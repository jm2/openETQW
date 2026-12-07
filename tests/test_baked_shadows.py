#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The sun's shadows come from the volumes in the map, as retail's do (#485).

The map has the sun's shadow volumes of the world and the static entities; r_vkBakedShadows 0
builds them from the casters instead.  Vulkan, without ray tracing.  The client runs outskirts
and looks at a building and its shadow; the game is paused, so the frames compared differ only
in the cvars.  Of the pixels, counted as different above 8 of 255:
  B0 two frames with r_vkBakedShadows 1 differ by at most 0.5%, or the others would mean little
  B1 r_vkBakedShadows 1 and 0 differ by at most 1.5%: they are the same shadows
  B2 r_shadows 1 and 0 differ by at least 5%: there are shadows to compare
  B3 the client's count of the map's volumes it drew, printed as it exits, is not 0
The screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_baked_shadows.py [--client-binary PATH] [--port N] [--log-dir DIR]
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
from test_menu_cursor import screenshot  # noqa: E402
from test_reconnect_restart import Failed, spawn  # noqa: E402
from test_shadow_cut import difference  # noqa: E402

VIEW = "-12436 11901 1100 345 35 0"
MAX_NOISE = 0.5      # percent
MAX_EXTRA = 1.5      # percent
MIN_SHADOWS = 5.0    # percent


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29907)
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
        log = Path(args.log_dir) / "baked-shadows.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-baked-shadows-") as tmp:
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
            gfx.send(f"setviewpos {VIEW}")
            time.sleep(2.0)
            gfx.send("pauseGame")
            gfx.sync()
            time.sleep(1.0)

            def frame(name: str, *commands: str) -> Path:
                for command in commands:
                    gfx.send(command)
                gfx.sync()
                time.sleep(0.5)
                return screenshot(gfx, Path(tmp) / f"{name}.tga")

            baked = frame("baked", "set r_vkBakedShadows 1")
            built = frame("built", "set r_vkBakedShadows 0")
            again = frame("again", "set r_vkBakedShadows 1")
            none = frame("none", "set r_shadows 0")
            noise = difference(baked, again)
            extra = difference(baked, built)
            shadows = difference(baked, none)
            expect(noise <= MAX_NOISE, f"B0 the scene holds still ({noise:.3f}% of pixels differ; need <= {MAX_NOISE}%)")
            expect(extra <= MAX_EXTRA,
                   f"B1 the map's shadows are the built ones ({extra:.3f}% of pixels differ; need <= {MAX_EXTRA}%)")
            expect(shadows >= MIN_SHADOWS,
                   f"B2 the view has shadows ({shadows:.2f}% of pixels differ without them; need >= {MIN_SHADOWS}%)")
        except Failed as e:
            failures.append(str(e))
            print(f"FAIL: {e}")
        finally:
            code = gfx.quit()
        expect(code == 0, f"the client exits 0 (exit {code})")
        counts = [m.group(1) for line in gfx.snapshot()
                  if (m := re.search(r"Vulkan shadow volumes: .* (\d+) baked,", line.text))]
        expect(bool(counts) and int(counts[-1]) > 0,
               f"B3 the map's volumes were drawn ({counts[-1] if counts else 'no count'})")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: the sun's shadows come from the map")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
