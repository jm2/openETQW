#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Track the third-party libraries inside openETQW's release packages.

Every package bundles libraries a player's system does not update: SDL3 (all of
them), zlib (Windows), the Vulkan loader, Mesa's KosmicKrisp and its SPIRV-Tools
(macOS), glslangValidator (all of them) and the AppImage runtime. A fix in one of
them reaches players only when openETQW is rebuilt and released (SECURITY.md).
Each comes from a pinned source:

  .github/workflows/manual-release.yml   SDL3_TAG, the Linux packages' SDL3
  tools/build/prepare_macos_deps.py      SDL3, Vulkan-Loader, SPIRV-Tools and Mesa (macOS)
  tools/build/build_glslang.py           glslang
  tools/build/package_linux_appimage.py  appimagetool, whose runtime starts the AppImage
  tools/ci/vcpkg.ref                     the vcpkg commit Windows takes SDL3 and zlib from

This script compares the pins, and what upstream offers now, with
tools/ci/bundled_versions.txt, the versions the last published release shipped:

  python3 tools/ci/bundled_versions.py --check                    # the changes (Markdown); exit 3 if any
  python3 tools/ci/bundled_versions.py --write --release vX.Y.Z   # record a published release's pins

--write reads the pins at the release's tag, so run it once the release is published:
a release that failed or is still a draft never counts as shipped.

A library is listed when its pin moved since the release (fixed on main, not yet
released) or upstream has a newer release than the pin (the pin needs a bump). Exit
status 2: a pin, the tag or the baseline could not be read, or a source could not be
queried; no report is better than a wrong one. Upstream tags come from `git ls-remote`, Mesa's releases
from archive.mesa3d.org and vcpkg's ports from raw.githubusercontent.com, so no
token is needed. (Adapted from Transom's scripts/bundled-versions.py, GPL-3.0-or-later.)
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASELINE = Path("tools/ci/bundled_versions.txt")
VCPKG_REF = Path("tools/ci/vcpkg.ref")

# (source, package): (file holding the pin, pattern whose group 1 is the pinned
# version, (kind, upstream, pattern of an upstream release whose group 1 is its version))
PINNED: dict[tuple[str, str], tuple[str, str, tuple[str, str, str]]] = {
    ("linux", "SDL3"): (
        ".github/workflows/manual-release.yml", r"\bSDL3_TAG:\s*release-(\d+(?:\.\d+)+)\b",
        ("git", "https://github.com/libsdl-org/SDL.git", r"release-(\d+\.\d+\.\d+)")),
    ("macos", "SDL3"): (
        "tools/build/prepare_macos_deps.py", r'"SDL3":\s*\(\s*"[^"]+",\s*"release-(\d+(?:\.\d+)+)"',
        ("git", "https://github.com/libsdl-org/SDL.git", r"release-(\d+\.\d+\.\d+)")),
    ("macos", "Vulkan-Loader"): (
        "tools/build/prepare_macos_deps.py", r'"Vulkan-Loader":\s*\(\s*"[^"]+",\s*"v(\d+(?:\.\d+)+)"',
        ("git", "https://github.com/KhronosGroup/Vulkan-Loader.git", r"v(\d+\.\d+\.\d+)")),
    ("macos", "SPIRV-Tools"): (
        "tools/build/prepare_macos_deps.py", r'"SPIRV-Tools":\s*\(\s*"[^"]+",\s*"vulkan-sdk-(\d+(?:\.\d+)+)"',
        ("git", "https://github.com/KhronosGroup/SPIRV-Tools.git", r"vulkan-sdk-(\d+\.\d+\.\d+\.\d+)")),
    ("macos", "Mesa"): (
        "tools/build/prepare_macos_deps.py", r'\bMESA_VERSION\s*=\s*"(\d+(?:\.\d+)+)"',
        ("mesa", "https://archive.mesa3d.org/", r"mesa-(\d+\.\d+\.\d+)\.tar\.xz")),
    ("all", "glslang"): (
        "tools/build/build_glslang.py", r'\bGLSLANG_TAG\s*=\s*"(\d+(?:\.\d+)+)"',
        ("git", "https://github.com/KhronosGroup/glslang.git", r"(\d+\.\d+\.\d+)")),
    ("appimage", "appimagetool"): (
        "tools/build/package_linux_appimage.py", r'\bAPPIMAGETOOL_VERSION\s*=\s*"(\d+(?:\.\d+)+)"',
        ("git", "https://github.com/AppImage/appimagetool.git", r"(\d+\.\d+\.\d+)")),
}
# the vcpkg ports whose DLLs tools/build/package_release.py bundles (SDL3.dll, libz.dll)
VCPKG_PORTS = ("sdl3", "zlib")
VCPKG_RAW = "https://raw.githubusercontent.com/microsoft/vcpkg"

SOURCE_NAMES = {
    "linux": "Linux tar.xz and AppImage (`SDL3_TAG`)",
    "macos": "macOS app (`prepare_macos_deps.py`)",
    "all": "every package (`build_glslang.py`)",
    "appimage": "AppImage runtime (`package_linux_appimage.py`)",
    "vcpkg": "Windows (vcpkg at `tools/ci/vcpkg.ref`)",
}


class QueryError(Exception):
    pass


def version_key(version: str) -> list[int]:
    return [int(part) for part in re.findall(r"\d+", version)]


def git(root: Path, *args: str) -> str:
    env = dict(os.environ, GIT_TERMINAL_PROMPT="0")
    try:
        out = subprocess.run(["git", "-C", str(root), *args], capture_output=True, text=True,
                             encoding="utf-8", timeout=60, env=env, check=False)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise QueryError(f"git {' '.join(args)}: {e}") from e
    if out.returncode:
        raise QueryError(f"git {' '.join(args)}: exit {out.returncode}: {out.stderr.strip()[:300]}")
    return out.stdout


def read_file(root: Path, path: str | Path, release: str | None = None) -> str:
    """A tracked file in the working tree, or as it is at the release's tag."""
    if release is not None:
        return git(root, "show", f"refs/tags/{release}:{Path(path).as_posix()}")
    try:
        return (root / path).read_text(encoding="utf-8")
    except OSError as e:
        raise QueryError(f"{path}: {e}") from e


def read_pins(root: Path, release: str | None = None) -> dict[tuple[str, str], str]:
    pins = {}
    for key, (path, pattern, _) in PINNED.items():
        text = read_file(root, path, release)
        found = set(re.findall(pattern, text))
        if len(found) != 1:
            raise QueryError(f"{path}: expected one {key[1]} pin, found {sorted(found) or 'none'}")
        pins[key] = found.pop()
    return pins


def read_vcpkg_ref(root: Path, release: str | None = None) -> str:
    ref = read_file(root, VCPKG_REF, release).strip()
    if not re.fullmatch(r"[0-9a-f]{40}", ref):
        raise QueryError(f"{VCPKG_REF}: not a full commit SHA: {ref!r}")
    return ref


def fetch_text(url: str) -> str:
    if not url.startswith("https://"):
        raise QueryError(f"{url}: only https sources")
    request = urllib.request.Request(url, headers={"User-Agent": "openetqw-bundled-versions"})
    try:
        with urllib.request.urlopen(request, timeout=60) as response:
            return response.read().decode("utf-8", errors="replace")
    except OSError as e:
        raise QueryError(f"{url}: {e}") from e


def git_tags(url: str) -> list[str]:
    env = dict(os.environ, GIT_TERMINAL_PROMPT="0")
    try:
        out = subprocess.run(["git", "ls-remote", "--tags", "--refs", url], capture_output=True,
                             text=True, timeout=120, env=env, check=False)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise QueryError(f"git ls-remote {url}: {e}") from e
    if out.returncode:
        raise QueryError(f"git ls-remote {url}: exit {out.returncode}: {out.stderr.strip()[:300]}")
    return [line.split("refs/tags/", 1)[1] for line in out.stdout.splitlines() if "refs/tags/" in line]


def upstream_versions(kind: str, source: str, pattern: str) -> list[str]:
    if kind == "git":
        names = git_tags(source)
        versions = [m.group(1) for name in names if (m := re.fullmatch(pattern, name))]
    else:  # a release directory listing, such as archive.mesa3d.org
        versions = re.findall(pattern, fetch_text(source))
    if not versions:
        raise QueryError(f"{source}: no release matches {pattern}")
    return sorted(set(versions), key=version_key)


def newest(versions: list[str], pin: str) -> tuple[str, str]:
    """The newest release in the pin's series (its first two numbers), and the newest overall."""
    series = version_key(pin)[:2]
    in_series = [v for v in versions if version_key(v)[:2] == series]
    overall = max(versions, key=version_key)
    return (max(in_series, key=version_key) if in_series else pin), overall


def vcpkg_port_version(ref: str, port: str) -> str:
    text = fetch_text(f"{VCPKG_RAW}/{ref}/ports/{port}/vcpkg.json")
    try:
        manifest = json.loads(text)
    except ValueError as e:
        raise QueryError(f"vcpkg {port} at {ref}: {e}") from e
    for field in ("version", "version-semver", "version-date", "version-string"):
        if field in manifest:
            version = str(manifest[field])
            break
    else:
        raise QueryError(f"vcpkg {port} at {ref}: no version field")
    port_version = manifest.get("port-version", 0)
    return f"{version}#{port_version}" if port_version else version


def current(root: Path, release: str | None = None) -> dict[tuple[str, str], str]:
    """{(source, package): version} the next release would ship, or the release shipped."""
    found = read_pins(root, release)
    ref = read_vcpkg_ref(root, release)
    for port in VCPKG_PORTS:
        found[("vcpkg", port)] = vcpkg_port_version(ref, port)
    return found


def upstream(pins: dict[tuple[str, str], str]) -> dict[tuple[str, str], tuple[str, str]]:
    """{(source, package): (newest in the pin's series, newest overall)}; vcpkg: master's port."""
    latest = {}
    cache: dict[tuple[str, str, str], list[str]] = {}
    for key, (_, _, query) in PINNED.items():
        if query not in cache:
            cache[query] = upstream_versions(*query)
        latest[key] = newest(cache[query], pins[key])
    for port in VCPKG_PORTS:
        version = vcpkg_port_version("master", port)
        latest[("vcpkg", port)] = (version, version)
    return latest


def read_baseline(root: Path) -> dict[tuple[str, str], str]:
    rows = {}
    for number, line in enumerate(read_file(root, BASELINE).splitlines(), 1):
        if line.strip() and not line.startswith("#"):
            fields = line.split("\t")
            if len(fields) != 3 or not all(fields):
                raise QueryError(f"{BASELINE.as_posix()}:{number}: expected source<TAB>package<TAB>version")
            rows[(fields[0], fields[1])] = fields[2]
    return rows


def changes(base: dict[tuple[str, str], str], now: dict[tuple[str, str], str],
            latest: dict[tuple[str, str], tuple[str, str]]) -> list[tuple[str, str, str, str]]:
    """(source, package, at the last release, now) for every library that moved."""
    rows = []
    for key in sorted(now):
        released, pin = base.get(key), now[key]
        in_series, overall = latest[key]
        parts = []
        if released != pin:
            parts.append(f"pinned {pin}, not yet released")
        if version_key(in_series) > version_key(pin):
            parts.append(f"{in_series} in vcpkg master" if key[0] == "vcpkg" else f"{in_series} upstream")
        if version_key(overall) > max(version_key(pin), version_key(in_series)):
            parts.append(f"newest release {overall}")
        if parts:
            rows.append((key[0], key[1], released or "(not recorded)", "; ".join(parts)))
    return rows


def write_baseline(root: Path, now: dict[tuple[str, str], str], release: str) -> None:
    lines = [
        "# SPDX-License-Identifier: GPL-3.0-or-later",
        "#",
        "# The third-party libraries in openETQW's release packages, as pinned at the",
        "# last published release: tools/ci/bundled_versions.py --write --release <tag>",
        "# records them, and the daily Bundled libraries workflow (--check) opens an issue",
        "# when a pin or upstream moves. Source<TAB>package<TAB>version.",
        f"# Recorded from {release}.",
    ]
    lines += [f"{s}\t{p}\t{v}" for (s, p), v in sorted(now.items())]
    (root / BASELINE).write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None, root: Path = ROOT) -> int:
    ap = argparse.ArgumentParser(description=(__doc__ or "").split("\n\n")[0])
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="print what moved since the last release")
    mode.add_argument("--write", action="store_true", help="record a published release's pins")
    ap.add_argument("--release", metavar="TAG", help="with --write: the published release's tag")
    args = ap.parse_args(argv)
    if args.write != (args.release is not None):
        ap.error("--write needs --release TAG (the published release), and --release goes with --write")
    try:
        if args.write:
            try:
                git(root, "rev-parse", "--verify", "--quiet", f"refs/tags/{args.release}^{{commit}}")
            except QueryError:
                raise QueryError(f"no tag {args.release} here: record a release once it is published "
                                 "(and git fetch --tags)") from None
            now = current(root, args.release)
        else:
            now = current(root)
            base = read_baseline(root)
            latest = upstream(now)
    except QueryError as e:
        print(f"bundled_versions: {e}", file=sys.stderr)
        return 2

    if args.write:
        write_baseline(root, now, args.release)
        print(f"wrote {BASELINE.as_posix()} from {args.release} ({len(now)} libraries)")
        return 0

    rows = changes(base, now, latest)
    if not rows:
        print("No changes since the last release.")
        return 0
    print("| Library | Where | At the last release | Now |")
    print("|---|---|---|---|")
    for source, package, released, now_text in rows:
        print(f"| `{package}` | {SOURCE_NAMES[source]} | {released} | {now_text} |")
    # Not 1: that is what Python exits with when the script itself fails.
    return 3


if __name__ == "__main__":
    sys.exit(main())
