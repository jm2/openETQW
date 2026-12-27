#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A human joins a server that bots fill, and a bot leaves to make room (#466).

The game's ServerAllowClient takes the human and bot counts apart: it refuses a
connect only when the humans fill the server, and otherwise kicks a bot when
humans and bots together do. The engine once counted the bots as humans and
passed no bots, so a server with bot_minClients == si_maxPlayers refused every
human with "Server is full". A dedicated server with 4 slots, bot_minClients 4
and a password; raw UDP peers then run the connectionless handshake
(getChallenge, challengeResponse, connect):
  J1 the bots fill all 4 slots;
  J2 a connect with the wrong password is refused with "Invalid password",
     and no bot is dropped (the password is checked before a bot is kicked);
  J3 a connect with the right password gets connectResponse, and one bot is
     dropped: 3 bots and 1 human hold the 4 slots;
  J4 a second human, from another port, gets in the same way: 2 bots, 2 humans
     (half a second after J3, past the game tick that removes the kicked bot's
     player; J6 tests connects without that gap);
  J6 two more humans, from two more ports, connect back to back: both
     challenges first, then both connects without waiting for an answer. Both
     get connectResponse and a different bot is dropped for each: 0 bots,
     4 humans. A kicked bot's player stays in its slot until the next game
     tick, and a second connect before that tick used to find it there and
     kick the human who had just taken the slot: 1 bot, 3 humans
     (jm2/openETQW-game#75). The server reads all its queued packets before
     it ticks, so the two connects usually come before that tick, but back to
     back does not guarantee it;
  J5 no failure marker and the server exits 0 on quit.

Exit 77 when ETQW_DATA_PATH is unset/invalid or the binary is missing.
"""

import argparse
import re
import socket
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import etqw_harness as h  # noqa: E402

OPENETQW_PROTOCOL = (0x4F45 << 16) + 5
MAX_PLAYERS = 4
PASSWORD = "joinbots"
SLOT_RE = re.compile(r"slot\s+(\d+): (\S+)\s+(bot|human)\b")
DROPPED_RE = re.compile(r"client (\d+) dropped:")


class Failed(Exception):
    pass


def oob(*parts: bytes) -> bytes:
    return struct.pack("<h", -1) + b"".join(parts)


def cstr(s: str) -> bytes:
    return s.encode("ascii") + b"\0"


def read_cstr(data: bytes, pos: int) -> tuple[str, int]:
    end = data.index(b"\0", pos)
    return data[pos:end].decode("latin1"), end + 1


def answer(sock):
    """The server's next connectionless answer as (command, text)."""
    while True:
        data, _ = sock.recvfrom(4096)
        if struct.unpack_from("<h", data)[0] != -1:
            continue
        cmd, pos = read_cstr(data, 2)
        if cmd == "print":
            text, _ = read_cstr(data, pos + 1)
            return cmd, text
        return cmd, ""


def get_challenge(sock, addr, client_id: int, timeout: float = 5.0) -> int:
    """getChallenge; the challenge from the server's challengeResponse."""
    sock.settimeout(timeout)
    sock.sendto(oob(cstr("getChallenge"), struct.pack("<i", client_id)), addr)
    cmd, pos = "", 0
    while cmd != "challengeResponse":
        data, _ = sock.recvfrom(4096)
        if struct.unpack_from("<h", data)[0] != -1:
            continue
        cmd, pos = read_cstr(data, 2)
    return struct.unpack_from("<i", data, pos)[0]


def send_connect(sock, addr, client_id: int, challenge: int, password: str):
    sock.sendto(oob(cstr("connect"), struct.pack("<ihiihi", OPENETQW_PROTOCOL, 0, 0, challenge, client_id, 25000),
                    cstr("0123456789a"), cstr(password)), addr)


def handshake(sock, addr, client_id: int, password: str, timeout: float = 5.0):
    """getChallenge then connect; the server's answer to connect as (command, text)."""
    send_connect(sock, addr, client_id, get_challenge(sock, addr, client_id, timeout), password)
    return answer(sock)


def slots(srv):
    """{slot: (state, 'bot' or 'human')} from the server's status."""
    out = srv.command("status") or []
    return {int(m.group(1)): (m.group(2), m.group(3)) for line in out if (m := SLOT_RE.search(line.text))}


def kinds(table):
    bots = sum(1 for _, kind in table.values() if kind == "bot")
    return bots, len(table) - bots


def dropped(srv, start):
    return [int(m.group(1)) for line in srv.snapshot(start) if (m := DROPPED_RE.search(line.text))]


def wait_slots(srv, want_bots, want_humans, timeout):
    deadline = time.monotonic() + timeout
    table = {}
    while time.monotonic() < deadline:
        table = slots(srv)
        if kinds(table) == (want_bots, want_humans):
            return table
        time.sleep(0.5)
    return table


def join(srv, sock, addr, client_id, label, bots_before, failures):
    """A connect with the right password: accepted, and one bot makes room."""
    before = slots(srv)
    start = srv.mark()
    cmd, text = handshake(sock, addr, client_id, PASSWORD)
    print(f"{label} connect with the password -> {cmd} {text!r}")
    if cmd != "connectResponse":
        failures.append(f"{label}: the connect was refused with {cmd} {text!r} on a server that bots fill")
        return
    table = wait_slots(srv, bots_before - 1, MAX_PLAYERS - bots_before + 1, 10.0)
    gone = dropped(srv, start)
    print(f"{label} slots {sorted(table.items())}, dropped {gone}")
    if kinds(table) != (bots_before - 1, MAX_PLAYERS - bots_before + 1):
        failures.append(f"{label}: slots {kinds(table)} (bots, humans), want "
                        f"({bots_before - 1}, {MAX_PLAYERS - bots_before + 1})")
    if len(gone) != 1 or before.get(gone[0], ("", ""))[1] != "bot":
        failures.append(f"{label}: dropped {gone}, want exactly one of the bots {sorted(before)}")


def join_back_to_back(srv, socks, addr, client_ids, label, failures):
    """Two connects with the right password, back to back: both challenges first,
    then both connects without waiting for an answer. Both are accepted, and a
    different bot makes room for each (jm2/openETQW-game#75). It starts from the
    slots the checks before it left, so a failure of theirs is not repeated here."""
    before = slots(srv)
    bots_before, humans_before = kinds(before)
    if bots_before < 2 or bots_before + humans_before != MAX_PLAYERS:
        failures.append(f"{label}: needs a full server with two bots to make room, found {kinds(before)} "
                        f"(bots, humans); see the checks before it")
        return
    want = (bots_before - 2, humans_before + 2)
    start = srv.mark()
    challenges = [get_challenge(sock, addr, client_id) for sock, client_id in zip(socks, client_ids)]
    for sock, client_id, challenge in zip(socks, client_ids, challenges):
        send_connect(sock, addr, client_id, challenge, PASSWORD)
    answers = [answer(sock) for sock in socks]
    print(f"{label} back-to-back connects with the password -> {answers}")
    if any(cmd != "connectResponse" for cmd, _ in answers):
        failures.append(f"{label}: the connects were answered {answers} on a server that bots fill, "
                        f"want connectResponse for each")
        return
    table = wait_slots(srv, *want, 10.0)
    gone = dropped(srv, start)
    print(f"{label} slots {sorted(table.items())}, dropped {gone}")
    if kinds(table) != want:
        failures.append(f"{label}: slots {kinds(table)} (bots, humans), want {want}")
    bots = sorted(slot for slot, (_, kind) in before.items() if kind == "bot")
    if len(gone) != 2 or len(set(gone)) != 2 or any(slot not in bots for slot in gone):
        failures.append(f"{label}: dropped {gone}, want two different ones of the bots {bots}")


def run(binary, data, port, map_name, log_dir):
    failures = []
    srv = h.DedicatedServer(binary, data, map_name, port,
                            log_path=(log_dir / "server.log") if log_dir else None,
                            cvars={"si_rules": "sdGameRulesObjective", "si_pure": "0",
                                   "si_maxPlayers": str(MAX_PLAYERS), "bot_enable": "1",
                                   "bot_minClients": str(MAX_PLAYERS), "bot_sleepWhenServerEmpty": "0",
                                   "bot_threading": "0", "si_needPass": "1", "g_password": PASSWORD})
    srv.start()
    try:
        if srv.sync(180.0) is None:
            raise Failed("the server did not answer after loading the map")
        table = wait_slots(srv, MAX_PLAYERS, 0, 60.0)
        print(f"J1 slots {sorted(table.items())}")
        if kinds(table) != (MAX_PLAYERS, 0):
            raise Failed(f"J1: the bots did not fill the {MAX_PLAYERS} slots: {sorted(table.items())}")

        addr = ("127.0.0.1", port)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as first, \
                socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as second, \
                socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as third, \
                socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as fourth:
            start = srv.mark()
            cmd, text = handshake(first, addr, 4001, "wrong")
            time.sleep(1.0)
            table = slots(srv)
            gone = dropped(srv, start)
            print(f"J2 connect with a wrong password -> {cmd} {text!r}; slots {kinds(table)}, dropped {gone}")
            if cmd != "print" or "Invalid password" not in text:
                failures.append(f"J2: a wrong password got {cmd} {text!r}, want the 'Invalid password' print")
            if gone or kinds(table) != (MAX_PLAYERS, 0):
                failures.append(f"J2: a refused connect cost a bot: dropped {gone}, slots {kinds(table)}")

            join(srv, first, addr, 4002, "J3", MAX_PLAYERS, failures)
            time.sleep(0.5)   # past the tick that removes the kicked bot's player (openETQW-game#75)
            join(srv, second, addr, 4003, "J4", MAX_PLAYERS - 1, failures)
            time.sleep(0.5)   # as above, so only J6's own two connects can share a tick
            join_back_to_back(srv, (third, fourth), addr, (4004, 4005), "J6", failures)
    finally:
        code = srv.quit()
        run_failed = bool(failures) or code != 0
        bad = h.scan_failures((line.text for line in srv.snapshot()), run_failed=run_failed)
        srv.cleanup()
    if bad or code != 0:
        failures.append(f"J5: failure markers {bad[:3]}, exit code {code}")
    return failures


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ded-binary")
    ap.add_argument("--map", default="valley")
    ap.add_argument("--port", type=int, default=29961)
    ap.add_argument("--log-dir")
    args = ap.parse_args(argv)
    try:
        binary = h.find_ded_binary(args.ded_binary)
        data = h.resolve_data_path()
    except h.SkipTest as e:
        print(f"[SKIP] {e}")
        return 77
    h.install_signal_handlers()
    log_dir = Path(args.log_dir) if args.log_dir else None
    if log_dir:
        log_dir.mkdir(parents=True, exist_ok=True)
    failures = []
    try:
        failures += run(binary, data, args.port, args.map, log_dir)
    except (Failed, OSError) as e:
        failures.append(f"run: {e}")
    if failures:
        print("\nFAILURES:")
        for f in failures:
            print(f"  - {f}")
        return 1
    print("\nPASS: humans joined a server that bots filled, a bot leaving for each, two of them back to back; "
          "a wrong password cost no bot")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
