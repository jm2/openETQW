#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""offview-caster-sites (#536): src/renderer/tr_light.cpp takes the off-view shadow casters'
decisions from src/renderer/OffViewCasters.h, so animated models outside the view cast.

Before #536 the off-view pass (#128) skipped every entity with a render callback and
every dynamic model: an MD5 player or vehicle just outside the view cast no shadow into
it. What the decisions are is unit-tested in offview-casters; this checks, on the code
with comments and string contents left out, that tr_light.cpp uses them:
  GatherOffViewCasters  asks OffViewEntityKind which entities the view culled cast, and no
                        longer skips dynamic models or entities with a callback itself
  OffViewEntityKind     answers with R_OffViewCasterKind, under r_offViewAnimatedShadows
  AddOffViewShadows     asks R_OffViewLightStep what each light does with a group, and
                        poses an animated one for the first light that needs it
  PoseOffViewModel      runs the entity's render callback, then instantiates its model
  ShadowMayReachView    tests the shadow with R_PointShadowMayReachView and
                        R_ParallelShadowMayReachView

Usage: test_offview_caster_sites.py [tr_light.cpp]  (default: this checkout's)
Exit 0 pass, 1 fail.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TR_LIGHT = ROOT / "src" / "renderer" / "tr_light.cpp"
COMMENTS = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
STRINGS = re.compile(r'"(?:\\.|[^"\\\n])*"')

# function, patterns its body must hold, patterns it must not hold, what it does
SITES = (
    ("GatherOffViewCasters",
     (r"\bOffViewEntityKind\s*\(", r"\bOVC_ANIMATED\b", r"\bOVP_PENDING\b"),
     (r"IsDynamicModel\s*\(\s*\)\s*!=\s*DM_STATIC", r"->callback\s*!=\s*NULL"),
     "gathering the entities the view culled by their kind"),
    ("OffViewEntityKind",
     (r"\bR_OffViewCasterKind\s*\(", r"\br_offViewAnimatedShadows\s*\.\s*GetBool\s*\("),
     (),
     "taking the kind from OffViewCasters.h"),
    ("AddOffViewShadows",
     (r"\bR_OffViewLightStep\s*\(", r"\bOVL_POSE_AND_CAST\b", r"\bPoseOffViewGroup\s*\("),
     (),
     "posing an animated group for the first light that needs it"),
    ("PoseOffViewModel",
     (r"->callback\s*\(", r"\bBackendInstantiateDynamicModel\s*\("),
     (),
     "running the callback, then instantiating the model"),
    ("ShadowMayReachView",
     (r"\bR_PointShadowMayReachView\s*\(", r"\bR_ParallelShadowMayReachView\s*\("),
     (),
     "testing the shadow with OffViewCasters.h"),
)


def strip_code(text):
    # comments and string contents out, line count kept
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


def main(argv):
    path = Path(argv[1]) if len(argv) > 1 else TR_LIGHT
    raw = path.read_text(encoding="utf-8", errors="replace")
    text = strip_code(raw)
    failures = []
    if not re.search(r'^\s*#\s*include\s+"OffViewCasters\.h"', raw, re.M):
        print(f"  FAIL {path.name}: does not include OffViewCasters.h")
        failures.append("include")
    for function, required, forbidden, what in SITES:
        body = function_body(text, function)
        if body is None:
            print(f"  FAIL {path.name}: no definition of {function} (for {what})")
            failures.append(function)
            continue
        missing = [pattern for pattern in required if not re.search(pattern, body)]
        present = [pattern for pattern in forbidden if re.search(pattern, body)]
        if missing or present:
            detail = "; ".join([f"lacks {p}" for p in missing] + [f"still has {p}" for p in present])
            print(f"  FAIL {path.name} {function}: not {what} ({detail})")
            failures.append(function)
        else:
            print(f"  ok   {path.name} {function}: {what}")
    if failures:
        print(f"FAIL: {len(failures)} place(s) do not take OffViewCasters.h: {', '.join(failures)}")
        return 1
    print("PASS: tr_light.cpp takes its off-view casters, animated models among them, from OffViewCasters.h")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
