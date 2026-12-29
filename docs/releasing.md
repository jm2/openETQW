<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CI, packages and releases

openETQW's CI and release pipeline follows openQ4's (jm2/openQ4 b37b1456), with
one deliberate difference: **one macOS build**. openQ4 ships an OpenGL and a Metal
macOS build; openETQW's renderer defaults to Vulkan on every platform (Mesa's KosmicKrisp
over Metal on macOS) and falls back to OpenGL at run time, so there is one macOS app.

Both repositories are public since 2026-10-29, so the workflows below run on hosted
runners and fetch the companion anonymously. Before that, hosted CI had not run since
2026-09-24. Each workflow is checked with `actionlint`, and every step that can run on a
developer machine is a script under `tools/` that runs the same way locally.

## Validation profiles

`tools/validation/openetqw_validate.py` is the one build-and-check entry point for
CI, the release and developers (`validate_push.sh`/`.ps1`, `validate_pr.sh`/`.ps1`):

```sh
python3 tools/validation/openetqw_validate.py pr     # what a pull request runs
python3 tools/validation/openetqw_validate.py push   # what main runs
python3 tools/validation/openetqw_validate.py push --dry-run   # print the commands only
```

In order: the game build (`../openETQW-game/build`), the engine build (client,
dedicated server, tests), the unit suite, the integration suite (every test must
skip without retail data), `meson install` into `<build-dir>/install`, the
staged-payload checks, and the assetless dedicated-server smoke on the staged
binary. `pr` also fails when the run leaves the source tree dirty.

The staged-payload checks: the client, the dedicated server and exactly one game
module for the architecture; `base/vkprogs` equal to the tracked files (no shader
cache); the six licence texts every package carries; no symlinks or names that
differ only in case; on Linux the ELF machine, full RELRO, `BIND_NOW`, a
non-executable stack and a `$ORIGIN` RUNPATH on the engine; on macOS the Mach-O
architecture and the 11.0 minimum OS of every binary; on Windows `SDL3.dll` and
`libz.dll` (`z.dll` on zlib 1.3) next to the engine.

Options: `--sanitize address,undefined`, `--cross-file tools/cross/linux-arm64.ini
--arch arm64` (builds and checks, runs nothing), `--buildtype`, `--no-client`,
`--no-tests`, `--no-install`, `--no-smoke`, `--skip-game-build`, `--clean`,
`--meson-option KEY=VALUE`.

## Workflows

| Workflow | Trigger | What it does |
|---|---|---|
| `commit-validation.yml` | pull request | actionlint and shellcheck; script smoke (pyflakes, include case, Zero-SDK, integration skips, profile dry runs); the `pr` profile on Linux x64 GCC and Clang, Linux ARM64, macOS arm64, Windows x64 and ARM64; the `pr` profile under ASan+UBSan on Linux x64 Clang |
| `push-verification.yml` | push to `main` | the `push` profile on Linux x64 and ARM64, macOS arm64, Windows x64 and ARM64; publishes each staged payload as a tarball artifact (modes kept) |
| `linux-arm64-cross.yml` | pull request, push to `main` | the game and the engine cross-compiled for Linux ARM64 on an x64 runner, installed and checked |
| `macos-debug.yml` | manual | a debug build through the `push` profile, host diagnostics, an optional KosmicKrisp `vulkaninfo` probe; publishes the debug payload |
| `macos-sanitizer.yml` | manual | ASan+UBSan build, instrumentation check, unit suite and smoke |
| `manual-release.yml` | manual | version, packages for every platform, checks, changelog, GitHub release (a draft by default) |
| `bundled-libraries.yml` | daily, manual | the bundled libraries' pins and upstream releases against the versions recorded at the last release (`tools/ci/bundled_versions.py`); keeps one issue open listing what moved ([Bundled libraries](#bundled-libraries)) |

Every build job first runs `.github/actions/prepare`: it fetches `openETQW-game` at
the commit pinned in `tools/ci/companion.ref`; if it cannot (the companion was private
until 2026-10-29), the job skips its build steps and stays green. The repository variable `OPENETQW_COMPANION_REQUIRED=true` makes an
inaccessible companion an error. On Windows it installs SDL3, zlib, the Vulkan headers
and loader and pkgconf with vcpkg at the commit pinned in `tools/ci/vcpkg.ref`, not the
runner image's vcpkg, which lags and changes with no commit here. Legs marked
`experimental: true` report failures without failing the run; flip one once it has
passed on `main`.

## Packages

`tools/build/package_release.py` turns the staged tree into the package users
download. Every package carries the engine, the game module, `base/vkprogs`,
`glslangValidator` next to the engine (the renderer compiles its shaders at run time;
`tools/build/build_glslang.py` builds a pinned, static one), the libraries a user's
system may lack, `licenses/` (the GPL, the ET:QW SDK EULA, the third-party notices,
and one text per bundled binary) and a README.

| Platform | Release assets | Bundled libraries |
|---|---|---|
| Windows x64, ARM64 | `openetqw-<v>-windows-<arch>.zip`, `openetqw-<v>-windows-<arch>-setup.exe` (Inno Setup, per-user install) | SDL3 and zlib (vcpkg at `tools/ci/vcpkg.ref`), the MSVC runtime (the runner image's Visual Studio) |
| Linux x64, ARM64 | `openetqw-<v>-linux-<arch>.tar.xz`, `-debug.tar.xz` (split symbols), `openetqw-<v>-<x86_64\|aarch64>.AppImage` | SDL3 (the rest is the system's: Vulkan, OpenGL, zlib) |
| macOS arm64 | `openetqw-<v>-macos-arm64.dmg` when signed and notarized, else `openetqw-<v>-macos-arm64-unsigned.tar.gz` | SDL3 and the Vulkan loader for macOS 11.0, and the Vulkan driver, Mesa's KosmicKrisp with its SPIRV-Tools, for macOS 26.0 (it needs Metal 4; on an older macOS the engine starts on OpenGL), all built from pinned sources (`tools/build/prepare_macos_deps.py`); the packager checks that every library the app names is inside it and runs on 11.0, the driver and its SPIRV-Tools on 26.0 |

macOS is arm64 only: the owner dropped macOS x64 on 2026-09-30, and the universal2 candidate workflow and its assembler went with it. The macOS app is `openETQW.app` in the self-contained layout the engine expects
(`OpenETQWRuntimeLayout` = `self-contained-v1`): the engine's content in
`Contents/Resources/base`, the game module in `Contents/Frameworks`, KosmicKrisp found by
the Vulkan loader through `Contents/Resources/vulkan/icd.d`. KosmicKrisp replaced MoltenVK
on 2026-11-02 (owner; #417: about 3x the frame rate on an M1 Max). Without the Apple
signing secrets it is signed ad hoc; macOS then asks the user to allow it on first
launch.

Every package needs the retail data. Without `+set fs_basepath`, the engine searches
the usual install folders, Steam libraries and Wine/CrossOver prefixes, and on a client's
first run asks for the folder and stores the answer (`docs/compat-ledger.md` row 068;
the dialogs themselves have not been exercised by a test). On macOS it searches
`~/Library/Application Support/openETQW` before the other install folders, so the data's
`base/` contents can be copied into `~/Library/Application Support/openETQW/base` (a
folder chosen earlier at the first-run prompt, stored in `basepath.txt`, still wins). Users can also extract the
Linux or Windows package into their ET:QW directory, or pass
`+set fs_basepath <ET:QW directory>`. Each package's `README.txt` says this, and the
unsigned macOS tarball's README says how to clear the quarantine flag. Saves, configs and the shader
cache go to the per-user directory (`~/.local/share/openetqw`,
`$env:LOCALAPPDATA\openETQW`, `~/Library/Application Support/openETQW`).

## Bundled libraries

Every package bundles libraries a player's system does not update, each from a pinned
source: SDL3 (`SDL3_TAG` in the workflows for Linux, `tools/build/prepare_macos_deps.py`
for macOS, vcpkg for Windows), zlib (vcpkg, Windows), the Vulkan loader, Mesa's
KosmicKrisp and its SPIRV-Tools (`prepare_macos_deps.py`), glslangValidator
(`tools/build/build_glslang.py`) and the AppImage runtime (appimagetool,
`tools/build/package_linux_appimage.py`). Windows takes SDL3 and zlib from vcpkg at the
commit in `tools/ci/vcpkg.ref`. A fix in one of them reaches players only with a new
release.

`tools/ci/bundled_versions.txt` records the versions the last published release
shipped. `python3 tools/ci/bundled_versions.py --check` lists every library whose pin
moved since then, or whose upstream has a newer release than the pin, and exits 3 when
there is one; the daily **Bundled libraries** workflow runs it and keeps one issue open
with the list, commenting when the list changes. `--write --release vX.Y.Z` records the
pins at a published release's tag. The MSVC runtime is not tracked: it comes with the
runner image's Visual Studio.

## Making a release

Before the release, bring the bundled libraries up to date: `python3
tools/ci/bundled_versions.py --check` shows what moved. Bump a pin whose new release
fixes a security problem (a tag and its commit together, or the vcpkg commit in
`tools/ci/vcpkg.ref`) and merge it. Once the release is published, record what it
shipped: `git fetch --tags`, `python3 tools/ci/bundled_versions.py --write --release
vX.Y.Z`, and merge the updated `tools/ci/bundled_versions.txt`. Until then the daily
issue keeps listing a bumped pin as not yet released, which a failed or still-draft
release leaves true.

Run **Manual Releases** (`manual-release.yml`) from `main`:

- `bump_mode`: `auto` (from the size of the change since the last `v*` tag), `major`,
  `minor` or `patch`; or `version_override`.
- `companion_ref`: empty builds the pinned companion.
- `draft` (default **true**): the release gate in `STATUS.md` is not cleared, so
  releases stay unpublished drafts until the owner decides otherwise. A draft is not
  announced; publishing it later announces it.

The workflow computes the version, checks that an existing tag of that name points at
the commit being released, builds and validates every platform with the release
version stamped in (`version_track=stable`), packages, checks the exact asset set
(names, archive members, sizes and SHA-256), writes the changelog, and creates or
updates the GitHub release as a draft (a re-run turns it back into one,
retargets it to the commit and removes assets this run did not make). The assets
include the Windows PDB zips and `openetqw-<v>-SHA256SUMS.txt`, the checksum of every
other asset. Only when GitHub is shown to hold exactly those bytes does it set the
pre-release flag and, unless `draft` is set, publish. A release that is not a draft
also needs a successful Push Verification run for the exact commit.

Secrets and variables, all optional:

| Name | Effect when set |
|---|---|
| `OPENETQW_CROSS_REPO_TOKEN` | read access to the companion; not needed since it is public |
| `MACOS_DEVELOPER_ID_APPLICATION_CERTIFICATE_BASE64`, `MACOS_DEVELOPER_ID_APPLICATION_CERTIFICATE_PASSWORD`, `MACOS_DEVELOPER_ID_APPLICATION_IDENTITY`, `MACOS_NOTARY_APPLE_ID`, `MACOS_NOTARY_TEAM_ID`, `MACOS_NOTARY_APP_PASSWORD` | a Developer ID signed, notarized and stapled DMG instead of the unsigned tarball (all six are needed) |
