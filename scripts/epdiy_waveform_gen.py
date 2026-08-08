#!env python3

import argparse
import json
from modenames import mode_names, mode_id

"""
This script generates json files to generate waveforms from.
"""

FRAME_TIMES_WHITE_TO_GL16 = {
    "ED097OC4": [3.0, 3.0, 2.0, 2.0, 3.0, 3.0, 3.0, 4.0, 4.0, 5.0, 5.0, 5.0, 10.0, 20.0, 30.0],
    "ED097OC1": [3.0, 3.0, 2.0, 2.0, 3.0, 3.0, 3.0, 4.0, 4.0, 5.0, 5.0, 5.0, 10.0, 20.0, 30.0],
    "ED060SC4": [3.0, 3.0, 2.0, 2.0, 3.0, 3.0, 3.0, 4.0, 4.0, 5.0, 5.0, 5.0, 10.0, 20.0, 30.0],
    "ED060XC3": [5.0, 4.0, 3.0, 3.0, 3.0, 3.0, 4.0, 4.0, 4.0, 5.0, 5.0, 5.0, 10.0, 20.0, 120.0],
    "ED047TC1": [3.0, 3.0, 2.0, 2.0, 3.0, 3.0, 3.0, 4.0, 4.0, 5.0, 5.0, 5.0, 10.0, 20.0, 30.0],
    "ED097TC2": [1.5, .8, .8, .8, .8, .8, 1.0, 1.0, 1.0, 1.0, 2.0, 2.0, 5.0, 10.0, 20.0],
    "ED060SCT": [1.5, .8, .8, .8, .8, .8, 1.0, 1.0, 1.0, 1.0, 2.0, 2.0, 5.0, 10.0, 20.0],
    "ED133UT2": [6.0, 3.0, 2.0, 2.0, 2.0, 2.0, 2.0, 3.0, 3.0, 3.0, 5.0, 5.0, 10.0, 20.0, 30.0],
}

FRAME_TIMES_BLACK_TO_GL16 = {

    "ED097OC4": [1.0, 1.0, .8, .8, .8, .8, .8, 1.0, 1.0, 1.5, 1.5, 2.0, 2.0, 10.0, 30.0],
    "ED097OC1": [1.0, 1.0, .8, .8, .8, .8, .8, 1.0, 1.0, 1.5, 1.5, 2.0, 2.0, 10.0, 30.0],
    "ED060SC4": [1.0, 1.0, .8, .8, .8, .8, .8, .8, .8, 1.0, 1.0, 2.0, 2.0, 10.0, 30.0],
    "ED060XC3": [1.0, 1.0, .5, .5, .5, .5, .5, .5, .5, 1.0, 1.0, 2.0, 2.0, 10.0, 30.0],
    "ED047TC1": [1.0, 1.0, .8, .8, .8, .8, .8, 1.0, 1.0, 1.5, 1.5, 2.0, 2.0, 10.0, 30.0],
    "ED097TC2": [1.5, .8, .4, .3, .3, .3, .3, .6, .6, .6, .6, 1.5, 2.0, 5.0, 15.0],
    "ED060SCT": [1.5, .8, .4, .3, .3, .3, .3, .6, .6, .6, .6, 1.5, 2.0, 5.0, 15.0],
    "ED133UT2": [2.0, 1.5, 1.5, 1.5, 1.5, 1.5, 1.5, 1.5, 1.5, 2.0, 3.0, 3.0, 5.0, 10.0, 20.0]
}

FRAME_TIMES_DU = {
    "ED097OC4": [100, 100, 100, 100],
    "ED097OC1": [100, 100, 100, 100],
    "ED060SC4": [100, 100, 100, 100],
    "ED060XC3": [100, 100, 100, 100],
    "ED047TC1": [100, 100, 100, 100, 100],
    "ED097TC2": [100, 100, 100, 100, 100],
    "ED060SCT": [100, 100, 100, 100, 100],
    "ED133UT2": [100, 100, 100, 100]
}


def generate_frame(lut_func):
    phase = []
    for t in range(0, 32):
        line = []
        for f in range(0, 32):
            line.append(lut_func(t, f))
        phase.append(line)
    return phase

def generate_mode_x_to_GL16(display, mode):
    """
    Generates LUTs for drawing successive black frames
    on a white screen.
    """
    frame_times = None
    dirfunc = None
    if mode_names[mode] == "MODE_EPDIY_WHITE_TO_GL16":
        frame_times = FRAME_TIMES_WHITE_TO_GL16[display]
        def dirfunc(f, t, frame):
            return (t < (30 - 2 * frame) and f == 30)
        dirfunc = dirfunc

    elif mode_names[mode] == "MODE_EPDIY_BLACK_TO_GL16":
        frame_times = FRAME_TIMES_BLACK_TO_GL16[display]
        def dirfunc(f, t, frame):
            return 2 * (t > (2 * frame) and f == 0)
        dirfunc = dirfunc
    else:
        raise ValueError(f"Cannot generate {mode} here.")

    phases = []
    for frame in range(15):
        phase = generate_frame(lambda t, f: dirfunc(f, t, frame))
        phases.append(phase)
    return {"mode": mode, "ranges": [{"index": 0, "phases": phases, "phase_times": frame_times}]}

def generate_mode_GC16(display):
    """
    Do arbitrary transitions by going to full black, then the desired value.
    """
    phases = []
    for frame in range(15):
        phase = generate_frame(lambda t, f: f >= (30 - 2 * frame))
        phases.append(phase)
    for frame in range(15):
        phase = generate_frame(lambda t, f: 2 * (t > (2 * frame)))
        phases.append(phase)

    frame_times = FRAME_TIMES_WHITE_TO_GL16[display] + FRAME_TIMES_BLACK_TO_GL16[display]
    return {"mode": mode_id("MODE_GC16"), "ranges": [{"index": 0, "phases": phases, "phase_times": frame_times}]}

def generate_mode_GL16(display):
    """
    Do non-flashing arbitrary transitions by going to full black, then the desired value.
    """
    phases = []
    for frame in range(15):
        phase = generate_frame(lambda t, f: f >= (30 - 2 * frame))
        phase[30][30] = 0
        phase[0][0] = 0
        phases.append(phase)
    for frame in range(15):
        phase = generate_frame(lambda t, f: 2 * (t > (2 * frame)))
        phase[30][30] = 0
        phase[0][0] = 0
        phases.append(phase)

    frame_times = FRAME_TIMES_WHITE_TO_GL16[display] + FRAME_TIMES_BLACK_TO_GL16[display]
    return {"mode": mode_id("MODE_GL16"), "ranges": [{"index": 0, "phases": phases, "phase_times": frame_times}]}


def generate_du(display, num_phases=None):
    """
    Generate the "direct update" mode for a display.

    If num_phases is given, it overrides the pass count from FRAME_TIMES_DU,
    keeping the formula's fixed per-phase time of 100 (in 1/10 ms units).
    """
    if num_phases is None:
        frame_times = FRAME_TIMES_DU[display]
    else:
        frame_times = [100] * num_phases
    num_phases = len(frame_times)

    phases = []
    for frame in range(num_phases):
        def lutfunc(t, f):
            if t == 0 and f > 0:
                return 1
            elif t == 30 and f < 30:
                return 2
            else:
                return 0
        phase = generate_frame(lutfunc)
        phases.append(phase)

    return {"mode": mode_id("MODE_DU"), "ranges": [{"index": 0, "phases": phases, "phase_times": frame_times}]}


def generate_epdiy_waveform(display, du_passes=None, cold_range=None, cold_du_passes=None):
    # we say that these temperature waveforms are valid in ~room temperature.
    default_temperature_range = {"from": 20, "to": 30}

    white_to_gl16 = generate_mode_x_to_GL16(display, mode_id("MODE_EPDIY_WHITE_TO_GL16"))
    black_to_gl16 = generate_mode_x_to_GL16(display, mode_id("MODE_EPDIY_BLACK_TO_GL16"))
    gc16 = generate_mode_GC16(display)
    gl16 = generate_mode_GL16(display)
    du = generate_du(display, du_passes)

    modes = [
        du,
        gc16,
        gl16,
        white_to_gl16,
        black_to_gl16
    ]

    range_bounds = [default_temperature_range]

    if cold_range is not None:
        # Prepend a colder temperature range. EPD particle mobility drops
        # sharply with temperature, so the cold DU gets more passes; the
        # grayscale modes reuse the room-temperature LUTs (their long ramps
        # already have margin, and the S3 LCD path ignores phase timings).
        if cold_du_passes is None:
            cold_du_passes = (du_passes or len(FRAME_TIMES_DU[display])) + 2
        cold_du = generate_du(display, cold_du_passes)

        for mode in modes:
            room = dict(mode["ranges"][0])
            if mode is du:
                cold = dict(cold_du["ranges"][0])
            else:
                cold = dict(room)
            cold["index"] = 0
            room["index"] = 1
            mode["ranges"] = [cold, room]

        range_bounds = [
            {"from": cold_range[0], "to": cold_range[1]},
            default_temperature_range,
        ]

    temperature_ranges = {"range_bounds": range_bounds}
    return {"temperature_ranges": temperature_ranges, "modes": modes}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description="Generate an epdiy waveform description (JSON on stdout)."
    )
    parser.add_argument("display", help="display name, e.g. ED047TC1")
    parser.add_argument(
        "--du-passes",
        type=int,
        default=None,
        help="override the number of DU (direct update) passes for the room-temperature range.",
    )
    parser.add_argument(
        "--cold-range",
        default=None,
        help="add a colder temperature range as 'min,max' in °C (e.g. '5,15').",
    )
    parser.add_argument(
        "--cold-du-passes",
        type=int,
        default=None,
        help="number of DU passes for the cold range (default: room passes + 2).",
    )
    args = parser.parse_args()

    cold_range = None
    if args.cold_range:
        cold_range = tuple(map(int, args.cold_range.split(",")))

    waveform = generate_epdiy_waveform(
        args.display,
        du_passes=args.du_passes,
        cold_range=cold_range,
        cold_du_passes=args.cold_du_passes,
    )
    print (json.dumps(waveform))
