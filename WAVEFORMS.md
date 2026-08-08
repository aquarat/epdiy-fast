# Waveform tables in this fork

This fork ships an additional, speed-tuned waveform table for the ED047TC1
(the 960x540 4.7" panel): `epdiy_ED047TC1_fast`. The stock tables are
untouched, so the two can be A/B tested at runtime.

## How the tables are generated

The epdiy waveform tables for most panels are **not** vendor panel
characterization data — they are produced by a two-stage script pipeline in
`scripts/`:

1. `epdiy_waveform_gen.py <DISPLAY>` emits a JSON waveform description on
   stdout. LUTs come from simple formulaic ramps; per-display
   `FRAME_TIMES_*` tables set the phase count and nominal per-phase times.
2. `waveform_hdrgen.py <name>` reads that JSON on stdin and prints the C
   header (LUT arrays + `EpdWaveformPhases` / `EpdWaveformMode` /
   `EpdWaveform` structs) on stdout.

The shipped `src/waveforms/epdiy_ED047TC1.h` is reproduced **byte-identically**
(verified on this tree) by:

```sh
cd scripts
python3 epdiy_waveform_gen.py ED047TC1 \
  | python3 waveform_hdrgen.py --export-modes 1,2,5,16,17 epdiy_ED047TC1 \
  > ../src/waveforms/epdiy_ED047TC1.h
```

Note the explicit `--export-modes 1,2,5,16,17`: without it,
`waveform_hdrgen.py` defaults its mode filter to `range(len(modes))`
(list *indices*, not mode *ids*) and silently drops GL16 (5) and the
EPDIY_*_TO_GL16 modes (16, 17).

The fast variant was generated the same way, using the pass-count options
added to the generator in this fork:

```sh
cd scripts
python3 epdiy_waveform_gen.py ED047TC1 --du-passes 3 --cold-range 5,15 --cold-du-passes 5 \
  | python3 waveform_hdrgen.py --export-modes 1,2,5,16,17 epdiy_ED047TC1_fast \
  > ../src/waveforms/epdiy_ED047TC1_fast.h
```

Generator options (all additive; a plain `epdiy_waveform_gen.py ED047TC1`
still reproduces the stock table exactly):

- `--du-passes N` — number of MODE_DU passes for the room-temperature
  (20-30 C) range. The DU LUT is identical in every pass, so this only
  changes the pass count.
- `--cold-range MIN,MAX` — add a second, colder temperature range (prepended,
  so temperature intervals stay ascending).
- `--cold-du-passes N` — DU pass count in the cold range (default: room
  passes + 2). All grayscale modes reuse the room-temperature LUTs in the
  cold range: their long 30/15-frame ramps already have charge margin, and
  regenerating them per-temperature is not something the formula models.

## What `epdiy_ED047TC1_fast` changes

| mode (type)                   | stock (20-30 C) | fast, 20-30 C | fast, 5-15 C |
|-------------------------------|-----------------|---------------|--------------|
| MODE_DU (1)                   | 5 passes        | **3 passes**  | 5 passes     |
| MODE_GC16 (2)                 | 30              | 30            | 30 (same LUT)|
| MODE_GL16 (5)                 | 30              | 30            | 30 (same LUT)|
| MODE_EPDIY_WHITE_TO_GL16 (16) | 15              | 15            | 15 (same LUT)|
| MODE_EPDIY_BLACK_TO_GL16 (17) | 15              | 15            | 15 (same LUT)|

The cold-range DU (5 passes) is byte-identical to the stock room DU.
GC16 quality is untouched by design — the fast table only reduces DU cost.

## Cost model (why pass count is the only lever)

On the ESP32-S3 LCD output path, every update scans out the full panel
height once per waveform pass at a fixed line time derived from the pixel
clock; the per-phase `phase_times` stored in these tables are **ignored**
(the LCD driver never reads them — line pacing comes only from pclk). At the
stock 20 MHz pclk that is 13 us/line x 544 lines + frame-start overhead ≈
**7.1 ms per pass**, regardless of dirty-rect size or which mode's "slow" or
"fast" phase is being driven.

Expected DU scan-out per update (any size), at 20 MHz:

- stock, 5 passes: ~35.5 ms
- fast, 3 passes: ~21.3 ms (−40%)

Measured baselines with the stock table (20 MHz, ~20 C): DU full-screen
66 ms, DU 100x50 partial 40-43 ms, GC16 full 238 ms. The non-scan-out
remainder (diff/copy/rails) is unaffected by the waveform, so expect roughly
DU partial ~29 ms and DU full ~52 ms with the fast table.

## Ghosting caveat — needs on-glass A/B

Each DU pass delivers a fixed quantum of charge; 3 passes instead of 5 means
~40% less total drive per transition. Plausible artifacts: weaker black/white
saturation, edge ghosting, slower ghost decay under repeated partials. None
of this can be validated without hardware — **A/B on glass** (text contrast
plus a checkerboard-invert ghosting test) before adopting the fast table as
the default, and keep the stock table's GC16 (identical in both tables) as a
periodic deep clean. DC-balance character is unchanged (same LUT shape, less
total drive), but that too is an on-glass question.

## Temperature ranges and runtime selection

`epdiy_ED047TC1_fast` declares two temperature intervals, `{5,15}` and
`{20,30}` (the stock table has only `{20,30}`). Two caveats about what the
runtime actually does with them, as of this tree:

- `waveform_temp_range_index()` (src/render.c) advances while
  `temp_intervals[idx].min < temperature`, i.e. it effectively selects the
  first range whose **min** is at or above the reported temperature. With
  this table that means the cold LUTs are used when the reported temperature
  is <= 5 C, not across the whole 5-15 C span. A selection loop comparing
  `.max` would give the intended window; that is a render.c change and is
  deliberately not made here.
- The default board temperature fallback reports 20 C when rails are off, so
  unless real temperature plumbing feeds `epd_draw_base()`/highlevel with a
  measured value, both ranges behave exactly like the stock room table.

Net effect: the cold range is currently inert scaffolding that costs ~6 KB of
flash (95 duplicated 64-byte phase LUTs plus structs); it becomes useful once
a real temperature source is wired in.

## Selecting a variant (consumer side)

The fast table is registered additively in `src/builtin_waveforms.c`; the
`epdiy_ED047TC1` symbol and the display default are unchanged. Opt in per
init:

```c
#include "epd_highlevel.h"
#include "waveforms/epdiy_fast_waveforms.h"

// stock (display default):
EpdiyHighlevelState hl = epd_hl_init(EPD_BUILTIN_WAVEFORM);

// fast variant:
EpdiyHighlevelState hl = epd_hl_init(&epdiy_ED047TC1_fast);
```

Low-level users pass the same pointer as the `waveform` argument of
`epd_draw_base()`. Since the waveform is chosen at init (or per draw), an
application config toggle is enough to A/B stock vs fast on the same build.
