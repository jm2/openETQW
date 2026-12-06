#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""At r_aspectRatio 1 (16:9) the GUI fits the screen (#456).

The game lays its fullscreen GUIs out 640 units wide at 4:3 and 853 at 16:9
(sdDeviceContext::GetAspectRatioCorrection). The engine drew 640 units across the
screen whatever the setting, so at 16:9 everything past 640 ran off the right edge: the
LAN page, the menus' right-hand buttons, the HUD's command map.

The Vulkan client hosts valley (objective rules) and joins GDF so the deploy menu opens.
With r_aspectRatio 1, in fractions of the screen:
  A1 the panel right of the campaign map (0.86,0.17 - 0.97,0.50) is on screen: the flat
     dark panel, mean luminance <= 40 and standard deviation <= 5 (main: the map, which
     runs off the right edge)
  A2 the campaign map's left half (0.45,0.14 - 0.56,0.70) is the bright, varied map:
     mean luminance >= 50 and standard deviation >= 20 (main: the panel left of the map)
Then r_aspectRatio 0 and 1 are compared:
  A3 the first objective's white text is as wide in pixels at both, within 3%: glyphs are
     rasterised at the screen's size, so only their spacing could have changed. This
     fails if the text's scale does not follow the GUI's
The screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_gui_aspect.py [--client-binary PATH] [--port N] [--log-dir DIR]
Exit status: 0 pass, 1 fail, 77 skip (no client binary or retail data).
"""

from __future__ import annotations

import argparse
import statistics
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

# fractions of the screen
RIGHT_PANEL = (0.86, 0.17, 0.97, 0.50)
MAP_LEFT = (0.45, 0.14, 0.56, 0.70)
# the first objective's text, from just right of its icon (which has white in it too)
TEXT_WIDE = (0.294, 0.832, 0.60, 0.868)
TEXT_STANDARD = (0.392, 0.832, 0.60, 0.868)
WHITE = 140          # every channel above this is the text's white
MIN_TEXT = 0.04      # of the screen's width: less than this is not the objective's text
TEXT_TOLERANCE = 0.03


def box(size: tuple[int, int], area: tuple[float, float, float, float]) -> tuple[range, range]:
    (width, height), (x0, y0, x1, y1) = size, area
    return range(int(x0 * width), int(x1 * width)), range(int(y0 * height), int(y1 * height))


def luminance(path: Path, area: tuple[float, float, float, float]) -> tuple[float, float]:
    """Mean and standard deviation of luminance over an area in fractions of the screen."""
    width, height, pixel = read_tga(path)
    xs, ys = box((width, height), area)
    values = []
    for y in ys[::2]:
        for x in xs[::2]:
            r, g, b = pixel(x, y)
            values.append(0.299 * r + 0.587 * g + 0.114 * b)
    return statistics.mean(values), statistics.pstdev(values)


def text_width(path: Path, area: tuple[float, float, float, float]) -> int:
    """The width in pixels of the white text in an area in fractions of the screen."""
    width, height, pixel = read_tga(path)
    xs, ys = box((width, height), area)
    columns = [x for x in xs if any(min(pixel(x, y)) > WHITE for y in ys)]
    if not columns or columns[-1] - columns[0] < MIN_TEXT * width:
        raise Failed(f"{path.name}: the first objective's text was not found")
    return columns[-1] - columns[0] + 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29917)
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
        log = Path(args.log_dir) / "gui-aspect.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-gui-aspect-") as tmp:
        gfx = VulkanClient(client, data, args.port, map_name="valley", log_path=log,
                           cvars={"si_rules": "sdGameRulesObjective", "r_vkValidation": "0", "r_aspectRatio": "1"})
        gfx.name = "VulkanClient"
        gfx.slot = 0
        try:
            gfx.start()
            if not gfx.wait_for_text("Spawning entities", 180.0):
                raise Failed("the listen server never loaded valley")
            gfx.sync()
            time.sleep(5.0)
            gfx.send("clientTeam gdf")
            gfx.sync()
            time.sleep(4.0)
            wide = screenshot(gfx, Path(tmp) / "wide.tga")
            mean, spread = luminance(wide, RIGHT_PANEL)
            expect(mean <= 40.0 and spread <= 5.0,
                   f"A1 at 16:9 the panel right of the campaign map is on screen (luminance mean {mean:.1f}, "
                   f"deviation {spread:.1f}; need <= 40 and <= 5)")
            mean, spread = luminance(wide, MAP_LEFT)
            expect(mean >= 50.0 and spread >= 20.0,
                   f"A2 at 16:9 the campaign map is where its layout puts it (luminance mean {mean:.1f}, "
                   f"deviation {spread:.1f}; need >= 50 and >= 20)")
            wide_text = text_width(wide, TEXT_WIDE)
            gfx.send("set r_aspectRatio 0")
            gfx.sync()
            time.sleep(2.0)
            standard_text = text_width(screenshot(gfx, Path(tmp) / "standard.tga"), TEXT_STANDARD)
            expect(abs(wide_text - standard_text) <= TEXT_TOLERANCE * standard_text,
                   f"A3 the objective's text is as wide at 16:9 as at 4:3 ({wide_text} and {standard_text} pixels; "
                   f"need within {TEXT_TOLERANCE:.0%})")
        except Failed as e:
            failures.append(str(e))
            print(f"FAIL: {e}")
        finally:
            code = gfx.quit()
        expect(code == 0, f"the client exits 0 (exit {code})")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: at 16:9 the GUI fits the screen")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
