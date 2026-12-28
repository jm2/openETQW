#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The lit Vulkan interaction's shaders fit a 160-byte push-constant range again (#535).

Since #510 (PR #531) interaction.vert and skinned_interaction.vert declare the bump
and specular maps' texture matrices after the 40-float light block: 224 bytes of push
constants. A device with 160-223 bytes, lit before, then got none of the lit
pipelines (light interaction, ambient cube, fog, sun terrain scale, GPU-skinned
lighting). CreateInteractionPipeline now compiles every shader of those pipelines
through CompileVulkanInteractionShader, which puts
"#define OPENETQW_INTERACTION_PER_MAP_MATRICES 1" (224 bytes and more) or "... 0"
(160-223 bytes) after the #version line (src/renderer/VulkanInteractionVariant.h);
with 0 the bump and specular maps take the diffuse map's coordinates, as before #510.

No engine, GPU or retail data. Checked:
  * the lit shaders are the ones CreateInteractionPipeline names (the albedo pass's
    material.vert/.frag aside), among them interaction.vert, skinned_interaction.vert,
    interaction.frag and ambient_cube.frag, and it compiles each of them through
    CompileVulkanInteractionShader;
  * every shader under base/vkprogs that names InteractionPushConstants, a bump or
    specular matrix row, fragmentBumpSpecularTexCoord or the define is one of them;
  * with the define put in as the engine puts it, each lit shader's push-constant
    block, laid out by std430 (GLSL's push_constant layout), fits the variant's range:
    160 bytes with 0, 224 with 1, and the vertex shaders declare exactly that;
  * the two variants' blocks agree on their first 160 bytes (names, types, offsets),
    so the CPU's floats 0-39 mean the same in both;
  * with 0 no shader reads a bump or specular matrix row, and a vertex shader that
    declares fragmentBumpSpecularTexCoord (which interaction.frag and ambient_cube.frag
    read) still writes it.
With --compile, each lit shader is compiled in each variant by glslangValidator (the
tool the engine's runtime compiler runs, r_vkShaderCompiler) and the push-constant
struct in its SPIR-V must have the size worked out above; without glslangValidator on
PATH that run exits 77 (skip).

Exit status: 0 pass, 1 fail, 77 skip (--compile without glslangValidator).
"""

from __future__ import annotations

import argparse
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import private_dirs  # noqa: E402

VKPROGS = ROOT / "base" / "vkprogs"
BACKEND = ROOT / "src" / "renderer" / "VulkanBackend.cpp"
DEFINE = "OPENETQW_INTERACTION_PER_MAP_MATRICES"
# the variant's define value and the push-constant range it is compiled for
VARIANTS = ((1, 224), (0, 160))
LIGHT_BLOCK_BYTES = 160
ALBEDO_SHADERS = {"vkprogs/world/material.vert", "vkprogs/world/material.frag"}
REQUIRED_LIT = {"vkprogs/world/interaction.vert", "vkprogs/world/skinned_interaction.vert",
                "vkprogs/world/interaction.frag", "vkprogs/world/ambient_cube.frag"}
MARKERS = re.compile(r"InteractionPushConstants|bumpMatrix[ST]|specularMatrix[ST]|"
                     r"fragmentBumpSpecularTexCoord|" + DEFINE)
SPIRV_TARGET_ENV = "vulkan1.3"	# RuntimeSpirvCompiler.cpp

failures: list[str] = []


def fail(message: str) -> None:
    failures.append(message)
    print(f"FAIL: {message}")


class LayoutError(Exception):
    pass


def lit_shaders() -> list[str]:
    """The vkprogs CreateInteractionPipeline compiles, the albedo pass's aside; each must
    go through CompileVulkanInteractionShader."""
    source = BACKEND.read_text(encoding="utf-8")
    start = source.find("bool CreateInteractionPipeline( sdVulkanBackendState& state ) {")
    if start < 0:
        fail("VulkanBackend.cpp has no CreateInteractionPipeline")
        return []
    end = source.find("\n}\n", start)
    body = source[start:end]
    names = []
    for name in re.findall(r'"(vkprogs/[^"]+)"', body):
        if name in ALBEDO_SHADERS or name in names:
            continue
        names.append(name)
        if not re.search(r'CompileVulkanInteractionShader\(\s*state\s*,\s*"' + re.escape(name) + '"', body):
            fail(f"CreateInteractionPipeline compiles {name} without the variant's define "
                 "(not through CompileVulkanInteractionShader)")
    for name in sorted(REQUIRED_LIT - set(names)):
        fail(f"CreateInteractionPipeline no longer names {name}")
    return names


def with_define(text: str, value: int) -> str:
    """VulkanShaderSourceWithDefines: the define after the #version line, then a #line
    directive for the line that follows it."""
    lines = text.split("\n")
    for index, line in enumerate(lines):
        if re.match(r"\s*#\s*version\b", line):
            head = "\n".join(lines[:index + 1]) + "\n"
            tail = "\n".join(lines[index + 1:])
            return f"{head}#define {DEFINE} {value}\n#line {index + 2}\n{tail}"
    return f"#define {DEFINE} {value}\n#line 1\n{text}"


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def preprocess(text: str) -> str:
    """The lines the GLSL preprocessor keeps, for the directives these shaders use:
    #define NAME [value], #ifdef, #ifndef, #if NAME-or-number, #else, #endif. Anything
    else is an error, so a shader that outgrows this fails here rather than being
    misread."""
    defines: dict[str, str] = {}
    active: list[bool] = []
    kept: list[str] = []

    def value_of(token: str) -> int:
        token = defines.get(token, token)
        if re.fullmatch(r"\d+", token):
            return int(token)
        if re.fullmatch(r"[A-Za-z_]\w*", token):
            return 0	# an undefined name is 0
        raise LayoutError(f"#if expression {token!r} is beyond this test's preprocessor")

    for line in strip_comments(text).split("\n"):
        directive = re.match(r"\s*#\s*(\w+)\s*(.*?)\s*$", line)
        on = all(active)
        if not directive:
            if on:
                kept.append(line)
            continue
        name, argument = directive.group(1), directive.group(2)
        if name in ("version", "extension", "line"):
            continue
        if name == "define":
            if on:
                parts = argument.split(None, 1)
                defines[parts[0]] = parts[1] if len(parts) > 1 else "1"
        elif name == "ifdef":
            active.append(argument in defines)
        elif name == "ifndef":
            active.append(argument not in defines)
        elif name == "if":
            active.append(value_of(argument) != 0)
        elif name == "else":
            if not active:
                raise LayoutError("#else without #if")
            active[-1] = not active[-1]
        elif name == "endif":
            if not active:
                raise LayoutError("#endif without #if")
            active.pop()
        else:
            raise LayoutError(f"#{name} is beyond this test's preprocessor")
    if active:
        raise LayoutError("#if without #endif")
    return "\n".join(kept)


# std430 sizes and alignments of the types push blocks here use
SCALAR = {"float": 4, "int": 4, "uint": 4, "bool": 4}
VECTOR = re.compile(r"([iub]?)vec([234])")


def size_align(type_name: str) -> tuple[int, int]:
    if type_name in SCALAR:
        return 4, 4
    vector = VECTOR.fullmatch(type_name)
    if vector:
        count = int(vector.group(2))
        return 4 * count, 8 if count == 2 else 16
    matrix = re.fullmatch(r"mat([234])", type_name)
    if matrix:
        columns = int(matrix.group(1))
        return 16 * columns, 16
    raise LayoutError(f"type {type_name!r} is beyond this test's layout rules")


def push_block(text: str) -> list[tuple[str, str, int, int]] | None:
    """(type, name, offset, size) of each member of the push_constant block, or None."""
    block = re.search(r"layout\s*\(\s*push_constant\s*\)\s*uniform\s+\w+\s*\{(.*?)\}", text, re.S)
    if not block:
        return None
    members = []
    offset = 0
    for declaration in block.group(1).split(";"):
        declaration = declaration.strip()
        if not declaration:
            continue
        match = re.fullmatch(r"(\w+)\s+(\w+(?:\s*,\s*\w+)*)", declaration)
        if not match:
            raise LayoutError(f"member {declaration!r} is beyond this test's layout rules")
        size, align = size_align(match.group(1))
        for name in re.split(r"\s*,\s*", match.group(2)):
            offset = (offset + align - 1) // align * align
            members.append((match.group(1), name, offset, size))
            offset += size
    return members


def block_bytes(members: list[tuple[str, str, int, int]]) -> int:
    return max((offset + size for _, _, offset, size in members), default=0)


def check_layouts(names: list[str]) -> dict[tuple[str, int], int]:
    """The push block's size for each lit shader and variant."""
    sizes: dict[tuple[str, int], int] = {}
    for name in names:
        path = ROOT / "base" / name
        if not path.is_file():
            fail(f"{name} does not exist")
            continue
        source = path.read_text(encoding="utf-8")
        vertex = name.endswith(".vert")
        blocks = {}
        for value, limit in VARIANTS:
            try:
                text = preprocess(with_define(source, value))
                members = push_block(text)
            except LayoutError as error:
                fail(f"{name}, {DEFINE} {value}: {error}")
                continue
            if members is None:
                continue
            blocks[value] = members
            size = block_bytes(members)
            sizes[(name, value)] = size
            print(f"{name}, {DEFINE} {value}: a {size}-byte push block (the range holds {limit})")
            if size > limit:
                fail(f"{name}, {DEFINE} {value}: its push block is {size} bytes, more than the {limit} "
                     "the variant's pipeline layout holds")
            elif vertex and "InteractionPushConstants" in text and size != limit:
                fail(f"{name}, {DEFINE} {value}: its push block is {size} bytes, not the {limit} "
                     "the interaction draw pushes")
            if value == 0:
                rows = re.findall(r"pc\s*\.\s*((?:bump|specular)Matrix[ST])", text)
                if rows:
                    fail(f"{name}, {DEFINE} 0: reads {', '.join(sorted(set(rows)))}, which the "
                         "160-byte block does not hold")
            if re.search(r"\bout\s+vec4\s+fragmentBumpSpecularTexCoord\b", text) and \
                    not re.search(r"\bfragmentBumpSpecularTexCoord\s*=", text):
                fail(f"{name}, {DEFINE} {value}: declares fragmentBumpSpecularTexCoord but never writes it")
        if 0 in blocks and 1 in blocks:
            first = [member for member in blocks[0] if member[2] < LIGHT_BLOCK_BYTES]
            per_map = [member for member in blocks[1] if member[2] < LIGHT_BLOCK_BYTES]
            if first != per_map:
                fail(f"{name}: the two variants' blocks differ in their first {LIGHT_BLOCK_BYTES} bytes:\n"
                     f"  0: {first}\n  1: {per_map}")
    return sizes


def check_coverage(names: list[str]) -> None:
    for path in sorted(VKPROGS.rglob("*")):
        if not path.is_file() or path.suffix not in (".vert", ".frag", ".comp", ".glsl", ".inc"):
            continue
        name = path.relative_to(ROOT / "base").as_posix()
        if name in names:
            continue
        if MARKERS.search(path.read_text(encoding="utf-8", errors="replace")):
            fail(f"{name} uses the lit interaction's push block or varyings but is not one of "
                 "CreateInteractionPipeline's lit shaders, so no variant covers it")


def spirv_push_bytes(words: list[int]) -> int | None:
    """The size of the PushConstant variable's struct in a SPIR-V module."""
    types: dict[int, tuple] = {}
    offsets: dict[tuple[int, int], int] = {}
    strides: dict[tuple[int, int], int] = {}
    variable_type = None
    index = 5
    while index < len(words):
        count, opcode = words[index] >> 16, words[index] & 0xFFFF
        operands = words[index + 1:index + count]
        if opcode == 72 and operands[2] == 35:		# OpMemberDecorate Offset
            offsets[(operands[0], operands[1])] = operands[3]
        elif opcode == 72 and operands[2] == 7:		# OpMemberDecorate MatrixStride
            strides[(operands[0], operands[1])] = operands[3]
        elif opcode in (21, 22):					# OpTypeInt, OpTypeFloat
            types[operands[0]] = ("scalar", operands[1] // 8)
        elif opcode == 20:							# OpTypeBool
            types[operands[0]] = ("scalar", 4)
        elif opcode == 23:							# OpTypeVector
            types[operands[0]] = ("vector", operands[1], operands[2])
        elif opcode == 24:							# OpTypeMatrix
            types[operands[0]] = ("matrix", operands[1], operands[2])
        elif opcode == 30:							# OpTypeStruct
            types[operands[0]] = ("struct", tuple(operands[1:]))
        elif opcode == 32:							# OpTypePointer
            types[operands[0]] = ("pointer", operands[1], operands[2])
        elif opcode == 59 and operands[2] == 9:		# OpVariable, PushConstant
            variable_type = operands[0]
        index += max(count, 1)
    if variable_type is None:
        return None

    def size_of(type_id: int, struct_id: int = 0, member: int = 0) -> int:
        kind = types[type_id]
        if kind[0] == "scalar":
            return kind[1]
        if kind[0] == "vector":
            return size_of(kind[1]) * kind[2]
        if kind[0] == "matrix":
            stride = strides.get((struct_id, member), 16)
            return stride * (kind[2] - 1) + size_of(kind[1])
        if kind[0] == "struct":
            return max(offsets[(type_id, i)] + size_of(member_type, type_id, i)
                       for i, member_type in enumerate(kind[1]))
        raise LayoutError(f"SPIR-V type {kind} is beyond this test's layout rules")

    pointer = types[variable_type]
    return size_of(pointer[2])


def check_compiled(names: list[str], sizes: dict[tuple[str, int], int], compiler: str) -> None:
    with private_dirs.PrivateTempDir(prefix="openetqw-push-layout-") as tmp:
        for name in names:
            source = (ROOT / "base" / name).read_text(encoding="utf-8")
            stage = Path(name).suffix[1:]
            for value, _ in VARIANTS:
                shader = Path(tmp) / f"variant{value}.{stage}"
                output = Path(tmp) / f"variant{value}.{stage}.spv"
                shader.write_text(with_define(source, value), encoding="utf-8")
                result = subprocess.run([compiler, "-V", "--target-env", SPIRV_TARGET_ENV, "-S", stage,
                                         "-e", "main", "-o", str(output), str(shader)],
                                        capture_output=True, text=True)
                if result.returncode != 0:
                    fail(f"{name}, {DEFINE} {value}: glslangValidator failed:\n{result.stdout}{result.stderr}")
                    continue
                data = output.read_bytes()
                words = list(struct.unpack(f"<{len(data) // 4}I", data))
                compiled = spirv_push_bytes(words)
                expected = sizes.get((name, value))
                print(f"{name}, {DEFINE} {value}: compiled, a {compiled}-byte push block in the SPIR-V")
                if compiled != expected:
                    fail(f"{name}, {DEFINE} {value}: the SPIR-V's push block is {compiled} bytes, "
                         f"the layout worked out from the source {expected}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--compile", action="store_true",
                        help="also compile each variant with glslangValidator (exit 77 without it)")
    args = parser.parse_args()
    compiler = None
    if args.compile:
        compiler = shutil.which("glslangValidator")
        if compiler is None:
            print("SKIP: glslangValidator is not on PATH")
            return 77

    names = lit_shaders()
    print(f"lit shaders: {', '.join(names)}")
    check_coverage(names)
    sizes = check_layouts(names)
    if compiler is not None:
        check_compiled(names, sizes, compiler)

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: every lit interaction shader fits 160 bytes of push constants with "
          f"{DEFINE} 0 and 224 with 1, and the two agree on the light block")
    return 0


if __name__ == "__main__":
    sys.exit(main())
