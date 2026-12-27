#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""frame-poses' A10 negative control over several tick phases (#495). Synthetic frame
timings: no engine, no game data, no ports.

With com_unlock_tickFrames 0 a tick frame is a base draw: it shows the tick's game time at
fraction 0, late by the part of the tick already elapsed when it is prepared. At cap 60
that is the offset of the frame grid from the tick boundary (0 to 16.7 ms) plus the tick's
own work, so the control's late signal depends on the phase of the frames against the
ticks. Before #495 the control measured one phase, and on a network client one run
measured +3.66 ms mean (+3.30 median) over 104 tick frames, under the 4.3 ms it needs
(A10's 3.3 ms bound at cap 60 plus CONTROL_MARGIN_MS). Pinned here:
  * the issue's phase on its own fails the control, as it did before #495 (the condition
    main used is reproduced in old_control_passes), and tick_control_check gives the same
    verdict for one phase;
  * the same phase with the frame grid moved a third and two thirds of a frame period
    earlier, as the live run now measures it, passes; through replay(), on an observer log
    as the live run writes it, too (replay() before #495 read the first phase only, and
    failed);
  * the control does not pass when the tick frames are on time: with the feature on at
    every phase, with base draws drawn at the tick boundary, or when the shift did not
    move the phase (the same unfavourable phase three times);
  * every phase must show the feature off (one phase with its tick frames unlocked fails
    the control, though the pool is late), and every phase needs MIN_PAIRS tick frames;
  * the bound and the margin are A10's: a pool late by 4.0 ms fails at cap 60.
"""

from __future__ import annotations

import contextlib
import io
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_frame_poses as T  # noqa: E402

failures: list[str] = []
CAP = 60
TICK_US = 33000      # a game tick, in wall time as in game time
FRAME_MS = 16.5      # two frames a tick, so one phase holds for the whole run
WORK_MS = 3.0        # from a tick frame's start to its draw: the tick and the prediction run first
RO_WORK_MS = 1.0     # the same for a render-only frame
T0_US = 50_000_000
GT0 = 99_000


def check(name: str, ok: bool, detail: str) -> None:
    print(f"{'PASS' if ok else 'FAIL'}  {name}: {detail}")
    if not ok:
        failures.append(name)


def draws(offsets: list[float], feature_on: bool, t0_us: int = T0_US, work_ms: float = WORK_MS) -> list[dict]:
    """One phase's FRAME_POSE draws at cap 60. Tick n starts at wall time t0 + n x 33 ms and
    game time GT0 + 33 n. Its first frame starts offsets[n] ms after that and draws work_ms
    later (the tick frame); the next frame, FRAME_MS later, is a render-only draw at the
    fraction of the tick elapsed when it draws. With the feature off the tick frame is a base
    draw (ud=0, fr=-1); with it on it is unlocked at its own fraction."""
    out = []
    for n, g in enumerate(offsets):
        b = t0_us + n * TICK_US
        gt = GT0 + 33 * n
        e_tick = g + work_ms
        e_ro = g + FRAME_MS + RO_WORK_MS
        assert 0.0 <= g < FRAME_MS and e_ro < 33.0, (g, e_ro)
        tick = {"us": b + round(e_tick * 1000), "gt": gt, "ud": 0, "cu": 1, "fr": -1.0}
        if feature_on:
            tick.update(ud=1, fr=e_tick / 33.0)
        out.append(tick)
        out.append({"us": b + round(e_ro * 1000), "gt": gt, "ud": 1, "cu": 1, "fr": e_ro / 33.0})
    return out


def shifted(offsets: list[float], k: int) -> list[float]:
    """The frame grid moved k thirds of a frame period earlier against the ticks: a tick frame
    that would start before the tick boundary is the next frame."""
    return [(g - k * FRAME_MS / 3.0) % FRAME_MS for g in offsets]


def issue_offsets(ticks: int = 105, every: int = 26) -> list[float]:
    """The issue's phase: tick frames late by +3.30 ms, and one in 26 by +12.66 (a clock
    correction moved the tick a frame later), so that 104 of them (the first draw is not
    counted as a tick frame) present +3.66 ms mean, +3.30 median."""
    return [9.66 if n % every == 13 else 0.30 for n in range(ticks)]


def old_control_passes(c10: dict) -> bool:
    """The control before #495 (main at 6e672ee), on tick_frame_check of the one phase."""
    return not (c10["unlocked_ok"] or c10["lag_ok"] is not False or c10["n"] < T.MIN_PAIRS
                or c10["mean"] is None or c10["mean"] < c10["bound"] + T.CONTROL_MARGIN_MS)


tick_control_check = getattr(T, "tick_control_check", None)   # None before #495


def control(phases: list[list[dict]]) -> dict | None:
    return tick_control_check(phases, CAP) if tick_control_check is not None else None


def need_new(name: str) -> bool:
    if tick_control_check is None:
        check(name, False, "test_frame_poses has no tick_control_check (the control before #495)")
        return False
    return True


# 1. the issue's phase alone: the control before #495 fails it, and so does the new one
base = issue_offsets()
p0 = draws(base, feature_on=False)
c_old = T.tick_frame_check([p0], CAP)
check("the issue's phase: +3.66 ms mean, +3.30 median over 104 tick frames, none unlocked",
      c_old["n"] == 104 and abs(c_old["mean"] - 3.66) < 0.005 and "(median +3.30)" in c_old["detail"]
      and c_old["detail"].startswith("0 of 104 tick frames unlocked"), c_old["detail"])
check("the threshold is A10's bound plus the margin: 3.33 + 1.0 ms at cap 60",
      abs(c_old["bound"] - 1000.0 / 60 / 5) < 1e-9 and T.CONTROL_MARGIN_MS == 1.0 and T.TICK_LAG_MS == 3.0,
      f"bound {c_old['bound']:.3f} ms, margin {T.CONTROL_MARGIN_MS} ms")
check("the control before #495 fails the issue's phase (the flake)", not old_control_passes(c_old), c_old["detail"])
if need_new("tick_control_check on the issue's phase alone gives the same verdict"):
    r = control([p0])
    check("tick_control_check on the issue's phase alone gives the same verdict", r["ok"] is False, r["detail"])

# 2. the same phase with the frame grid a third and two thirds of a frame period earlier
p1 = draws(shifted(base, 1), feature_on=False, t0_us=T0_US + 10_000_000)
p2 = draws(shifted(base, 2), feature_on=False, t0_us=T0_US + 20_000_000)
if need_new("three phases a third of a frame period apart pass the control"):
    r = control([p0, p1, p2])
    check("three phases a third of a frame period apart pass the control", r["ok"] is True, r["detail"])
    pool = r["pool"]
    check("  pooled: 312 tick frames, none unlocked, +8.95 ms mean, +8.80 median",
          pool["n"] == 312 and pool["unlocked"] == 0 and abs(pool["mean"] - 8.95) < 0.01
          and abs(pool["median"] - 8.80) < 0.005, pool["detail"])

# 3. frames on time: the control must not pass
on = [draws(base, True), draws(shifted(base, 1), True, T0_US + 10_000_000),
      draws(shifted(base, 2), True, T0_US + 20_000_000)]
if need_new("feature on at every phase: the control does not pass"):
    r = control(on)
    check("feature on at every phase: the control does not pass", r["ok"] is False, r["detail"])
    check("  every tick frame unlocked and on time (pooled mean within 0.01 ms)",
          all(x["unlocked"] == x["n"] for x in r["phases"]) and abs(r["pool"]["mean"]) < 0.01, r["pool"]["detail"])
at_boundary = [draws([0.0] * 105, False, T0_US + k * 10_000_000, work_ms=0.0) for k in range(3)]
if need_new("base draws at the tick boundary (no late signal): the control does not pass"):
    r = control(at_boundary)
    check("base draws at the tick boundary (no late signal): the control does not pass", r["ok"] is False, r["detail"])
same = [draws(base, False, T0_US + k * 10_000_000) for k in range(3)]
if need_new("the shift did not move the phase (the issue's phase three times): the control does not pass"):
    r = control(same)
    check("the shift did not move the phase (the issue's phase three times): the control does not pass",
          r["ok"] is False and abs(r["pool"]["mean"] - 3.66) < 0.005, r["detail"])

# 4. every phase must show the feature off, with enough tick frames
if need_new("one phase with its tick frames unlocked fails the control, though the pool is late"):
    r = control([p0, p1, draws(shifted(base, 2), True, T0_US + 20_000_000)])
    check("one phase with its tick frames unlocked fails the control, though the pool is late",
          r["ok"] is False and r["pool"]["mean"] >= r["pool"]["bound"] + T.CONTROL_MARGIN_MS, r["detail"])
if need_new("a phase with fewer than MIN_PAIRS tick frames fails the control"):
    short = draws(shifted(base, 2)[:T.MIN_PAIRS], False, T0_US + 20_000_000)   # 19 counted tick frames
    r = control([p0, p1, short])
    check("a phase with fewer than MIN_PAIRS tick frames fails the control", r["ok"] is False, r["detail"])

# 5. the margin is kept: late by more than the bound but less than the margin fails
four = [draws([1.0] * 105, False, T0_US + k * 10_000_000) for k in range(3)]   # 1.0 + 3.0 work: +4.0 ms
if need_new("a pool late by +4.0 ms (beyond 3.3, short of 4.3) fails the control"):
    r = control(four)
    check("a pool late by +4.0 ms (beyond 3.3, short of 4.3) fails the control",
          r["ok"] is False and r["pool"]["lag_ok"] is False and abs(r["pool"]["mean"] - 4.0) < 0.005, r["detail"])


# 6. replay(): an observer log as the live run writes it (FRAME_POSE lines between FP_BEGIN
#    and FP_END markers; replay drops EDGE_S at each edge of a segment)
def pose_line(n: int, d: dict, cap: int) -> str:
    return (f"FRAME_POSE: n={n} us={d['us']} cap={cap} gt={d['gt']} fn={(d['gt'] - GT0) // 33} ud={d['ud']}"
            f" cu={d['cu']} fr={d['fr']:.4f} vp=0 view=0.000,0.000,0.000,0.000,0.000,0.000 wpn=- seat=- veh=-")


def observer_log(segments: list[tuple[str, int, list[dict]]]) -> str:
    lines, n = [], 0
    for name, cap, ds in segments:
        lines.append(f"FP_BEGIN {name} {cap}")
        for d in ds:
            lines.append(pose_line(n, d, cap))
            n += 1
        lines.append(f"FP_END {name} {cap}")
    return "\n".join(lines) + "\n"


def replay(segments: list[tuple[str, int, list[dict]]]) -> tuple[int, str]:
    # replay() needs the uncapped calibration segment: 1 s of draws at 400 fps
    calib = [{"us": T0_US - 5_000_000 + 2500 * i, "gt": GT0 - 99_000, "ud": 1, "cu": 1, "fr": 0.5} for i in range(400)]
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "join-vulkan.log"
        path.write_text(observer_log([("calibrate", 0, calib)] + segments))
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = T.replay(str(path), "join", 1)
    line = next((ln for ln in out.getvalue().splitlines() if "com_unlock_tickFrames 0" in ln), "(no control line)")
    return code, line


long_base = issue_offsets(ticks=130)   # 4.3 s, about the live control's walk
code, line = replay([("controltick", CAP, draws(long_base, False)),
                     ("controltick1", CAP, draws(shifted(long_base, 1), False, T0_US + 10_000_000)),
                     ("controltick2", CAP, draws(shifted(long_base, 2), False, T0_US + 20_000_000))])
check("replay: a log of the three phases passes the control (exit 0)", code == 0, line)
code, line = replay([("controltick", CAP, draws(long_base, True)),
                     ("controltick1", CAP, draws(shifted(long_base, 1), True, T0_US + 10_000_000)),
                     ("controltick2", CAP, draws(shifted(long_base, 2), True, T0_US + 20_000_000))])
check("replay: the same log with the feature on fails the control (exit 1)", code == 1, line)
code, line = replay([("controltick", CAP, draws(long_base, False))])
check("replay: a log from before #495 (the issue's phase only) fails it as before (exit 1)", code == 1, line)

if failures:
    print(f"\nFAIL: {len(failures)} checks: " + "; ".join(failures))
    sys.exit(1)
print("\nPASS: the A10 control is judged over its phases, with A10's bound and margin")
