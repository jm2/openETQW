#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""surface-bounds-sites (#478): no bounds grow by += a point, and the MD5 surfaces take
their bounds from src/renderer/SurfaceBounds.h.

For a point, idBounds::operator+= moves the bounds (idlib/bv/Bounds.h in openETQW-game);
AddPoint is what adds it. A cleared box moved by any amount is still cleared, so the
CPU-skinned MD5 surfaces, the deferred MD5 meshes and the binary MD5 meshes in
src/renderer/Model.cpp had no bounds, as ground cover had before #490. What bounds each
takes is unit-tested in surface-bounds; this checks that Model.cpp uses those helpers.

Two checks, on the code with comments and string contents left out:
  1. In the engine's src/ (.cpp and .h), every `<name> += <x>;` whose name is `bounds` or
     ends in `Bounds` adds bounds: <x> is `bounds` or ends in `Bounds`, or is a call of
     one, such as surface->bounds or model->Bounds(). Anything else is a point or a
     vector, which moves the box. A number added (`+= 2`) and a name that starts with
     `num` (a count, as numVerts is) are not bounds and are left out.
  2. Each of the three functions in Model.cpp that builds those surfaces' bounds sets
     them last with its helper, over the surface's own vertices:
       CreateDynamicSnapshot   geometry->bounds = R_DynamicSurfaceBounds( ..., geometry->verts, ... )
       AddDeferredMD5Surface   triangles->bounds = R_DrawVertBounds( triangles->verts, ... )
       ReadMD5MeshBinary       triangles->bounds = R_DrawVertBounds( triangles->verts, ... )
     "Last" means no later statement in the function assigns, clears, grows or moves
     that surface's bounds.

Exit 0 pass, 1 fail.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / "src" / "renderer" / "Model.cpp"
COMMENTS = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
STRINGS = re.compile(r'"(?:\\.|[^"\\\n])*"')
ADD = re.compile(r"\b(bounds|\w*Bounds)\s*\+=\s*([^;]+);")
BOUNDS_OPERAND = re.compile(r"\b(?:bounds|\w*Bounds)\s*(?:\([^()]*\))?$")
NUMBER = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?[fFuUlL]*$")
# what sets the bounds of a surface reached as <name>->bounds
BOUNDS_WRITE = re.compile(r"\b(\w+)->bounds\s*(?:=(?!=)|\+=|\.\s*(?:Clear|Zero|AddPoint|AddPointExpanded|"
                          r"AddBounds|ExpandSelf|TranslateSelf|RotateSelf|IntersectSelf)\s*\()")
SITES = (
    # function, helper, surface variable, what it builds
    ("CreateDynamicSnapshot", "R_DynamicSurfaceBounds", "geometry", "animated models' snapshot surfaces"),
    ("AddDeferredMD5Surface", "R_DrawVertBounds", "triangles", "deferred MD5 meshes"),
    ("ReadMD5MeshBinary", "R_DrawVertBounds", "triangles", "binary MD5 meshes"),
)


def strip_code(text):
    # comments and string contents out, line count kept, so line numbers still match
    text = COMMENTS.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    return STRINGS.sub('""', text)


def function_body(text, name):
    """The body of the definition of name (from its opening brace to the matching one), or None."""
    for match in re.finditer(r"\b" + re.escape(name) + r"\s*\(", text):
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
                    return text[start:i + 1]
        return None
    return None


def statement_at(text, pos):
    """The statement that starts at pos, up to and including its semicolon."""
    end = text.find(";", pos)
    return text[pos:end + 1] if end >= 0 else text[pos:]


def main():
    failures = []

    adds = skipped = 0
    for path in sorted(p for ext in ("*.cpp", "*.h") for p in (ROOT / "src").rglob(ext)):
        rel = path.relative_to(ROOT).as_posix()
        lines = strip_code(path.read_text(encoding="utf-8", errors="replace")).splitlines()
        for i, line in enumerate(lines):
            for match in ADD.finditer(line):
                name, operand = match.group(1), match.group(2).strip()
                if name.startswith("num") or NUMBER.match(operand):
                    skipped += 1
                    continue
                adds += 1
                if BOUNDS_OPERAND.search(operand):
                    continue
                print(f"  FAIL {rel}:{i + 1}: {line.strip()}  ({operand} is not bounds: += moves the box)")
                failures.append(f"{rel}:{i + 1}")
    print(f"  {adds} `bounds +=` in src/, {adds - len(failures)} adding bounds"
          f" ({skipped} adding a number or to a count left out)")

    model = strip_code(MODEL.read_text(encoding="utf-8", errors="replace"))
    for function, helper, surface, what in SITES:
        body = function_body(model, function)
        if body is None:
            print(f"  FAIL src/renderer/Model.cpp: no definition of {function} ({what})")
            failures.append(function)
            continue
        writes = [m for m in BOUNDS_WRITE.finditer(body) if m.group(1) == surface]
        last = statement_at(body, writes[-1].start()) if writes else ""
        call = re.match(r"\s*" + surface + r"->bounds\s*=\s*" + helper + r"\s*\((.*)\)\s*;$", last, re.S)
        if call is None:
            print(f"  FAIL src/renderer/Model.cpp {function}: the {what} do not take {helper} last"
                  f" (last write: {' '.join(last.split()) or 'none'})")
            failures.append(function)
        elif not re.search(r"\b" + surface + r"->verts\b", call.group(1)):
            print(f"  FAIL src/renderer/Model.cpp {function}: {helper} is not given {surface}->verts")
            failures.append(function)
        else:
            print(f"  ok   src/renderer/Model.cpp {function}: the {what} take {helper}")

    if failures:
        print(f"FAIL: {len(failures)} place(s) get a surface's bounds wrong: {', '.join(failures)}")
        return 1
    print("PASS: every `bounds +=` in src/ adds bounds, and the MD5 surfaces take their bounds from SurfaceBounds.h")
    return 0


if __name__ == "__main__":
    sys.exit(main())
