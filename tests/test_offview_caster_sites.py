#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""offview-caster-sites (#536): the renderer takes the off-view shadow casters' decisions
from src/renderer/OffViewCasters.h, so animated models outside the view cast, with stencil
shadows and with ray tracing.

Before #536 the off-view pass (#128) skipped every entity with a render callback and
every dynamic model, and ray tracing had no casters outside the view: an MD5 player or
vehicle just outside the view cast no shadow into it. What the decisions are is
unit-tested in offview-casters; this checks, on the code with comments, string contents
and `#if 0` blocks left out, that the renderer uses them.

src/renderer/tr_light.cpp, stencil shadows:
  GatherOffViewCasters  asks OffViewEntityKind which entities the view culled cast, and no
                        longer skips dynamic models or entities with a callback itself
  OffViewEntityKind     answers with R_OffViewCasterKind, under r_offViewAnimatedShadows
  AddOffViewShadows     asks R_OffViewLightStep what each light does with a group, and
                        poses an animated one for the first light that needs it
  PoseOffViewModel      runs the entity's render callback, then instantiates its model
  ShadowMayReachView    tests the shadow with R_PointShadowMayReachView and
                        R_ParallelShadowMayReachView
tr_light.cpp, ray tracing:
  R_AddLightSurfaces           with ray tracing, calls AddRayTracingOffViewCasters
  AddRayTracingOffViewCasters  takes the animated models the view culled whose shadow
                               R_RayTracedShadowMayReachView lets reach it, poses each
                               once and hands their surfaces to the back end
                               (viewDef_s::rayTracingShadowCasters)
  RayTracedShadowSurface       takes a surface as R_RayTracedShadowSurface says
src/renderer/VulkanBackend.cpp: puts view->rayTracingShadowCasters in the scene as
  shadowOnly geometry, before R_RayTracingDrawView.
src/renderer/draw_raytracing.cpp: gives shadowOnly instances their own mask, and
  WriteViewLighting takes its lights by the rules the front end tests them by
  (RayTracingLightRadius, R_RayTracingSunDirection).
base/vkprogs/raytracing/lighting.comp: the instance masks are draw_raytracing.cpp's;
  traceVisibility (the shadow rays) takes the shadow casters, and no other ray does, so
  the camera, the water and its reflections never see them.

With --compile, lighting.comp is compiled by glslangValidator (the tool the engine's
runtime compiler runs); without it on PATH that run exits 77 (skip).

Usage: test_offview_caster_sites.py [--root DIR] [--compile]
  DIR: a tree with src/renderer and base/vkprogs (default: this checkout)
Exit 0 pass, 1 fail, 77 skip (--compile without glslangValidator).
"""

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
COMMENTS = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
STRINGS = re.compile(r'"(?:\\.|[^"\\\n])*"')
PREPROCESSOR = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)$")

# file, function, patterns its body must hold, patterns it must not hold, what it does
SITES = (
    ("src/renderer/tr_light.cpp", "GatherOffViewCasters",
     (r"\bOffViewEntityKind\s*\(", r"\bOVC_ANIMATED\b", r"\bOVP_PENDING\b"),
     (r"IsDynamicModel\s*\(\s*\)\s*!=\s*DM_STATIC", r"->callback\s*!=\s*NULL"),
     "gathering the entities the view culled by their kind"),
    ("src/renderer/tr_light.cpp", "OffViewEntityKind",
     (r"\bR_OffViewCasterKind\s*\(", r"\br_offViewAnimatedShadows\s*\.\s*GetBool\s*\("),
     (),
     "taking the kind from OffViewCasters.h"),
    ("src/renderer/tr_light.cpp", "AddOffViewShadows",
     (r"\bR_OffViewLightStep\s*\(", r"\bOVL_POSE_AND_CAST\b", r"\bPoseOffViewGroup\s*\("),
     (),
     "posing an animated group for the first light that needs it"),
    ("src/renderer/tr_light.cpp", "PoseOffViewModel",
     (r"->callback\s*\(", r"\bBackendInstantiateDynamicModel\s*\("),
     (),
     "running the callback, then instantiating the model"),
    ("src/renderer/tr_light.cpp", "ShadowMayReachView",
     (r"\bR_PointShadowMayReachView\s*\(", r"\bR_ParallelShadowMayReachView\s*\("),
     (),
     "testing the shadow with OffViewCasters.h"),
    ("src/renderer/tr_light.cpp", "R_AddLightSurfaces",
     (r"R_RayTracingIsInitialized\s*\(\s*\)\s*\)\s*\{[^{}]*\bAddRayTracingOffViewCasters\s*\(",),
     (),
     "gathering ray tracing's off-view casters"),
    ("src/renderer/tr_light.cpp", "AddRayTracingOffViewCasters",
     (r"\bOffViewEntityKind\s*\(", r"\bOVC_ANIMATED\b", r"\bR_RayTracedShadowMayReachView\s*\(",
      r"\bR_OffViewLightStep\s*\(", r"\bPoseOffViewModel\s*\(", r"\bRayTracedShadowSurface\s*\(",
      r"\bR_RayTracingShadowLightRadius\s*\(", r"\bR_RayTracingSunDirection\s*\(",
      r"view\s*->\s*rayTracingShadowCasters\s*="),
     (),
     "posing the animated models whose ray-traced shadow may reach the view"),
    ("src/renderer/tr_light.cpp", "RayTracedShadowSurface",
     (r"\bR_RayTracedShadowSurface\s*\(",),
     (),
     "taking the surfaces as OffViewCasters.h says"),
    ("src/renderer/draw_raytracing.cpp", "WriteViewLighting",
     (r"\bRayTracingLightRadius\s*\(", r"\bR_RayTracingSunDirection\s*\("),
     (),
     "lighting by the rules the front end tests the shadows by"),
)

MASKS = {
    # lighting.comp name: draw_raytracing.cpp name
    "SCENE_MASK": "RAY_TRACING_SOLID_INSTANCE_MASK",
    "WATER_MASK": "RAY_TRACING_WATER_INSTANCE_MASK",
    "SHADOW_CASTER_MASK": "RAY_TRACING_SHADOW_CASTER_INSTANCE_MASK",
}


def strip_if0(text):
    """Blank out `#if 0` blocks (to their #else or #endif), line count kept."""
    out = []
    depth = 0           # nesting inside the #if 0 being blanked
    for line in text.split("\n"):
        match = PREPROCESSOR.match(line)
        if depth == 0:
            if match and match.group(1) == "if" and match.group(2).strip() == "0":
                depth = 1
                out.append("")
            else:
                out.append(line)
            continue
        if match:
            if match.group(1) in ("if", "ifdef", "ifndef"):
                depth += 1
            elif match.group(1) == "endif":
                depth -= 1
            elif match.group(1) in ("else", "elif") and depth == 1:
                depth = 0
        out.append("")
    return "\n".join(out)


def strip_code(text):
    # comments, string contents and #if 0 blocks out, line count kept
    text = COMMENTS.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    text = STRINGS.sub('""', text)
    return strip_if0(text)


def matching_block(text, start):
    """text[start] is '{': the block to its matching '}', or None."""
    depth = 0
    for i in range(start, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return None


def paren_end(text, start):
    """text[start] is '(': the index just past its matching ')', or -1."""
    depth = 0
    for i in range(start, len(text)):
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return i + 1
    return -1


def is_definition(text, match):
    """Whether the `name (` at match opens a definition: its parameter list is followed by its body."""
    end = paren_end(text, match.end() - 1)
    return end >= 0 and re.match(r"\s*(?:const\s*)?\{", text[end:]) is not None


def function_body(text, name):
    """(start, body) of the definition of name, from its opening brace to the matching one, or None."""
    for match in re.finditer(r"\b" + re.escape(name) + r"\s*\(", text):
        if not is_definition(text, match):
            continue    # a call or a declaration
        start = text.index("{", paren_end(text, match.end() - 1))
        body = matching_block(text, start)
        return (start, body) if body is not None else None
    return None


def enclosing_block(text, pos):
    """The innermost {...} block around pos, or None."""
    depth = 0
    for i in range(pos, -1, -1):
        if text[i] == "}":
            depth += 1
        elif text[i] == "{":
            if depth == 0:
                return matching_block(text, i)
            depth -= 1
    return None


def call_arguments(text, start):
    """text[start] is '(': the call's top-level arguments."""
    depth = 0
    args, current = [], []
    for i in range(start, len(text)):
        c = text[i]
        if c in "([{":
            depth += 1
            if depth == 1:
                continue
        elif c in ")]}":
            depth -= 1
            if depth == 0:
                args.append("".join(current).strip())
                return args
        elif c == "," and depth == 1:
            args.append("".join(current).strip())
            current = []
            continue
        current.append(c)
    return args


def mask_values(text, pattern):
    return {m.group(1): int(m.group(2), 16) for m in re.finditer(pattern, text)}


class Checker:
    def __init__(self, root):
        self.root = root
        self.failures = []
        self.texts = {}

    def read(self, rel):
        """(raw, stripped) text of a file, or (None, None) after a failure."""
        if rel in self.texts:
            return self.texts[rel]
        path = self.root / rel
        if not path.is_file():
            self.fail(rel, f"no {rel}")
            self.texts[rel] = (None, None)
        else:
            raw = path.read_text(encoding="utf-8", errors="replace")
            self.texts[rel] = (raw, strip_code(raw))
        return self.texts[rel]

    def fail(self, where, message):
        print(f"  FAIL {message}")
        self.failures.append(where)

    def ok(self, message):
        print(f"  ok   {message}")

    def sites(self):
        raw, _ = self.read("src/renderer/tr_light.cpp")
        if raw is not None:
            if re.search(r'^\s*#\s*include\s+"OffViewCasters\.h"', raw, re.M):
                self.ok("tr_light.cpp includes OffViewCasters.h")
            else:
                self.fail("include", "tr_light.cpp does not include OffViewCasters.h")
        for rel, function, required, forbidden, what in SITES:
            text = self.read(rel)[1]
            if text is None:
                continue
            name = Path(rel).name
            found = function_body(text, function)
            if found is None:
                self.fail(function, f"{name}: no definition of {function} (for {what})")
                continue
            body = found[1]
            missing = [pattern for pattern in required if not re.search(pattern, body)]
            present = [pattern for pattern in forbidden if re.search(pattern, body)]
            if missing or present:
                detail = "; ".join([f"lacks {p}" for p in missing] + [f"still has {p}" for p in present])
                self.fail(function, f"{name} {function}: not {what} ({detail})")
            else:
                self.ok(f"{name} {function}: {what}")

    def backend(self):
        text = self.read("src/renderer/VulkanBackend.cpp")[1]
        if text is None:
            return
        use = re.search(r"view\s*->\s*rayTracingShadowCasters\s*\[", text)
        if use is None:
            self.fail("VulkanBackend", "VulkanBackend.cpp: nothing reads view->rayTracingShadowCasters")
            return
        block = enclosing_block(text, use.start()) or ""
        later_draws = [m for m in re.finditer(r"\bR_RayTracingDrawView\s*\(", text) if m.start() > use.start()]
        if not re.search(r"\.\s*shadowOnly\s*=\s*true\b", block) or \
                not re.search(r"\bAppendRayTracingInstances\s*\(", block):
            self.fail("VulkanBackend", "VulkanBackend.cpp: view->rayTracingShadowCasters are not put in the"
                      " scene as shadowOnly geometry")
        elif not later_draws:
            self.fail("VulkanBackend", "VulkanBackend.cpp: view->rayTracingShadowCasters are read after"
                      " R_RayTracingDrawView")
        else:
            self.ok("VulkanBackend.cpp puts view->rayTracingShadowCasters in the scene as shadowOnly geometry,"
                    " before R_RayTracingDrawView")

    def masks(self):
        cpp = self.read("src/renderer/draw_raytracing.cpp")[1]
        comp = self.read("base/vkprogs/raytracing/lighting.comp")[1]
        if cpp is None or comp is None:
            return
        before = len(self.failures)
        cpp_masks = mask_values(cpp, r"\b(RAY_TRACING_\w+_INSTANCE_MASK)\s*=\s*(0x[0-9A-Fa-f]+)u?\s*;")
        comp_masks = mask_values(comp, r"\bconst\s+uint\s+(\w+_MASK)\s*=\s*(0x[0-9A-Fa-f]+)u?\s*;")
        for shader_name, cpp_name in MASKS.items():
            if cpp_name not in cpp_masks or shader_name not in comp_masks:
                self.fail("masks", f"no {cpp_name} in draw_raytracing.cpp or no {shader_name} in lighting.comp")
            elif cpp_masks[cpp_name] != comp_masks[shader_name]:
                self.fail("masks", f"{cpp_name} {cpp_masks[cpp_name]:#x} is not lighting.comp's {shader_name}"
                          f" {comp_masks[shader_name]:#x}")
            else:
                self.ok(f"{cpp_name} is lighting.comp's {shader_name} ({cpp_masks[cpp_name]:#x})")
        values = [cpp_masks[name] for name in MASKS.values() if name in cpp_masks]
        if any(a & b for i, a in enumerate(values) for b in values[i + 1:]):
            self.fail("masks", "the instance masks share bits")
        mask = re.search(r"\binstance\s*\.\s*mask\s*=([^;]*);", cpp)
        if mask is None or "shadowOnly" not in mask.group(1) or \
                "RAY_TRACING_SHADOW_CASTER_INSTANCE_MASK" not in mask.group(1):
            self.fail("masks", "draw_raytracing.cpp: a shadowOnly instance does not get"
                      " RAY_TRACING_SHADOW_CASTER_INSTANCE_MASK")
        else:
            self.ok("draw_raytracing.cpp gives a shadowOnly instance RAY_TRACING_SHADOW_CASTER_INSTANCE_MASK")

        # every ray lighting.comp traces, by the mask it passes
        definition = function_body(comp, "traceFilteredGeometry")
        if definition is None or not re.search(r"rayQueryInitializeEXT\s*\([^;]*\binstanceMask\b", definition[1]):
            self.fail("shader", "lighting.comp: traceFilteredGeometry does not trace with the mask it is given")
            return
        visibility = function_body(comp, "traceVisibility")
        shadow_rays = other_rays = 0
        for call in re.finditer(r"\btraceFilteredGeometry\s*\(", comp):
            if is_definition(comp, call):
                continue
            args = call_arguments(comp, call.end() - 1)
            line = comp.count("\n", 0, call.start()) + 1
            if len(args) < 5:
                self.fail("shader", f"lighting.comp:{line}: traceFilteredGeometry with {len(args)} arguments")
                continue
            mask = " ".join(args[4].split())
            in_visibility = visibility is not None and \
                visibility[0] <= call.start() < visibility[0] + len(visibility[1])
            if in_visibility:
                shadow_rays += 1
                if "SHADOW_CASTER_MASK" not in mask or "SCENE_MASK" not in mask:
                    self.fail("shader", f"lighting.comp:{line}: the shadow rays (traceVisibility) take {mask},"
                              " not the scene and the shadow casters")
            else:
                other_rays += 1
                if not re.fullmatch(r"SCENE_MASK|WATER_MASK", mask):
                    self.fail("shader", f"lighting.comp:{line}: a ray that is not a shadow ray takes {mask}")
        if shadow_rays == 0:
            self.fail("shader", "lighting.comp: traceVisibility traces no ray")
        if len(self.failures) == before:
            self.ok(f"lighting.comp: the shadow rays take the shadow casters; its {other_rays} other rays"
                    " (camera, water, reflection) do not")

    def compile(self):
        shader = self.root / "base" / "vkprogs" / "raytracing" / "lighting.comp"
        result = subprocess.run([shutil.which("glslangValidator"), "-V", "--target-env", "vulkan1.2",
                                 "-S", "comp", str(shader), "-o", "/dev/null"],
                                capture_output=True, text=True)
        if result.returncode != 0:
            self.fail("compile", f"glslangValidator failed on lighting.comp:\n{result.stdout}{result.stderr}")
        else:
            self.ok("glslangValidator compiles lighting.comp")


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--root", type=Path, default=ROOT, help="tree to check (default: this checkout)")
    parser.add_argument("--compile", action="store_true",
                        help="also compile lighting.comp with glslangValidator (exit 77 without it)")
    args = parser.parse_args(argv[1:])
    if args.compile and shutil.which("glslangValidator") is None:
        print("SKIP: glslangValidator is not on PATH")
        return 77
    checker = Checker(args.root.resolve())
    checker.sites()
    checker.backend()
    checker.masks()
    if args.compile:
        checker.compile()
    if checker.failures:
        places = list(dict.fromkeys(checker.failures))
        print(f"FAIL: {len(places)} place(s) do not take OffViewCasters.h's casters: {', '.join(places)}")
        return 1
    print("PASS: animated models outside the view cast, with stencil shadows and ray tracing,"
          " as OffViewCasters.h decides")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
