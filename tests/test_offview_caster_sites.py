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
                        longer skips dynamic models or entities with a callback itself;
                        one whose space its scissor culled whole counts as in view
  OffViewEntityKind     answers with R_OffViewCasterKind on R_OffViewEntityTraits, under
                        r_offViewAnimatedShadows
  OffViewEntityInView   answers with R_OffViewEntityInView, from MarkViewedEntities,
                        which tells the spaces culled whole from the others
  AddOffViewShadows     asks R_OffViewLightStep what each light does with a group, and
                        poses an animated one for the first light that needs it, after
                        the area test (SurfaceSharesLightArea), not before
  PoseOffViewModel      does what R_OffViewPoseWork says, from what R_BuildDrawView did
                        with the entity this view: its render callback, then its model
  R_BuildDrawView       notes, by entity, the callbacks it ran and the models it
                        instantiated (NoteViewCallback, NoteViewInstantiation)
  ShadowMayReachView    tests the shadow with R_PointShadowMayReachView and
                        R_ParallelShadowMayReachView, at R_FarthestBoundsPoint and
                        R_ParallelShadowExtrusion
tr_light.cpp, ray tracing:
  R_AddLightSurfaces           with ray tracing, calls AddRayTracingInViewShadowOnlyCasters
                               and AddRayTracingOffViewCasters
  AddRayTracingInViewShadowOnlyCasters
                               takes in-view shadow-only meshes (frontEndShadowSurfaces,
                               #480) through R_RayTracedSpaceShadows and
                               R_RayTracedShadowSurface, commits their caches, and appends
                               them to frontEndRayTracingShadowCasters regardless of
                               r_offViewAnimatedShadows
  AddRayTracingOffViewCasters  takes the animated models the view culled (or made a space
                               its scissor culled whole) whose shadow
                               R_RayTracedShadowMayReachView lets reach it, within the
                               entity's shadow limits (EntityShadowInViewRange,
                               dontCastFromAtmosLight), poses each once and hands their
                               surfaces to the back end (viewDef_s::rayTracingShadowCasters)
  R_RayTracedSpaceShadows      computes in-view and off-view entity shadow limits from
                               R_RayTracedEntityShadowTraits and R_RayTracedEntityShadows
  RayTracedShadowSurface       takes a surface as R_RayTracedShadowSurface says
Nowhere in tr_light.cpp or OffViewCasters.h is one of those decisions called and its
answer dropped (a call standing as a statement of its own). Where a swap of arguments
would compile, each argument of a decision is the one its parameter, by the header's
name and order, must be given (ARGUMENTS): R_OffViewEntityTraits' animated and
stuffModel, for one. PoseOffViewModel is walked through its branches for each answer of
R_OffViewPoseWork, and does only what that answer means (POSE_WORK): none returns
false, reuse takes the view's snapshot and returns true, and neither poses the model
again. MarkViewedEntities marks a space its scissor culled whole OVV_CULLED_WHOLE and a
drawn one OVV_DRAWN, the greater, so a drawn space wins.
src/renderer/VulkanBackend.cpp: applies R_RayTracedSpaceShadows to both in-view drawn
  opaque surfaces and view->rayTracingShadowCasters, putting shadow-only/off-view casters
  in the scene as shadowOnly geometry before R_RayTracingDrawView.
src/renderer/draw_raytracing.cpp: computes TLAS instance masks via RayTracingInstanceMask
  (evaluated across all flag combinations), skips zero-mask instances before BLAS
  acquisition, and shares RayTracingActiveLight between WriteViewLighting and
  R_RayTracingShadowLightRadius so dark/switched-off lights do not pose off-view models.
base/vkprogs/raytracing/lighting.comp: the four instance masks are draw_raytracing.cpp's;
  every mask expression passed to traceVisibility and traceFilteredGeometry is parsed and
  evaluated so sun shadow rays take strictly SUN_SHADOW_CASTER_MASK, point-light shadow
  rays take strictly SHADOW_CASTER_MASK, and camera/water/reflection rays take strictly
  SCENE_MASK or WATER_MASK.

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
     (r"\bOffViewEntityKind\s*\(", r"\bOVC_ANIMATED\b", r"\bOVP_PENDING\b",
      r"\bOffViewEntityInView\s*\(\s*\w+\s*,\s*false\s*\)"),
     (r"IsDynamicModel\s*\(\s*\)\s*!=\s*DM_STATIC", r"->callback\s*!=\s*NULL", r"offViewEntityViewed\s*\["),
     "gathering the entities the view culled by their kind (a space culled whole counts as in view)"),
    ("src/renderer/tr_light.cpp", "OffViewEntityKind",
     (r"\bR_OffViewCasterKind\s*\(", r"\bR_OffViewEntityTraits\s*\(",
      r"\br_offViewAnimatedShadows\s*\.\s*GetBool\s*\("),
     (r"\btraits\s*\.\s*\w+\s*=",),
     "taking the traits and the kind from OffViewCasters.h"),
    ("src/renderer/tr_light.cpp", "OffViewEntityInView",
     (r"\bR_OffViewEntityInView\s*\(", r"\bOVV_CULLED_WHOLE\b"),
     (),
     "taking whether an entity is in view from OffViewCasters.h"),
    ("src/renderer/tr_light.cpp", "MarkViewedEntities",
     (r"\bspace\s*->\s*culled\b", r"\bOVV_CULLED_WHOLE\b", r"\bOVV_DRAWN\b"),
     (),
     "telling the spaces culled whole from those the view draws"),
    ("src/renderer/tr_light.cpp", "AddOffViewShadows",
     (r"\bR_OffViewLightStep\s*\(", r"\bOVL_POSE_AND_CAST\b", r"\bPoseOffViewGroup\s*\(",
      r"\bSurfaceSharesLightArea\s*\(", r"\bEntityShadowInRange\s*\("),
     (),
     "posing an animated group for the first light that needs it"),
    ("src/renderer/tr_light.cpp", "PoseOffViewModel",
     (r"->callback\s*\(", r"\bBackendInstantiateDynamicModel\s*\(", r"\bR_OffViewPoseWork\s*\(",
      r"\bOVW_CALLBACK_AND_INSTANTIATE\b", r"\bOVW_REUSE\b", r"\bOVW_NONE\b", r"\bViewEntityPose\s*\("),
     (),
     "running the callback, then instantiating the model, unless the view did"),
    ("src/renderer/tr_light.cpp", "NoteViewCallback",
     (r"\bViewEntityPose\s*\(\s*entityIndex\s*\)", r"->\s*calledBack\s*=\s*true\b"),
     (),
     "noting the callbacks the view ran"),
    ("src/renderer/tr_light.cpp", "NoteViewInstantiation",
     (r"\bViewEntityPose\s*\(\s*entityIndex\s*\)", r"->\s*instantiateTried\s*=\s*true\b",
      r"->\s*model\s*=\s*model\s*;"),
     (),
     "noting the models the view instantiated"),
    ("src/renderer/tr_light.cpp", "ShadowMayReachView",
     (r"\bR_PointShadowMayReachView\s*\(", r"\bR_ParallelShadowMayReachView\s*\(",
      r"\bR_FarthestBoundsPoint\s*\(", r"\bR_ParallelShadowExtrusion\s*\("),
     (),
     "testing the shadow with OffViewCasters.h"),
    ("src/renderer/tr_light.cpp", "R_AddLightSurfaces",
     (r"R_RayTracingIsInitialized\s*\(\s*\)\s*\)\s*\{[^{}]*\bAddRayTracingInViewShadowOnlyCasters\s*\([^{}]*\bAddRayTracingOffViewCasters\s*\(",),
     (),
     "gathering ray tracing's in-view shadow-only and off-view casters"),
    ("src/renderer/tr_light.cpp", "AddRayTracingInViewShadowOnlyCasters",
     (r"\bfrontEndShadowSurfaces\b", r"\bR_RayTracedSpaceShadows\s*\(",
      r"\bR_RayTracedShadowSurface\s*\(", r"\bR_CommitSurfaceCaches\s*\(",
      r"\bfrontEndRayTracingShadowCasters\s*\.\s*Append\s*\("),
     (r"\br_offViewAnimatedShadows\b",),
     "gathering in-view shadow-only meshes for ray tracing regardless of r_offViewAnimatedShadows"),
    ("src/renderer/tr_light.cpp", "AddRayTracingOffViewCasters",
     (r"\bOffViewEntityKind\s*\(", r"\bOVC_ANIMATED\b", r"\bR_RayTracedShadowMayReachView\s*\(",
      r"\bR_OffViewLightStep\s*\(", r"\bPoseOffViewModel\s*\(", r"\bRayTracedShadowSurface\s*\(",
      r"\bR_RayTracingShadowLightRadius\s*\(", r"\bR_RayTracingSunDirection\s*\(",
      r"\bR_RayTracingSunShadowDistance\s*\(", r"view\s*->\s*rayTracingShadowCasters\s*=",
      r"\bOffViewEntityInView\s*\(\s*\w+\s*,\s*true\s*\)", r"\bEntityShadowInViewRange\s*\(",
      r"\bflags\s*\.\s*dontCastFromAtmosLight\b"),
     (r"offViewEntityViewed\s*\[",),
     "posing the animated models whose ray-traced shadow may reach the view"),
    ("src/renderer/tr_light.cpp", "R_RayTracedSpaceShadows",
     (r"\bR_EntityShadowInViewRange\s*\(", r"\bR_RayTracedEntityShadowTraits\s*\(",
      r"\bR_RayTracedEntityShadows\s*\("),
     (),
     "applying per-entity ray-tracing shadow limits from OffViewCasters.h"),
    ("src/renderer/tr_light.cpp", "RayTracedShadowSurface",
     (r"\bR_RayTracedShadowSurface\s*\(",),
     (),
     "taking the surfaces as OffViewCasters.h says"),
    ("src/renderer/draw_raytracing.cpp", "RayTracingActiveLight",
     (r"\bRayTracingLightRadius\s*\(", r"\bResolveLightColor\s*\(",
      r"\bLengthSqr\s*\(\s*\)\s*<=\s*0*\.000001f?\b"),
     (),
     "filtering active ray-traced point lights (radius and non-zero resolved colour)"),
    ("src/renderer/draw_raytracing.cpp", "WriteViewLighting",
     (r"\bRayTracingActiveLight\s*\(", r"\bR_RayTracingSunDirection\s*\("),
     (),
     "lighting by the shared active-light and sun rules"),
    ("src/renderer/draw_raytracing.cpp", "R_RayTracingShadowLightRadius",
     (r"flags\s*\.\s*noShadows", r"\bRayTracingActiveLight\s*\("),
     (),
     "filtering shadow-casting point lights with the shared active-light check"),
)

# the decisions whose answer must be used where they are called: OffViewCasters.h's, and
# tr_light.cpp's wrappers of them
DECISIONS = (
    "R_OffViewEntityInView", "R_OffViewEntityTraits", "R_OffViewCasterKind", "R_OffViewLightStep",
    "R_OffViewPoseWork", "R_PointShadowMayReachView", "R_ParallelShadowMayReachView", "R_ParallelShadowExtrusion",
    "R_FarthestBoundsPoint", "R_RayTracedShadowMayReachView", "R_RayTracedShadowSurface",
    "R_RayTracedEntityShadowTraits", "R_RayTracedEntityShadows", "R_RayTracedSpaceShadows",
    "OffViewEntityKind", "OffViewEntityInView", "ShadowMayReachView", "PoseOffViewGroup", "PoseOffViewModel",
    "RayTracedShadowSurface", "ModelHasRayTracedShadowSurface", "EntityShadowInViewRange",
    "R_EntityShadowInViewRange", "R_InstanceShadowInViewRange", "EntityShadowInRange", "SurfaceSharesLightArea",
)

# (function, the pattern that must come first, the one that must follow, what it means)
ORDERS = (
    ("AddOffViewShadows", r"\bSurfaceSharesLightArea\s*\(", r"\bPoseOffViewGroup\s*\(",
     "the area test before posing: a light in other areas does not pose a model it cannot shadow"),
)

# The calls of OffViewCasters.h's decisions whose arguments a swap would still compile:
# (function the calls are in, decision, ((parameter, what its argument must be), ...)).
# Every call of the decision in that function is held to it, argument by argument, and
# the parameters must be the header's, in its order.
ARGUMENTS = (
    ("OffViewEntityKind", "R_OffViewEntityTraits", (
        ("entity", r"\*\s*entity"),
        ("inView", r"false|inView"),
        ("animated", r"hasModel\s*&&\s*entity\s*->\s*hModel\s*->\s*IsDynamicModel\s*\(\s*\)\s*!=\s*DM_STATIC"),
        ("stuffModel", r"hasModel\s*&&\s*R_IsStuffModel\s*\(\s*entity\s*->\s*hModel\s*\)"),
        ("beyondVisDist", r"beyondVisDist"),
        ("viewID", r"view\s*->\s*renderView\s*\.\s*viewID"),
        ("gpuSpec", r"com_gpuSpec\s*\.\s*GetInteger\s*\(\s*\)"))),
    ("OffViewEntityKind", "R_OffViewCasterKind", (
        ("entity", r"traits"),
        ("animatedCasters", r"r_offViewAnimatedShadows\s*\.\s*GetBool\s*\(\s*\)"))),
    ("OffViewEntityInView", "R_OffViewEntityInView", (
        ("hasSpace", r"viewed\s*!=\s*OVV_NONE"),
        ("spacesCulledWhole", r"viewed\s*==\s*OVV_CULLED_WHOLE"),
        ("rayTracing", r"rayTracing"))),
    ("PoseOffViewModel", "R_OffViewPoseWork", (
        ("calledBack", r"done\s*->\s*calledBack"),
        ("instantiateTried", r"done\s*->\s*instantiateTried"),
        ("instantiated", r"done\s*->\s*model\s*!=\s*NULL"))),
    ("AddOffViewShadows", "R_OffViewLightStep", (
        ("pose", r"group\s*\.\s*pose"),
        ("boundsKnown", r"boundsKnown"),
        ("mayReach", r"mayReach"))),
    ("AddRayTracingOffViewCasters", "R_OffViewLightStep", (
        ("pose", r"OVP_PENDING"),
        ("boundsKnown", r"!\s*bounds\s*\.\s*IsCleared\s*\(\s*\)"),
        ("mayReach", r"mayReach"))),
    ("ShadowMayReachView", "R_ParallelShadowMayReachView", (
        ("corners", r"corners"),
        ("direction", r"direction"),
        ("extrusion", r"R_ParallelShadowExtrusion\s*\(\s*corners\s*,\s*direction\s*,\s*lightBounds\s*\)"),
        ("planes", r"view\s*->\s*frustum"),
        ("numPlanes", r"view\s*->\s*numPlanes"))),
    ("ShadowMayReachView", "R_PointShadowMayReachView", (
        ("corners", r"corners"),
        ("worldBox", r"world"),
        ("origin", r"origin"),
        ("farthest", r"R_FarthestBoundsPoint\s*\(\s*lightBounds\s*,\s*origin\s*\)"),
        ("planes", r"view\s*->\s*frustum"),
        ("numPlanes", r"view\s*->\s*numPlanes"))),
    ("AddRayTracingOffViewCasters", "R_RayTracedShadowMayReachView", (
        ("corners", r"corners"),
        ("worldBox", r"worldBounds"),
        ("towardsSun", r"towardsSun"),
        ("sunDistance", r"sunSuppressed\s*\?\s*0(?:\.0*)?f?\s*:\s*sunDistance"),
        ("lights", r"lights\s*\.\s*Begin\s*\(\s*\)"),
        ("numLights", r"lights\s*\.\s*Num\s*\(\s*\)"),
        ("suppressedLightId", r"entity\s*->\s*suppressShadowInLightID"),
        ("planes", r"view\s*->\s*frustum"),
        ("numPlanes", r"view\s*->\s*numPlanes"))),
    ("R_RayTracedSpaceShadows", "R_RayTracedEntityShadowTraits", (
        ("entity", r"entity"),
        ("spaceWeaponDepthHack", r"weaponDepthHack"),
        ("spaceModelDepthHack", r"modelDepthHack"),
        ("inShadowRange", r"inShadowRange"),
        ("viewID", r"viewID"),
        ("sunLightId", r"sunLightId"))),
    ("R_RayTracedSpaceShadows", "R_RayTracedEntityShadows", (
        ("entity", r"traits"),)),
)

# What PoseOffViewModel must do for each answer of R_OffViewPoseWork, walked through its
# branches: (answer, what it means, {action: "no" (on no path), "may" (on some path) or
# "yes" (on every path)}, what it must return, or None).
POSE_ACTIONS = (
    ("callback", r"->\s*callback\s*\(", "runs the render callback", "run the render callback"),
    ("instantiate", r"\bBackendInstantiateDynamicModel\s*\(", "instantiates the model", "instantiate the model"),
    ("reuse", r"\bspace\s*->\s*model\s*=\s*done\s*->\s*model\b", "takes the view's snapshot",
     "take the view's snapshot"),
)
POSE_WORK = (
    ("OVW_NONE", "the view's instantiation failed",
     {"callback": "no", "instantiate": "no", "reuse": "no"}, "false"),
    ("OVW_REUSE", "the view instantiated it",
     {"callback": "no", "instantiate": "no", "reuse": "yes"}, "true"),
    ("OVW_INSTANTIATE", "the view ran its callback",
     {"callback": "no", "instantiate": "yes", "reuse": "no"}, None),
    ("OVW_CALLBACK_AND_INSTANTIATE", "the view did neither",
     {"callback": "may", "instantiate": "yes", "reuse": "no"}, None),
)

# MarkViewedEntities keeps the greatest mark of an entity's spaces, so a drawn one wins
VIEWED = ("OVV_NONE", "OVV_CULLED_WHOLE", "OVV_DRAWN")

MASKS = {
    # lighting.comp name: draw_raytracing.cpp name
    "SCENE_MASK": "RAY_TRACING_SOLID_INSTANCE_MASK",
    "WATER_MASK": "RAY_TRACING_WATER_INSTANCE_MASK",
    "SHADOW_CASTER_MASK": "RAY_TRACING_SHADOW_CASTER_INSTANCE_MASK",
    "SUN_SHADOW_CASTER_MASK": "RAY_TRACING_SUN_SHADOW_CASTER_INSTANCE_MASK",
}

MASK_TOKEN = re.compile(
    r"\s*(?:(0[xX][0-9A-Fa-f]+[uU]?|[0-9]+[uU]?)|"
    r"([A-Za-z_]\w*(?:\s*(?:\.|->)\s*[A-Za-z_]\w*)*)|"
    r"([()?:|&^~!]))"
)


def eval_mask_expr(expr, env):
    """Parse and evaluate a C/GLSL bitwise/ternary mask expression against env (32-bit unsigned)."""
    tokens = []
    pos = 0
    while pos < len(expr):
        if expr[pos].isspace():
            pos += 1
            continue
        m = MASK_TOKEN.match(expr, pos)
        if m is None:
            raise ValueError(f"unexpected token in mask expression at {expr[pos:]!r}")
        if m.group(1) is not None:
            tokens.append(("NUM", int(m.group(1).rstrip("uU"), 0) & 0xFFFFFFFF))
        elif m.group(2) is not None:
            name = re.sub(r"\s+", "", m.group(2))
            tokens.append(("ID", name))
        else:
            tokens.append(("OP", m.group(3)))
        pos = m.end()

    idx = 0

    def peek():
        return tokens[idx] if idx < len(tokens) else None

    def take(expected=None):
        nonlocal idx
        tok = peek()
        if tok is None or (expected is not None and tok != expected):
            raise ValueError(f"expected {expected}, got {tok} in {expr!r}")
        idx += 1
        return tok

    def parse_ternary():
        cond = parse_bitor()
        if peek() == ("OP", "?"):
            take(("OP", "?"))
            yes = parse_ternary()
            take(("OP", ":"))
            no = parse_ternary()
            return yes if cond != 0 else no
        return cond

    def parse_bitor():
        val = parse_bitxor()
        while peek() == ("OP", "|"):
            take(("OP", "|"))
            val = (val | parse_bitxor()) & 0xFFFFFFFF
        return val

    def parse_bitxor():
        val = parse_bitand()
        while peek() == ("OP", "^"):
            take(("OP", "^"))
            val = (val ^ parse_bitand()) & 0xFFFFFFFF
        return val

    def parse_bitand():
        val = parse_unary()
        while peek() == ("OP", "&"):
            take(("OP", "&"))
            val = (val & parse_unary()) & 0xFFFFFFFF
        return val

    def parse_unary():
        tok = peek()
        if tok == ("OP", "~"):
            take()
            return (~parse_unary()) & 0xFFFFFFFF
        if tok == ("OP", "!"):
            take()
            return 0 if parse_unary() != 0 else 1
        if tok == ("OP", "("):
            take(("OP", "("))
            val = parse_ternary()
            take(("OP", ")"))
            return val
        if tok is not None and tok[0] == "NUM":
            take()
            return tok[1]
        if tok is not None and tok[0] == "ID":
            take()
            name = tok[1]
            if name == "true":
                return 1
            if name == "false":
                return 0
            if name in env:
                v = env[name]
                return (1 if v else 0) if isinstance(v, bool) else (int(v) & 0xFFFFFFFF)
            raise ValueError(f"unknown identifier {name!r} in {expr!r}")
        raise ValueError(f"unexpected {tok} in {expr!r}")

    value = parse_ternary()
    if idx != len(tokens):
        raise ValueError(f"trailing tokens {tokens[idx:]} in {expr!r}")
    return value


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


def parameter_names(text, name):
    """The parameter names of the definition of name in text, or None."""
    for match in re.finditer(r"\b" + re.escape(name) + r"\s*\(", text):
        if not is_definition(text, match):
            continue
        names = []
        for parameter in call_arguments(text, match.end() - 1):
            parameter = re.sub(r"\[[^\]]*\]|=.*$", "", parameter, flags=re.S)
            words = re.findall(r"\w+", parameter)
            if words:
                names.append(words[-1])
        return names
    return None


def skip_space(text, pos):
    while pos < len(text) and text[pos].isspace():
        pos += 1
    return pos


def parse_statements(text, pos, end):
    """The statements of text[pos:end]: ("if", condition, then, else or None), ("loop", body),
    ("block", statements) or ("stmt", text)."""
    statements = []
    pos = skip_space(text, pos)
    while pos < end:
        statement, pos = parse_statement(text, pos, end)
        statements.append(statement)
        pos = skip_space(text, pos)
    return statements


def parse_statement(text, pos, end):
    if text[pos] == "{":
        close = pos + len(matching_block(text, pos) or text[pos:end]) - 1
        return ("block", parse_statements(text, pos + 1, close)), close + 1
    keyword = re.compile(r"(if|for|while|switch)\s*\(").match(text, pos)
    if keyword is not None:
        close = paren_end(text, keyword.end() - 1)
        condition = text[keyword.end():close - 1]
        then, after = parse_statement(text, skip_space(text, close), end)
        if keyword.group(1) != "if":
            return ("loop", [then]), after
        other = re.compile(r"else\b").match(text, skip_space(text, after))
        if other is None:
            return ("if", condition, [then], None), after
        otherwise, after = parse_statement(text, skip_space(text, other.end()), end)
        return ("if", condition, [then], [otherwise]), after
    if re.compile(r"do\b").match(text, pos):
        body, after = parse_statement(text, skip_space(text, pos + 2), end)
        semicolon = text.find(";", after)
        return ("loop", [body]), (semicolon + 1 if semicolon >= 0 else end)
    depth = 0
    for i in range(pos, end):
        if text[i] in "([{":
            depth += 1
        elif text[i] in ")]}":
            depth -= 1
        elif text[i] == ";" and depth == 0:
            return ("stmt", " ".join(text[pos:i].split())), i + 1
    return ("stmt", " ".join(text[pos:end].split())), end


def split_top(text, operator):
    """text split at operator outside parentheses."""
    parts, depth, start, i = [], 0, 0, 0
    while i < len(text):
        if text[i] in "([{":
            depth += 1
        elif text[i] in ")]}":
            depth -= 1
        elif depth == 0 and text.startswith(operator, i):
            parts.append(text[start:i])
            start = i + len(operator)
            i = start
            continue
        i += 1
    parts.append(text[start:])
    return [part.strip() for part in parts]


def condition_value(condition, variable, value):
    """True, False, or None when it depends on more than variable being value."""
    condition = " ".join(condition.split())
    while condition.startswith("(") and paren_end(condition, 0) == len(condition):
        condition = condition[1:-1].strip()
    for operator in ("||", "&&"):
        parts = split_top(condition, operator)
        if len(parts) > 1:
            values = [condition_value(part, variable, value) for part in parts]
            if operator == "||":
                return True if True in values else (False if all(v is False for v in values) else None)
            return False if False in values else (True if all(v is True for v in values) else None)
    if condition.startswith("!") and not condition.startswith("!="):
        inner = condition_value(condition[1:], variable, value)
        return None if inner is None else not inner
    if condition in ("true", "false"):
        return condition == "true"
    name = re.escape(variable)
    compare = re.fullmatch(name + r"\s*(==|!=)\s*(\w+)|(\w+)\s*(==|!=)\s*" + name, condition)
    if compare is not None:
        operator = compare.group(1) or compare.group(4)
        other = compare.group(2) or compare.group(3)
        return (other == value) == (operator == "==")
    return None


def walk(statements, variable, value, actions, certain, trace):
    """Follows statements with variable equal to value. trace gets (action, certain) for
    each action reached in order. Returns what a return reached on every path gives, or
    None when the statements can end without one."""
    for statement in statements:
        kind = statement[0]
        if kind == "stmt":
            for name, pattern, _, _ in actions:
                if re.search(pattern, statement[1]):
                    trace.append((name, certain))
            returned = re.fullmatch(r"return\b\s*(.*)", statement[1])
            if returned is not None and certain:
                return returned.group(1)
        elif kind == "block":
            result = walk(statement[1], variable, value, actions, certain, trace)
            if result is not None:
                return result
        elif kind == "loop":
            walk(statement[1], variable, value, actions, False, trace)
        else:
            _, condition, then, otherwise = statement
            for name, pattern, _, _ in actions:
                if re.search(pattern, condition):
                    trace.append((name, False))
            taken = condition_value(condition, variable, value)
            if taken is None:
                walk(then, variable, value, actions, False, trace)
                if otherwise is not None:
                    walk(otherwise, variable, value, actions, False, trace)
                continue
            branch = then if taken else otherwise
            if branch is not None:
                result = walk(branch, variable, value, actions, certain, trace)
                if result is not None:
                    return result
    return None


def enum_values(text, name):
    """The names of enum name's values, in order, or None (also when one is given a value)."""
    match = re.search(r"\benum\s+" + re.escape(name) + r"\s*\{([^}]*)\}", text)
    if match is None:
        return None
    values = [value.strip() for value in match.group(1).split(",") if value.strip()]
    return None if any("=" in value for value in values) else values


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

    def orders(self):
        text = self.read("src/renderer/tr_light.cpp")[1]
        if text is None:
            return
        for function, first, then, what in ORDERS:
            found = function_body(text, function)
            if found is None:
                self.fail(function, f"tr_light.cpp: no definition of {function} (for {what})")
                continue
            a = re.search(first, found[1])
            b = re.search(then, found[1])
            if a is None or b is None or a.start() > b.start():
                self.fail(function, f"tr_light.cpp {function}: not {what}")
            else:
                self.ok(f"tr_light.cpp {function}: {what}")

    def build_view(self):
        """R_BuildDrawView notes what it did with each entity, for PoseOffViewModel."""
        text = self.read("src/renderer/tr_light.cpp")[1]
        if text is None:
            return
        found = function_body(text, "R_BuildDrawView")
        if found is None:
            self.fail("R_BuildDrawView", "tr_light.cpp: no definition of R_BuildDrawView")
            return
        body = found[1]
        reset = re.search(r"\bResetViewEntityPoses\s*\(", body)
        loop = re.search(r"\bfor\s*\([^;]*;\s*entityIndex\s*<\s*renderWorld\s*->\s*BackendNumEntityDefs", body)
        callback = re.search(r"->\s*callback\s*\([^;]*;\s*NoteViewCallback\s*\(\s*entityIndex\s*\)\s*;", body)
        instantiate = re.search(r"(\w+)\s*=\s*renderWorld\s*->\s*BackendInstantiateDynamicModel\s*\([^;]*;"
                                r"\s*NoteViewInstantiation\s*\(\s*entityIndex\s*,\s*(\w+)\s*\)\s*;", body)
        if reset is None or loop is None or reset.start() > loop.start():
            self.fail("R_BuildDrawView", "tr_light.cpp R_BuildDrawView: does not reset its notes before its entities")
        elif callback is None:
            self.fail("R_BuildDrawView", "tr_light.cpp R_BuildDrawView: does not note the callbacks it runs")
        elif instantiate is None or instantiate.group(1) != instantiate.group(2):
            self.fail("R_BuildDrawView", "tr_light.cpp R_BuildDrawView: does not note the models it instantiates")
        else:
            self.ok("tr_light.cpp R_BuildDrawView notes the callbacks it runs and the models it instantiates")

    def arguments(self):
        """Each argument of a decision comes from what its parameter means."""
        text = self.read("src/renderer/tr_light.cpp")[1]
        header = self.read("src/renderer/OffViewCasters.h")[1]
        if text is None or header is None:
            return
        before = len(self.failures)
        for function, decision, bound in ARGUMENTS:
            expected = [name for name, _ in bound]
            names = parameter_names(header, decision)
            if names != expected:
                self.fail(decision, f"OffViewCasters.h {decision} takes ({', '.join(names or [])}), not the"
                          f" ({', '.join(expected)}) this test binds its arguments to")
                continue
            found = function_body(text, function)
            if found is None:
                self.fail(function, f"tr_light.cpp: no definition of {function} (to call {decision})")
                continue
            start, body = found
            calls = [call for call in re.finditer(r"\b" + decision + r"\s*\(", body)]
            if not calls:
                self.fail(function, f"tr_light.cpp {function}: no call of {decision}")
            for call in calls:
                line = text.count("\n", 0, start + call.start()) + 1
                given = call_arguments(body, call.end() - 1)
                if len(given) != len(bound):
                    self.fail(function, f"tr_light.cpp:{line} {function}: {decision} with {len(given)} arguments,"
                              f" not {len(bound)}")
                    continue
                for (name, pattern), argument in zip(bound, given):
                    argument = " ".join(argument.split())
                    if not re.fullmatch(pattern, argument):
                        self.fail(function, f"tr_light.cpp:{line} {function}: {decision}'s {name} is `{argument}`,"
                                  f" not what it means (`{pattern}`)")
        if len(self.failures) == before:
            self.ok("tr_light.cpp gives the off-view decisions each argument from what its parameter means")

    def pose_work(self):
        """PoseOffViewModel does, for each answer of R_OffViewPoseWork, what it means."""
        text = self.read("src/renderer/tr_light.cpp")[1]
        header = self.read("src/renderer/OffViewCasters.h")[1]
        if text is None or header is None:
            return
        answers = [answer for answer, _, _, _ in POSE_WORK]
        values = enum_values(header, "offViewPoseWork_t")
        if values is None or sorted(values) != sorted(answers):
            self.fail("PoseOffViewModel", f"OffViewCasters.h offViewPoseWork_t is ({', '.join(values or [])}), not the"
                      f" ({', '.join(answers)}) this test walks PoseOffViewModel for")
            return
        found = function_body(text, "PoseOffViewModel")
        if found is None:
            self.fail("PoseOffViewModel", "tr_light.cpp: no definition of PoseOffViewModel")
            return
        body = found[1]
        statements = parse_statements(body, 1, len(body) - 1)
        assigned = [s for s in statements if s[0] == "stmt" and
                    re.fullmatch(r"const\s+offViewPoseWork_t\s+work\s*=\s*R_OffViewPoseWork\s*\(.*\)", s[1])]
        if len(assigned) != 1 or len(re.findall(r"\bwork\s*=[^=]", body)) != 1:
            self.fail("PoseOffViewModel", "tr_light.cpp PoseOffViewModel: does not take `work` once, from"
                      " R_OffViewPoseWork, at the top of its body")
            return
        before = len(self.failures)
        for answer, meaning, expected, returns in POSE_WORK:
            trace = []
            result = walk(statements, "work", answer, POSE_ACTIONS, True, trace)
            for name, _, does, do in POSE_ACTIONS:
                reached = [certain for action, certain in trace if action == name]
                if expected[name] == "no" and reached:
                    self.fail("PoseOffViewModel", f"tr_light.cpp PoseOffViewModel: for {answer} ({meaning}) it {does}")
                elif expected[name] == "may" and not reached:
                    self.fail("PoseOffViewModel", f"tr_light.cpp PoseOffViewModel: for {answer} ({meaning}) it never"
                              f" {does}")
                elif expected[name] == "yes" and True not in reached:
                    self.fail("PoseOffViewModel", f"tr_light.cpp PoseOffViewModel: for {answer} ({meaning}) it does not"
                              f" always {do}")
            order = [action for action, _ in trace if action in ("callback", "instantiate")]
            if "callback" in order and "instantiate" in order and order.index("callback") > order.index("instantiate"):
                self.fail("PoseOffViewModel", f"tr_light.cpp PoseOffViewModel: for {answer} it instantiates the model"
                          " before its render callback")
            if returns is not None and result != returns:
                outcome = f"returns {result}" if result is not None else "can end without a return"
                self.fail("PoseOffViewModel", f"tr_light.cpp PoseOffViewModel: for {answer} ({meaning}) it {outcome},"
                          f" not {returns}")
        if len(self.failures) == before:
            self.ok("tr_light.cpp PoseOffViewModel: for each answer of R_OffViewPoseWork, only what it means (none:"
                    " false; reuse: the view's snapshot; else the callback when the view ran none, then the snapshot)")

    def viewed(self):
        """MarkViewedEntities: a space culled whole is OVV_CULLED_WHOLE, a drawn one OVV_DRAWN, and a drawn one wins."""
        text = self.read("src/renderer/tr_light.cpp")[1]
        if text is None:
            return
        values = enum_values(text, "offViewViewed_t")
        if values is None or tuple(values) != VIEWED:
            self.fail("MarkViewedEntities", f"tr_light.cpp offViewViewed_t is ({', '.join(values or [])}), not"
                      f" ({', '.join(VIEWED)}) in that order, which MarkViewedEntities' Max needs (a drawn space wins)")
            return
        found = function_body(text, "MarkViewedEntities")
        if found is None:
            self.fail("MarkViewedEntities", "tr_light.cpp: no definition of MarkViewedEntities")
            return
        body = found[1]
        marks = list(re.finditer(r"(!\s*)?\(?\s*space\s*->\s*culled\s*\)?\s*\?\s*(\w+)\s*:\s*(\w+)", body))
        kept = re.search(r"\bint\s*&\s*viewed\s*=\s*offViewEntityViewed\s*\[\s*space\s*->\s*entityIndex\s*\]",
                         body) and re.search(r"\bviewed\s*=\s*Max\s*\(\s*viewed\s*,", body)
        if len(marks) != 1:
            self.fail("MarkViewedEntities", f"tr_light.cpp MarkViewedEntities: {len(marks)} marks from space->culled,"
                      " not one")
            return
        culled, drawn = marks[0].group(2), marks[0].group(3)
        if marks[0].group(1):
            culled, drawn = drawn, culled
        if (culled, drawn) != ("OVV_CULLED_WHOLE", "OVV_DRAWN"):
            self.fail("MarkViewedEntities", f"tr_light.cpp MarkViewedEntities: a space its scissor culled whole is marked"
                      f" {culled} and a drawn one {drawn}, not OVV_CULLED_WHOLE and OVV_DRAWN (ray tracing would"
                      " take the drawn ones again, or miss the ones culled whole)")
        elif not kept:
            self.fail("MarkViewedEntities", "tr_light.cpp MarkViewedEntities: does not keep the greatest mark of an"
                      " entity's spaces (viewed = Max( viewed, ... ) on offViewEntityViewed[ space->entityIndex ])")
        else:
            self.ok("tr_light.cpp MarkViewedEntities: a space culled whole is OVV_CULLED_WHOLE, a drawn one OVV_DRAWN,"
                    " and a drawn one wins")

    def results_used(self):
        """No decision is called as a statement of its own, its answer dropped."""
        before = len(self.failures)
        for rel in ("src/renderer/tr_light.cpp", "src/renderer/OffViewCasters.h"):
            text = self.read(rel)[1]
            if text is None:
                continue
            for name in DECISIONS:
                for call in re.finditer(r"\b" + re.escape(name) + r"\s*\(", text):
                    if is_definition(text, call):
                        continue
                    # what comes before it starts a statement: the end of one, a block, a
                    # condition's or a (void) cast's closing parenthesis, else or do
                    lead = text[:call.start()].rstrip()
                    ends_statement = lead == "" or lead[-1] in ";{})" or re.search(r"\b(?:else|do)$", lead)
                    if ends_statement and not self.is_declaration(text, call):
                        line = text.count("\n", 0, call.start()) + 1
                        self.fail("results", f"{Path(rel).name}:{line}: {name}'s answer is dropped")
        if len(self.failures) == before:
            self.ok("tr_light.cpp and OffViewCasters.h use every off-view decision they call")

    @staticmethod
    def is_declaration(text, call):
        """A prototype (`type name( params );`), not a call."""
        end = paren_end(text, call.end() - 1)
        line_start = text.rfind("\n", 0, call.start()) + 1
        lead = text[line_start:call.start()].strip()
        return end >= 0 and re.match(r"\s*;", text[end:]) is not None and \
            re.fullmatch(r"(?:[\w:<>]+[\s*&]+)+", lead + " ") is not None

    def backend(self):
        text = self.read("src/renderer/VulkanBackend.cpp")[1]
        if text is None:
            return
        # 1. In-view drawn opaque surfaces: check R_RayTracedSpaceShadows, skip excludeFromScene,
        #    and populate castsShadow / castsSunShadow before AppendRayTracingInstances.
        inview = re.search(r"rayTracingSurface\s*!=\s*NULL\s*&&[^{]*\{", text)
        if inview is None:
            self.fail("VulkanBackend", "VulkanBackend.cpp: no in-view rayTracingSurface block")
        else:
            inview_block = matching_block(text, inview.end() - 1) or ""
            inview_checks = (
                (r"\bR_RayTracedSpaceShadows\s*\(", "R_RayTracedSpaceShadows"),
                (r"!\s*shadowCasting\s*\.\s*excludeFromScene\b", "excludeFromScene check"),
                (r"\bMF_ONLYATMOSPHEREINTERACTION\b", "MF_ONLYATMOSPHEREINTERACTION"),
                (r"\.\s*castsShadow\s*=\s*!\s*onlyAtmos\s*&&\s*shadowCasting\s*\.\s*castsPointShadow\b",
                 "castsShadow from shadowCasting.castsPointShadow & !onlyAtmos"),
                (r"\.\s*castsSunShadow\s*=\s*shadowCasting\s*\.\s*castsSunShadow\b",
                 "castsSunShadow from shadowCasting.castsSunShadow"),
                (r"\bAppendRayTracingInstances\s*\(", "AppendRayTracingInstances"),
            )
            missing = [label for pat, label in inview_checks if not re.search(pat, inview_block)]
            if missing:
                self.fail("VulkanBackend", "VulkanBackend.cpp: in-view ray-tracing surface path lacks "
                          + ", ".join(missing))
            else:
                self.ok("VulkanBackend.cpp applies R_RayTracedSpaceShadows (excludeFromScene, castsShadow, "
                        "castsSunShadow) on in-view ray-traced surfaces")

        # 2. Shadow-only / off-view casters loop before R_RayTracingDrawView.
        use = re.search(r"view\s*->\s*rayTracingShadowCasters\s*\[", text)
        if use is None:
            self.fail("VulkanBackend", "VulkanBackend.cpp: nothing reads view->rayTracingShadowCasters")
            return
        block = enclosing_block(text, use.start()) or ""
        later_draws = [m for m in re.finditer(r"\bR_RayTracingDrawView\s*\(", text) if m.start() > use.start()]
        caster_checks = (
            (r"\bR_RayTracedSpaceShadows\s*\(", "R_RayTracedSpaceShadows"),
            (r"\bMF_ONLYATMOSPHEREINTERACTION\b", "MF_ONLYATMOSPHEREINTERACTION"),
            (r"\bcastsPointShadow\s*=\s*!\s*onlyAtmos\s*&&\s*shadowCasting\s*\.\s*castsPointShadow\b",
             "castsPointShadow from shadowCasting & !onlyAtmos"),
            (r"\bcastsSunShadow\s*=\s*shadowCasting\s*\.\s*castsSunShadow\b",
             "castsSunShadow from shadowCasting"),
            (r"\bshadowCasting\s*\.\s*excludeFromScene\b", "excludeFromScene"),
            (r"\.\s*shadowOnly\s*=\s*true\b", "shadowOnly = true"),
            (r"\.\s*castsShadow\s*=\s*castsPointShadow\b", "castsShadow"),
            (r"\.\s*castsSunShadow\s*=\s*castsSunShadow\b", "castsSunShadow"),
            (r"\bAppendRayTracingInstances\s*\(", "AppendRayTracingInstances"),
        )
        missing_caster = [label for pat, label in caster_checks if not re.search(pat, block)]
        if missing_caster:
            self.fail("VulkanBackend", "VulkanBackend.cpp: view->rayTracingShadowCasters loop lacks "
                      + ", ".join(missing_caster))
        elif not later_draws:
            self.fail("VulkanBackend", "VulkanBackend.cpp: view->rayTracingShadowCasters are read after"
                      " R_RayTracingDrawView")
        else:
            self.ok("VulkanBackend.cpp puts view->rayTracingShadowCasters in the scene as shadowOnly geometry"
                    " with R_RayTracedSpaceShadows limits, before R_RayTracingDrawView")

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
            elif cpp_masks[cpp_name] == 0 or cpp_masks[cpp_name] > 0xFF:
                self.fail("masks", f"{cpp_name} ({cpp_masks[cpp_name]:#x}) is outside 8-bit Vulkan instance mask")
            else:
                self.ok(f"{cpp_name} is lighting.comp's {shader_name} ({cpp_masks[cpp_name]:#x})")
        values = [cpp_masks[name] for name in MASKS.values() if name in cpp_masks]
        if any(a & b for i, a in enumerate(values) for b in values[i + 1:]):
            self.fail("masks", "the instance masks share bits")

        # Evaluate draw_raytracing.cpp's RayTracingInstanceMask expression across all 16 flag combinations.
        mask_fn = function_body(cpp, "RayTracingInstanceMask")
        mask_params = parameter_names(cpp, "RayTracingInstanceMask")
        if mask_fn is None or mask_params != ["geometry", "water"]:
            self.fail("masks", "draw_raytracing.cpp: no RayTracingInstanceMask(geometry, water) definition")
        else:
            ret = re.fullmatch(r"\{\s*return\s+([^;]+);\s*\}", mask_fn[1].strip())
            if ret is None:
                self.fail("masks", "draw_raytracing.cpp: RayTracingInstanceMask body is not a single return expression")
            else:
                expr = ret.group(1)
                solid = cpp_masks.get("RAY_TRACING_SOLID_INSTANCE_MASK", 0)
                water_bit = cpp_masks.get("RAY_TRACING_WATER_INSTANCE_MASK", 0)
                pt_bit = cpp_masks.get("RAY_TRACING_SHADOW_CASTER_INSTANCE_MASK", 0)
                sun_bit = cpp_masks.get("RAY_TRACING_SUN_SHADOW_CASTER_INSTANCE_MASK", 0)
                expr_ok = True
                for water in (False, True):
                    for shadow_only in (False, True):
                        for casts_shadow in (False, True):
                            for casts_sun in (False, True):
                                env = dict(cpp_masks)
                                env.update({
                                    "water": water,
                                    "geometry.shadowOnly": shadow_only,
                                    "geometry.castsShadow": casts_shadow,
                                    "geometry.castsSunShadow": casts_sun,
                                })
                                expected = water_bit if water else (
                                    (0 if shadow_only else solid) |
                                    (pt_bit if casts_shadow else 0) |
                                    (sun_bit if casts_sun else 0)
                                )
                                try:
                                    got = eval_mask_expr(expr, env)
                                except ValueError as exc:
                                    self.fail("masks", f"draw_raytracing.cpp RayTracingInstanceMask: {exc}")
                                    expr_ok = False
                                    break
                                if got != expected:
                                    self.fail("masks", f"draw_raytracing.cpp RayTracingInstanceMask"
                                              f"(water={water}, shadowOnly={shadow_only}, "
                                              f"castsShadow={casts_shadow}, castsSunShadow={casts_sun}) "
                                              f"evaluated to {got:#x}, expected {expected:#x}")
                                    expr_ok = False
                                    break
                            if not expr_ok:
                                break
                        if not expr_ok:
                            break
                    if not expr_ok:
                        break
                if expr_ok:
                    self.ok("draw_raytracing.cpp RayTracingInstanceMask evaluates cleanly across all 16 flag combinations")

        build_fn = function_body(cpp, "BuildAccelerationStructures")
        if build_fn is None:
            self.fail("masks", "draw_raytracing.cpp: no BuildAccelerationStructures definition")
        else:
            bbody = build_fn[1]
            call_mask = re.search(r"\bRayTracingInstanceMask\s*\(", bbody)
            skip_zero = re.search(r"\bif\s*\(\s*mask\s*==\s*0u?\s*\)\s*\{\s*continue\s*;\s*\}", bbody)
            acq_blas = re.search(r"\bAcquireBlasCacheEntry\s*\(", bbody)
            store_mask = re.search(r"\binstanceInput\s*\.\s*mask\s*=\s*mask\s*;", bbody)
            assign_mask = re.search(r"\binstance\s*\.\s*mask\s*=\s*input\s*\.\s*mask\s*;", bbody)
            if call_mask is None or skip_zero is None or acq_blas is None or store_mask is None or \
                    not (call_mask.start() < skip_zero.start() < acq_blas.start() < store_mask.start()) or \
                    assign_mask is None:
                self.fail("masks", "draw_raytracing.cpp BuildAccelerationStructures: does not compute mask with"
                          " RayTracingInstanceMask, skip mask == 0 before AcquireBlasCacheEntry, store"
                          " instanceInput.mask = mask, and set instance.mask = input.mask")
            else:
                self.ok("draw_raytracing.cpp BuildAccelerationStructures skips zero-mask instances before BLAS"
                        " acquisition and wires instanceInput.mask -> instance.mask")

        # Every ray lighting.comp traces, evaluating its mask expression rather than substring matching.
        definition = function_body(comp, "traceFilteredGeometry")
        tfg_params = parameter_names(comp, "traceFilteredGeometry")
        if definition is None or tfg_params is None or len(tfg_params) < 5:
            self.fail("shader", "lighting.comp: no traceFilteredGeometry(..., instanceMask, ...) definition")
            return
        tfg_mask_param = tfg_params[4]
        rq_in_tfg = 0
        for rq in re.finditer(r"\brayQueryInitializeEXT\s*\(", comp):
            line = comp.count("\n", 0, rq.start()) + 1
            in_tfg = definition[0] <= rq.start() < definition[0] + len(definition[1])
            if not in_tfg:
                self.fail("shader", f"lighting.comp:{line}: rayQueryInitializeEXT called outside traceFilteredGeometry")
                continue
            rq_in_tfg += 1
            rq_args = call_arguments(comp, rq.end() - 1)
            if len(rq_args) < 4:
                self.fail("shader", f"lighting.comp:{line}: rayQueryInitializeEXT with {len(rq_args)} arguments")
                continue
            rq_mask = " ".join(rq_args[3].split())
            for sentinel in (0x5A, 0xA5):
                env = dict(comp_masks)
                env[tfg_mask_param] = sentinel
                try:
                    val = eval_mask_expr(rq_mask, env)
                except ValueError as exc:
                    self.fail("shader", f"lighting.comp:{line}: rayQueryInitializeEXT mask `{rq_mask}`: {exc}")
                    break
                if val != sentinel:
                    self.fail("shader", f"lighting.comp:{line}: traceFilteredGeometry alters its instanceMask"
                              f" (`{rq_mask}` evaluated to {val:#x} for {sentinel:#x})")
                    break
        if rq_in_tfg == 0:
            self.fail("shader", "lighting.comp: traceFilteredGeometry does not call rayQueryInitializeEXT")
            return
        visibility = function_body(comp, "traceVisibility")
        vis_params = parameter_names(comp, "traceVisibility")
        if visibility is None or vis_params is None or len(vis_params) < 4:
            self.fail("shader", "lighting.comp: traceVisibility must take shadowMask as its 4th parameter")
            return
        shadow_param = vis_params[3]
        shadow_rays = other_rays = 0
        for call in re.finditer(r"\btraceFilteredGeometry\s*\(", comp):
            if is_definition(comp, call):
                continue
            args = call_arguments(comp, call.end() - 1)
            line = comp.count("\n", 0, call.start()) + 1
            if len(args) < 5:
                self.fail("shader", f"lighting.comp:{line}: traceFilteredGeometry with {len(args)} arguments")
                continue
            mask_expr = " ".join(args[4].split())
            in_visibility = visibility[0] <= call.start() < visibility[0] + len(visibility[1])
            if in_visibility:
                shadow_rays += 1
                for sentinel in (0x5A, 0xA5):
                    env = dict(comp_masks)
                    env[shadow_param] = sentinel
                    try:
                        val = eval_mask_expr(mask_expr, env)
                    except ValueError as exc:
                        self.fail("shader", f"lighting.comp:{line}: traceVisibility mask `{mask_expr}`: {exc}")
                        break
                    if val != sentinel:
                        self.fail("shader", f"lighting.comp:{line}: traceVisibility alters its shadowMask"
                                  f" (`{mask_expr}` evaluated to {val:#x} for {sentinel:#x})")
                        break
            else:
                other_rays += 1
                try:
                    val = eval_mask_expr(mask_expr, comp_masks)
                except ValueError as exc:
                    self.fail("shader", f"lighting.comp:{line}: non-shadow ray mask `{mask_expr}`: {exc}")
                    continue
                allowed = (comp_masks.get("SCENE_MASK"), comp_masks.get("WATER_MASK"))
                if val not in allowed:
                    self.fail("shader", f"lighting.comp:{line}: non-shadow ray mask `{mask_expr}` evaluated to"
                              f" {val:#x}, not SCENE_MASK or WATER_MASK")
        if shadow_rays == 0:
            self.fail("shader", "lighting.comp: traceVisibility traces no ray")

        sun_rays = point_rays = 0
        for call in re.finditer(r"\btraceVisibility\s*\(", comp):
            if is_definition(comp, call):
                continue
            args = call_arguments(comp, call.end() - 1)
            line = comp.count("\n", 0, call.start()) + 1
            if len(args) < 4:
                self.fail("shader", f"lighting.comp:{line}: traceVisibility with {len(args)} arguments")
                continue
            direction = " ".join(args[1].split())
            mask_expr = " ".join(args[3].split())
            try:
                val = eval_mask_expr(mask_expr, comp_masks)
            except ValueError as exc:
                self.fail("shader", f"lighting.comp:{line}: traceVisibility mask `{mask_expr}`: {exc}")
                continue
            if direction == "sunDirection":
                sun_rays += 1
                if val != comp_masks.get("SUN_SHADOW_CASTER_MASK"):
                    self.fail("shader", f"lighting.comp:{line}: sun shadow ray mask `{mask_expr}` evaluated to"
                              f" {val:#x}, not SUN_SHADOW_CASTER_MASK ({comp_masks.get('SUN_SHADOW_CASTER_MASK', 0):#x})")
            else:
                point_rays += 1
                if val != comp_masks.get("SHADOW_CASTER_MASK"):
                    self.fail("shader", f"lighting.comp:{line}: point-light shadow ray mask `{mask_expr}` evaluated"
                              f" to {val:#x}, not SHADOW_CASTER_MASK ({comp_masks.get('SHADOW_CASTER_MASK', 0):#x})")
        if sun_rays != 1 or point_rays < 1:
            self.fail("shader", f"lighting.comp: expected 1 sun and >=1 point shadow ray, found {sun_rays} sun,"
                      f" {point_rays} point")
        if len(self.failures) == before:
            self.ok(f"lighting.comp: mask expressions evaluated — {sun_rays} sun ray (SUN_SHADOW_CASTER_MASK),"
                    f" {point_rays} point ray(s) (SHADOW_CASTER_MASK), {other_rays} non-shadow rays"
                    " (strictly SCENE_MASK or WATER_MASK)")

    def sun_distance(self):
        """lighting.comp's sun shadow ray is RAY_TRACING_SUN_SHADOW_DISTANCE long."""
        cpp = self.read("src/renderer/draw_raytracing.cpp")[1]
        comp = self.read("base/vkprogs/raytracing/lighting.comp")[1]
        if cpp is None or comp is None:
            return
        constant = re.search(r"\bconst\s+float\s+RAY_TRACING_SUN_SHADOW_DISTANCE\s*=\s*([0-9.eE+-]+)f?\s*;", cpp)
        if constant is None:
            self.fail("sun distance", "draw_raytracing.cpp: no RAY_TRACING_SUN_SHADOW_DISTANCE")
            return
        distance = float(constant.group(1))
        front = function_body(cpp, "R_RayTracingSunShadowDistance")
        if front is None or not re.search(r"\bRAY_TRACING_SUN_SHADOW_DISTANCE\b", front[1]):
            self.fail("sun distance", "draw_raytracing.cpp: R_RayTracingSunShadowDistance does not give"
                      " RAY_TRACING_SUN_SHADOW_DISTANCE")
        lengths = []
        for call in re.finditer(r"\btraceVisibility\s*\(", comp):
            if is_definition(comp, call):
                continue
            args = call_arguments(comp, call.end() - 1)
            if len(args) >= 3 and " ".join(args[1].split()) == "sunDirection":
                lengths.append(" ".join(args[2].split()))
        if len(lengths) != 1:
            self.fail("sun distance", f"lighting.comp: {len(lengths)} sun shadow rays (traceVisibility along"
                      " sunDirection), not one")
            return
        try:
            shader = float(lengths[0].rstrip("fF"))
        except ValueError:
            self.fail("sun distance", f"lighting.comp: the sun shadow ray is {lengths[0]} long, not a number to"
                      " check against RAY_TRACING_SUN_SHADOW_DISTANCE")
            return
        if shader != distance:
            self.fail("sun distance", f"lighting.comp's sun shadow ray is {shader:g} long, draw_raytracing.cpp's"
                      f" RAY_TRACING_SUN_SHADOW_DISTANCE {distance:g}")
        else:
            self.ok(f"lighting.comp's sun shadow ray is RAY_TRACING_SUN_SHADOW_DISTANCE long ({distance:g})")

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
    checker.orders()
    checker.build_view()
    checker.arguments()
    checker.pose_work()
    checker.viewed()
    checker.results_used()
    checker.backend()
    checker.masks()
    checker.sun_distance()
    if args.compile:
        checker.compile()
    if checker.failures:
        places = list(dict.fromkeys(checker.failures))
        print(f"FAIL: {len(places)} place(s) do not cast as OffViewCasters.h decides: {', '.join(places)}")
        return 1
    print("PASS: animated models outside the view cast, with stencil shadows and ray tracing,"
          " as OffViewCasters.h decides")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
