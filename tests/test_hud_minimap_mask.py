#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The HUD minimap keeps its territory outlines inside its circle (#379).

The command map draws territory outlines far larger than the map, masked:
retail's material stage runs trivialMaskImage, which multiplies the outline by
textures/common/cmmask at the draw's mask coordinates. sdGuiModel::ClipToMask
cuts a masked draw only to the square where those coordinates are 0..1, so
without the mask texture the outlines run out of the HUD minimap's circle into
the square's corners (Vulkan). Under OpenGL the stage was not drawn at all: its Cg
vertex program had no ARB port, and the GUI path passed no mask coordinates (#396).

The client hosts valley (objective rules), spawns a GDF soldier and takes a
screenshot (r_vkScreenshot, which OpenGL also writes); --render-api opengl runs it
on the OpenGL renderer. The minimap is a circle of radius about 56 around
(576.75, 63) in the 640x480 GUI space. Territory outlines are the bright green of
friendly territory (green at least 70, and at least 25 above red and 40 above
blue); samples every half unit:
  M1 inside the circle (radius below 0.95 of its own) at least 1,300 samples are
     outline green: the HUD and its masked territory outlines are drawn (Vulkan:
     about 1,660-1,700; OpenGL before #396, without the masked stage: about 920)
  M2 between the circle (radius above 1.08 of its own) and the square around it
     at most 15 samples are outline green (main: about 160)
  M3 there, at most 15 samples are near black (luminance below 12; none on main
     or with the fix): outlines the mask turned black rather than away would
     pass M2
  M4 the weapon ammo panel at the bottom right shows all five glyphs of "40 / 80"
     for a fresh GDF soldier's assault rifle (#484; before the fix, clipping
     DrawText to the 3-4 virtual-unit layout rect dropped the trailing "0" so
     only four glyph runs appeared)
The screenshot shows retail content and is deleted with the test's temporary
directory.

Usage: test_hud_minimap_mask.py [--client-binary PATH] [--port N] [--log-dir DIR] [--vk-validation]
                               [--render-api vulkan|opengl]
Exit status: 0 pass, 1 fail, 77 skip (no client binary or retail data).
"""

from __future__ import annotations

import argparse
import math
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import etqw_harness as h  # noqa: E402
from test_campaign_client_maps import find_client  # noqa: E402
from test_client_network import VulkanClient  # noqa: E402
from test_limbo_command_map import read_tga  # noqa: E402
from test_reconnect_restart import Failed, spawn  # noqa: E402

CENTRE = (576.75, 63.0)
RADIUS = 56.0
INSIDE = 0.95
OUTSIDE = 1.08
MIN_INSIDE = 1300
MAX_OUTSIDE = 15
DARK = 12.0
MAX_DARK = 15

# #484: "40 / 80" in the weapon ammo panel (virtual 640x480 GUI space).
# Bottom stops at 440.0 (above the panel's lower border at vy ~ 441); requiring
# neutral bright ink (luma >= 200 and every channel >= 190) across at least two
# vertical pixels per column separates white glyph strokes from the semi-
# transparent panel background and inter-digit antialiasing at both 640x480 and
# HiDPI resolutions.
AMMO_BOX = (558.0, 427.0, 608.0, 440.0)
AMMO_INK_LUMA = 200.0
AMMO_INK_MIN_CHANNEL = 190
AMMO_INK_MIN_COL_PIXELS = 2
AMMO_GLYPH_RUNS = 5


def count_ammo_glyph_runs(path: Path) -> int:
    """Count distinct horizontal bright-ink glyph runs in the weapon ammo strip."""
    width, height, pixel = read_tga(path)
    x0 = max(0, int(AMMO_BOX[0] * width / 640))
    y0 = max(0, int(AMMO_BOX[1] * height / 480))
    x1 = min(width, int(math.ceil(AMMO_BOX[2] * width / 640)))
    y1 = min(height, int(math.ceil(AMMO_BOX[3] * height / 480)))
    runs = 0
    in_run = False
    for x in range(x0, x1):
        col_hits = 0
        for y in range(y0, y1):
            r, g, b = pixel(x, y)[:3]
            if (min(r, g, b) >= AMMO_INK_MIN_CHANNEL and
                    0.299 * r + 0.587 * g + 0.114 * b >= AMMO_INK_LUMA):
                col_hits += 1
                if col_hits >= AMMO_INK_MIN_COL_PIXELS:
                    break
        col_ink = col_hits >= AMMO_INK_MIN_COL_PIXELS
        if col_ink and not in_run:
            runs += 1
            in_run = True
        elif not col_ink:
            in_run = False
    return runs


def outline_green(rgb: tuple[int, int, int]) -> bool:
    r, g, b = rgb
    return g >= 70 and g >= r + 25 and g >= b + 40


def count_outline(path: Path) -> tuple[int, int, int]:
    """Outline-green samples inside the minimap's circle and in the square's
    corners, and near-black samples in the corners."""
    width, height, pixel = read_tga(path)
    cx, cy = CENTRE
    inside = outside = dark = 0
    steps = int(RADIUS * 4)
    for j in range(-steps, steps + 1):
        for i in range(-steps, steps + 1):
            gx = cx + i * 0.5
            gy = cy + j * 0.5
            d = math.hypot(gx - cx, gy - cy) / RADIUS
            if INSIDE <= d <= OUTSIDE:
                continue
            x = min(width - 1, int(gx * width / 640))
            y = min(height - 1, int(gy * height / 480))
            if y < 0:
                continue
            rgb = pixel(x, y)
            if d > OUTSIDE and 0.299 * rgb[0] + 0.587 * rgb[1] + 0.114 * rgb[2] < DARK:
                dark += 1
            if not outline_green(rgb):
                continue
            if d < INSIDE:
                inside += 1
            else:
                outside += 1
    return inside, outside, dark


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29919)
    ap.add_argument("--log-dir")
    ap.add_argument("--vk-validation", action="store_true",
                    help="run with the Vulkan validation layer (r_vkValidation 1)")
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
        log = Path(args.log_dir) / f"hud-minimap-mask-{args.render_api}.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-minimap-mask-") as tmp:
        shot = Path(tmp) / "hud.tga"
        gfx = VulkanClient(client, data, args.port, map_name="valley", log_path=log,
                           cvars={"si_rules": "sdGameRulesObjective",
                                  "r_renderAPI": args.render_api,
                                  "r_vkValidation": "1" if args.vk_validation else "0"})
        gfx.name = "VulkanClient"
        gfx.slot = 0
        try:
            gfx.start()
            if not gfx.wait_for_text("Spawning entities", 180.0):
                raise Failed("the listen server never loaded valley")
            gfx.sync()
            spawn(gfx, gfx, "gdf")
            # Valley's initial GDF spawn parachutes down before drawing the
            # assault rifle; wait long enough for the player to land and the
            # weapon ammo counter ("40 / 80") to appear.
            time.sleep(8.0)
            gfx.send(f'set r_vkScreenshot "{shot}"')
            gfx.sync()
            # wait until the file exists and its size has stopped changing
            deadline = time.monotonic() + 20.0
            last_size = -1
            while time.monotonic() < deadline:
                size = shot.stat().st_size if shot.exists() else -1
                if size > 18 and size == last_size:
                    break
                last_size = size
                time.sleep(0.5)
            else:
                raise Failed("r_vkScreenshot wrote no complete screenshot")
            inside, outside, dark = count_outline(shot)
            expect(inside >= MIN_INSIDE,
                   f"M1 the minimap draws its territory outlines ({inside} green samples inside the circle; "
                   f"need >= {MIN_INSIDE})")
            expect(outside <= MAX_OUTSIDE,
                   f"M2 no outline outside the circle ({outside} green samples in the square's corners; "
                   f"need <= {MAX_OUTSIDE})")
            expect(dark <= MAX_DARK,
                   f"M3 nothing drawn black outside the circle ({dark} near-black samples in the square's "
                   f"corners; need <= {MAX_DARK})")
            ammo_runs = count_ammo_glyph_runs(shot)
            expect(ammo_runs == AMMO_GLYPH_RUNS,
                   f"M4 weapon ammo panel draws all glyphs of '40 / 80' ({ammo_runs} bright-ink runs; "
                   f"need {AMMO_GLYPH_RUNS})")
        except Failed as e:
            failures.append(str(e))
            print(f"FAIL: {e}")
        finally:
            code = gfx.quit()
        expect(code == 0, f"the client exits 0 (exit {code})")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: the HUD minimap keeps its territory outlines inside its circle")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
