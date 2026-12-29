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

No engine, GPU or retail data. Checked, on src/renderer/VulkanBackend.cpp with its
comments left out:
  * the lit shaders are the ones CreateInteractionPipeline names (the albedo pass's
    material.vert/.frag aside), among them interaction.vert, skinned_interaction.vert,
    interaction.frag and ambient_cube.frag, and it compiles each of them through
    CompileVulkanInteractionShader;
  * nowhere under src/ is a lit shader named outside a CompileVulkanInteractionShader
    call, unless the define changes nothing in it (light_ambient.frag also draws the
    sky triangle's flat ambient, compiled plainly);
  * CompileVulkanInteractionShader compiles with
    VulkanInteractionShaderDefine( state.interactionVariant );
  * state.pushConstantFloats is set once, from VulkanPushConstantFloats(
    state.maxPushConstantsSize, r_vkMaxPushConstantBytes ), in CreateGuiResources, and
    after it, from that one value, state.interactionVariant ( VulkanInteractionVariant )
    and the shared range ( pushRange.size ); every other pushRange.size is that value
    too, and nothing else sets either (the state's constructor defaults aside);
  * every CmdPushConstants in DrawVulkanLightInteraction pushes sizeof( float ) times
    the one variable set to litInteraction ? VulkanInteractionPushFloats(
    state.interactionVariant ) : VULKAN_BASE_PUSH_FLOATS.
And on the shaders:
  * every shader under base/vkprogs that names InteractionPushConstants, a bump or
    specular matrix row, fragmentBumpSpecularTexCoord or the define is a lit shader;
  * every lit shader declares a push-constant block (any layout qualifiers);
  * with each variant's define put in, each lit shader's block, laid out by std430
    (GLSL's push_constant layout), fits the variant's range: 160 bytes with 0, 224
    with 1, and the vertex shaders declare exactly that;
  * the two variants' blocks agree on their first 160 bytes (names, types, offsets),
    so the CPU's floats 0-39 mean the same in both;
  * with 0 no shader reads a bump or specular matrix row, and a vertex shader that
    declares fragmentBumpSpecularTexCoord (which interaction.frag and ambient_cube.frag
    read) still writes it.
The define is put in by the engine's own VulkanShaderSourceWithDefines when
--define-tool names the vulkan-interaction-variant test binary (meson passes it: its
--print-defined prints a shader as CreateInteractionPipeline compiles it), and this
script's copy of it must then give the same text. Run on its own, without
--define-tool, it uses its copy and says so.
With --compile, each lit shader is compiled in each variant by glslangValidator (the
tool the engine's runtime compiler runs, r_vkShaderCompiler) and the push-constant
struct in its SPIR-V must have the size worked out above; without glslangValidator on
PATH that run exits 77 (skip).

What it cannot check: that a Vulkan driver creates the pipelines, that a push stays
inside a layout at run time, or what is drawn; those need a GPU (#529).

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

SRC = ROOT / "src"
VKPROGS = ROOT / "base" / "vkprogs"
BACKEND = SRC / "renderer" / "VulkanBackend.cpp"
DEFINE = "OPENETQW_INTERACTION_PER_MAP_MATRICES"
# the variant's define value and the push-constant range it is compiled for
VARIANTS = ((1, 224), (0, 160))
LIGHT_BLOCK_BYTES = 160
ALBEDO_SHADERS = {"vkprogs/world/material.vert", "vkprogs/world/material.frag"}
REQUIRED_LIT = {"vkprogs/world/interaction.vert", "vkprogs/world/skinned_interaction.vert",
                "vkprogs/world/interaction.frag", "vkprogs/world/ambient_cube.frag"}
MARKERS = re.compile(r"InteractionPushConstants|bumpMatrix[ST]|specularMatrix[ST]|"
                     r"fragmentBumpSpecularTexCoord|" + DEFINE)
PUSH_BLOCK = re.compile(r"layout\s*\([^)]*\bpush_constant\b[^)]*\)\s*uniform\s+\w+\s*\{(.*?)\}", re.S)
SPIRV_TARGET_ENV = "vulkan1.3"	# RuntimeSpirvCompiler.cpp

failures: list[str] = []


def fail(message: str) -> None:
    failures.append(message)
    print(f"FAIL: {message}")


class LayoutError(Exception):
    pass


# --- VulkanBackend.cpp ------------------------------------------------------------

CPP_TOKENS = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*', re.S)


def strip_cpp_comments(text: str) -> str:
    """Comments out (their lines kept), string and character literals kept."""
    return CPP_TOKENS.sub(lambda m: m.group(0) if m.group(0)[0] in "\"'" else "\n" * m.group(0).count("\n"), text)


def blank_literals(text: str) -> str:
    """The same text with the inside of each literal blanked, so braces and parentheses
    in strings do not count."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',
                  lambda m: m.group(0)[0] + " " * (len(m.group(0)) - 2) + m.group(0)[-1], text)


def matching(plain: str, start: int) -> int:
    """The index just past the bracket that closes the one at start."""
    depth = 0
    for index in range(start, len(plain)):
        if plain[index] in "([{":
            depth += 1
        elif plain[index] in ")]}":
            depth -= 1
            if depth == 0:
                return index + 1
    return len(plain)


def function_body(code: str, name: str) -> str | None:
    """The body of the definition of name: its parameter list followed by a brace (a
    call or a declaration is not), from that brace to the matching one."""
    plain = blank_literals(code)
    for match in re.finditer(r"\b" + re.escape(name) + r"\s*\(", plain):
        after = matching(plain, match.end() - 1)
        brace = re.compile(r"\s*(?:const\s*)?\{").match(plain, after)
        if brace:
            start = brace.end() - 1
            return code[start:matching(plain, start)]
    return None


def calls(code: str, name: str) -> list[list[str]]:
    """The arguments of each call of name in code, split at its top-level commas."""
    plain = blank_literals(code)
    found = []
    for match in re.finditer(r"\b" + re.escape(name) + r"\s*\(", plain):
        depth, start, arguments = 1, match.end(), []
        index = start
        while index < len(plain) and depth > 0:
            char = plain[index]
            if char in "([{":
                depth += 1
            elif char in ")]}":
                depth -= 1
            elif char == "," and depth == 1:
                arguments.append(code[start:index])
                start = index + 1
            index += 1
        arguments.append(code[start:index - 1])
        found.append([argument.strip() for argument in arguments])
    return found


def squeeze(expression: str) -> str:
    return re.sub(r"\s+", "", expression)


def assignments(code: str, member: str) -> list[tuple[str, str]]:
    """(what it is reached through, the value) of each `<...>member = value;`."""
    found = []
    for match in re.finditer(r"([\w.>\-]*?)\b" + re.escape(member) + r"\s*=(?!=)\s*([^;]*);", code):
        found.append((squeeze(match.group(1)), squeeze(match.group(2))))
    return found


def lit_shaders(code: str) -> list[str]:
    """The vkprogs CreateInteractionPipeline compiles, the albedo pass's aside; each must
    go through CompileVulkanInteractionShader."""
    body = function_body(code, "CreateInteractionPipeline")
    if body is None:
        fail("VulkanBackend.cpp has no CreateInteractionPipeline")
        return []
    names = []
    for name in re.findall(r'"(vkprogs/[^"]+)"', body):
        if name in ALBEDO_SHADERS or name in names:
            continue
        names.append(name)
        if not any(len(arguments) > 1 and arguments[1] == f'"{name}"'
                   for arguments in calls(body, "CompileVulkanInteractionShader")):
            fail(f"CreateInteractionPipeline compiles {name} without the variant's define "
                 "(not through CompileVulkanInteractionShader)")
    for name in sorted(REQUIRED_LIT - set(names)):
        fail(f"CreateInteractionPipeline no longer names {name}")
    return names


def check_backend_wiring(code: str) -> None:
    """The variant reaches the compiler, the range and the pushes (VulkanBackend.cpp)."""
    compile_body = function_body(code, "CompileVulkanInteractionShader")
    if compile_body is None:
        fail("VulkanBackend.cpp has no CompileVulkanInteractionShader")
    else:
        sources = calls(compile_body, "CompileVulkanShaderSource")
        if not sources or any(squeeze(arguments[-1]) != "VulkanInteractionShaderDefine(state.interactionVariant)"
                              for arguments in sources):
            fail("CompileVulkanInteractionShader does not compile with VulkanInteractionShaderDefine( "
                 f"state.interactionVariant ): {[arguments[-1] for arguments in sources]}")

    gui = function_body(code, "CreateGuiResources")
    floats = assignments(code, "pushConstantFloats")
    expected_floats = ("state.", "VulkanPushConstantFloats(state.maxPushConstantsSize,r_vkMaxPushConstantBytes.GetInteger())")
    for assignment in floats:
        if assignment not in (expected_floats, ("", "VULKAN_BASE_PUSH_FLOATS")):
            fail(f"pushConstantFloats is set to something other than VulkanPushConstantFloats: {assignment}")
    if floats.count(expected_floats) != 1:
        fail(f"state.pushConstantFloats is set from VulkanPushConstantFloats {floats.count(expected_floats)} "
             "time(s), not once")
    for assignment in assignments(code, "interactionVariant"):
        if assignment not in (("state.", "VulkanInteractionVariant(state.pushConstantFloats)"),
                              ("", "VULKAN_INTERACTION_ALBEDO")):
            fail(f"interactionVariant is set to something other than VulkanInteractionVariant( "
                 f"state.pushConstantFloats ): {assignment}")
    for assignment in assignments(code, "pushRange.size"):
        if assignment[1] != "sizeof(float)*state.pushConstantFloats":
            fail(f"a push-constant range is not sizeof( float ) * state.pushConstantFloats: {assignment[1]}")
    if gui is None:
        fail("VulkanBackend.cpp has no CreateGuiResources")
    else:
        squeezed = squeeze(gui)
        set_floats = squeezed.find("state.pushConstantFloats=" + expected_floats[1] + ";")
        set_variant = squeezed.find("state.interactionVariant=VulkanInteractionVariant(state.pushConstantFloats);")
        set_range = squeezed.find("pushRange.size=sizeof(float)*state.pushConstantFloats;")
        if set_floats < 0 or not set_floats < set_variant or not set_floats < set_range:
            fail("CreateGuiResources does not set state.interactionVariant and pushRange.size from the "
                 "state.pushConstantFloats it has just set from VulkanPushConstantFloats")

    draw = function_body(code, "DrawVulkanLightInteraction")
    if draw is None:
        fail("VulkanBackend.cpp has no DrawVulkanLightInteraction")
        return
    declared = re.findall(r"\bconst\s+int\s+(\w+)\s*=\s*litInteraction\s*\?\s*VulkanInteractionPushFloats\s*\(\s*"
                          r"state\s*\.\s*interactionVariant\s*\)\s*:\s*VULKAN_BASE_PUSH_FLOATS\s*;", draw)
    if len(declared) != 1:
        fail("DrawVulkanLightInteraction does not set one push size to litInteraction ? "
             "VulkanInteractionPushFloats( state.interactionVariant ) : VULKAN_BASE_PUSH_FLOATS")
        return
    pushes = calls(draw, "CmdPushConstants")
    if not pushes:
        fail("DrawVulkanLightInteraction pushes no constants")
    for arguments in pushes:
        size = squeeze(arguments[4]) if len(arguments) == 6 else "?"
        if size != f"sizeof(float)*{declared[0]}":
            fail(f"a CmdPushConstants in DrawVulkanLightInteraction pushes {size}, not "
                 f"sizeof( float ) * {declared[0]}")
    print(f"DrawVulkanLightInteraction: {len(pushes)} CmdPushConstants, each of sizeof( float ) * {declared[0]}")


def check_plain_compiles(names: list[str], defined) -> None:
    """No lit shader is named under src/ outside a CompileVulkanInteractionShader call,
    unless the define changes nothing in it."""
    neutral = {}
    for name in names:
        try:
            neutral[name] = preprocess(defined(name, 0)) == preprocess(defined(name, 1))
        except (LayoutError, OSError):
            neutral[name] = False
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".cpp", ".h") or not path.is_file():
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        if "vkprogs/" not in text:
            continue
        code = strip_cpp_comments(text)
        through = [arguments[1] for arguments in calls(code, "CompileVulkanInteractionShader") if len(arguments) > 1]
        for name in names:
            outside = code.count(f'"{name}"') - through.count(f'"{name}"')
            if outside <= 0:
                continue
            where = path.relative_to(ROOT).as_posix()
            if neutral.get(name):
                print(f"{where}: {name} also compiled without the define, {outside} time(s); "
                      f"{DEFINE} changes nothing in it")
            else:
                fail(f"{where} names {name} outside CompileVulkanInteractionShader {outside} time(s): "
                     "compiled without the variant's define, its push block is the per-map one")


# --- the shaders ------------------------------------------------------------------

def with_define(text: str, value: int) -> str:
    """This test's copy of VulkanShaderSourceWithDefines: the define after the #version
    line (a byte order mark, white space and comments may come before it), then a #line
    directive for the line that follows.  A line ends at LF, CR or CR LF, and a backslash
    just before a line end joins the next line on, as in GLSL."""
    length = len(text)
    pos = 1 if text.startswith("\ufeff") else 0
    insert_at, line_after, version_line, line = pos, 1, False, 1

    def line_end(at: int) -> int:
        if text.startswith("\r\n", at):
            return 2
        return 1 if at < length and text[at] in "\r\n" else 0

    def skip_continuation() -> bool:
        nonlocal pos, line
        if pos < length and text[pos] == "\\" and line_end(pos + 1):
            pos += 1 + line_end(pos + 1)
            line += 1
            return True
        return False

    def skip_comment() -> bool:
        nonlocal pos, line
        if text.startswith("//", pos):
            pos += 2
            while pos < length and not line_end(pos):
                if not skip_continuation():
                    pos += 1
            return True
        if text.startswith("/*", pos):
            end = text.find("*/", pos + 2)
            end = length if end < 0 else end + 2
            while pos < end:
                step = line_end(pos)
                line += 1 if step else 0
                pos += step or 1
            pos = end
            return True
        return False

    while pos < length:
        char = text[pos]
        if line_end(pos):
            line += 1
            pos += line_end(pos)
        elif char in " \t\f\v":
            pos += 1
        elif skip_continuation() or skip_comment():
            continue
        else:
            directive = re.compile(r"#[ \t]*version(?![A-Za-z0-9_])").match(text, pos)
            if directive:
                pos = directive.end()
                while pos < length and not line_end(pos):
                    if not skip_continuation() and not skip_comment():
                        pos += 1
                insert_at = pos + line_end(pos)
                line_after, version_line = line + 1, True
            break
    head = text[:insert_at]
    if version_line and not head.endswith(("\n", "\r")):
        head += "\n"
    return f"{head}#define {DEFINE} {value}\n#line {line_after}\n{text[insert_at:]}"


def check_with_define() -> None:
    """This copy on the cases VulkanInteractionVariantTest.cpp gives the engine's."""
    define = f"#define {DEFINE} 0\n"
    for source, head, line, what in (
            ("#version 450\nvoid main() {}\n", "#version 450\n", 2, "a first-line #version"),
            ("/* a\n#version 100\n*/\n#version 450\nvoid main() {}\n", "/* a\n#version 100\n*/\n#version 450\n", 5,
             "a #version inside a block comment"),
            ("#version 450 /* a\nb */\nvoid main() {}\n", "#version 450 /* a\nb */\n", 3,
             "a block comment the #version line opens"),
            ("\ufeff#version 450\nvoid main() {}\n", "\ufeff#version 450\n", 2, "a byte order mark"),
            ("// a\r#version 450\rvoid main() {}\r", "// a\r#version 450\r", 3, "CR line ends"),
            ("// a\r\n#version 450\r\nvoid main() {}\r\n", "// a\r\n#version 450\r\n", 3, "CR LF line ends"),
            ("#version 450 // a \\\nb\nvoid main() {}\n", "#version 450 // a \\\nb\n", 3,
             "a line comment the #version line opens, joined on by a backslash"),
            ("// a \\\r\n#version 100\n#version 450\nvoid main() {}\n", "// a \\\r\n#version 100\n#version 450\n", 4,
             "a #version a backslash joins onto a line comment"),
            ("void main() {}\n", "", 1, "no #version")):
        expected = f"{head}{define}#line {line}\n{source[len(head):]}"
        if with_define(source, 0) != expected:
            fail(f"this test's with_define, {what}: {with_define(source, 0)!r}, not {expected!r}")


def make_defined(tool: str | None):
    """name, value -> the shader's text as CreateInteractionPipeline compiles it."""
    cache: dict[tuple[str, int], str] = {}

    def defined(name: str, value: int) -> str:
        if (name, value) not in cache:
            path = ROOT / "base" / name
            source = path.read_bytes().decode("utf-8")
            ours = with_define(source, value)
            if tool is None:
                cache[(name, value)] = ours
            else:
                result = subprocess.run([tool, "--print-defined", str(value), str(path)], capture_output=True)
                if result.returncode != 0:
                    fail(f"{tool} --print-defined {value} {name} failed: {result.stderr.decode(errors='replace')}")
                    cache[(name, value)] = ours
                else:
                    engine = result.stdout.decode("utf-8")
                    if engine != ours:
                        fail(f"{name}, {DEFINE} {value}: this test's with_define differs from the engine's "
                             "VulkanShaderSourceWithDefines")
                    cache[(name, value)] = engine
        return cache[(name, value)]

    return defined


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

    for line in strip_comments(text.lstrip("\ufeff")).split("\n"):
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
    block = PUSH_BLOCK.search(text)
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


def check_layouts(names: list[str], defined) -> dict[tuple[str, int], int]:
    """The push block's size for each lit shader and variant."""
    sizes: dict[tuple[str, int], int] = {}
    for name in names:
        if not (ROOT / "base" / name).is_file():
            fail(f"{name} does not exist")
            continue
        vertex = name.endswith(".vert")
        blocks = {}
        for value, limit in VARIANTS:
            try:
                text = preprocess(defined(name, value))
                members = push_block(text)
            except LayoutError as error:
                fail(f"{name}, {DEFINE} {value}: {error}")
                continue
            if members is None:
                fail(f"{name}, {DEFINE} {value}: no push_constant block found, so its size is not checked")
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


def check_compiled(names: list[str], sizes: dict[tuple[str, int], int], compiler: str, defined) -> None:
    with private_dirs.PrivateTempDir(prefix="openetqw-push-layout-") as tmp:
        for name in names:
            stage = Path(name).suffix[1:]
            for value, _ in VARIANTS:
                shader = Path(tmp) / f"variant{value}.{stage}"
                output = Path(tmp) / f"variant{value}.{stage}.spv"
                shader.write_bytes(defined(name, value).encode("utf-8"))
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
    parser.add_argument("--define-tool", help="the vulkan-interaction-variant test binary, whose "
                        "--print-defined puts the define in as the engine does")
    args = parser.parse_args()
    compiler = None
    if args.compile:
        compiler = shutil.which("glslangValidator")
        if compiler is None:
            print("SKIP: glslangValidator is not on PATH")
            return 77
    if args.define_tool:
        print(f"the define is put in by the engine's VulkanShaderSourceWithDefines ({Path(args.define_tool).name})")
    else:
        print("the define is put in by this test's copy of VulkanShaderSourceWithDefines (no --define-tool)")
    check_with_define()
    defined = make_defined(args.define_tool)

    code = strip_cpp_comments(BACKEND.read_text(encoding="utf-8"))
    names = lit_shaders(code)
    print(f"lit shaders: {', '.join(names)}")
    check_backend_wiring(code)
    check_plain_compiles(names, defined)
    check_coverage(names)
    sizes = check_layouts(names, defined)
    if compiler is not None:
        check_compiled(names, sizes, compiler, defined)

    if failures:
        print(f"FAIL: {len(failures)} check(s) failed")
        return 1
    print("PASS: every lit interaction shader fits 160 bytes of push constants with "
          f"{DEFINE} 0 and 224 with 1, the two agree on the light block, and VulkanBackend.cpp "
          "compiles, sizes and pushes them by the variant")
    return 0


if __name__ == "__main__":
    sys.exit(main())
