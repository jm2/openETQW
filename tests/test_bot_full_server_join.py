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

With --listen-host it runs #526's check instead: the Vulkan client hosts
(net_serverDedicated 0, 4 slots, bot_minClients -1) and adds 3 bots, so the
host and the bots fill the server; then 'spawnServer' of another map. Once the
load has begun, a raw UDP peer sends getChallenge and connect every 100 ms. A
map load removes every player and the bots get theirs back only after it, so a
connect read during the load (the host's pacifier reads them) found no bot to
kick and was let in all the same: slot 4, si_maxPlayers + 1 players. Each of
the peer's connects must be refused while the host loads ("Server is spawning";
one at least, or the run did not test the load) and let in after it, or let in
with exactly one bot dropped; after the load at most 4 slots are in use and
none is numbered 4 or above. It needs the Vulkan client (exit 77 without it).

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
import threading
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


LISTEN_MAX_PLAYERS = 4                  # the host (client 0) and 3 bots
LISTEN_BOTS = (("gdf", "soldier"), ("strogg", "soldier"), ("gdf", "medic"))
LISTEN_PEER_ID = 4601
LISTEN_RESEND_S = 0.1
SPAWNING = "Server is spawning"
PEER_CONNECTED_RE = re.compile(r"Client (\d+) connected from \S+ \(clientId: (\d+)\)")
BOT_BEGUN_RE = re.compile(r"\bclient (\d+) connected\.")     # the game's ServerClientConnect


def keep_connecting(addr, client_id, stop, answers):
    """A raw UDP peer that sends getChallenge, then connect, every LISTEN_RESEND_S
    until it gets connectResponse or stop is set. answers gets (command, text) for
    each print and ("connectResponse", slot) for the answer that lets it in."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        challenge = None
        while not stop.is_set():
            if challenge is None:
                sock.sendto(oob(cstr("getChallenge"), struct.pack("<i", client_id)), addr)
            else:
                sock.sendto(oob(cstr("connect"), struct.pack("<ihiihi", OPENETQW_PROTOCOL, 0, 0, challenge,
                                                             client_id, 25000), cstr("0123456789a"), cstr("")), addr)
            deadline = time.monotonic() + LISTEN_RESEND_S
            while (left := deadline - time.monotonic()) > 0:
                sock.settimeout(left)
                try:
                    data, _ = sock.recvfrom(4096)
                except socket.timeout:
                    break
                if struct.unpack_from("<h", data)[0] != -1:
                    continue
                cmd, pos = read_cstr(data, 2)
                if cmd == "challengeResponse":
                    challenge = struct.unpack_from("<i", data, pos)[0]
                elif cmd == "connectResponse":
                    answers.append((cmd, struct.unpack_from("<ii", data, pos)[1]))
                    return
                elif cmd == "print":
                    text, _ = read_cstr(data, pos + 1)
                    answers.append((cmd, text))
                    if text == "Bad challenge":
                        challenge = None


def listen_host_run(client, data, port, map_name, load_map, log_dir):
    """#526: a connect while a listen host loads a map, on a server the host and its bots fill."""
    from test_client_network import VulkanClient
    from test_campaign_client_maps import BAD_MARKERS
    failures = []
    host = VulkanClient(client, data, port, map_name=map_name,
                        log_path=(log_dir / "listen-host.log") if log_dir else None,
                        cvars={"net_serverDedicated": "0", "si_rules": "sdGameRulesObjective", "si_pure": "0",
                               "si_maxPlayers": str(LISTEN_MAX_PLAYERS), "bot_enable": "1", "bot_minClients": "-1",
                               "ui_name": "Host"})
    host.name = "Host"
    stop, answers = threading.Event(), []
    peer = None
    try:
        host.start()
        if not host.wait_for_text(f"Map: maps/{map_name}", 180.0) or host.sync(180.0) is None:
            raise Failed(f"the listen host never loaded {map_name}")
        for team, cls in LISTEN_BOTS:
            host.send(f"addbot {team} {cls}")
        table = wait_slots(host, len(LISTEN_BOTS), 1, 60.0)
        print(f"L1 slots {sorted(table.items())}")
        if kinds(table) != (len(LISTEN_BOTS), 1) or table.get(0, ("", ""))[1] != "human":
            raise Failed(f"L1: the host and {len(LISTEN_BOTS)} bots did not fill the {LISTEN_MAX_PLAYERS} slots: "
                         f"{sorted(table.items())}")
        bots = sorted(slot for slot, (_, kind) in table.items() if kind == "bot")

        start = host.mark()
        host.send(f"spawnServer {load_map}")
        if not host.wait_for_text(f"Map: maps/{load_map}.world", 120.0, start):
            raise Failed(f"L2: 'spawnServer {load_map}' did not begin a load of maps/{load_map}.world")
        peer = threading.Thread(target=keep_connecting, args=(("127.0.0.1", port), LISTEN_PEER_ID, stop, answers),
                                daemon=True)
        peer.start()
        # the load is done once the bots have been begun on the new map (FinishMapChange)
        begun = set()
        deadline = time.monotonic() + 180.0
        while not begun.issuperset(bots) and time.monotonic() < deadline and host.alive():
            begun = {int(m.group(1)) for line in host.snapshot(start) if (m := BOT_BEGUN_RE.search(line.text))}
            time.sleep(0.2)
        if not begun.issuperset(bots):
            raise Failed(f"L2: the load of {load_map} did not end with the bots {bots} begun (saw {sorted(begun)})")
        peer.join(20.0)
        stop.set()
        peer.join(5.0)
        end = host.sync()
        lines = host.snapshot(start, end)
        table = slots(host)
        print(f"L3 the peer's {len(answers)} answers, the last {answers[-3:]}; slots after the load "
              f"{sorted(table.items())}")

        # where in the host's log the peer was let in, and the bots begun on the new map
        let_in = next((i for i, line in enumerate(lines)
                       if (m := PEER_CONNECTED_RE.search(line.text)) and int(m.group(2)) == LISTEN_PEER_ID), None)
        last_begun = max((i for i, line in enumerate(lines) if (m := BOT_BEGUN_RE.search(line.text))
                          and int(m.group(1)) in bots), default=None)
        gone = [int(m.group(1)) for line in lines[:let_in] if (m := DROPPED_RE.search(line.text))]
        spawning = sum(1 for cmd, text in answers if cmd == "print" and text == SPAWNING)
        other = [a for a in answers if a[0] == "print" and a[1] != SPAWNING]
        slot = answers[-1][1] if answers and answers[-1][0] == "connectResponse" else None
        print(f"L3 refused as spawning {spawning} time(s); let in as client {slot} at log line "
              f"{let_in} (the bots begun by line {last_begun}); dropped before that {gone}")
        if slot is None or let_in is None:
            failures.append(f"L3: the peer was not let in within 20 s of the load (answers {answers[-3:]})")
        else:
            refused_then_in = spawning > 0 and let_in > last_begun
            one_bot = len(gone) == 1 and gone[0] in bots
            if not (refused_then_in or one_bot):
                failures.append(f"L3: the peer was let in as client {slot} during the load with {len(gone)} bot(s) "
                                f"dropped ({gone}), want refused during the load or exactly one bot dropped (#526)")
            if slot >= LISTEN_MAX_PLAYERS:
                failures.append(f"L3: the peer got slot {slot}, at or above si_maxPlayers {LISTEN_MAX_PLAYERS}")
        if spawning == 0 and (let_in is None or last_begun is None or let_in > last_begun):
            failures.append("L3: no connect of the peer was answered during the load, so the run did not test it")
        if other:
            failures.append(f"L3: the peer was refused with {other[:3]}, want only '{SPAWNING}'")
        if len(table) > LISTEN_MAX_PLAYERS or any(n >= LISTEN_MAX_PLAYERS for n in table):
            failures.append(f"L4: after the load {len(table)} slots are in use {sorted(table)}, want at most "
                            f"{LISTEN_MAX_PLAYERS}, none numbered {LISTEN_MAX_PLAYERS} or above")
    finally:
        stop.set()
        if peer is not None:
            peer.join(5.0)
        code = host.quit() if host.alive() else None
        run_failed = bool(failures) or code != 0
        snapshot = host.snapshot()
        bad = h.scan_failures((line.text for line in snapshot), run_failed=run_failed)
        bad += [{"line": i + 1, "text": line.text} for i, line in enumerate(snapshot)
                if any(marker in line.text for marker in BAD_MARKERS)]
        host.cleanup()
    if bad or code != 0:
        failures.append(f"L5: failure markers {bad[:3]}, exit code {code}")
    return failures


def listen_host_main(args):
    from test_campaign_client_maps import find_client
    try:
        client = find_client(args.client_binary)
        data = h.resolve_data_path()
    except h.SkipTest as e:
        print(f"[SKIP] {e}")
        return 77
    h.install_signal_handlers()
    log_dir = Path(args.log_dir) if args.log_dir else None
    if log_dir:
        log_dir.mkdir(parents=True, exist_ok=True)
    try:
        failures = listen_host_run(client, data, args.port, args.map, args.load_map, log_dir)
    except (Failed, OSError) as e:
        failures = [f"run: {e}"]
    if failures:
        print("\nFAILURES:")
        for f in failures:
            print(f"  - {f}")
        return 1
    print("\nPASS: a connect while a listen host loaded a map was refused until the load was done, and let in"
          " with a bot leaving; the host and its bots kept to si_maxPlayers")
    return 0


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
                         "each on a server of its own, instead of J1-J6")
    ap.add_argument("--map", default="valley")
    ap.add_argument("--port", type=int, default=29961)
    ap.add_argument("--log-dir")
    ap.add_argument("--listen-host", action="store_true", help="#526's check: a connect during a listen host's map load")
    ap.add_argument("--client-binary", help="the Vulkan client, for --listen-host")
    ap.add_argument("--load-map", default="quarry", help="the map --listen-host loads with the peer connecting")
    args = ap.parse_args(argv)
    if args.listen_host:
        return listen_host_main(args)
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
    print("\nPASS: humans joined a server that bots filled, a bot leaving for each, two of them back to back; "
          "a wrong password cost no bot")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
