<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Platform matrix (M7 release gate)

What has been verified on each platform: the latest full retail-data suite on record for each,
with its commits and result. The per-run evidence register (every row with its raw log) is kept
by the project's sessions outside this repository; this file carries the summary.

Last updated: 2026-12-30.

## Evidence levels

- **runtime**: the thing ran on that host and its own assertions or checks were read. The
  `CONTRIBUTING.md` level is given in parentheses when it is narrower (`map-loaded`,
  `match-tested`).
- **outcome-only**: an outcome was observed but not asserted by a test (a manual session, a
  screenshot review, a one-off measurement).
- **static**: no game execution; source, build, scan or validation checks only.

A skip (exit 77) is not a pass. A run on a software rasterizer (llvmpipe, no `/dev/dri`) is
not GPU evidence.

## Platform coverage

| Platform | Latest full retail suite on record | Date | Commits | Result |
|---|---|---|---|---|
| Linux arm64 | 77 tests | 2026-10-26 | `527c1ef` / `7fbdf80` | 76 OK, 0 FAIL, 1 SKIP (`cross-os`) on the post-merge leg at `-O2`. The 2026-10-28 run at `7031119` (79 OK, 0 FAIL, 1 SKIP) was reported but has not been recorded from its raw log yet |
| Linux x86_64 | 160 tests | 2026-12-29 | `main` `7823b0a` / game `c9e789b6` | 159 OK, 0 FAIL, 1 SKIP (`cross-os`, single-OS host) at `debugoptimized` on AMD Radeon RX 6400 / RADV + radeonsi Mesa 26.3.2 (`--no-suite soak`, `-j 1`): 154 OK under `SDL_VIDEO_DRIVER=offscreen` plus 5/5 PASS when re-run under `Xvfb` (`escape-menu`, `text-input-x11`, `menu-cursor`) and a clean working directory without stale untracked `base/*.cfg` (`reload-engine`, `fresh-profile-spec`); Phase F screenshot compare (`7823b0a` vs `6e672ee`, RT off & on, 44/44 views) and Linux x64 release package (`glslang 16.7.0` + `SDL3 3.4.22`) verified (#529) |
| Windows 11 x64 | 85 tests | 2026-11-14 | `main` `1cfd3f9` / game `b821709` | 77 OK, 0 FAIL, 8 SKIP. One skip is a setup skip, `cross-os` (no second host was used); the rest are platform skips: `client-server-timeout` (no SIGSTOP), `determinism-heap-fill` (no glibc), `reload-engine` (a new process on Windows), `text-input-x11` (Linux only), and `escape-menu`, `menu-cursor` and `video-modes` (they need an X display). The display was 640x480 (the session was disconnected) |
| Windows 11 arm64 | 80 tests | 2026-10-28 | `7031119` / `7fbdf80` | 78 OK, 0 FAIL, 2 SKIP; clean, and the first suite on Vulkan (no OpenGL/D3D12 fallback) |
| macOS arm64 | 161 tests | 2026-12-29 | `main` `4ba7c9fc` (`8046d973`) / game `c9e789b6` | 154 OK, 0 FAIL, 7 SKIP at `debugoptimized` on Apple M1 Max / KosmicKrisp Mesa `26.3.3` (`--no-suite soak`, `-j 1`, retail 1.5 data): primary run 153 OK, 1 FAIL (`seat-poses-devmap`, passed on rerun and root-caused/fixed by #555/#557 at `0482a828`), 7 platform/setup SKIP (`determinism-heap-fill`, `cross-os`, `escape-menu`, `text-input-x11`, `menu-cursor`, `video-modes`, `rt-build-prewarm`). Also verified: Phase F `--rt 0` screenshot compare (`8046d973` vs `6e672ee`, 22/22 views visually reviewed), active `r_vkValidation 1` at `160B` and `128B` push constants, MoltenVK `1.4.2` in-play smoke, and cold-cache `.app` release packages with Mesa `26.3.1` and `26.3.3` (#529, #556) |

A result stands for the commits named in its row, not for `main` today. The Linux x86_64
row (`7823b0a` / `c9e789b6`) covers Waves 0–2 and #542; the macOS arm64 row (`4ba7c9fc` /
`c9e789b6`) covers Waves 0–2, #542, and #553/#554. Directly afterward, #556 (`ad5262d9`,
macOS app Mesa `26.3.3` packaging pin) and test-only #557 (`0482a828`, `test_seat_poses.py`
fix for #555) landed with targeted `.app` / `seat-poses` verification, while subsequent
`#475` performance cuts (#558, #559) are logged in #529 for the final cross-platform
Phase F freeze. The Windows 11
x64 row (`2026-11-14`, `1cfd3f9`) covers the 0.1.0 fixes (#457, #459, #460, #462 and #464)
and predates the later November/v0.1.2 merges and the December 2026 burndown; the Linux
arm64 and Windows 11 arm64 rows also predate the LAN-session fixes (#363 to #412), seat
defaults (#450), 0.1.0 fixes, v0.1.2 merges, and the December 2026 burndown.

## Accepted test gaps

Checks the maintainer has closed without the runtime evidence a platform would normally need.
Each stays listed here until a test covers it.

| Check | Platform | What is missing | Decision |
|---|---|---|---|
| `reloadEngine` restarts the engine at the main menu (#420, #426) | Windows (x64 and arm64) | No runtime evidence for `Sys_Relaunch` on Windows: the `reload-engine` test skips there (exit 77; it can't follow the new process). Runtime on Linux x64 (ledger row 085) | Owner, 2026-11-05: "Document it as an accepted test gap and close." |
| Menus follow the system pointer; capture only in play (#382, #404) | Windows x64 | No recorded Windows run. The owner's own use is at most outcome-only, and it isn't recorded as evidence | Owner, 2026-11-05: "Pretty certain cursor is good" |
