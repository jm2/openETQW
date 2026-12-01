#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Network-free unit test for tools/ci/bundled_versions.py (the daily Bundled
libraries check): reading the pins, the series logic, the change rows, the vcpkg
port versions, the baseline and the exit codes, with the upstream queries replaced
by fixed answers.

Plain Python (no pytest). Exit 0 when every check passes, 1 otherwise.
"""

from __future__ import annotations

import contextlib
import importlib.util
import io
import sys
from pathlib import Path

import private_dirs

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools" / "ci" / "bundled_versions.py"

FAILURES: list[str] = []
CHECKS = 0


def check(condition: bool, label: str, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if not condition:
        FAILURES.append(f"{label}{': ' + detail if detail else ''}")


def load():
    spec = importlib.util.spec_from_file_location("bundled_versions", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


PIN_FILES = {
    ".github/workflows/manual-release.yml": "env:\n  SDL3_TAG: release-3.4.16\n",
    "tools/build/prepare_macos_deps.py": (
        'SOURCES = {\n'
        '    "SDL3": ("https://github.com/libsdl-org/SDL.git", "release-3.4.16", "a" * 40),\n'
        '    "Vulkan-Loader": ("https://github.com/KhronosGroup/Vulkan-Loader.git", "v1.4.364", "b"),\n'
        '    "SPIRV-Tools": ("https://github.com/KhronosGroup/SPIRV-Tools.git", "vulkan-sdk-1.4.363.0", "c"),\n'
        '}\nMESA_VERSION = "26.2.4"\n'),
    "tools/build/build_glslang.py": 'GLSLANG_TAG = "16.6.0"\n',
    "tools/build/package_linux_appimage.py": 'APPIMAGETOOL_VERSION = "1.9.1"\n',
    "tools/ci/vcpkg.ref": "f" * 40 + "\n",
}
BASELINE = (
    "# comment\n"
    "all\tglslang\t16.6.0\nappimage\tappimagetool\t1.9.1\nlinux\tSDL3\t3.4.16\n"
    "macos\tMesa\t26.2.4\nmacos\tSDL3\t3.4.16\nmacos\tSPIRV-Tools\t1.4.363.0\n"
    "macos\tVulkan-Loader\t1.4.364\nvcpkg\tsdl3\t3.4.18\nvcpkg\tzlib\t1.3.2#2\n"
)
# upstream as it stood at the pins: nothing newer
TAGS = {
    "https://github.com/libsdl-org/SDL.git": ["release-3.4.16", "prerelease-3.5.1", "release-2.32.10"],
    "https://github.com/KhronosGroup/Vulkan-Loader.git": ["v1.4.364", "sdk-1.4.364.0"],
    "https://github.com/KhronosGroup/SPIRV-Tools.git": ["vulkan-sdk-1.4.363.0", "v2026.4"],
    "https://github.com/KhronosGroup/glslang.git": ["16.6.0", "main-tot"],
    "https://github.com/AppImage/appimagetool.git": ["1.9.1", "continuous"],
}
MESA_LISTING = ('<a href="mesa-26.2.3.tar.xz">x</a> <a href="mesa-26.2.4.tar.xz">x</a> '
                '<a href="mesa-26.2.4.tar.xz.sig">x</a> <a href="mesa-26.3.0-rc1.tar.xz">x</a>')
PORTS = {
    ("f" * 40, "sdl3"): '{"name": "sdl3", "version": "3.4.18"}',
    ("f" * 40, "zlib"): '{"name": "zlib", "version": "1.3.2", "port-version": 2}',
    ("master", "sdl3"): '{"name": "sdl3", "version": "3.4.18"}',
    ("master", "zlib"): '{"name": "zlib", "version": "1.3.2", "port-version": 2}',
}


def make_root(base: Path, name: str) -> Path:
    root = base / name
    for rel, text in PIN_FILES.items():
        (root / rel).parent.mkdir(parents=True, exist_ok=True)
        (root / rel).write_text(text, encoding="utf-8")
    (root / "tools/ci/bundled_versions.txt").write_text(BASELINE, encoding="utf-8")
    return root


def fake(bv, ports: dict | None = None, fail: bool = False, tags: dict | None = None,
         mesa: str = "") -> None:
    """Replace the upstream queries; `tags` and `mesa` add releases to the fixed answers."""
    ports = dict(PORTS if ports is None else ports)

    def git_tags(url: str) -> list[str]:
        if fail:
            raise bv.QueryError(f"git ls-remote {url}: offline")
        return TAGS[url] + (tags or {}).get(url, [])

    def fetch_text(url: str) -> str:
        if url == "https://archive.mesa3d.org/":
            return MESA_LISTING + mesa
        prefix = bv.VCPKG_RAW + "/"
        ref, _, rest = url[len(prefix):].partition("/ports/")
        return ports[(ref, rest.split("/")[0])]

    bv.git_tags = git_tags
    bv.fetch_text = fetch_text


def run(bv, root: Path, *args: str) -> tuple[int, str, str]:
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        status = bv.main(list(args), root=root)
    return status, out.getvalue(), err.getvalue()


def test_repository(bv) -> None:
    pins = bv.read_pins(ROOT)
    check(set(pins) == set(bv.PINNED), "repository: every pin is readable", str(sorted(pins)))
    check(bool(bv.read_vcpkg_ref(ROOT)), "repository: tools/ci/vcpkg.ref is a full SHA")
    tracked = set(bv.PINNED) | {("vcpkg", p) for p in bv.VCPKG_PORTS}
    check(set(bv.read_baseline(ROOT)) == tracked, "repository: the baseline records every tracked library",
          str(sorted(set(bv.read_baseline(ROOT)) ^ tracked)))
    check(set(bv.SOURCE_NAMES) == {s for s, _ in tracked}, "repository: every source has a name")


def test_versions(bv) -> None:
    check(bv.version_key("1.3.2#3") > bv.version_key("1.3.2#2"), "versions: port-version counts")
    check(bv.version_key("1.4") > bv.version_key("1.3.2#3"), "versions: 1.4 is newer than 1.3.2#3")
    check(bv.version_key("3.4.20#1") > bv.version_key("3.4.20"), "versions: a port revision is newer")
    check(bv.newest(["26.2.4", "26.2.8", "26.3.1"], "26.2.4") == ("26.2.8", "26.3.1"),
          "versions: newest in the series and overall")
    check(bv.newest(["16.6.0", "16.7.0"], "16.6.0") == ("16.6.0", "16.7.0"),
          "versions: no newer release in the series")
    check(bv.newest(["1.0.0"], "2.0.0") == ("2.0.0", "1.0.0"), "versions: a pin newer than every release")


def test_upstream_parsing(bv) -> None:
    fake(bv, tags={"https://github.com/libsdl-org/SDL.git": ["release-3.4.18"]})
    check(bv.upstream_versions("git", "https://github.com/libsdl-org/SDL.git", r"release-(\d+\.\d+\.\d+)")
          == ["2.32.10", "3.4.16", "3.4.18"], "upstream: release tags only, sorted")
    check(bv.upstream_versions("mesa", "https://archive.mesa3d.org/", r"mesa-(\d+\.\d+\.\d+)\.tar\.xz")
          == ["26.2.3", "26.2.4"], "upstream: Mesa tarballs, no release candidates, no duplicates")
    try:
        bv.upstream_versions("git", "https://github.com/AppImage/appimagetool.git", r"v(\d+\.\d+\.\d+)")
        check(False, "upstream: no matching release is an error")
    except bv.QueryError:
        check(True, "upstream: no matching release is an error")


def test_vcpkg(bv) -> None:
    fake(bv, {("r", "a"): '{"version": "3.4.20", "port-version": 1}', ("r", "b"): '{"version-date": "2026-11-01"}',
              ("r", "c"): '{"name": "c"}', ("r", "d"): "not json"})
    check(bv.vcpkg_port_version("r", "a") == "3.4.20#1", "vcpkg: version and port-version")
    check(bv.vcpkg_port_version("r", "b") == "2026-11-01", "vcpkg: version-date")
    for port in ("c", "d"):
        try:
            bv.vcpkg_port_version("r", port)
            check(False, f"vcpkg: port {port} is an error")
        except bv.QueryError:
            check(True, f"vcpkg: port {port} is an error")


def test_changes(bv) -> None:
    key = ("macos", "Mesa")
    check(bv.changes({key: "26.2.4"}, {key: "26.2.4"}, {key: ("26.2.4", "26.2.4")}) == [],
          "changes: nothing moved")
    check(bv.changes({key: "26.2.4"}, {key: "26.2.5"}, {key: ("26.2.5", "26.2.5")})
          == [("macos", "Mesa", "26.2.4", "pinned 26.2.5, not yet released")], "changes: an unreleased pin")
    check(bv.changes({key: "26.2.4"}, {key: "26.2.4"}, {key: ("26.2.8", "26.3.1")})
          == [("macos", "Mesa", "26.2.4", "26.2.8 upstream; newest release 26.3.1")], "changes: upstream moved")
    zlib = ("vcpkg", "zlib")
    check(bv.changes({}, {zlib: "1.3.2#3"}, {zlib: ("1.4", "1.4")})
          == [("vcpkg", "zlib", "(not recorded)", "pinned 1.3.2#3, not yet released; 1.4 in vcpkg master")],
          "changes: vcpkg master, an unrecorded library")


def test_main(bv, work: Path) -> None:
    root = make_root(work, "same")
    fake(bv)
    status, out, _ = run(bv, root, "--check")
    check(status == 0 and "No changes" in out, "main: nothing moved exits 0", out)

    root = make_root(work, "moved")
    fake(bv, {**PORTS, ("master", "zlib"): '{"version": "1.4"}'}, mesa='<a href="mesa-26.2.5.tar.xz">x</a>',
         tags={"https://github.com/libsdl-org/SDL.git": ["release-3.4.18"],
               "https://github.com/KhronosGroup/glslang.git": ["16.7.0"]})
    status, out, _ = run(bv, root, "--check")
    rows = [line for line in out.splitlines() if line.startswith("| `")]
    check(status == 3, "main: a move exits 3", str(status))
    check(len(rows) == 5, "main: one row per moved library (SDL3 twice, Mesa, glslang, zlib)", out)
    check(any("`zlib`" in r and "1.4 in vcpkg master" in r for r in rows), "main: the zlib row", out)

    root = make_root(work, "write")
    (root / "tools/build/build_glslang.py").write_text('GLSLANG_TAG = "16.7.0"\n', encoding="utf-8")
    fake(bv)
    status, out, _ = run(bv, root, "--write")
    text = (root / "tools/ci/bundled_versions.txt").read_text(encoding="utf-8")
    check(status == 0 and "all\tglslang\t16.7.0\n" in text and text.startswith("# SPDX-License-Identifier"),
          "main: --write records the current pins", text)

    root = make_root(work, "offline")
    fake(bv, fail=True)
    status, _, err = run(bv, root, "--check")
    check(status == 2 and "offline" in err, "main: a failed query exits 2", err)

    root = make_root(work, "missing-pin")
    (root / "tools/build/build_glslang.py").write_text("# no pin\n", encoding="utf-8")
    fake(bv)
    status, _, err = run(bv, root, "--write")
    check(status == 2 and "glslang" in err, "main: an unreadable pin exits 2 and writes nothing", err)
    check((root / "tools/ci/bundled_versions.txt").read_text(encoding="utf-8") == BASELINE,
          "main: the baseline is left alone")


def main() -> int:
    bv = load()
    test_repository(bv)
    test_versions(bv)
    test_upstream_parsing(bv)
    test_vcpkg(bv)
    test_changes(bv)
    work = private_dirs.make_private_dir("openetqw-bundled-versions-")
    try:
        test_main(bv, work)
    finally:
        private_dirs.remove_private_dir(work)
    for failure in FAILURES:
        print(f"FAIL: {failure}")
    print(f"bundled_versions: {CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
