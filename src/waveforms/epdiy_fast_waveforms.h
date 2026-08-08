/**
 * @file epdiy_fast_waveforms.h
 * @brief Declarations for the speed-tuned waveform variants shipped by this fork.
 *
 * The stock waveform tables (e.g. `epdiy_ED047TC1`, declared in
 * epd_internals.h) are unchanged. The `_fast` variants below are additive:
 * pass one of them to `epd_hl_init()` (or `epd_draw_base()`) instead of
 * `EPD_BUILTIN_WAVEFORM` to A/B against the stock table at runtime.
 *
 * See WAVEFORMS.md at the repository root for how these tables are
 * generated, what exactly the `_fast` variants change, and the expected
 * cost model on the ESP32-S3 LCD output path.
 */

#ifndef EPDIY_FAST_WAVEFORMS_H
#define EPDIY_FAST_WAVEFORMS_H

#include "epd_internals.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * ED047TC1 variant tuned for update speed on the S3 LCD path, where cost is
 * pass count x fixed per-pass scan-out time (~7.1 ms/pass at 20 MHz pclk):
 *
 *  - MODE_DU uses 3 passes instead of 5 in the 20-30 C range
 *    (~21.3 ms of scan-out instead of ~35.5 ms per update).
 *  - A second, colder temperature range (5-15 C) is included where MODE_DU
 *    uses 5 passes (EPD switching slows roughly 2x per 10-15 C drop).
 *  - All grayscale modes (GC16, GL16, WHITE/BLACK_TO_GL16) are identical to
 *    the stock table in both temperature ranges.
 *
 * Fewer DU passes deliver less total charge: expect somewhat weaker
 * black/white saturation and more edge ghosting. Validate on glass before
 * adopting; keep the stock table for comparison.
 */
extern const EpdWaveform epdiy_ED047TC1_fast;

#ifdef __cplusplus
}
#endif

#endif  // EPDIY_FAST_WAVEFORMS_H
