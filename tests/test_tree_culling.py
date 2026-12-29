#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Trees do not vanish when the player turns (#489).

Trees and shrubs are instanced entities: one model drawn at many places. The renderer left
such a model out when its own bounds, which sit at the world origin, were out of view. So
from many directions a map's nearby trees were not drawn at all.

The Vulkan client stands at valley's GDF base, paused and without the HUD or the gun, and
looks in three directions with a tree in view and the world origin out of it. In each it
captures r_useCulling 2 (the default), 0 (nothing is left out) and 2 again:
  C1 the two captures with culling on agree (at most 0.1% of the frame differs), so the
     scene really is still
  C2 culling does not change the picture: at most 0.5% of the frame differs (3.6% to 5.8%
     did when the trees were missing)
  C3 from above the GDF base looking back along the road (#493), the sunlit tree crown's
     green pixels stay smoothly shaded (top-10% luma <= 86, std <= 18, mean luma in
     [45, 72]; before #493, N.L per-card shading plus double-drawn back sides pushed p90
     to ~100 and std to ~22)
  C4 in the same view, the distant valley terrain through the gap between hills is
     textured rather than flat pale grey (#492; before the fix, unuploaded mips 6-7 of
     uncompressed MegaTexture atlases filled ~58% of the gap box with neutral pale grey
     at luma ~175-180, vs 0% and p90 ~134-137 in retail 1.5)
The screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_tree_culling.py [--client-binary PATH] [--port N] [--log-dir DIR]
                            [--render-api vulkan|opengl]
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
from test_client_network import VulkanClient  # noqa: E402
from test_limbo_command_map import read_tga  # noqa: E402
from test_menu_cursor import screenshot  # noqa: E402
from test_reconnect_restart import Failed  # noqa: E402

VIEW = "10600 -10824 1480.5"
YAWS = (60, 210, 270)
DIFFERENT = 8    # of 255, in any channel
MAX_MOVED = 0.001
MAX_CULLED = 0.005

# #493: looking down across the GDF base trees on valley at 640x480 4:3,
# high-spec foliage (com_gpuSpec 3); green pixels of the big right tree
FOLIAGE_VIEW = "10600 -10824 2680.5 270 35 0"
FOLIAGE_BOX = (390 / 640.0, 45 / 480.0, 505 / 640.0, 210 / 480.0)
MIN_FOLIAGE_SHARE = 0.40
FOLIAGE_MIN_MEAN_LUMA = 45.0
FOLIAGE_MAX_MEAN_LUMA = 72.0
FOLIAGE_MAX_P90_LUMA = 86.0
FOLIAGE_MAX_STD_LUMA = 18.0

# #492: distant valley terrain in the gap between hills in FOLIAGE_VIEW
DISTANT_TERRAIN_BOX = (285 / 640.0, 36 / 480.0, 335 / 640.0, 62 / 480.0)
FLAT_GREY_LUMA = 160.0
FLAT_GREY_MAX_CHROMA = 14
MAX_FLAT_GREY_SHARE = 0.05
DISTANT_TERRAIN_MIN_MEAN_LUMA = 40.0
DISTANT_TERRAIN_MAX_MEAN_LUMA = 130.0
DISTANT_TERRAIN_MAX_P90_LUMA = 155.0


class DevmapClient(VulkanClient):
    """The Vulkan client on a devmap (cheats on, for setviewpos), spawned as a GDF soldier."""

    def command_line(self):
        args = super().command_line()
        assert args[-2] == "+spawnServer"
        return args[:-2] + ["+devmap", args[-1], "+clientTeam", "gdf", "+clientClass", "soldier", "+closeLimbo"]


def changed(a: Path, b: Path) -> float:
    """The share of pixels that differ by more than DIFFERENT (every other one is read)."""
    width, height, pa = read_tga(a)
    other_width, other_height, pb = read_tga(b)
    if (width, height) != (other_width, other_height):
        raise Failed(f"{a.name} and {b.name} differ in size")
    hits = total = 0
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            hits += max(abs(p - q) for p, q in zip(pa(x, y), pb(x, y))) > DIFFERENT
            total += 1
    return hits / total


def foliage_luma_stats(path: Path) -> tuple[float, float, float, float]:
    """Green-pixel share, mean, 90th-percentile and stddev luma in FOLIAGE_BOX."""
    width, height, px = read_tga(path)
    x0 = int(round(FOLIAGE_BOX[0] * width))
    y0 = int(round(FOLIAGE_BOX[1] * height))
    x1 = int(round(FOLIAGE_BOX[2] * width))
    y1 = int(round(FOLIAGE_BOX[3] * height))
    box_area = max(1, (x1 - x0) * (y1 - y0))
    lumas: list[float] = []
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b = px(x, y)[:3]
            if g > r and g > b + 8:
                lumas.append(0.299 * r + 0.587 * g + 0.114 * b)
    if not lumas:
        return 0.0, 0.0, 0.0, 0.0
    lumas.sort()
    n = len(lumas)
    mean = sum(lumas) / n
    p90 = lumas[min(n - 1, int(0.9 * (n - 1)))]
    var = sum((v - mean) ** 2 for v in lumas) / n
    return n / box_area, mean, p90, var ** 0.5


def distant_terrain_stats(path: Path) -> tuple[float, float, float]:
    """Flat pale-grey share, mean luma and 90th-percentile luma in DISTANT_TERRAIN_BOX."""
    width, height, px = read_tga(path)
    x0 = int(round(DISTANT_TERRAIN_BOX[0] * width))
    y0 = int(round(DISTANT_TERRAIN_BOX[1] * height))
    x1 = int(round(DISTANT_TERRAIN_BOX[2] * width))
    y1 = int(round(DISTANT_TERRAIN_BOX[3] * height))
    lumas: list[float] = []
    flat_grey = 0
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b = px(x, y)[:3]
            luma = 0.299 * r + 0.587 * g + 0.114 * b
            lumas.append(luma)
            if luma >= FLAT_GREY_LUMA and max(r, g, b) - min(r, g, b) <= FLAT_GREY_MAX_CHROMA:
                flat_grey += 1
    if not lumas:
        return 1.0, 255.0, 255.0
    lumas.sort()
    n = len(lumas)
    mean = sum(lumas) / n
    p90 = lumas[min(n - 1, int(0.9 * (n - 1)))]
    return flat_grey / n, mean, p90


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29951)
    ap.add_argument("--log-dir")
    ap.add_argument("--render-api", choices=("vulkan", "opengl"), default="vulkan")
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
        log = Path(args.log_dir) / f"tree-culling-{args.render_api}.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    gfx = DevmapClient(client, data, args.port, map_name="valley", log_path=log,
                       cvars={"si_rules": "sdGameRulesObjective", "r_renderAPI": args.render_api,
                              "r_vkValidation": "0", "r_rayTracing": "0",
                              "r_mode": "3", "r_aspectRatio": "0", "com_gpuSpec": "3"})
    gfx.name = "VulkanClient" if args.render_api == "vulkan" else "OpenGLClient"
    with h.PrivateTempDir(prefix="openetqw-tree-culling-") as tmp:
        try:
            gfx.start()
            if not gfx.wait_for_text("spectating 0", 240.0):
                raise Failed("the player never spawned on valley")
            gfx.sync()
            time.sleep(6.0)
            for command in ("god", "noclip", "set g_showHud 0", "set ui_showGun 0"):
                gfx.send(command)
            for yaw in YAWS:
                gfx.send(f"setviewpos {VIEW} {yaw} 0 0")
                gfx.sync()
                time.sleep(2.0)
                gfx.send("pauseGame")
                gfx.sync()
                time.sleep(2.0)
                shots = []
                for index, culling in enumerate((2, 0, 2)):
                    gfx.send(f"set r_useCulling {culling}")
                    gfx.sync()
                    time.sleep(0.5)
                    shots.append(screenshot(gfx, Path(tmp) / f"{yaw}-{index}.tga"))
                gfx.send("unPauseGame")
                gfx.sync()
                on, off, again = shots
                moved = changed(on, again)
                expect(moved <= MAX_MOVED, f"C1 yaw {yaw}: the scene is still ({moved:.2%} changed between two captures; need <= {MAX_MOVED:.1%})")
                culled = changed(on, off)
                expect(culled <= MAX_CULLED, f"C2 yaw {yaw}: culling leaves nothing visible out ({culled:.2%} of the frame differs; need <= {MAX_CULLED:.1%})")
            # C3 (#493): sunlit foliage is smoothly shaded without bright per-card spikes
            gfx.send(f"setviewpos {FOLIAGE_VIEW}")
            gfx.sync()
            time.sleep(2.0)
            gfx.send("pauseGame")
            gfx.sync()
            time.sleep(1.0)
            foliage_shot = screenshot(gfx, Path(tmp) / "foliage-493.tga")
            gfx.send("unPauseGame")
            gfx.sync()
            share, mean_luma, p90_luma, std_luma = foliage_luma_stats(foliage_shot)
            expect(share >= MIN_FOLIAGE_SHARE,
                   f"C3 foliage: tree crown visible ({share:.1%} green pixels; need >= {MIN_FOLIAGE_SHARE:.0%})")
            expect(FOLIAGE_MIN_MEAN_LUMA <= mean_luma <= FOLIAGE_MAX_MEAN_LUMA,
                   f"C3 foliage: mean luma in range ({mean_luma:.1f}; need [{FOLIAGE_MIN_MEAN_LUMA:.0f}, {FOLIAGE_MAX_MEAN_LUMA:.0f}])")
            expect(p90_luma <= FOLIAGE_MAX_P90_LUMA,
                   f"C3 foliage: top-10% luma not overbright ({p90_luma:.1f}; need <= {FOLIAGE_MAX_P90_LUMA:.0f})")
            expect(std_luma <= FOLIAGE_MAX_STD_LUMA,
                   f"C3 foliage: crown smoothly shaded (std {std_luma:.1f}; need <= {FOLIAGE_MAX_STD_LUMA:.0f})")
            # C4 (#492): distant valley terrain stays textured (no unuploaded-mip flat grey patches)
            grey_share, gap_mean, gap_p90 = distant_terrain_stats(foliage_shot)
            expect(grey_share <= MAX_FLAT_GREY_SHARE,
                   f"C4 distant terrain: no flat pale-grey patches ({grey_share:.1%}; need <= {MAX_FLAT_GREY_SHARE:.0%})")
            expect(DISTANT_TERRAIN_MIN_MEAN_LUMA <= gap_mean <= DISTANT_TERRAIN_MAX_MEAN_LUMA,
                   f"C4 distant terrain: mean luma textured ({gap_mean:.1f}; need [{DISTANT_TERRAIN_MIN_MEAN_LUMA:.0f}, {DISTANT_TERRAIN_MAX_MEAN_LUMA:.0f}])")
            expect(gap_p90 <= DISTANT_TERRAIN_MAX_P90_LUMA,
                   f"C4 distant terrain: top-10% luma textured ({gap_p90:.1f}; need <= {DISTANT_TERRAIN_MAX_P90_LUMA:.0f})")
        except Failed as e:
            expect(False, str(e))
        finally:
            code = gfx.quit()
            gfx.cleanup()
    expect(code == 0, f"the client exited {code}")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: trees are drawn whichever way the player looks")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
