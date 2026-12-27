#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ending the sun's shadow volumes early does not change the picture (#475).

Each of the sun's shadow volumes ends below everything lit in it, instead of at infinity
(src/renderer/ShadowCut.h; r_vkShadowCut 0 draws them to infinity).  Vulkan, without ray
tracing, and with every volume built (r_vkBakedShadows 0): the map's own are not cut.  The client runs quarry and looks over the GDF spawn from above; the game is paused, so
the frames compared differ only in the cvar.  Of the pixels, counted as different above 8 of 255:
  S0 two frames with r_vkShadowCut 1 differ by at most 0.5%, or S1 would mean little
  S1 r_vkShadowCut 1 and 0 differ by no more than those two do, plus 0.1%
  S2 r_shadows 1 and 0 differ by at least 1%: there are shadows to compare (#477)
  S3 the client's count of cut volumes, printed as it exits, is not 0
  S4 nor did it leave all of a view's volumes uncut, for something lit without known bounds
A second client looks at a view of refinery that has a surface without triangles or bounds, as
the game's effects leave one (#515).  It's lit, so it once left every volume in the view uncut:
  S5 volumes were cut there
  S6 no view was left uncut
The screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_shadow_cut.py [--client-binary PATH] [--port N] [--log-dir DIR]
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

VIEW = "4371.7 8523.5 3402.5 248.0 15 0"
EMPTY_VIEW = "4154 -11171 3069 90 15 0"
CHANGED = 8
MAX_NOISE = 0.5      # percent
MAX_EXTRA = 0.1      # percent
MIN_SHADOWS = 1.0    # percent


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
    ap.add_argument("--port", type=int, default=29912)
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
        log = Path(args.log_dir) / "shadow-cut.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    def make_client(map_name: str, cvars: dict[str, str]) -> DevmapClient:
        gfx = DevmapClient(client, data, args.port, map_name=map_name,
                           log_path=log and log.with_name(f"shadow-cut-{map_name}.log"),
                           cvars={"si_rules": "sdGameRulesObjective", "r_vkValidation": "0", "r_rayTracing": "0",
                                  "r_multiSamples": "0", **cvars})
        gfx.name = "VulkanClient"
        gfx.slot = 0
        return gfx

    def look(gfx: DevmapClient, view: str) -> None:
        gfx.start()
        if not gfx.wait_for_text("------------- ETQW initialized -------------", 180.0):
            raise Failed("the client never started")
        gfx.sync(150.0)
        spawn(gfx, gfx, "gdf", timeout=90.0)
        time.sleep(3.0)
        gfx.send("noclip")
        gfx.send(f"setviewpos {view}")
        time.sleep(2.0)

    def counts(gfx: DevmapClient) -> tuple[int, int]:
        """The volumes cut and the views left uncut, as the client printed them on exit; -1, -1 if it did not."""
        found = [m.groups() for line in gfx.snapshot()
                 if (m := re.search(r"Vulkan shadow volumes: .* (\d+) cut, (\d+) views uncut$", line.text.strip()))]
        return (int(found[-1][0]), int(found[-1][1])) if found else (-1, -1)

    with h.PrivateTempDir(prefix="openetqw-shadow-cut-") as tmp:
        gfx = make_client("quarry", {"r_vkBakedShadows": "0", "g_showHud": "0"})
        try:
            look(gfx, VIEW)
            gfx.send("pauseGame")
            gfx.sync()
            time.sleep(1.0)

            def frame(name: str, *commands: str) -> Path:
                for command in commands:
                    gfx.send(command)
                gfx.sync()
                time.sleep(0.5)
                return screenshot(gfx, Path(tmp) / f"{name}.tga")

            cut = frame("cut", "set r_vkShadowCut 1")
            endless = frame("endless", "set r_vkShadowCut 0")
            again = frame("again", "set r_vkShadowCut 1")
            none = frame("none", "set r_shadows 0")
            noise = difference(cut, again)
            extra = difference(cut, endless)
            shadows = difference(cut, none)
            expect(noise <= MAX_NOISE, f"S0 the scene holds still ({noise:.3f}% of pixels differ; need <= {MAX_NOISE}%)")
            expect(extra <= noise + MAX_EXTRA,
                   f"S1 cut and endless volumes draw the same shadows ({extra:.3f}% of pixels differ, "
                   f"{noise:.3f}% between two frames; need within {MAX_EXTRA}%)")
            expect(shadows >= MIN_SHADOWS,
                   f"S2 the view has shadows ({shadows:.2f}% of pixels differ without them; need >= {MIN_SHADOWS}%)")
        except Failed as e:
            failures.append(str(e))
            print(f"FAIL: {e}")
        finally:
            code = gfx.quit()
        expect(code == 0, f"the client exits 0 (exit {code})")
        cut, uncut = counts(gfx)
        expect(cut > 0, f"S3 volumes were cut ({cut})")
        expect(uncut == 0, f"S4 no view was left uncut ({uncut})")

    gfx = make_client("refinery", {})
    try:
        look(gfx, EMPTY_VIEW)
        time.sleep(4.0)
    except Failed as e:
        failures.append(str(e))
        print(f"FAIL: {e}")
    finally:
        code = gfx.quit()
    expect(code == 0, f"the client on refinery exits 0 (exit {code})")
    cut, uncut = counts(gfx)
    expect(cut > 0, f"S5 volumes were cut on refinery ({cut})")
    expect(uncut == 0, f"S6 no view was left uncut there ({uncut})")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: the sun's shadow volumes are cut, and the picture is the same")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
