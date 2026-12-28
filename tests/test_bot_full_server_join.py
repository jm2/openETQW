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
     (half a second after J3: a connect in the same game tick as J3's can kick
     J3's human, since the kicked bot's player is removed on the next tick,
     jm2/openETQW-game#75);
  J5 no failure marker and the server exits 0 on quit.

Exit 77 when ETQW_DATA_PATH is unset/invalid or the binary is missing.

With --slot-reuse RUNS it runs #525's check instead, RUNS times, each on a
server of its own (4 slots, 1 of them private, bot_minClients 3, a join and a
private password): bots fill slots 0-2; peer A, with the private password,
gets slot 3 and no bot leaves; 'kick 3' leaves slot 3 a zombie at A's address;
peer B, from another port, with the join password, kicks the bot in slot 0 and
takes slot 3, its address's zombie slot; 'addbot' at once. A kicked bot's
player stays until the next game tick, and an addbot before that tick took
slot 0 and that player with it ('client 0 connected.' with no 'SpawnPlayer: 0'
after it): a bot with no player until the next map change. A run passes when
every bot that connected since B's connect has a SpawnPlayer line after its
connect and the bots refill slots 0-2 within 10 s: a refused addbot passes,
since the bot population adds a bot within 3 s. The window is one game tick
(33 ms), so a run can miss it.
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


def handshake(sock, addr, client_id: int, password: str, timeout: float = 5.0):
    """getChallenge then connect; the server's answer to connect as (command, text)."""
    sock.settimeout(timeout)
    sock.sendto(oob(cstr("getChallenge"), struct.pack("<i", client_id)), addr)
    cmd, pos = "", 0
    while cmd != "challengeResponse":
        data, _ = sock.recvfrom(4096)
        if struct.unpack_from("<h", data)[0] != -1:
            continue
        cmd, pos = read_cstr(data, 2)
    challenge = struct.unpack_from("<i", data, pos)[0]
    sock.sendto(oob(cstr("connect"), struct.pack("<ihiihi", OPENETQW_PROTOCOL, 0, 0, challenge, client_id, 25000),
                    cstr("0123456789a"), cstr(password)), addr)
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
                socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as second:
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
    finally:
        code = srv.quit()
        run_failed = bool(failures) or code != 0
        bad = h.scan_failures((line.text for line in srv.snapshot()), run_failed=run_failed)
        srv.cleanup()
    if bad or code != 0:
        failures.append(f"J5: failure markers {bad[:3]}, exit code {code}")
    return failures


# --slot-reuse: an addbot right after a connect that kicked a bot (#525), on servers of its own
REUSE_MAX_PLAYERS = 4
REUSE_BOTS = 3                      # bot_minClients; si_privateClients 1 keeps the bots in slots 0-2
REUSE_PRIVATE_PASSWORD = "priv"
REUSE_SETTLE_S = 10.0               # the bot population checks every 3 s
ENGINE_CONNECTED_RE = re.compile(r"Client (\d+) connected from \S+ \(clientId: (\d+)\)")
GAME_CONNECTED_RE = re.compile(r"\bclient (\d+) connected\.")
SPAWNED_RE = re.compile(r"\bSpawnPlayer: (\d+)\b")


def engine_slot(srv, start, client_id):
    """The slot the engine gave client_id since start ('Client N connected from ...'), or None."""
    for line in srv.snapshot(start):
        m = ENGINE_CONNECTED_RE.search(line.text)
        if m and int(m.group(2)) == client_id:
            return int(m.group(1))
    return None


def players_missing(lines, table):
    """Bot slots in table whose bot connected in lines (the game's 'client N connected.')
    with no 'SpawnPlayer: N' after it: the bot took over the player of the client that had
    left the slot, and the game's next tick deleted that player (#525). lines end at a SYNC
    echo, so a bot's connect and its spawn, printed in one frame, are both in or both out."""
    last_connect, spawned_after = {}, {}
    for i, line in enumerate(lines):
        if m := GAME_CONNECTED_RE.search(line.text):
            last_connect[int(m.group(1))] = i
            spawned_after.pop(int(m.group(1)), None)
        elif m := SPAWNED_RE.search(line.text):
            spawned_after[int(m.group(1))] = i
    return sorted(slot for slot, (_, kind) in table.items()
                  if kind == "bot" and slot in last_connect and slot not in spawned_after)


def slot_reuse_once(binary, data, port, map_name, log_dir, n):
    """One server, the steps of #525. A bot fills slots 0-2; peer A, with the private password,
    gets slot 3 and no bot leaves; 'kick 3' makes slot 3 a zombie at A's address; peer B, from
    another port, with the join password, kicks the bot in slot 0 and takes slot 3 (its address's
    zombie slot), leaving slot 0 free while the kicked bot's player waits for the next game tick;
    'addbot' at once. Every bot that connects from then on must get a player of its own
    (SpawnPlayer), and the bots refill slots 0-2."""
    label = f"R{n}"
    failures = []
    srv = h.DedicatedServer(binary, data, map_name, port,
                            log_path=(log_dir / f"slot-reuse-{n}.log") if log_dir else None,
                            cvars={"si_rules": "sdGameRulesObjective", "si_pure": "0",
                                   "si_maxPlayers": str(REUSE_MAX_PLAYERS), "si_privateClients": "1",
                                   "g_privatePassword": REUSE_PRIVATE_PASSWORD, "bot_enable": "1",
                                   "bot_minClients": str(REUSE_BOTS), "bot_sleepWhenServerEmpty": "0",
                                   "bot_threading": "0", "si_needPass": "1", "g_password": PASSWORD})
    srv.start()
    try:
        if srv.sync(180.0) is None:
            raise Failed(f"{label}: the server did not answer after loading the map")
        table = wait_slots(srv, REUSE_BOTS, 0, 60.0)
        print(f"{label} step 1 slots {sorted(table.items())}")
        if sorted(table) != list(range(REUSE_BOTS)) or kinds(table) != (REUSE_BOTS, 0):
            raise Failed(f"{label} step 1: the bots did not fill slots 0-{REUSE_BOTS - 1}: {sorted(table.items())}")

        addr = ("127.0.0.1", port)
        id_a, id_b = 5250 + 2 * n, 5251 + 2 * n
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer_a, \
                socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer_b:
            start = srv.mark()
            cmd, text = handshake(peer_a, addr, id_a, REUSE_PRIVATE_PASSWORD)
            srv.sync()
            slot_a, gone = engine_slot(srv, start, id_a), dropped(srv, start)
            print(f"{label} step 2 A with the private password -> {cmd} {text!r}, slot {slot_a}, dropped {gone}")
            if cmd != "connectResponse" or slot_a != REUSE_MAX_PLAYERS - 1 or gone:
                raise Failed(f"{label} step 2: A got {cmd} {text!r}, slot {slot_a}, dropped {gone}; "
                             f"want connectResponse, slot {REUSE_MAX_PLAYERS - 1}, no bot dropped")

            srv.command(f"kick {slot_a}")
            table = slots(srv)
            print(f"{label} step 3 slots {sorted(table.items())}")
            if table.get(slot_a) != ("zombie", "human"):
                raise Failed(f"{label} step 3: after 'kick {slot_a}' slot {slot_a} is {table.get(slot_a)}, "
                             f"want a human zombie")

            before = table
            step4 = srv.mark()
            cmd, text = handshake(peer_b, addr, id_b, PASSWORD)
            srv.send("addbot")      # step 5, at once: before the tick that removes the kicked bot's player
            srv.sync()
            slot_b, gone = engine_slot(srv, step4, id_b), dropped(srv, step4)
            print(f"{label} step 4 B with the join password -> {cmd} {text!r}, slot {slot_b}, dropped {gone}")
            if cmd != "connectResponse" or slot_b != slot_a or len(gone) != 1 \
                    or before.get(gone[0], ("", ""))[1] != "bot":
                raise Failed(f"{label} step 4: B got {cmd} {text!r}, slot {slot_b}, dropped {gone}; want "
                             f"connectResponse, slot {slot_a} (A's zombie slot) and one of the bots dropped")

            deadline = time.monotonic() + REUSE_SETTLE_S
            while True:
                table = slots(srv)
                end = srv.sync()
                lines = srv.snapshot(step4, end)
                missing = players_missing(lines, table)
                settled = sorted(s for s, (_, kind) in table.items() if kind == "bot") == list(range(REUSE_BOTS))
                if missing or settled or time.monotonic() >= deadline:
                    break
                time.sleep(0.5)
            took = [int(m.group(1)) for line in lines if (m := GAME_CONNECTED_RE.search(line.text))]
            print(f"{label} step 5 slots {sorted(table.items())}; bots connected since step 4 in slots {took}, "
                  f"with no player of their own: {missing}")
            if missing:
                failures.append(f"{label}: the bot in slot(s) {missing} connected with no SpawnPlayer after it: "
                                f"it took over the player of the bot that slot {gone[0]} had just lost (#525)")
            elif not settled:
                failures.append(f"{label}: the bots did not refill slots 0-{REUSE_BOTS - 1} within "
                                f"{REUSE_SETTLE_S:.0f} s of the addbot: {sorted(table.items())}")
    finally:
        code = srv.quit()
        run_failed = bool(failures) or code != 0
        bad = h.scan_failures((line.text for line in srv.snapshot()), run_failed=run_failed)
        srv.cleanup()
    if bad or code != 0:
        failures.append(f"{label}: failure markers {bad[:3]}, exit code {code}")
    return failures


def slot_reuse_main(binary, data, args, log_dir):
    """#525's done-test, run args.slot_reuse times: the window is one game tick, so a run
    can miss it; without the fix most runs fail."""
    failures = []
    for n in range(1, args.slot_reuse + 1):
        try:
            failures += slot_reuse_once(binary, data, args.port, args.map, log_dir, n)
        except (Failed, OSError) as e:
            failures.append(f"run {n}: {e}")
    if failures:
        print("\nFAILURES:")
        for f in failures:
            print(f"  - {f}")
        return 1
    print(f"\nPASS: in {args.slot_reuse} runs, every bot added right after a connect that kicked a bot "
          f"got a player of its own, and the bots refilled their slots")
    return 0


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ded-binary")
    ap.add_argument("--slot-reuse", type=int, default=0, metavar="RUNS",
                    help="run #525's check (an addbot right after a connect that kicked a bot) RUNS times, "
                         "each on a server of its own, instead of J1-J5")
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
    if args.slot_reuse > 0:
        return slot_reuse_main(binary, data, args, log_dir)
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
    print("\nPASS: humans joined a server that bots filled, a bot leaving for each; a wrong password cost no bot")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
