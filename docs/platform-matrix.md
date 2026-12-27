<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Platform matrix (M7 release gate)

What has been verified on each platform: the latest full retail-data suite on record for each,
with its commits and result. The per-run evidence register (every row with its raw log) is kept
by the project's sessions outside this repository; this file carries the summary.

Last updated: 2026-11-14.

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
| Linux x86_64 | 112 tests | 2026-11-02 | `main` `2f8eb52` with #408, #410, #411 and #412 merged in / game #70 `5b59b20` | 110 OK, 0 FAIL, 2 SKIP (`cross-os`; `text-input-x11`, which needs Xvfb and xdotool on the host); clean |
| Windows 11 x64 | 85 tests | 2026-11-14 | `main` `1cfd3f9` / game `b821709` | 77 OK, 0 FAIL, 8 SKIP. One skip is a setup skip, `cross-os` (no second host was used); the rest are platform skips: `client-server-timeout` (no SIGSTOP), `determinism-heap-fill` (no glibc), `reload-engine` (a new process on Windows), `text-input-x11` (Linux only), and `escape-menu`, `menu-cursor` and `video-modes` (they need an X display). The display was 640x480 (the session was disconnected) |
| Windows 11 arm64 | 80 tests | 2026-10-28 | `7031119` / `7fbdf80` | 78 OK, 0 FAIL, 2 SKIP; clean, and the first suite on Vulkan (no OpenGL/D3D12 fallback) |
| macOS arm64 | 80 tests | 2026-10-28 | `7031119` / `7fbdf80` | 78 OK, 1 FAIL, 1 SKIP; the first GPU suite (MoltenVK). The failure, `mixed-caps` A10 (#335), is fixed by #336 at `ce94b9e`; not yet re-run as a full suite |

A result stands for the commits named in its row, not for `main` today. The Windows 11 x64
row is from after the 0.1.0 fixes (#457, #459, #460, #462 and #464) and covers everything
merged before them. The other four rows also predate everything merged from #413 on,
including the seat defaults (#450) and the 0.1.0 fixes. Since 2026-10-28, #336 (the macOS
`mixed-caps` failure), #340, #344, #345 and #346 have also merged.
The arm64 and macOS rows predate the LAN-session fixes of 2026-10-30 to 2026-11-02
(#363 to #412); the Linux x86_64 row covers them, apart from the last commit of #412, which
changes only its OpenGL vertex program and the minimap test's bound (both minimap tests
passed at that commit on the Linux x64, Windows x64 and Linux arm64 hosts).

## Accepted test gaps

Checks the maintainer has closed without the runtime evidence a platform would normally need.
Each stays listed here until a test covers it.

| Check | Platform | What is missing | Decision |
|---|---|---|---|
| `reloadEngine` restarts the engine at the main menu (#420, #426) | Windows (x64 and arm64) | No runtime evidence for `Sys_Relaunch` on Windows: the `reload-engine` test skips there (exit 77; it can't follow the new process). Runtime on Linux x64 (ledger row 085) | Owner, 2026-11-05: "Document it as an accepted test gap and close." |
| Menus follow the system pointer; capture only in play (#382, #404) | Windows x64 | No recorded Windows run. The owner's own use is at most outcome-only, and it isn't recorded as evidence | Owner, 2026-11-05: "Pretty certain cursor is good" |
| `acquire-ahead`, `failed-frame-uploads` and `abandon-acquired-image` (#463) | Linux x64 | No pass on a real display since 2026-11-02. On the private headless compositor these sessions use, FIFO pacing runs at about 15 frames a second and the tests fail; the tests are unchanged. Real-display coverage is Windows x64 at 1cfd3f9. A real-display run on Linux x64 is in the deferred-test ledger (decision 0006) | Owner, 2026-12-27, approving the burndown plan's Wave 0, which closes it into the ledger (`docs/burndown-plan.md` §3): "do all proposed work in the recommended order" |
