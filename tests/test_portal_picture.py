#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Culling by the map's portals does not change the picture (#483); the sun stays outdoors (#482).

The renderer draws only the areas a view sees through the map's portals
(src/renderer/PortalFlood.h; r_usePortals 0 draws every area).  Vulkan, without ray tracing.
The client runs slipgate and looks through doorways from both of their sides; the game is
paused, so the frames compared differ only in the cvar.  Of the pixels, counted as different
above 16 of 255, in each view:
  P0 two frames with r_usePortals 1 differ by at most 0.5%, or P1 would mean little
  P1 r_usePortals 1 and 0 differ by no more than those two do, plus 0.05%
  P2 the client's count of visible areas, printed as it exits, is under half of them
  P3 in the first view, indoors, the sun lights at most 1% of the pixels (without its light,
     r_skipAtmosInteractions 1, no more differ), and at least 10% with r_sunOutsideOnly 0
The screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_portal_picture.py [--client-binary PATH] [--port N] [--log-dir DIR]
Exit status: 0 pass, 1 fail, 77 skip (no client binary or retail data).
"""

from __future__ import annotations

import argparse
import re
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import etqw_harness as h  # noqa: E402
from test_campaign_client_maps import find_client  # noqa: E402
from test_frame_poses import DevmapClient  # noqa: E402
from test_limbo_command_map import read_tga  # noqa: E402
from test_menu_cursor import screenshot  # noqa: E402
from test_reconnect_restart import Failed, spawn  # noqa: E402

# a doorway from its front area and from its back one, a lit room through one, and another
# at an angle: eye, yaw, pitch
VIEWS = {
    "front": "14400 736 384 90 0 0",
    "back": "14400 928 384 -90 0 0",
    "lit": "13312 5944 576 125 10 0",
    "angle": "14008 576 384 35 0 0",
}
CHANGED = 16
MAX_NOISE = 0.5      # percent
MAX_EXTRA = 0.05     # percent


def difference(a: Path, b: Path) -> float:
    """The percentage of pixels (every other one, both ways) that differ between a and b."""
    width, height, pa = read_tga(a)
    wb, hb, pb = read_tga(b)
    if (width, height) != (wb, hb):
        raise Failed(f"the screenshots differ in size ({width}x{height}, {wb}x{hb})")
    total = changed = 0
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            total += 1
            changed += max(abs(c - d) for c, d in zip(pa(x, y), pb(x, y))) > CHANGED
    return 100.0 * changed / total


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29909)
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
        log = Path(args.log_dir) / "portal-picture.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-portals-") as tmp:
        gfx = DevmapClient(client, data, args.port, map_name="slipgate", log_path=log,
                           cvars={"si_rules": "sdGameRulesObjective", "r_vkValidation": "0", "r_rayTracing": "0",
                                  "r_multiSamples": "0", "g_showHud": "0", "r_skipStuff": "1"})
        gfx.name = "VulkanClient"
        gfx.slot = 0
        try:
            gfx.start()
            if not gfx.wait_for_text("------------- ETQW initialized -------------", 180.0):
                raise Failed("the client never started")
            gfx.sync(150.0)
            spawn(gfx, gfx, "gdf", timeout=90.0)
            time.sleep(3.0)
            gfx.send("noclip")
            for view, position in VIEWS.items():
                gfx.send(f"setviewpos {position}")
                time.sleep(1.5)
                gfx.send("pauseGame")
                gfx.sync()
                time.sleep(0.5)

                def frame(name: str, portals: int) -> Path:
                    gfx.send(f"set r_usePortals {portals}")
                    gfx.sync()
                    time.sleep(0.3)
                    return screenshot(gfx, Path(tmp) / f"{view}-{name}.tga")

                if view == next(iter(VIEWS)):
                    def sunlit(outside_only: int) -> float:
                        shots = []
                        for skip in (0, 1):
                            gfx.send(f"set r_sunOutsideOnly {outside_only}")
                            gfx.send(f"set r_skipAtmosInteractions {skip}")
                            shots.append(frame(f"sun{outside_only}{skip}", 1))
                        gfx.send("set r_sunOutsideOnly 1")
                        gfx.send("set r_skipAtmosInteractions 0")
                        return difference(*shots)

                    kept_out, let_in = sunlit(1), sunlit(0)
                    expect(kept_out <= 1.0, f"P3 the sun stays outdoors (it lights {kept_out:.2f}%; need <= 1%)")
                    expect(let_in >= 10.0, f"P3 it would light the room (with r_sunOutsideOnly 0, {let_in:.2f}%; need >= 10%)")
                culled = frame("culled", 1)
                everything = frame("everything", 0)
                again = frame("again", 1)
                gfx.send("unPauseGame")
                gfx.sync()
                noise = difference(culled, again)
                extra = difference(culled, everything)
                expect(noise <= MAX_NOISE,
                       f"P0 {view}: the scene holds still ({noise:.3f}% of pixels differ; need <= {MAX_NOISE}%)")
                expect(extra <= noise + MAX_EXTRA,
                       f"P1 {view}: nothing visible is culled ({extra:.3f}% of pixels differ, "
                       f"{noise:.3f}% between two frames; need within {MAX_EXTRA}%)")
        except Failed as e:
            failures.append(str(e))
            print(f"FAIL: {e}")
        finally:
            code = gfx.quit()
        expect(code == 0, f"the client exits 0 (exit {code})")
        counts = [m.groups() for line in gfx.snapshot()
                  if (m := re.search(r"Vulkan portals: (\d+) views, (\d+) of (\d+) areas visible", line.text))]
        visible, areas = (int(counts[-1][1]), int(counts[-1][2])) if counts else (0, 0)
        expect(areas > 0 and 0 < visible < areas / 2, f"P2 areas are culled ({visible} of {areas} visible)")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: the picture is the same with the areas out of sight culled")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
