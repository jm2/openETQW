#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ground cover costs only what is in view, and only when it changes (Vulkan).

A stuff snapshot (the grass and rubbish around the player) is built in batches and drawn
until the player moves. Its batches' bounds were left empty, so all of them were drawn
whichever way the player looked; every 10 degrees of turning built the same snapshot again;
and every frame copied it into the frame arena, which is host memory: 2 MB a frame on
valley at the high preset, read by the GPU across the bus.

The Vulkan client stands at valley's GDF base with the high preset's ground cover and looks
in four directions. r_showStuffCache prints each build and its batches, r_showVertexCache
what each frame put in the frame arena ("dynamic") and which static caches it drew from
("used"), here with r_skipStuff 0 and then 1 (a batch is two caches):
  V1 the snapshot is not copied: at most 64 KB more in the frame arena with it than without
  V2 batches out of view are not drawn: at most 60% of them in any direction
  V3 batches in view are: the four directions together draw at least as many as there are
  V4 turning does not build the snapshot again

Usage: test_stuff_vertex_cache.py [--client-binary PATH] [--port N] [--log-dir DIR]
Exit status: 0 pass, 1 fail, 77 skip (no client binary or retail data).
"""

from __future__ import annotations

import argparse
import re
import statistics
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import etqw_harness as h  # noqa: E402
from test_campaign_client_maps import find_client  # noqa: E402
from test_client_network import VulkanClient  # noqa: E402
from test_reconnect_restart import Failed  # noqa: E402

VIEW = "10600 -10824 1480.5"
YAWS = (90, 180, 270, 0)
MAX_STREAMED_KB = 64
MAX_SHARE = 0.60
FADE_END = 4500
BUILT = re.compile(r"stuff: \S+ built (\d+) ")
LINE = re.compile(r"vertex dynamic:(\d+)=(\d+)k.*static alloc:\d+=\d+k used:(\d+)=(\d+)k")


class DevmapClient(VulkanClient):
    """The Vulkan client on a devmap (cheats on, for setviewpos), spawned as a GDF soldier."""

    def command_line(self):
        args = super().command_line()
        assert args[-2] == "+spawnServer"
        return args[:-2] + ["+devmap", args[-1], "+clientTeam", "gdf", "+clientClass", "soldier", "+closeLimbo"]


def cache_use(gfx: DevmapClient) -> tuple[int, int, int, int]:
    """Medians over a second's frames: frame arena blocks and KB, static blocks and KB drawn."""
    mark = gfx.mark()
    gfx.send("set r_showVertexCache 1")
    time.sleep(1.0)
    gfx.send("set r_showVertexCache 0")
    gfx.sync()
    frames = [m.groups() for m in (LINE.search(ln.text) for ln in gfx.snapshot(mark)) if m]
    if len(frames) < 10:
        raise Failed(f"r_showVertexCache printed {len(frames)} lines in a second (need >= 10)")
    return tuple(int(statistics.median(int(f[i]) for f in frames)) for i in range(4))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29948)
    ap.add_argument("--log-dir")
    args = ap.parse_args()
    try:
        client = find_client(args.client_binary)
        data = h.resolve_data_path()
    except h.SkipTest as e:
        print(f"[SKIP] {e}")
        return h.EXIT_SKIP
    h.install_signal_handlers()
    log = None
    if args.log_dir:
        Path(args.log_dir).mkdir(parents=True, exist_ok=True)
        log = Path(args.log_dir) / "stuff-vertex-cache.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    # the high preset's distances (specs/highspec_foliage.dat)
    gfx = DevmapClient(client, data, args.port, map_name="valley", log_path=log,
                       cvars={"si_rules": "sdGameRulesObjective", "r_rayTracing": "0", "r_skipStuff": "0",
                              "r_stuffFadeStart": "4000", "r_stuffFadeEnd": str(FADE_END)})
    gfx.name = "VulkanClient"
    try:
        gfx.start()
        if not gfx.wait_for_text("spectating 0", 240.0):
            raise Failed("the player never spawned on valley")
        gfx.sync()
        time.sleep(6.0)
        for command in ("god", f"setviewpos {VIEW} {YAWS[0]} 0 0"):
            gfx.send(command)
        gfx.sync()
        time.sleep(3.0)
        # a changed fade distance builds the snapshot where the player stands
        mark = gfx.mark()
        for command in ("set r_showStuffCache 1", f"set r_stuffFadeEnd {FADE_END + 1}", f"set r_stuffFadeEnd {FADE_END}"):
            gfx.send(command)
            gfx.sync()
            time.sleep(1.0)
        built = [int(m.group(1)) for m in (BUILT.search(ln.text) for ln in gfx.snapshot(mark)) if m]
        if not built or built[-1] < 20:
            raise Failed(f"no snapshot of at least 20 batches was built ({built})")
        batches = built[-1]
        print(f"valley: {batches} batches")
        mark = gfx.mark()
        drawn = {}
        for yaw in YAWS:
            gfx.send(f"setviewpos {VIEW} {yaw} 0 0")
            gfx.sync()
            time.sleep(2.0)
            use = {}
            for skip in (0, 1):
                gfx.send(f"set r_skipStuff {skip}")
                gfx.sync()
                time.sleep(1.0)
                use[skip] = cache_use(gfx)
            gfx.send("set r_skipStuff 0")
            drawn[yaw] = ((use[0][0] + use[0][2]) - (use[1][0] + use[1][2])) / 2
            streamed = use[0][1] - use[1][1]
            expect(streamed <= MAX_STREAMED_KB, f"V1 yaw {yaw}: the snapshot is not copied every frame ({streamed} KB; need <= {MAX_STREAMED_KB})")
            expect(drawn[yaw] <= MAX_SHARE * batches, f"V2 yaw {yaw}: {drawn[yaw]:.0f} batches drawn (need <= {MAX_SHARE * batches:.0f})")
        total = sum(drawn.values())
        expect(total >= batches, f"V3 the four directions draw {total:.0f} batches (need >= {batches})")
        rebuilt = [ln.text for ln in gfx.snapshot(mark) if BUILT.search(ln.text)]
        expect(not rebuilt, f"V4 turning built the snapshot {len(rebuilt)} times (need 0)")
    except Failed as e:
        expect(False, str(e))
    finally:
        code = gfx.quit()
        gfx.cleanup()
    expect(code == 0, f"the client exited {code}")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: ground cover costs only what is in view")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
