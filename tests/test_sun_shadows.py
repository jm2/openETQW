#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The sun's stencil shadows show, and fall away from the sun (#477, #480).

vulkan-shadows counts the volumes drawn. It passed while none of them showed: they were
wound the wrong way round, so every shadow counted down, and the interactions light a
count below 0 (#267). This test looks at the picture instead.

The Vulkan client (stencil path: r_rayTracing 0) looks down at valley's GDF base and then,
in a second client, at canyon's, paused and without the HUD or the gun. In each it
captures r_shadows 1, 0 and 1 again. A pixel is shadowed when r_shadows 1 makes a channel
darker by more than 8 of 255. On both maps:
  S1 the two captures with shadows on agree (at most 0.1% of the frame differs), so the
     scene really is still
  S2 at least 2% of the frame is shadowed (none was before the fix). Canyon's sun is a
     "shadowMapped" material, which the engine took to cast no shadow at all
On valley, in fractions of the screen:
  S3 the wall inside the open hangar (0.52,0.485 - 0.56,0.53) is: at least 80%
  S4 the hangar's sunlit roof (0.50,0.385 - 0.62,0.425) is not: at most 30% (its skylights
     are; volumes that go towards the sun shadow nearly all of it)
On canyon, two shadows that only a shadow-only mesh casts (textures/common/shadow*):
  S5 the gate's wall, a static model (0.19,0.285 - 0.24,0.31): at least 80%
  S6 the MCP, a skinned one (0.20,0.92 - 0.50,0.97): at least 80%
Retail 1.5 shadows all of these but the roof, which it leaves lit. The screenshots show
retail content and are deleted with the test's temporary directory.

Usage: test_sun_shadows.py [--client-binary PATH] [--port N] [--log-dir DIR]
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

VIEWS = {  # screenshot_set.py's terrain_air
    "valley": "10600 -10824 2680.5 90 35 0",
    "canyon": "-9710 -9379 2257 315 35 0",
}
FRAME = (0.0, 0.0, 1.0, 1.0)
WALL = (0.52, 0.485, 0.56, 0.53)
ROOF = (0.50, 0.385, 0.62, 0.425)
GATE = (0.19, 0.285, 0.24, 0.31)
MCP = (0.20, 0.92, 0.50, 0.97)
DARKER = 8       # of 255, in any channel
MAX_MOVED = 0.001
MIN_FRAME = 0.02
MIN_SHADOW = 0.80
MAX_ROOF = 0.30


class DevmapClient(VulkanClient):
    """The Vulkan client on a devmap (cheats on, for setviewpos), spawned as a GDF soldier."""

    def command_line(self):
        args = super().command_line()
        assert args[-2] == "+spawnServer"
        return args[:-2] + ["+devmap", args[-1], "+clientTeam", "gdf", "+clientClass", "soldier", "+closeLimbo"]


def share(a: Path, b: Path, area: tuple[float, float, float, float], either: bool = False) -> float:
    """The share of an area's pixels that a has darker than b by more than DARKER (either:
    darker or brighter)."""
    width, height, pa = read_tga(a)
    if (width, height) != read_tga(b)[:2]:
        raise Failed(f"{a.name} and {b.name} differ in size")
    pb = read_tga(b)[2]
    x0, y0, x1, y1 = area
    step = 2 if area == FRAME else 1
    hits = total = 0
    for y in range(int(y0 * height), int(y1 * height), step):
        for x in range(int(x0 * width), int(x1 * width), step):
            change = [q - p for p, q in zip(pa(x, y), pb(x, y))]
            hits += max(change) > DARKER or (either and -min(change) > DARKER)
            total += 1
    return hits / total


def capture(client: Path, data: Path, port: int, map_name: str, tmp: Path, log: Path | None) -> list[Path]:
    """Captures of the map's view with r_shadows 1, 0 and 1."""
    gfx = DevmapClient(client, data, port, map_name=map_name, log_path=log,
                       cvars={"si_rules": "sdGameRulesObjective", "r_vkValidation": "0", "r_rayTracing": "0"})
    gfx.name = "VulkanClient"
    shots = []
    try:
        gfx.start()
        if not gfx.wait_for_text("spectating 0", 240.0):
            raise Failed(f"the player never spawned on {map_name}")
        gfx.sync()
        time.sleep(6.0)
        for command in ("god", "noclip", "set g_showHud 0", "set ui_showGun 0", f"setviewpos {VIEWS[map_name]}"):
            gfx.send(command)
        gfx.sync()
        time.sleep(2.0)
        gfx.send("pauseGame")
        gfx.sync()
        time.sleep(2.0)
        for index, shadows in enumerate((1, 0, 1)):
            gfx.send(f"set r_shadows {shadows}")
            gfx.sync()
            time.sleep(1.0)
            shots.append(screenshot(gfx, tmp / f"{map_name}{index}.tga"))
    finally:
        code = gfx.quit()
    if code != 0:
        raise Failed(f"the client on {map_name} exited {code}")
    return shots


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29921)
    ap.add_argument("--log-dir")
    args = ap.parse_args()
    try:
        client = find_client(args.client_binary)
        data = h.resolve_data_path()
    except h.SkipTest as e:
        print(f"[SKIP] {e}")
        return h.EXIT_SKIP
    h.install_signal_handlers()
    if args.log_dir:
        Path(args.log_dir).mkdir(parents=True, exist_ok=True)

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-sun-shadows-") as tmp:
        for map_name in VIEWS:
            print(map_name)
            log = Path(args.log_dir) / f"sun-shadows-{map_name}.log" if args.log_dir else None
            try:
                on, off, again = capture(client, data, args.port, map_name, Path(tmp), log)
                moved = share(on, again, FRAME, either=True)
                expect(moved <= MAX_MOVED, f"S1 the scene is still ({moved:.2%} changed between two captures; need <= {MAX_MOVED:.1%})")
                frame = share(on, off, FRAME)
                expect(frame >= MIN_FRAME, f"S2 the sun's shadows show ({frame:.2%} of the frame; need >= {MIN_FRAME:.0%})")
                if map_name == "valley":
                    wall = share(on, off, WALL)
                    expect(wall >= MIN_SHADOW, f"S3 the hangar's inside wall is in shadow ({wall:.0%}; need >= {MIN_SHADOW:.0%})")
                    roof = share(on, off, ROOF)
                    expect(roof <= MAX_ROOF, f"S4 the hangar's roof is lit ({roof:.0%} in shadow; need <= {MAX_ROOF:.0%})")
                else:
                    gate = share(on, off, GATE)
                    expect(gate >= MIN_SHADOW, f"S5 the gate's wall casts a shadow ({gate:.0%}; need >= {MIN_SHADOW:.0%})")
                    mcp = share(on, off, MCP)
                    expect(mcp >= MIN_SHADOW, f"S6 the MCP casts a shadow ({mcp:.0%}; need >= {MIN_SHADOW:.0%})")
            except Failed as e:
                expect(False, str(e))

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: the sun's stencil shadows show and fall away from the sun")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
