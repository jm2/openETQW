#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ray-traced shadows: shadow-only meshes (in view and off view) and in-view entity shadow
limits (#480, #536).

Before #536's follow-up, Vulkan ray tracing left shadow-only meshes (forceShadows with no
draw stages, textures/common/shadow*) out of the TLAS everywhere (so retail props,
vehicles and players cast little or no shadow under ray tracing), and ignored per-entity
shadow limits (noShadow, depth hacks, suppressShadowInViewID/InLightID, shadowSpec,
shadowVisDistMult, dontCastFromAtmosLight) for in-view geometry.

One Vulkan client on canyon with ray tracing and Khronos validation active, paused and
without the HUD or gun:
  R0  ray tracing is active ("Ray tracing: Vulkan ray-query lighting active"), zero Vulkan
      validation errors, and clean exit 0. Skips (exit 77) without a client binary, retail
      data, or ray tracing on this host.
  R1  two captures of canyon's GDF base agree (<= 0.1% changed), so the scene is still.
  R2  in-view static shadow-only mesh (GATE, 0.19,0.285 - 0.24,0.31): >= 80% shadowed when
      comparing r_rayTracingShadowStrength 0.82 vs 0 (0.0% before the fix).
  R3  in-view animated MD5 shadow-only mesh (MCP, 0.20,0.92 - 0.50,0.97): >= 80% shadowed
      when comparing r_rayTracingShadowStrength 0.82 vs 0 (~3.9% before the fix).
  R4  in-view entity shadow limits (r_useShadowVisDistMult 0.001, models kept drawn):
      entity shadows drop out (GATE <= 10%, MCP <= 10%; norm vs clamped differs >= 5% of
      the frame) while terrain/world shadows remain (>= 1% vs shadow strength 0).
  R5  off-view animated shadow-only mesh (-9150 -10100 1780 155 24 0, Trojan off the left
      frustum edge): comparing r_offViewAnimatedShadows 1 vs 0, its shadow at bottom-left
      (0.01,0.90 - 0.06,0.96) is >= 70% shadowed (0% before the fix).

Screenshots show retail content and are deleted with the test's temporary directory.

Usage: test_rt_shadows.py [--client-binary PATH] [--port N] [--log-dir DIR]
Exit status: 0 pass, 1 fail, 77 skip (no client binary, retail data, or ray tracing).
"""

from __future__ import annotations

import argparse
import re
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import etqw_harness as h  # noqa: E402
from test_campaign_client_maps import BAD_MARKERS, find_client  # noqa: E402
from test_menu_cursor import screenshot  # noqa: E402
from test_reconnect_restart import Failed  # noqa: E402
from test_remote_client_map_change import READY  # noqa: E402
from test_sun_shadows import DevmapClient, FRAME, GATE, MCP, MAX_MOVED, MIN_SHADOW, share  # noqa: E402

RT_ACTIVE = "Ray tracing: Vulkan ray-query lighting active"
RT_INIT_FAILED = "Vulkan ray tracing initialization failed"
RT_UNAVAILABLE_RE = re.compile(r"Vulkan ray tracing unavailable.*")

CANYON_BASE_VIEW = "-9710 -9379 2257 315 35 0"
CANYON_OFFVIEW_TROJAN_VIEW = "-9150 -10100 1780 155 24 0"
TROJAN_OFFVIEW_BOX = (0.01, 0.90, 0.06, 0.96)

MAX_CLAMPED_ENTITY_SHADOW = 0.10
MIN_CLAMPED_DIFF = 0.05
MIN_WORLD_SHADOW = 0.01
MIN_OFFVIEW_SHADOW = 0.70


class SkipRun(Exception):
    pass


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--client-binary")
    ap.add_argument("--port", type=int, default=29976)
    ap.add_argument("--log-dir")
    args = ap.parse_args()
    try:
        client = find_client(args.client_binary)
        data = h.resolve_data_path()
    except h.SkipTest as e:
        print(f"[SKIP] {e}")
        return h.EXIT_SKIP
    h.install_signal_handlers()
    log_path = None
    if args.log_dir:
        Path(args.log_dir).mkdir(parents=True, exist_ok=True)
        log_path = Path(args.log_dir) / "rt-shadows-canyon.log"

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-rt-shadows-") as tmp:
        tmp_dir = Path(tmp)
        gfx = DevmapClient(
            client,
            data,
            args.port,
            map_name="canyon",
            log_path=log_path,
            cvars={
                "si_rules": "sdGameRulesObjective",
                "r_vkValidation": "1",
                "r_rayTracing": "1",
                "r_offViewAnimatedShadows": "1",
            },
        )
        gfx.name = "VulkanRTClient"
        lines: list[str] = []
        code: int | None = None
        skipped_reason: str | None = None
        try:
            gfx.start()
            if not gfx.wait_for_text(READY, 180.0) or not gfx.wait_for_text("Map: maps/canyon", 180.0):
                raise Failed("the client never loaded canyon")
            lines = [ln.text for ln in gfx.snapshot()]
            if not any(RT_ACTIVE in s for s in lines):
                init_failed = [s.strip() for s in lines if RT_INIT_FAILED in s]
                if init_failed:
                    raise Failed(f"ray tracing initialization failed on an RT-capable host: {init_failed[0]}")
                reason = next(
                    (m.group(0) for s in lines if (m := RT_UNAVAILABLE_RE.search(s))),
                    "no ray-tracing line",
                )
                raise SkipRun(f"ray tracing is not active on this host: {reason.strip()}")
            if not gfx.wait_for_text("spectating 0", 180.0):
                raise Failed("the player never spawned on canyon")

            gfx.sync()
            time.sleep(5.0)
            for cmd in (
                "god",
                "noclip",
                "set g_showHud 0",
                "set ui_showGun 0",
                "pauseGame",
                f"setviewpos {CANYON_BASE_VIEW}",
                "set r_useShadowVisDistMult 1",
                "set r_rayTracingShadowStrength 0.82",
            ):
                gfx.send(cmd)
            gfx.sync()
            time.sleep(1.5)

            base_on = screenshot(gfx, tmp_dir / "base_on.tga")

            gfx.send("set r_rayTracingShadowStrength 0")
            gfx.sync()
            time.sleep(0.8)
            base_off = screenshot(gfx, tmp_dir / "base_off.tga")

            gfx.send("set r_rayTracingShadowStrength 0.82")
            gfx.sync()
            time.sleep(0.8)
            base_again = screenshot(gfx, tmp_dir / "base_again.tga")

            gfx.send("set r_useShadowVisDistMult 0.001")
            gfx.sync()
            time.sleep(0.8)
            base_clamped = screenshot(gfx, tmp_dir / "base_clamped.tga")

            gfx.send("set r_useShadowVisDistMult 1")
            gfx.send(f"setviewpos {CANYON_OFFVIEW_TROJAN_VIEW}")
            gfx.send("set r_offViewAnimatedShadows 1")
            gfx.sync()
            time.sleep(1.0)
            offview_on = screenshot(gfx, tmp_dir / "offview_on.tga")

            gfx.send("set r_offViewAnimatedShadows 0")
            gfx.sync()
            time.sleep(0.8)
            offview_off = screenshot(gfx, tmp_dir / "offview_off.tga")
        except SkipRun as e:
            skipped_reason = str(e)
        except Failed as e:
            msg = str(e)
            print(f"  FAIL {msg}")
            failures.append(msg)
        finally:
            if skipped_reason is not None:
                # Avoid VulkanClient.quit()'s OpenGL-fallback fail banner when skipping a non-RT host.
                h.DedicatedServer.quit(gfx)
            else:
                code = gfx.quit()
            lines = [ln.text for ln in gfx.snapshot()]
            gfx.cleanup()

        if skipped_reason is not None:
            print(f"[SKIP] {skipped_reason}")
            return h.EXIT_SKIP

        val_errors = [ln for ln in lines if "Validation Error" in ln or "VUID-" in ln]
        for ve in val_errors[:10]:
            print(f"  FAIL Vulkan validation: {ve}")
        for f in h.scan_failures(lines, run_failed=bool(failures) or code != 0):
            msg = f"client log line {f['line']}: {f['text']}"
            print(f"  FAIL {msg}")
            failures.append(msg)
        for idx, text in enumerate(lines):
            if any(m in text for m in BAD_MARKERS):
                msg = f"client log line {idx + 1}: {text}"
                print(f"  FAIL {msg}")
                failures.append(msg)

        expect(
            code == 0 and not val_errors,
            f"R0 ray tracing active, exit 0 (got {code}), 0 Vulkan validation errors (got {len(val_errors)})",
        )
        if not failures:
            moved = share(base_on, base_again, FRAME, either=True)
            expect(
                moved <= MAX_MOVED,
                f"R1 the scene is still ({moved:.2%} changed between captures; need <= {MAX_MOVED:.1%})",
            )

            gate = share(base_on, base_off, GATE)
            expect(
                gate >= MIN_SHADOW,
                f"R2 in-view static shadow-only mesh (GATE) casts a ray-traced shadow ({gate:.2%}; need >= {MIN_SHADOW:.0%})",
            )

            mcp = share(base_on, base_off, MCP)
            expect(
                mcp >= MIN_SHADOW,
                f"R3 in-view animated shadow-only mesh (MCP) casts a ray-traced shadow ({mcp:.2%}; need >= {MIN_SHADOW:.0%})",
            )

            gate_clamped = share(base_clamped, base_off, GATE)
            mcp_clamped = share(base_clamped, base_off, MCP)
            clamped_diff = share(base_on, base_clamped, FRAME)
            world_remaining = share(base_clamped, base_off, FRAME)
            expect(
                gate_clamped <= MAX_CLAMPED_ENTITY_SHADOW
                and mcp_clamped <= MAX_CLAMPED_ENTITY_SHADOW
                and clamped_diff >= MIN_CLAMPED_DIFF
                and world_remaining >= MIN_WORLD_SHADOW,
                f"R4 in-view entity shadow limits honored under r_useShadowVisDistMult 0.001 "
                f"(GATE={gate_clamped:.2%}, MCP={mcp_clamped:.2%}, norm-vs-clamped={clamped_diff:.2%}, "
                f"world remaining={world_remaining:.2%})",
            )

            offview_trojan = share(offview_on, offview_off, TROJAN_OFFVIEW_BOX)
            expect(
                offview_trojan >= MIN_OFFVIEW_SHADOW,
                f"R5 off-view animated shadow-only mesh (Trojan) casts a ray-traced shadow into view "
                f"({offview_trojan:.2%}; need >= {MIN_OFFVIEW_SHADOW:.0%})",
            )

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: ray-traced shadow-only meshes (in view and off view) and entity shadow limits verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())
