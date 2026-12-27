#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A map that failed to load loads in full once its file is put right (#509).

The Vulkan client starts a listen server on valley with a damaged
maps/valley.procb in its save path, so the load fails. The test then removes
that file, which leaves the retail one, and starts the same map again. That load
must begin and end a level load of its own (the sound cache logs its end); it
used to count as a reload of the same map, which skips both. The client must
exit 0 on 'quit' and log no crash or fatal marker.

Exit 77 when ETQW_DATA_PATH is unset/invalid or the client binary is missing.
"""

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import etqw_harness as h  # noqa: E402
from test_campaign_client_maps import find_client  # noqa: E402
from test_client_network import VulkanClient  # noqa: E402
from test_gui_load_error import FATAL  # noqa: E402

LEVEL_LOAD_END = "idSoundCache::EndLevelLoad"


def run(gfx, map_name):
    damaged = Path(gfx.savepath) / "base" / "maps" / f"{map_name}.procb"
    damaged.parent.mkdir(parents=True, exist_ok=True)
    damaged.write_bytes(b"not a map\0")

    gfx.start()
    if not gfx.wait_for_text(f"ERROR: couldn't load maps/{map_name}.world", 240.0):
        return ["the damaged map did not fail to load"]
    if any(LEVEL_LOAD_END in ln.text for ln in gfx.snapshot()):
        return ["the failed load ended its level load: this test no longer shows anything"]
    gfx.sync(60.0)
    if not gfx.alive():
        return ["the client died when the map failed to load"]

    damaged.unlink()
    mark = gfx.mark()
    gfx.send(f"spawnServer {map_name}")
    if not gfx.wait_for(lambda s: "entities spawned" in s or None, 240.0, mark):
        return ["the map did not load once its file was put right"]
    gfx.sync(60.0)
    ended = sum(LEVEL_LOAD_END in ln.text for ln in gfx.snapshot(mark))
    print(f"level loads ended by the second load: {ended}")
    if ended != 1:
        return [f"the second load ended {ended} level loads, not 1"]
    return []


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--client-binary")
    ap.add_argument("--map", default="valley")
    ap.add_argument("--port", type=int, default=29850)
    ap.add_argument("--log-dir")
    args = ap.parse_args(argv)

    try:
        vk = find_client(args.client_binary)
        data = h.resolve_data_path()
    except h.SkipTest as e:
        print(f"[SKIP] {e}")
        return 77
    h.install_signal_handlers()
    log_dir = Path(args.log_dir) if args.log_dir else None
    if log_dir:
        log_dir.mkdir(parents=True, exist_ok=True)

    gfx = VulkanClient(vk, data, args.port, map_name=args.map,
                       log_path=(log_dir / "client.log") if log_dir else None,
                       cvars={"r_vkValidation": "0", "com_maxFPS": "60", "si_rules": "sdGameRulesObjective", "si_pure": "0"})
    try:
        failures = run(gfx, args.map)
        code = gfx.quit() if gfx.alive() else "none: it died"
        print(f"quit exit code: {code}")
        if code != 0:
            failures.append(f"quit exit code {code}")
        fatal = [ln.text for ln in gfx.snapshot() if any(marker in ln.text for marker in FATAL)]
        failures += [f"client log: {text}" for text in fatal[:1]]
    finally:
        gfx.cleanup()
    if failures:
        print("\nFAILURES:")
        for f in failures:
            print(f"  - {f}")
        return 1
    print("\nPASS: a map that failed to load loads in full the next time")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
