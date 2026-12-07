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
The screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_tree_culling.py [--client-binary PATH] [--port N] [--log-dir DIR]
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


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29951)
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
        log = Path(args.log_dir) / "tree-culling.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    gfx = DevmapClient(client, data, args.port, map_name="valley", log_path=log,
                       cvars={"si_rules": "sdGameRulesObjective", "r_vkValidation": "0", "r_rayTracing": "0"})
    gfx.name = "VulkanClient"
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
