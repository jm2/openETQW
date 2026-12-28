#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""bot-slot-sites (#525): src/framework/async/AsyncServer.cpp takes BotSlot.h's rule.

bot-slot unit-tests the rule itself: a bot gets a slot only once a game tick has run
since its last client left it. This checks that the server keeps the per-slot marker
that the rule reads, on the code with comments and string contents left out:
  1. DropClient sets slotPlayerGoneFrame[ clientNum ] = Server_SlotPlayerGoneFrame( gameFrame ).
  2. The constructor, Spawn and FinishMapChange clear slotPlayerGoneFrame, and every
     function that sets gameFrame back to 0 clears it as well, so no marker is left
     from the frames of another map.
  3. Nothing else in the file writes slotPlayerGoneFrame.
  4. AllocateClientSlotForBot takes its slot from Server_PickBotSlot( ...,
     slotPlayerGoneFrame, ..., gameFrame, ... ), and sets clientNum nowhere else.

Exit 0 pass, 1 fail.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SERVER = ROOT / "src" / "framework" / "async" / "AsyncServer.cpp"
COMMENTS = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
STRINGS = re.compile(r'"(?:\\.|[^"\\\n])*"')
DEFINITION = re.compile(r"^[\w:<>*& \t]*?\bidAsyncServer::(~?\w+)\s*\(", re.M)
MARK = re.compile(r"\bslotPlayerGoneFrame\s*\[\s*clientNum\s*\]\s*=\s*Server_SlotPlayerGoneFrame\s*\(\s*gameFrame\s*\)\s*;")
CLEAR = re.compile(r"\bmemset\s*\(\s*slotPlayerGoneFrame\s*,\s*0\s*,\s*sizeof\s*\(\s*slotPlayerGoneFrame\s*\)\s*\)\s*;")
# any write: an assignment to an element, a memset or memcpy into it, or the name passed on bare
WRITE = re.compile(r"\bslotPlayerGoneFrame\s*\[[^\]]*\]\s*(?:=(?!=)|\+=|-=|\+\+|--)|"
                   r"\b(?:memset|memcpy|memmove)\s*\(\s*slotPlayerGoneFrame\b")
# the server's own gameFrame, not a client's (client.gameFrame, clients[ i ].gameFrame)
GAME_FRAME_RESET = re.compile(r"(?<![.>\w])gameFrame\s*=\s*0\s*;")
PICK = re.compile(r"\bclientNum\s*=\s*Server_PickBotSlot\s*\(([^;]*)\)\s*;")
CLIENT_NUM_SET = re.compile(r"\bclientNum\s*(?:=(?!=)|\+=|-=|\+\+|--)")


def strip_code(text):
    # comments and string contents out, line count kept
    text = COMMENTS.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    return STRINGS.sub('""', text)


def definitions(text):
    """{name: body} for each idAsyncServer::name( ... ) { ... } in the file."""
    bodies = {}
    for match in DEFINITION.finditer(text):
        rest = text[match.end():]
        brace, semicolon = rest.find("{"), rest.find(";")
        if brace < 0 or 0 <= semicolon < brace:
            continue    # a call or a declaration
        start = match.end() + brace
        depth = 0
        for i in range(start, len(text)):
            if text[i] == "{":
                depth += 1
            elif text[i] == "}":
                depth -= 1
                if depth == 0:
                    bodies.setdefault(match.group(1), text[start:i + 1])
                    break
    return bodies


def main():
    text = strip_code(SERVER.read_text(encoding="utf-8"))
    bodies = definitions(text)
    failed = []

    def check(ok, what):
        print(("ok   " if ok else "FAIL ") + what)
        if not ok:
            failed.append(what)

    drop = bodies.get("DropClient", "")
    check(MARK.search(drop) is not None,
          "DropClient sets slotPlayerGoneFrame[ clientNum ] = Server_SlotPlayerGoneFrame( gameFrame )")

    resetters = {"idAsyncServer", "Spawn", "FinishMapChange"}
    resetters.update(name for name, body in bodies.items() if GAME_FRAME_RESET.search(body))
    for name in sorted(resetters):
        what = "the constructor" if name == "idAsyncServer" else name
        check(CLEAR.search(bodies.get(name, "")) is not None, what + " clears slotPlayerGoneFrame")

    writers = sorted(name for name, body in bodies.items() if WRITE.search(body))
    check(set(writers) <= resetters | {"DropClient"},
          "only DropClient and the functions that clear it write slotPlayerGoneFrame"
          + ("" if set(writers) <= resetters | {"DropClient"} else
             " (also: " + ", ".join(sorted(set(writers) - resetters - {"DropClient"})) + ")"))

    allocate = bodies.get("AllocateClientSlotForBot", "")
    pick = PICK.search(allocate)
    arguments = [a.strip() for a in pick.group(1).split(",")] if pick else []
    check(pick is not None and "slotPlayerGoneFrame" in arguments and "gameFrame" in arguments,
          "AllocateClientSlotForBot takes clientNum from Server_PickBotSlot( ..., slotPlayerGoneFrame, ..., gameFrame, ... )")
    check(pick is not None and len(CLIENT_NUM_SET.findall(allocate)) == 1,
          "AllocateClientSlotForBot sets clientNum nowhere else")

    if failed:
        print("FAIL: %d check(s) failed: AsyncServer.cpp does not keep BotSlot.h's marker" % len(failed))
        return 1
    print("PASS: AsyncServer.cpp marks every dropped slot, clears the marks with gameFrame, "
          "and gives a bot its slot by BotSlot.h's rule")
    return 0


if __name__ == "__main__":
    sys.exit(main())
