#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""surface-bounds-sites (#478): no bounds grow by += a point, the MD5 surfaces take
R_DrawVertBounds, and a GPU-skinned surface with no entity bounds keeps none.

For a point, idBounds::operator+= moves the bounds (idlib/bv/Bounds.h in openETQW-game);
AddPoint is what adds it. A cleared box moved by any amount is still cleared, so the
CPU-skinned MD5 surfaces, the deferred MD5 meshes and the binary MD5 meshes in
src/renderer/Model.cpp had no bounds, as ground cover had before #490.

Three checks:
  1. In the engine's src/ (.cpp and .h, comments left out), every `<name>bounds += <x>;`
     adds bounds: <x> ends in a name that ends in "bounds" (any case), or in a call of
     one, such as surface->bounds or model->Bounds(). Anything else is a point or a
     vector, which moves the box.
  2. The three functions in src/renderer/Model.cpp that build those surfaces each set
     their bounds with R_DrawVertBounds (src/renderer/SurfaceBounds.h, unit-tested by
     surface-bounds): CreateDynamicSnapshot (CPU-skinned surfaces), AddDeferredMD5Surface
     (deferred meshes) and ReadMD5MeshBinary (binary meshes).
  3. In CreateDynamicSnapshot, the GPU-skinned branch (the block that sets
     hardwareSkinnedSurface = true) clears the surface's bounds when the entity's are
     cleared: `if ( entity->bounds.IsCleared() ) geometry->bounds.Clear();`. The GPU draws
     the surface posed, and the bounds its bind-pose vertices gave it at load need not
     hold the posed mesh, so with no entity bounds its extent is unknown and it is never
     culled, as before #478.

Exit 0 pass, 1 fail.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / "src" / "renderer" / "Model.cpp"
COMMENTS = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
STRINGS = re.compile(r'"(?:\\.|[^"\\\n])*"')
ADD = re.compile(r"\b(\w*bounds)\s*\+=\s*([^;]+);", re.I)
BOUNDS_OPERAND = re.compile(r"\w*bounds\s*(?:\([^()]*\))?$", re.I)
GPU_SKINNED = re.compile(r"\bgeometry->hardwareSkinnedSurface\s*=\s*true\s*;")
CLEARED_GUARD = re.compile(
    r"\bif\s*\(\s*entity->bounds\.IsCleared\s*\(\s*\)\s*\)\s*\{?\s*geometry->bounds\.Clear\s*\(\s*\)\s*;")
SITES = {
    "CreateDynamicSnapshot": "CPU-skinned MD5 surfaces",
    "AddDeferredMD5Surface": "deferred MD5 meshes",
    "ReadMD5MeshBinary": "binary MD5 meshes",
}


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


def enclosing_block(text, pos):
    """The innermost brace block around pos (from its opening brace to the matching one), or None."""
    depth = 0
    for start in range(pos - 1, -1, -1):
        if text[start] == "}":
            depth += 1
        elif text[start] == "{":
            if depth == 0:
                break
            depth -= 1
    else:
        return None
    depth = 0
    for i in range(start, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return None


def main():
    failures = []

    adds = 0
    for path in sorted(p for ext in ("*.cpp", "*.h") for p in (ROOT / "src").rglob(ext)):
        rel = path.relative_to(ROOT).as_posix()
        lines = strip_code(path.read_text(encoding="utf-8", errors="replace")).splitlines()
        for i, line in enumerate(lines):
            for match in ADD.finditer(line):
                adds += 1
                operand = match.group(2).strip()
                if BOUNDS_OPERAND.search(operand):
                    continue
                print(f"  FAIL {rel}:{i + 1}: {line.strip()}  ({operand} is not bounds: += moves the box)")
                failures.append(f"{rel}:{i + 1}")
    print(f"  {adds} `bounds +=` in src/, {adds - len(failures)} adding bounds")

    model = strip_code(MODEL.read_text(encoding="utf-8", errors="replace"))
    for name, what in SITES.items():
        body = function_body(model, name)
        if body is None:
            print(f"  FAIL src/renderer/Model.cpp: no definition of {name} ({what})")
            failures.append(name)
        elif not re.search(r"\bbounds\s*=\s*R_DrawVertBounds\s*\(", body):
            print(f"  FAIL src/renderer/Model.cpp {name}: the {what} do not take R_DrawVertBounds")
            failures.append(name)
        else:
            print(f"  ok   src/renderer/Model.cpp {name}: the {what} take R_DrawVertBounds")

    snapshot = function_body(model, "CreateDynamicSnapshot")
    gpu_skinned = GPU_SKINNED.search(snapshot) if snapshot is not None else None
    branch = enclosing_block(snapshot, gpu_skinned.start()) if gpu_skinned else None
    if branch is None:
        print("  FAIL src/renderer/Model.cpp CreateDynamicSnapshot: no GPU-skinned branch"
              " (geometry->hardwareSkinnedSurface = true)")
        failures.append("CreateDynamicSnapshot GPU-skinned branch")
    elif not CLEARED_GUARD.search(branch):
        print("  FAIL src/renderer/Model.cpp CreateDynamicSnapshot: the GPU-skinned branch keeps its"
              " bind-pose bounds when the entity's are cleared")
        failures.append("CreateDynamicSnapshot GPU-skinned guard")
    else:
        print("  ok   src/renderer/Model.cpp CreateDynamicSnapshot: a GPU-skinned surface with no"
              " entity bounds keeps none")

    if failures:
        print(f"FAIL: {len(failures)} place(s) get a surface's bounds wrong: {', '.join(failures)}")
        return 1
    print("PASS: every `bounds +=` in src/ adds bounds, the MD5 surfaces take R_DrawVertBounds,"
          " and a GPU-skinned surface with no entity bounds keeps none")
    return 0


if __name__ == "__main__":
    sys.exit(main())
