#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The terrain looks the same drawn and lit the faster way (#475).

Vulkan, without ray tracing, draws a piece of terrain once, all its MegaTexture levels
together (r_vkTerrainOneDraw 0 blends a draw for each), and lights it under the sun by
scaling the colour drawn there (r_vkTerrainScale 0 adds the light from a copy of the unlit
scene).  The client runs outskirts and looks over the ground; the game is paused, so the
frames compared differ only in the cvar.  Of the pixels, counted as different above 16 of
255, in each view:
  T0 two frames differ by at most 0.5%, or the rest would mean little
  T1 r_vkTerrainOneDraw 1 and 0 differ by no more than those two do, plus 0.05%
  T2 r_vkTerrainScale 1 and 0 differ by no more than those two do, plus 0.05%
  T3 without the sun's light (r_skipAtmosInteractions 1) at least 10% differ, and without
     shadows at least 0.1%: there is terrain in sun and shadow to compare
The screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_terrain_picture.py [--client-binary PATH] [--port N] [--log-dir DIR]
Exit status: 0 pass, 1 fail, 77 skip (no client binary or retail data).
"""

from __future__ import annotations

import argparse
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

# over the ground from above the GDF spawn, and from its height: eye, yaw, pitch
VIEWS = {
    "above": "-12558 11943 1100 315 20 0",
    "level": "-12558 11943 469 45 3 0",
}
CHANGED = 16
MAX_NOISE = 0.5      # percent
MAX_EXTRA = 0.05     # percent
MIN_SUN = 10.0       # percent
MIN_SHADOW = 0.1     # percent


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
    ap.add_argument("--port", type=int, default=29922)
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
        log = Path(args.log_dir) / "terrain-picture.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-terrain-") as tmp:
        gfx = DevmapClient(client, data, args.port, map_name="outskirts", log_path=log,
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
                time.sleep(2.0)
                gfx.send("pauseGame")
                gfx.sync()
                time.sleep(0.5)

                def frame(name: str, cvar: str = "", value: int = 0, back: int = 1) -> Path:
                    if cvar:
                        gfx.send(f"set {cvar} {value}")
                        gfx.sync()
                        time.sleep(0.3)
                    shot = screenshot(gfx, Path(tmp) / f"{view}-{name}.tga")
                    if cvar:
                        gfx.send(f"set {cvar} {back}")
                        gfx.sync()
                        time.sleep(0.3)
                    return shot

                fast = frame("fast")
                noise = difference(fast, frame("again"))
                levels = difference(fast, frame("levels", "r_vkTerrainOneDraw"))
                copied = difference(fast, frame("copied", "r_vkTerrainScale"))
                sun = difference(fast, frame("sunless", "r_skipAtmosInteractions", 1, 0))
                shadow = difference(fast, frame("shadowless", "r_shadows"))
                gfx.send("unPauseGame")
                gfx.sync()
                expect(noise <= MAX_NOISE,
                       f"T0 {view}: the scene holds still ({noise:.3f}% of pixels differ; need <= {MAX_NOISE}%)")
                expect(levels <= noise + MAX_EXTRA,
                       f"T1 {view}: one draw looks like a draw per level ({levels:.3f}% differ, {noise:.3f}% between "
                       f"two frames; need within {MAX_EXTRA}%)")
                expect(copied <= noise + MAX_EXTRA,
                       f"T2 {view}: scaled looks like lit from a copy ({copied:.3f}% differ, {noise:.3f}% between "
                       f"two frames; need within {MAX_EXTRA}%)")
                expect(sun >= MIN_SUN and shadow >= MIN_SHADOW,
                       f"T3 {view}: there is sun and shadow (they change {sun:.2f}% and {shadow:.2f}%; "
                       f"need >= {MIN_SUN}% and {MIN_SHADOW}%)")
        except Failed as e:
            failures.append(str(e))
            print(f"FAIL: {e}")
        finally:
            code = gfx.quit()
        expect(code == 0, f"the client exits 0 (exit {code})")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: the terrain looks the same")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
