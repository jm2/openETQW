#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A server with no map says so to a connecting client and does not let it in (#526).

A new client is let through to the game's ServerAllowClient only while a map is
spawned: until a map has loaded, the bots have no players for it to kick, so it
let a client in beside them all. A listen host reads connects during its map
loads (they are told "Server is spawning"); a dedicated server reads them while
it has no map, after a load that failed or a first map start the game denied
(they are told "Server has no map"). This test makes the second state on
synthetic data (fs_validateOfficialPaks 0, as test_log_version.py does): a
dedicated server started with '+spawnServer' of a map that does not exist
("User Map Start Denied") runs with no map. A raw UDP peer then runs the connectionless
handshake (getChallenge, challengeResponse, connect) two times, each with a new
challenge:
  N1 'status' says the server has no map;
  N2 each connect is answered "Server has no map" (it was connectResponse);
  N3 no client was let in: 'status' lists no slot, the log no "Client N
     connected from";
  N4 no failure marker, and the server exits 0 on quit.

Usage: test_connect_no_map.py [--ded-binary PATH] [--game-module PATH] (meson
passes the binary and the game module this build directory uses).
Exit status: 0 pass, 1 fail, 77 skip (no dedicated server binary).
"""

from __future__ import annotations

import argparse
import re
import shutil
import socket
from pathlib import Path

import etqw_harness as h
from test_bot_full_server_join import handshake

SPAWNED_RE = re.compile(r"Server spawned on \S+:(\d+)")
CONNECTED_RE = re.compile(r"Client \d+ connected from")
SLOT_RE = re.compile(r"^slot\s+\d+:")
NO_MAP = "Server has no map"


def main() -> int:
    ap = argparse.ArgumentParser(description="a server with no map tells a connecting client so")
    ap.add_argument("--ded-binary", help="dedicated server binary (default: $OPENETQW_DED_BINARY, then build/)")
    ap.add_argument("--game-module", help="game module to stage into the synthetic base/ (default: none staged)")
    args = ap.parse_args()
    try:
        ded = h.find_ded_binary(args.ded_binary)
    except h.SkipTest as e:
        print(f"[SKIP] {e}")
        return h.EXIT_SKIP

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    with h.PrivateTempDir(prefix="openetqw-connect-no-map-") as tmp:
        root = Path(tmp)
        (root / "base").mkdir()
        if args.game_module:
            module = Path(args.game_module)
            shutil.copy2(module, root / "base" / module.name)
        h.write_synthetic_stub_decls(root / "base")
        # net_port 0: the first free port from the engine's default on (several tests run at once)
        srv = h.DedicatedServer(ded, root, "openetqw_no_such_map", 0, savepath=root / "save",
                                cvars={"fs_validateOfficialPaks": "0", "si_pure": "0"})
        code = None
        try:
            srv.start()
            if srv.sync(60.0) is None:
                raise RuntimeError("the server did not answer on its console")
            spawned = srv.wait_for(lambda s: SPAWNED_RE.search(s), 1.0)
            if spawned is None:
                raise RuntimeError("the server printed no 'Server spawned on' line")
            addr = ("127.0.0.1", int(spawned[2].group(1)))

            status = [line.text for line in srv.command("status") or []]
            expect(any(line.strip() == "map: <none>" for line in status), f"N1 the server has no map ({status[-3:]})")

            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                for n in (1, 2):
                    cmd, text = handshake(sock, addr, 4701, "")
                    expect(cmd == "print" and text == NO_MAP,
                           f"N2 connect {n} is answered '{NO_MAP}' (got {cmd} {text!r})")

            status = [line.text for line in srv.command("status") or []]
            listed = [line for line in status if SLOT_RE.match(line.strip())]
            let_in = [line.text for line in srv.snapshot() if CONNECTED_RE.search(line.text)]
            expect(not listed and not let_in, f"N3 no client was let in (slots {listed}, log {let_in})")
        except (RuntimeError, OSError) as e:
            failures.append(f"run: {e}")
        finally:
            code = srv.quit()
            bad = h.scan_failures((line.text for line in srv.snapshot()), run_failed=bool(failures) or code != 0)
            srv.cleanup()
        expect(not bad and code == 0, f"N4 no failure marker and exit 0 (markers {bad[:3]}, exit {code})")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print(f"PASS: a server with no map answers a connect '{NO_MAP}' and lets no client in")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
