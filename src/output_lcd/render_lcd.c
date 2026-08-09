#include <stdint.h>
#include <string.h>

#include "../output_common/render_method.h"

#ifdef RENDER_METHOD_LCD

#include <rom/cache.h>
#include <esp_log.h>
#include <esp_timer.h>

// D27: stochastic producer transients must drop a frame, not hang both cores.
// Bound for the queue-full wait in lcd_calculate_frame. The output ISR drains
// one line every ~13 us, so a slot normally frees within microseconds; if no
// slot frees for this long, the ISR is stalled or the frame never started and
// waiting longer can only hang the (per-core, high-priority) feed task.
#define FEED_QUEUE_FULL_TIMEOUT_US 50000
// Bound for frame-level completion waits. A full frame scan-out takes on the
// order of 10 ms; 500 ms means the vsync ISR is dead, not slow.
#define FRAME_DONE_TIMEOUT_TICKS pdMS_TO_TICKS(500)

#include "render_lcd.h"
#include "epd_board.h"
#include "epdiy.h"
#include "../epd_internals.h"
#include "lcd_driver.h"
#include "../output_common/line_queue.h"
#include "../output_common/lut.h"
#include "../output_common/render_context.h"

static bool IRAM_ATTR fill_line_noop(RenderContext_t* ctx, uint8_t *line) {
    memset(line, 0x00, ctx->display_width / 4);
    return false;
}

static bool IRAM_ATTR fill_line_white(RenderContext_t* ctx, uint8_t *line) {
    memset(line, CLEAR_BYTE, ctx->display_width / 4);
    return false;
}

static bool IRAM_ATTR fill_line_black(RenderContext_t* ctx, uint8_t *line) {
    memset(line, DARK_BYTE, ctx->display_width / 4);
    return false;
}

__attribute__((optimize("O3")))
static bool IRAM_ATTR retrieve_line_isr(RenderContext_t* ctx, uint8_t *buf) {
    if (ctx->lines_consumed >= ctx->lines_total) {
        return false;
    }
    int thread = ctx->line_threads[ctx->lines_consumed];
    assert(thread < NUM_RENDER_THREADS);

    LineQueue_t *lq = &ctx->line_queues[thread];

    BaseType_t awoken = pdFALSE;

    if (lq_read(lq, buf) != 0) {
        ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
        memset(buf, 0x00, ctx->display_width / 4);
    }

    if (ctx->lines_consumed >= ctx->display_height) {
        memset(buf, 0x00, ctx->display_width / 4);
    }
    ctx->lines_consumed += 1;
    return awoken;
}

/// start the next frame in the current update cycle
static void IRAM_ATTR handle_lcd_frame_done(RenderContext_t *ctx) {
    epd_lcd_frame_done_cb(NULL, NULL);
    epd_lcd_line_source_cb(NULL, NULL);

    BaseType_t task_awoken = pdFALSE;
    xSemaphoreGiveFromISR(ctx->frame_done, &task_awoken);

    portYIELD_FROM_ISR();
}

void lcd_do_update(RenderContext_t *ctx) {

    epd_set_mode(1);

    // D27: stochastic producer transients must drop a frame, not hang both
    // cores. Drain completion semaphores that a previously timed-out update
    // may have left in a given state (a late ISR / feed-task give after our
    // bounded wait expired), so this update's frame accounting starts clean.
    xSemaphoreTake(ctx->frame_done, 0);
    for (int i = 0; i < NUM_RENDER_THREADS; i++) {
        xSemaphoreTake(ctx->feed_done_smphr[i], 0);
    }

    for (uint8_t k = 0; k < ctx->cycle_frames; k++) {
        epd_lcd_frame_done_cb((frame_done_func_t)handle_lcd_frame_done, ctx);
        prepare_context_for_next_frame(ctx);

        // start both feeder tasks
        xTaskNotifyGive(ctx->feed_tasks[!xPortGetCoreID()]);
        xTaskNotifyGive(ctx->feed_tasks[xPortGetCoreID()]);

        // transmission is started in renderer threads, now wait util it's done.
        // D27: stochastic producer transients must drop a frame, not hang
        // both cores. Bounded: if a feed task aborted before the trigger
        // line, epd_lcd_start_frame() was never called and frame_done will
        // never be given; if the vsync ISR died mid-frame, likewise. Either
        // way waiting forever hangs the render; record the underrun error,
        // detach the callbacks (so a wedged/late ISR cannot fire into a
        // later update) and abort the remaining passes.
        bool frame_ok = xSemaphoreTake(ctx->frame_done, FRAME_DONE_TIMEOUT_TICKS) == pdTRUE;
        if (!frame_ok) {
            ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
            epd_lcd_line_source_cb(NULL, NULL);
            epd_lcd_frame_done_cb(NULL, NULL);
            ESP_LOGE("epd_lcd", "timeout waiting for frame %d completion", ctx->current_frame);
        }

        for (int i = 0; i < NUM_RENDER_THREADS; i++) {
            // D27: bounded as well. The feed tasks' queue-full spins are
            // themselves time-bounded, so they always give feed_done shortly;
            // a timeout here means a feed task is wedged outside our control
            // and continuing to notify it next frame would desync the
            // handshake -- abort the update instead of hanging.
            if (xSemaphoreTake(ctx->feed_done_smphr[i], FRAME_DONE_TIMEOUT_TICKS) != pdTRUE) {
                ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
                ESP_LOGE("epd_lcd", "timeout waiting for feed task %d", i);
                frame_ok = false;
            }
        }

        ctx->current_frame++;

        // make the watchdog happy.
        vTaskDelay(0);

        if (!frame_ok) {
            break;
        }
    }

    epd_lcd_line_source_cb(NULL, NULL);
    epd_lcd_frame_done_cb(NULL, NULL);

    epd_set_mode(0);
}

void epd_push_pixels_lcd(RenderContext_t *ctx, short time, int color) {
    epd_set_mode(1);
    ctx->current_frame = 0;
    epd_lcd_frame_done_cb((frame_done_func_t)handle_lcd_frame_done, ctx);
    if (color == 0) {
        epd_lcd_line_source_cb((line_cb_func_t)&fill_line_black, ctx);
    } else if (color == 1) {
        epd_lcd_line_source_cb((line_cb_func_t)&fill_line_white, ctx);
    } else {
        epd_lcd_line_source_cb((line_cb_func_t)&fill_line_noop, ctx);
    }
    // D27: stochastic producer transients must drop a frame, not hang both
    // cores. Drain a stale give from a previously timed-out wait, then bound
    // this wait too: on success the ISR detaches both callbacks itself
    // (handle_lcd_frame_done), so on timeout we must detach them here to keep
    // a wedged/late ISR from firing into a later update.
    xSemaphoreTake(ctx->frame_done, 0);
    epd_lcd_start_frame();
    if (xSemaphoreTake(ctx->frame_done, FRAME_DONE_TIMEOUT_TICKS) != pdTRUE) {
        ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
        epd_lcd_line_source_cb(NULL, NULL);
        epd_lcd_frame_done_cb(NULL, NULL);
        ESP_LOGE("epd_lcd", "timeout waiting for push_pixels frame completion");
    }
    epd_set_mode(0);
}

#define int_min(a, b) (((a) < (b)) ? (a) : (b))
__attribute__((optimize("O3")))
void IRAM_ATTR lcd_calculate_frame(RenderContext_t *ctx, int thread_id) {
    uint8_t* input_line = ctx->feed_line_buffers[thread_id];

    LineQueue_t *lq = &ctx->line_queues[thread_id];
    int l = 0;

    lut_func_t input_calc_func = get_lut_function(ctx);

    // if there is an error, start the frame but don't feed data.
    if (ctx->error) {
        memset(ctx->line_threads, 0, ctx->lines_total);
        epd_lcd_line_source_cb((line_cb_func_t)&retrieve_line_isr, ctx);
        epd_lcd_start_frame();
        ESP_LOGW("epd_lcd", "draw frame draw initiated, but an error flag is set: %X", ctx->error);
        return;
    }

    assert(input_calc_func != NULL);

    // line must be able to hold 2-pixel-per-byte or 1-pixel-per-byte data
    memset(input_line, 0x00, ctx->display_width);


    EpdRect area = ctx->area;
    int min_y, max_y, bytes_per_line, _ppB;
    const uint8_t *ptr_start;
    get_buffer_params(ctx, &bytes_per_line, &ptr_start, &min_y, &max_y, &_ppB);

    assert(area.width == ctx->display_width && area.x == 0 && !ctx->error);

    // index of the line that triggers the frame output when processed
    int trigger_line = int_min(63, max_y - min_y);

    while (l = atomic_fetch_add(&ctx->lines_prepared, 1), l < ctx->lines_total) {

        ctx->line_threads[l] = thread_id;

        // queue is sufficiently filled to fill both bounce buffers, frame
        // can begin
        if (l - min_y == trigger_line) {
            epd_lcd_line_source_cb((line_cb_func_t)&retrieve_line_isr, ctx);
            epd_lcd_start_frame();
        }

        if (l < min_y || l >= max_y ||
            (ctx->drawn_lines != NULL &&
             !ctx->drawn_lines[l - area.y])) {
            uint8_t *buf = NULL;
            int64_t spin_start_us = 0;
            while (buf == NULL) {
                // break in case of errors
                if (ctx->error & EPD_DRAW_EMPTY_LINE_QUEUE) {
                    printf("on err 1: %d %d\n", ctx->lines_prepared, ctx->lines_consumed);
                    lq_reset(lq);
                    return;
                };

                buf = lq_current(lq);
                if (buf == NULL) {
                    // D27: stochastic producer transients must drop a frame,
                    // not hang both cores. If the ISR stops draining the
                    // queue (frame never started, LCD peripheral wedged, ...)
                    // this loop would otherwise spin forever at near-max
                    // priority, pinned on this core, starving everything --
                    // including the sibling feed task on the other core.
                    // Bound the wait by wall time (esp_timer, NOT ticks:
                    // taskYIELD spins far faster than the tick), then record
                    // the existing underrun error and exit cleanly; the
                    // feed_done handshake is performed by our caller
                    // (render_thread), so returning here is balanced.
                    int64_t now_us = esp_timer_get_time();
                    if (spin_start_us == 0) {
                        spin_start_us = now_us;
                    } else if (now_us - spin_start_us > FEED_QUEUE_FULL_TIMEOUT_US) {
                        ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
                        printf("queue-full timeout 1: %d %d\n",
                               ctx->lines_prepared, ctx->lines_consumed);
                        lq_reset(lq);
                        return;
                    }
                    // The queue is full, i.e. we are ahead of the output ISR.
                    // Yield instead of busy-spinning, so equally-prioritized
                    // work can run while we wait for a free slot.
                    // taskYIELD() rather than vTaskDelay(1): the ISR drains
                    // one line every ~13 us, so a full 32-line queue only
                    // buys ~420 us of slack -- far less than a FreeRTOS tick
                    // (1-10 ms), which a blocking delay could sleep for and
                    // thereby underrun the queue (see epdiy-fast tuning doc,
                    // feed-task priority fix).
                    taskYIELD();
                }
            }
            memset(buf, 0x00, lq->element_size);
            lq_commit(lq);
            continue;
        }

        uint32_t *lp = (uint32_t *)input_line;
        const uint8_t *ptr = ptr_start + bytes_per_line * (l - min_y);

        Cache_Start_DCache_Preload((uint32_t)ptr, ctx->display_width, 0);

        lp = (uint32_t *)ptr;

        uint8_t *buf = NULL;
        int64_t spin_start_us = 0;
        while (buf == NULL) {
            // break in case of errors
            if (ctx->error & EPD_DRAW_EMPTY_LINE_QUEUE) {
                lq_reset(lq);
                printf("on err 2: %d %d\n", ctx->lines_prepared, ctx->lines_consumed);
                return;
            };

            buf = lq_current(lq);
            if (buf == NULL) {
                // D27: stochastic producer transients must drop a frame, not
                // hang both cores. Bounded wall-time wait; see the rationale
                // at the identical timeout in the skipped-line loop above.
                int64_t now_us = esp_timer_get_time();
                if (spin_start_us == 0) {
                    spin_start_us = now_us;
                } else if (now_us - spin_start_us > FEED_QUEUE_FULL_TIMEOUT_US) {
                    ctx->error |= EPD_DRAW_EMPTY_LINE_QUEUE;
                    printf("queue-full timeout 2: %d %d\n",
                           ctx->lines_prepared, ctx->lines_consumed);
                    lq_reset(lq);
                    return;
                }
                // Queue full: yield instead of busy-spinning. See the
                // rationale at the yield in the skipped-line loop above.
                taskYIELD();
            }
        }

        (*input_calc_func)(lp, buf, ctx->conversion_lut, ctx->display_width);

        lq_commit(lq);
    }
}

#endif
