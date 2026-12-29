#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""rt-multiview-isolation (#542): each ray-traced view in a frame owns its own
instance buffer, scratch buffer, TLAS, and descriptor set.

Before #542, sdRayTracingFrame held one instance buffer, one scratch buffer, one
TLAS, and one descriptor set shared by up to MAX_RAY_TRACING_VIEWS views recorded
into the same frame command buffer. Recording a second view in the same frame
(such as a GUI render world with a 3D model drawn over the map) overwrote the
host-mapped instance buffer before submit, updated the bound descriptor set in
flight (invalid Vulkan without UPDATE_AFTER_BIND), and failed to grow buffers
for a larger later view.

This asset-free source check verifies draw_raytracing.cpp isolates those
per-view resources across sdRayTracingViewSlot[MAX_RAY_TRACING_VIEWS].

Usage: test_rt_multiview_isolation.py [--root DIR]
Exit status: 0 pass, 1 fail.
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# Match C/C++ comments and string/char literals in one left-to-right pass so
# braces or comment tokens inside string literals never skew block parsing.
TOKEN_RE = re.compile(
    r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
    re.S,
)


def strip_comments_and_strings(text: str) -> str:
    def repl(m: re.Match[str]) -> str:
        tok = m.group(0)
        if tok.startswith(("/",)):
            return "\n" * tok.count("\n")
        return '""' if tok.startswith('"') else "''"

    return TOKEN_RE.sub(repl, text)


def matching_block(text: str, start: int) -> str | None:
    depth = 0
    for i in range(start, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return None


def struct_body(text: str, name: str) -> str | None:
    m = re.search(r"\bstruct\s+" + re.escape(name) + r"\s*\{", text)
    return matching_block(text, m.end() - 1) if m else None


def func_body(text: str, name: str) -> str | None:
    for m in re.finditer(r"\b" + re.escape(name) + r"\s*\(", text):
        depth = 0
        pos = m.end() - 1
        end = -1
        for i in range(pos, len(text)):
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        if end < 0:
            continue
        after = re.match(r"\s*(?:const\s*)?\{", text[end:])
        if after:
            brace = end + after.end() - 1
            return matching_block(text, brace)
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--root", type=Path, default=ROOT)
    args = ap.parse_args()

    src = args.root / "src" / "renderer" / "draw_raytracing.cpp"
    if not src.is_file():
        print(f"FAIL: missing {src}")
        return 1
    code = strip_comments_and_strings(src.read_text(encoding="utf-8", errors="replace"))

    failures: list[str] = []

    def expect(ok: bool, what: str) -> None:
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        if not ok:
            failures.append(what)

    slot = struct_body(code, "sdRayTracingViewSlot") or ""
    frame = struct_body(code, "sdRayTracingFrame") or ""
    expect(bool(slot) and all(re.search(p, slot) for p in (
        r"\bsdRayTracingBuffer\s+instances\s*;",
        r"\bsdRayTracingBuffer\s+scratch\s*;",
        r"\bsdRayTracingAccelerationStructure\s+tlas\s*;",
        r"\bVkDescriptorSet\s+descriptorSet\s*;",
    )), "sdRayTracingViewSlot holds per-view instances, scratch, tlas and descriptorSet")

    expect(bool(frame) and re.search(r"\bsdRayTracingViewSlot\s+views\s*\[\s*MAX_RAY_TRACING_VIEWS\s*\]\s*;", frame) is not None
           and not re.search(r"\b(?:instances|scratch|tlas|descriptorSet)\s*;", frame),
           "sdRayTracingFrame stores views[MAX_RAY_TRACING_VIEWS] with no frame-shared TLAS/instances/descriptorSet")

    descs = func_body(code, "CreateRayTracingDescriptors") or ""
    expect(all(re.search(p, descs) for p in (
        r"\btotalDescriptorSets\s*=\s*state\s*\.\s*frameCount\s*\*\s*MAX_RAY_TRACING_VIEWS\s*;",
        r"poolSizes\s*\[\s*0\s*\]\s*\.\s*descriptorCount\s*=\s*totalDescriptorSets\s*;",
        r"poolSizes\s*\[\s*1\s*\]\s*\.\s*descriptorCount\s*=\s*totalDescriptorSets\s*;",
        r"poolSizes\s*\[\s*2\s*\]\s*\.\s*descriptorCount\s*=\s*totalDescriptorSets\s*\*\s*2\s*;",
        r"poolSizes\s*\[\s*3\s*\]\s*\.\s*descriptorCount\s*=\s*totalDescriptorSets\s*;",
        r"poolInfo\s*\.\s*maxSets\s*=\s*totalDescriptorSets\s*;",
        r"allocateInfo\s*\.\s*descriptorSetCount\s*=\s*totalDescriptorSets\s*;",
        r"\.views\s*\[\s*\w+\s*\]\s*\.\s*descriptorSet\s*=",
    )), "CreateRayTracingDescriptors sizes pool and allocates frameCount * MAX_RAY_TRACING_VIEWS descriptor sets")

    destroy = func_body(code, "DestroyRayTracingState") or ""
    expect(re.search(r"MAX_RAY_TRACING_VIEWS", destroy) is not None
           and all(re.search(p, destroy) for p in (
               r"DestroyAccelerationStructure\s*\([^;]*\.views\s*\[[^]]+\]\s*\.\s*tlas",
               r"DestroyBuffer\s*\([^;]*\.views\s*\[[^]]+\]\s*\.\s*instances",
               r"DestroyBuffer\s*\([^;]*\.views\s*\[[^]]+\]\s*\.\s*scratch",
           )),
           "DestroyRayTracingState destroys every view slot's tlas, instances and scratch")

    build = func_body(code, "BuildAccelerationStructures") or ""
    expect(all(re.search(p, build) for p in (
        r"EnsureBuffer\s*\(\s*state\s*,\s*viewSlot\s*\.\s*instances\b",
        r"viewSlot\s*\.\s*instances\s*\.\s*mapped\b",
        r"BufferAddress\s*\(\s*state\s*,\s*viewSlot\s*\.\s*instances\s*\.\s*buffer\s*\)",
        r"EnsureAccelerationStructure\s*\(\s*state\s*,\s*viewSlot\s*\.\s*tlas\b",
        r"EnsureBuffer\s*\(\s*state\s*,\s*viewSlot\s*\.\s*scratch\b",
        r"BufferAddress\s*\(\s*state\s*,\s*viewSlot\s*\.\s*scratch\s*\.\s*buffer\s*\)",
        r"tlasBuild\s*\.\s*dstAccelerationStructure\s*=\s*viewSlot\s*\.\s*tlas\s*\.\s*handle\s*;",
    )) and not re.search(r"\bframe\s*\.\s*(?:instances|tlas|scratch)\b", build)
           and not re.search(r"!\s*frame\s*\.\s*usedAccelerationStructures\b", build),
           "BuildAccelerationStructures uses per-view viewSlot instances, tlas and scratch with unrestricted growth")

    update = func_body(code, "UpdateRayTracingDescriptors") or ""
    expect(re.search(r"pAccelerationStructures\s*=\s*&\s*viewSlot\s*\.\s*tlas\s*\.\s*handle\s*;", update) is not None
           and re.search(r"dstSet\s*=\s*viewSlot\s*\.\s*descriptorSet\s*;", update) is not None
           and not re.search(r"\bframe\s*\.\s*(?:tlas|descriptorSet)\b", update),
           "UpdateRayTracingDescriptors writes viewSlot.tlas into viewSlot.descriptorSet")

    draw = func_body(code, "R_RayTracingDrawView") or ""
    expect(all(re.search(p, draw) for p in (
        r"frame\s*\.\s*viewCount\s*>=\s*MAX_RAY_TRACING_VIEWS",
        r"\bviewIndex\s*=\s*frame\s*\.\s*viewCount\s*;",
        r"\bviewSlot\s*=\s*frame\s*\.\s*views\s*\[\s*viewIndex\s*\]\s*;",
        r"BuildAccelerationStructures\s*\(\s*state\s*,\s*frame\s*,\s*viewSlot\b",
        r"UpdateRayTracingDescriptors\s*\(\s*state\s*,\s*frame\s*,\s*viewSlot\b",
        r"&\s*viewSlot\s*\.\s*descriptorSet\b",
        r"frame\s*\.\s*viewCount\s*\+\+\s*;",
    )) and not re.search(r"&\s*frame\s*\.\s*descriptorSet\b", draw),
           "R_RayTracingDrawView indexes frame.views[frame.viewCount], uses viewSlot throughout, and advances viewCount")

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: ray-tracing views in a frame isolate their instances, scratch, TLAS and descriptor set")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
