<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Burndown plan: the open issues, 2026-12-27

This is the order of work for every issue and PR open on 2026-12-27 in both repositories:
19 engine issues, the engine draft PR #318, game issue #75 and game PR #76. Engine `main`
is `6e672ee` (last merge 2026-12-13) and game `main` is `545c354`. v0.1.2 was published on
2026-12-11.

The full suite, the screenshot set and the cross-platform runs are deferred to the end of
the burndown (`docs/decisions/0006-cross-platform-test-waiver.md`). Until Phase F (§7), a PR
is tested by its targeted tests on its author's own host and by hosted CI. What it did not
run goes into the deferred-test ledger (§8).

The owner's answers of 2026-12-27 are in: the waiver also covers the author's own full suite,
#317's stage 2 is not planned, #475's exit criterion is as proposed in §6, and #416's retail
question is answered from the retail game code (§3.3). §10 lists them.

Revise this file as items land. Every claim about an issue below comes from the issue
thread or from reading `main` on 2026-12-27. Nothing here was run. §1's first table and
§10 were revised on 2026-12-28 (`fe556c9f` / `c9e789b6`), on 2026-12-29 after the Linux
x64 GPU/retail burndown and Phase F leg (`7823b0a` / `c9e789b6`), and again on 2026-12-30
after the macOS arm64 burndown, Phase F leg, Mesa `26.3.3` update, and initial `#475`
performance cuts (`26a12e57` / `c9e789b6`). Where that table differs from the waves below,
the table holds.

## 1. Where each item stands

### On 2026-12-30 (after Linux x64 and macOS arm64 burndown & Phase F legs)

All Linux x64 and macOS arm64 GPU/retail-data bugs in Waves 0–2, #542, #553, and #555 have
been resolved (except #505, closed unmerged after matching retail 1.5, and #463, parked for
a real connected display). Both the Linux x64 Phase F leg (`7823b0a` / `c9e789b6`: 159/159
runnable PASS, 0 FAIL, 1 SKIP `cross-os`, 44/44 RT0/RT1 screenshots, release package smoke)
and the macOS arm64 Phase F leg (`4ba7c9fc` (`8046d973`) / `c9e789b6`: 154/154 runnable
PASS, 0 FAIL, 7 platform/setup SKIP, 22/22 RT0 screenshots, active KosmicKrisp `160B`/`128B`
validation, MoltenVK `1.4.2` in-play smoke, cold-cache `.app` smokes with Mesa `26.3.1` &
`26.3.3`) are complete and posted on #529. Wave 4 macOS Mesa `26.3.3` landed in #556
(`ad5262d9`), `#555` landed in #557 (`0482a828`), and Wave 3 `#475` CPU cuts #558
(`dd25a13f`) and #559 (`26a12e57`) landed on `main` (logged in #529 for final cross-platform
Phase F verification across all five platforms, including Linux x64 and macOS arm64).
Everything remaining waits on Windows x64/arm64, Linux arm64, `cross-os`, final-freeze
re-checks of #558/#559, unlocked-display `#475` measurements, a real connected display
(#463), or the owner.

| Item | Landed | What is left | Waiting on |
|---|---|---|---|
| game #75, game #76 | game #76 merged as `c9e789b6`. game #75 is closed | — (the engine pins it: next row) | — |
| Engine pin and J6 | #523 (`22a2bf2b`): `tools/ci/companion.ref` is `c9e789b6`, and `bot-full-server-join` has J6. Verified on Linux x64 (5/5 fail at `545c354`, 5/5 pass at `c9e789b6`, Phase F full suite) and macOS arm64 (Phase F full suite pass) | J6 and full retail suite on Windows x64/arm64 and Linux arm64 (#529) | Phase F (other platforms) |
| #416 | #524; Escape menu verified against retail 1.5 on Linux x64; macOS arm64 Phase F verified `image-match`, `gui-aspect`, `bse-effects`, and 22/22 `--rt 0` screenshots (`escape-menu` skips without X11); closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #436, #456, #392 | Closed, their waived runs in the ledger | Machine-specific checks (#436 listener, #456 4K@200% GNOME, #392 real Xorg/non-US XKB) and arm64 audio runs | Phase F / owner |
| #317, #318 | Closed; `feat/render-portal-culling` and all four §3.6 stale branches deleted | — | — |
| #463 | — | Parked, unchanged (`acquire-ahead`, `abandon-acquired-image`, `failed-frame-uploads` passed under offscreen in Phase F Linux x64; still needs a real connected display) | A real, connected display |
| #478 | #527; verified on Linux x64 and macOS arm64 Phase F; closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #536 (from #527's review) | #541 (`r_offViewAnimatedShadows`, ledger row 074). Linux x64 32-player Canyon timing, RT shadow-only check, and determinism suite posted on #529 and #536; Phase F Linux x64 & macOS arm64 screenshots clean | Owner decisions on the 3 defaults (RT shadow-only meshes, off-view render callback, `r_offViewAnimatedShadows` default); follow-ups listed on #536; Phase F screenshots on remaining platforms | The owner, Phase F (other platforms) |
| #508 | #530; verified on Linux x64 and macOS arm64 Phase F; closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #510 | #531; verified on Linux x64 and macOS arm64 Phase F; closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #535 (from #531) | #538 (ledger row 089); verified on Linux x64 and macOS arm64 (`r_vkMaxPushConstantBytes 160` & `128` + `r_vkValidation 1`); closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #505 | Empirical retail 1.5 check on `ark` and `sewer` confirmed flat ambient only (matches OpenETQW OpenGL and Vulkan `main`). Draft #532 and #505 closed; recorded in `docs/compat-ledger.md` row 090 | — | — |
| #546 | #547 (`059f35e`): Vulkan parses `renderProgram` decls without an OpenGL shader backend. Verified on Linux x64 and macOS arm64; closed | Phase F runs on remaining platforms | Phase F (other platforms) |
| #484 | #549 (`7397bad`): `DrawText` clips only to the active clip stack, not the layout rect; HUD spare ammo reads `40 / 80` on Vulkan and OpenGL (`hud-minimap-mask` M4 verified on Linux x64 and macOS arm64). Closed | Phase F runs on remaining platforms | Phase F (other platforms) |
| #418 | Re-tested on macOS arm64 (KosmicKrisp `26.3.3`, 0x and 4x MSAA, `2560x1440` -> High preset -> `3456x2168` fullscreen -> windowed: `alpha=[255,255]`, 0 active Vulkan validation errors, clean render); closed with owner approval | — | — |
| #553 (found building on macOS) | #554 (`4ba7c9fc`): local `VulkanPortabilitySubset.h` ABI header for `Vulkan-Headers >= 1.4.370` (which removed `VK_KHR_portability_subset` from `vulkan_beta.h`). Verified with Homebrew `1.4.370.0`, pinned `1.4.372`, and MoltenVK `1.4.2` on macOS arm64; closed | Phase F runs on remaining platforms (rides final freeze) | Phase F (other platforms) |
| #555 (found in macOS Phase F) | #557 (`0482a828`): `test_seat_poses.py` re-marks `resetVehicle` when the badger respawns during the ~60 s `trojan`/`husky` checks. Verified on macOS arm64 (`seat-poses-devmap` & `seat-poses-listen`); closed | — | — |
| #482 | #528; verified on Linux x64 against retail 1.5 and on macOS arm64 Phase F screenshots (`canyon` hangar); closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #493 | #548 (`f69ded2`): Vulkan foliage lighting and dynamic interaction face culling match retail (`tree-culling` C3 verified on Linux x64 and macOS arm64). Closed | Phase F runs on remaining platforms | Phase F (other platforms) |
| #492 | #550 (`ab8048e`): MegaTexture moving-atlas mip count and OpenGL `GL_TEXTURE_MAX_LEVEL` clamp (`megatexture-mips`, `tree-culling` C4 verified on Linux x64 and macOS arm64). Closed | Phase F runs on remaining platforms | Phase F (other platforms) |
| #475 | #558 (`dd25a13f`, Vulkan GUI batching & pass-state cache: `-66%` GUI draws/frame; locked-display `sewer` hotspot non-acquire work `dt_p50 - acquire_ms` `-0.55 ms` un-sampled / `-0.46 ms` 4-run ABBA mean) and #559 (`26a12e57`, Vulkan raster lighting pass state cache: locked-display `sewer` non-acquire work `-0.22 ms`) | Unlocked-display 12-map baseline & exit-criterion runs (§6), remaining CPU/GPU cuts as needed, battle-length owner decision (§10), and final cross-platform Phase F full-suite + screenshot re-check (#529) | Unlocked macOS display, the owner, Phase F (all platforms) |
| #469 | #522 (glslang `16.7.0`, macOS Vulkan-Loader `1.4.372`, SPIRV-Tools `1.4.370.0`), #545 (`a1e62f6`: SDL3 `3.4.22` Linux/macOS; Windows vcpkg SDL3 `3.5.2#1` + zlib `1.4`), and #556 (`ad5262d9`: macOS app Mesa KosmicKrisp `26.3.3`, verified by cold-cache `.app` smoke and locked-display ABBA battle non-acquire work measurements vs `26.3.1`). Linux x64 and macOS arm64 release packages verified on retail data | Windows x64/arm64 and Linux arm64 release package smokes | Phase F (other platforms) |
| #495 | #533; verified passing (`frame-poses-join` PASS in Linux x64 and macOS arm64 Phase F) and closed | Phase F runs on remaining platforms | Phase F (other platforms) |
| #451 | Passed all three `seat-poses-*` tests in Linux x64 and macOS arm64 Phase F (macOS primary `seat-poses-devmap` failed on unrelated `#555` badger respawn with pivot gunner L4 clean, then passed on rerun and after `#557`) | Watch on remaining platforms | Phase F (other platforms) |
| #525 (from game #76's review) | #539; `bot-slot-reuse` verified on Linux x64 and macOS arm64 Phase F; closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #526 (from game #76's review) | #540; `bot-listen-host-load` verified on Linux x64 and macOS arm64 Phase F; closed (#529) | Phase F runs on remaining platforms | Phase F (other platforms) |
| #542 (found reading #541's code) | #551 (`7823b0a`): per-view `sdRayTracingViewSlot` isolation in `draw_raytracing.cpp` (`rt-multiview-isolation`, `rt-build-prewarm`, live RT validation). Closed | Phase F RT runs on Windows x64 | Phase F (other platforms) |
| #529 | The ledger: Linux x64 (`7823b0a` / `c9e789b6`) and macOS arm64 (`4ba7c9fc` / `c9e789b6`) Phase F legs complete; #558/#559 added to ledger for final Phase F freeze | Phase F on Windows x64/arm64, Linux arm64, `cross-os`, and final frozen re-check of #558/#559 across all five platforms | All platforms (remaining legs + final freeze) |

### On 2026-12-27 (when this plan was written)

| Item | State on 2026-12-27 | What is left | Where it goes |
|---|---|---|---|
| game #75, game #76 | The fix is in game #76 (`8cfc71e`). CI has passed every job once (macOS runners needed re-runs). The independent review's findings are answered. The full suite on macOS arm64: 135 OK, 1 FAIL (`vid-restart`, a locked screen, pre-existing), 7 SKIP | A merge. Then the engine PR with the pin and J6 in `bot-full-server-join`. J6 is not pushed to any branch | Wave 0 |
| #416 in-game menu black | Root cause found. The fix is on `fix/416-ingame-menu-background` (`dc2488c`, 2026-12-06): a built-in image matches whatever filter a material names. No PR yet, and the branch is 144 commits behind `main`. Retail's game code implies that its in-game menu has no 3D scene (§3.3) | A test and a PR. Then the owner may close #416, with the look at retail's menu in the ledger | Wave 0 |
| #318 (draft), #317 render portals | Stage 1 is parked on `feat/render-portal-culling`. `main` has had its own portal flood since #483 and #486 (`PortalFlood.h`), so that branch is superseded. Stage 2: not planned (owner, 2026-12-27) | #318 closed. #317 closes when this plan merges. The branch is to be deleted | Wave 0: done |
| #436 game audio | Code complete with #438, #439, #441 and #442. `sound-mix` and `sound-params` pass on Windows x64, macOS arm64 and Linux x64 | Only waived runs: both arm64 platforms, and a person listening | Wave 0: close, ledger |
| #456 LAN menus off screen | Fixed on `main` (#473, #474, game #74) | Only a waived run: confirmation on the owner's 3840x2160 panel at 200% | Wave 0: close, ledger |
| #392 X11 typed text | The cause is the test setup (a headless mutter's Xwayland). Under Xvfb, XTest typing works and is tested by `text-input-x11` (#405) | Only waived runs: a real keyboard on an Xorg desktop, and a non-US layout | Wave 0: close, ledger |
| #463 Linux acquire-ahead | Parked. On the headless compositor, FIFO presents run at about 15 fps. Windows x64 passed all three tests at `1cfd3f9`, but on a 640x480 virtual display (its session was disconnected) | A waived run on a real, connected display. And the issue's open question: whether the client's stop after injected failures under a slow compositor is an engine stall | Stays open, parked. Its runs go to the ledger |
| #478 MD5 bounds | Ground cover fixed (#490). Three MD5 sites still use `+=`: `src/renderer/Model.cpp:640`, `:1271`, `:1419` | `AddPoint` at all three sites, plus a culling check | Wave 1 |
| #505 polygon offset not lit | From reading: `DrawVulkanLightInteraction` sets the depth bias to 0 (`VulkanBackend.cpp:11776`) | The fix | Wave 1 |
| #508 glow stage lit | From reading: the interaction takes the first stage that has a texture (`VulkanBackend.cpp:11472`). The base pass instead scores the stages (`selectedImageScore`, `:6304`) and skips any that is switched off | The fix | Wave 1 |
| #510 bump/specular matrix | From reading: #500 gives the bump and specular maps the diffuse map's matrix. Four retail materials are affected | The fix | Wave 1 |
| #484 HUD spare ammo `40 / 8` | Seen on both renderers. Not investigated | A root cause and a fix | Wave 1 |
| #418 macOS fullscreen black after High | Filed under MoltenVK on 2026-11-02. #409 names it. The macOS driver has been KosmicKrisp since then. Not re-tested | A re-test, then a fix or a close | Wave 1 |
| #482 interiors too bright | The sun half is fixed (#486). The ambient half: canyon hangar 52.2 against retail's 43.9 | Ambient gated by indoor area | Wave 2 |
| #493 Vulkan trees too bright | #500 removed the outlines. Each bunch of leaves is still lit on its own (top 10% luma 101 against retail's 91) | A root cause and a fix | Wave 2 |
| #492 valley distant terrain grey | Both renderers. Six CVars ruled out | A root cause and a fix | Wave 2 |
| #475 macOS 120 fps | Battles run at a median of 138 to 145 fps. Eight of 12 maps have seconds below 119 (CPU-bound in sewer and refinery, GPU-bound in ark explosions; outskirts and volcano not looked at) | Perf work until the exit criterion in §6 holds (owner, 2026-12-27) | Wave 3 |
| #469 bundled library pins | The bot issue. Pins have drifted since v0.1.2 | One pin PR before the next release | Wave 4 |
| #495 A10 control flake | The negative control depends on the client's tick phase | A phase-independent control (owner's OK given 2026-12-27, rule 4, §10). It must still fail with `com_unlock_tickFrames 0` at the 3.3 ms bound plus the 1.0 ms margin | Phase F, first |
| #451 pivot gunner L4 flake | Seen once (1.56x against 1.5x), in the #381 family | Watch. Investigate if it fails again | Phase F, first |

## 2. Rules for the burndown

- **The waiver** is decision 0006. The author runs gate 1 and, for a runtime change, the
  targeted tests with retail data on their own host: the PR's own test that fails without
  the fix, the meson tests that exercise the changed code, and `vehicle-physics-golden` and
  `seat-gate` where gate 2 names them. Hosted CI builds every platform. The full suite, the
  screenshot set, and anything that needs another platform or a particular machine move to
  the ledger.
- **Small PRs.** One defect per PR, with a test that fails without it. Phase F will bisect
  over these merges, so size matters more than usual.
- **Bugs first** (`AGENTS.md`): Waves 1 and 2, then performance (Wave 3), then release
  work (Wave 4), then evidence (Phase F).
- **One PR in flight per lane** (§9). CodeRabbit allows about one review an hour, so more
  just queues up.
- **Visual bugs need a numeric test**, because the screenshot set no longer stands in for
  one. Where the defect is in a pure function (a stage choice, a matrix, a text layout, a
  bounds), factor that function out and unit-test it. Otherwise, use a client test that
  reads a captured frame or a counter, as the minimap and `sound-mix` tests do.

## 3. Wave 0: unblock and close (owner actions and ready merges)

1. **Merge decision 0006 and this plan.** Open the deferred-test ledger as one tracking
   issue, seeded from §8 (done: #529).
2. **game #76 → engine pin and J6.** Merge game #76. Then, on an engine branch:
   `python3 tools/ci/bump_companion.py --sha <merged game sha>`, plus J6 in
   `tests/test_bot_full_server_join.py`. Its PASS line says "back to back", not "same tick"
   (review finding 4). Write J6 from the game PR's description if the host that wrote it is
   offline. Review findings 2 and 3 (console `addbot` into a freed slot, and connects
   during a map load) are pre-existing: file each as its own issue. Both trace to engine code,
   so they are engine #525 and #526. Run on: macOS arm64.
   Ledger: J6 on Linux and Windows.
3. **#416.** The owner asked for the retail question to be checked in a container. The
   cloud container has no retail data and no GPU, so retail could not be run there. The
   retail 1.5 game code answers it instead:
   - At map start, `idGameLocal::OnPreMapStart` calls `PurgeMainMenuPartialMedia`
     (game `src/game/Game_local.cpp:3767`). That purges the partial-load images of the
     main menu's models (`PurgeMainMenuPartialMedia`, `:11082`): the Earth, the stars and
     the Strogg fleet, as `src/game/guis/UserInterfaceLocal_Script.cpp:271` names them.
   - Those images come back only when the map is over: `MapShutdown` calls
     `LoadMainMenuPartialMedia( false )` (`:4228`). The only other load is the blocking one
     in `Init` (`:2390`).
   - So, as retail's game code implies, its in-game menu has no background scene to draw
     for the whole map. The `partialLoad` window's opaque black cover over the scene
     (traced on the issue, 2026-11-05) is what retail would show.
   - Our engine stubs out the purge, the load and `IsFinishedPartialLoading`
     (`src/renderer/Model.cpp:367-369`). That is why the scene can be seen at all, under the
     cover, once Apply's defaulted `_white` copy stops the cover from drawing.

   This is read from code, not seen on screen. A look at retail's Escape menu goes to the
   ledger. The fix on the branch is still needed, because it is what stops Apply from
   taking the cover away. Merge `main` into `fix/416-ingame-menu-background` (no rebase,
   rule 2). Add a unit or client test showing that a second request for `_white` with
   another repeat returns the same image. Open the PR. The test plan says the in-game menu
   stays black after Apply, as retail's game code implies. The PR refers to #416 without
   closing it: the owner closes it, with the look at retail's menu in the ledger (rule 8).
   Run on: macOS arm64.
4. **Close** #436, #456 and #392 (the owner's go-ahead, 2026-12-27, §10). Their code is
   done, and what is left of each is waived runs, which go to the ledger. **#463 stays
   open**, parked, for its engine-stall question. Its only Windows x64 pass was on a
   virtual display, so it gets no accepted-test-gap row; its runs go to the ledger.
5. **#317: no** (owner, 2026-12-27). Stage 2 would be a network and gameplay change
   (snapshot culling, `AreasAreConnected` for the game), and no measurement asks for it.
   `docs/render-portals.md` records the answer. #482's ambient half doesn't need stage 2
   (Wave 2). #318 is closed. #317 closes when this plan merges. `feat/render-portal-culling`
   is to be deleted.
6. **Stale branches** with no open PR, for the owner to delete:
   `fix/390-aas-sample-density` and `fix/ark-retail-aas-gap` (#390 is closed and #399 was
   closed unmerged), and `fix/417-macos-point-size` (#417 is closed and #422 was closed
   unmerged).
   Since 2026-12-27 also `fix/416-ingame-menu-background`: every commit of it is in `main`
   (#524 landed the fix from `claude/416-builtin-image-match`). The owner chose "Watch and
   delete", but GitHub refuses a cloud session's push to any branch but its own, so all five
   are still there on 2026-12-28.

## 4. Wave 1: bugs with a known or likely cause

Each is one PR on the author's host, with Phase F's runs logged in the ledger.

- **#478 MD5 bounds (S).** Use `AddPoint` at `Model.cpp:640`, `:1271` and `:1419`. Add a unit
  test that builds a surface from three points and expects their bounds. Risk: culling that
  never ran starts to run. On their own host, the author checks animated players and vehicles
  at the eight compass angles and from above (`Model_Stuff.cpp` records an earlier culling
  test that rejected visible ground cover). Do this before #475: MD5 models that can be
  culled cost less in battles.
- **#505, #508, #510: the Vulkan interaction pass (M, one lane, in sequence).** All three
  are in `DrawVulkanLightInteraction` (`VulkanBackend.cpp:11371`), so they share a lane to
  avoid conflicts:
  1. **#508:** pick the stage with the base pass's scorer (`selectedImageScore`, `:6304`),
     which skips stages that are switched off and prefers one with a diffuse map. Unit
     test: `volcano/reactor` in the form a glow stage plus a material-level `diffusemap`.
  2. **#510:** give the bump, diffuse and specular maps a matrix each, as
     `interaction/basic_vertex.inc` and the OpenGL path do. Unit test: the four materials
     named in the issue.
  3. **#505:** use `SetVulkanPolygonOffset` in the interaction, ambient and fog passes, in
     place of the zero at `:11776`. Test: a client counter or capture on
     `wall_plaster08_256_offset` (ark).

  Run on: a Vulkan raster host (Linux x64, or Windows x64 with ray tracing off). Check the
  outskirts windows from #508's comment while there.
- **#484 HUD ammo (S–M).** Measure the `40 / 80` string's width from `GuiFont`'s
  `GetTextDimensions` against the HUD window's rect, and read how retail's 1.5 data sizes
  that window. The likely cause is that our advances are wider than retail's, so the text
  is truncated or clipped. Add a `GuiTextLayoutTest` case that fails today. Run on: Linux x64
  (the host with a retail 1.5 client for comparison).
- **#418 macOS fullscreen black (S, then M if it reproduces).** Re-test on `main` with
  KosmicKrisp and with #416's image fix. Both the driver and the image fix touch the path
  that Apply exercises. If it still reproduces, probe what the in-place resize leaves at the
  old size (the issue's hypothesis). If it doesn't, the owner closes it. Run on: macOS arm64.

## 5. Wave 2: bugs that need a root cause

- **#482 ambient (M).** #486 keeps the sun out of the indoor areas (`37c72a4`). Gate the
  atmosphere's ambient by the same area classification, inside the renderer. The game-facing
  `AreasAreConnected` stub stays as it is, so the #317 decision isn't needed. Test: the
  hangar's mean brightness in a client capture, bounded against retail's 43.9 with a
  tolerance written down before the fix (rule 4). Run on: Linux x64.
- **#493 Vulkan trees (M).** Start after #510 merges, because foliage takes its matrices from
  `foliage_vertex.inc`. Compare the per-vertex normal and tangent inputs of the Vulkan
  foliage interaction with the OpenGL path's. Retail's crown is smoothly shaded, which
  points at normals, not at the texture. Test: the top-10% luma over the tree's pixels from
  the issue's view, against the OpenGL path. Run on: the interaction lane's host.
- **#492 valley distant terrain (M, unknown).** Find the surface at those pixels with the
  material and surface info CVars. Both renderers show it, so look at the front end first:
  megatexture LOD, terrain patches or imposters (`r_skipImposters 1` didn't change it).
  Run on: Linux x64.

## 6. Wave 3: macOS performance (#475)

**The exit criterion** (owner, 2026-12-27): on every one of the twelve maps, the issue's
16-bot battle runs at a median of at least 138 fps, with no more than 2 seconds below 119.
It is measured fullscreen at the panel's size with 4x MSAA and no frame cap, on the Apple M1
Max, by the issue's method (whole seconds from `com_logFrameTiming`). #475 closes when all
twelve maps meet it. The run's length is not yet fixed (§10, still owed): the 2026-12-08
runs were about 67 seconds, sewer's 129, and 2 seconds below 119 is easier to meet in a
shorter run. On the 2026-12-08 numbers, refinery (17 seconds below 119, before #515's fix), outskirts
and ark (12 each), sewer (8), volcano (6), island (4) and area22 (3) don't yet. Then:

1. Refinery and sewer, where the CPU is the limit (about 8.5 to 9.5 ms a frame). Profile
   the view build (40%, effects 13%) and the draw recording (35%), one cut per PR.
2. Ark's explosions on the GPU: see-through effects (about 6 ms) and the explosions' lights
   (3 to 4 ms).
3. Outskirts and volcano: measure first.

Every cut is a runtime change with a frame-timing measurement before and after, on the
macOS arm64 host. Any cut that changes what is drawn also gets a ledger row for the
screenshot set.

## 7. Wave 4 and Phase F: release prep, then the deferred testing

**Wave 4: #469 pins (S), in two PRs.**
- **The pin PR (lane D):** glslang 16.7.0, SDL3 3.4.22 (the Linux packages and the macOS
  app), SPIRV-Tools 1.4.370.0 and Vulkan-Loader 1.4.372 (the macOS app), and
  `tools/ci/vcpkg.ref` with sdl3 3.4.22 on Windows. It is a packaging change: it changes no
  engine or game source, and hosted CI builds every platform with the new pins. Its
  packages' runs go to the ledger.
- **The Mesa PR (lane A):** Mesa 26.3.3 for the macOS app. The macOS host measures a battle
  before and after, because a Mesa minor once cost 70% (#475). It merges only after that
  measurement.

SDL3 3.5 on Windows and zlib 1.4 are bigger steps. Hold them until the owner decides
(§10, still owed). The release build already validates every platform (`manual-release.yml`).

**Phase F, in order:**
1. **Fix the flakes first**, so the final runs read cleanly:
   - **#495:** make the A10 negative control independent of the tick phase, for example
     by measuring over several connections. This changes a check, so the PR quotes the
     owner's OK (rule 4).
   - **#451:** investigate only if it fails again.
2. **Freeze** one pair of commits (engine and game `main`). Nothing merges until step 5
   passes, except fixes for regressions found here.
3. **Full retail suite on all five platforms** (Linux x64, Linux arm64, Windows x64,
   Windows arm64, macOS arm64), one suite per host at a time (rule 7). Also `cross-os`
   with at least one arm64 pair.
4. **Screenshot set on every platform** (Windows x64 with ray tracing on and off): the
   baseline is engine `6e672ee` and game `545c354`, and the compare is the frozen pair.
   Look at every sheet (gate 2's own rule). Also compare against retail
   (`docs/retail-comparison.md`) for the views in #482, #484, #492, #493 and #508.
5. **Work through the ledger** (§8), item by item.
6. **A regression:** bisect over the waived merges, file an issue and fix it. The fix makes
   a new frozen pair, and steps 3, 4 and 5 run again at it: the full suite and the
   screenshot set on every platform, and every ledger item. The one exception: a fix whose
   changed files are built on one platform only (for example under `src/sys/osx/` or
   `src/sys/win32/`) re-runs steps 3 and 4 on that platform only, and the ledger items that
   name that platform. The other platforms build the same code at both pairs, so their
   results stand. Hosted CI still builds every platform at the new pair, and the PR names
   the exception.
7. **Records:** `docs/platform-matrix.md` (every row is older than 2026-11-14 today),
   `STATUS.md` (last updated 2026-11-02, with a stale open-bugs list), and the release notes.
   Then the next release.

## 8. Deferred-test ledger (seed)

It is kept in the tracking issue, #529. A PR merged under decision 0006 adds one line in this form:
PR, the platforms it ran on, what is owed.

| From | Owed |
|---|---|
| game #76 / engine J6 | `bot-full-server-join` with J6 on macOS arm64, Windows x64 and an arm64 host. Linux x64 ran it on 2026-12-29 (#523): 5/5 fail at the old pin, 5/5 pass at the new one |
| #436 | `sound-mix` and `sound-params` on Windows arm64 and Linux arm64. A person listening against retail |
| #456 | The owner's 3840x2160 panel at 200% on GNOME: the menus fit at 16:9, and a chosen resolution takes effect |
| #392 | A real keyboard on an Xorg desktop. A non-US XKB layout |
| #463 | `acquire-ahead`, `failed-frame-uploads` and `abandon-acquired-image` on a real, connected display (the owner, 2026-11-14: desktop runs go to the Windows session). Then the issue's engine-stall question |
| #416 | Retail 1.5's in-game Escape menu, looked at: black over the scene, as its game code implies |
| every runtime PR under 0006 | The full suite (Phase F step 3) |
| every graphics PR under 0006 | The Phase F screenshot compare (step 4) |
| `docs/platform-matrix.md` | A full suite on all five platforms (step 3) |

## 9. Lanes

Each host's session runs one lane, and its PRs are tested on that host. Items that need no
retail data or GPU (decision records, docs, the #469 pin PR without Mesa, the tracking
issue) can go to any session. So can fixes whose test runs without retail data. Their
targeted retail-data tests go to the ledger when no host runs them (decision 0006).

| Lane | Host | Order |
|---|---|---|
| A | macOS arm64 | game #76 → engine pin and J6 → #416 PR → #418 → #475 (Wave 3) → #469's Mesa PR and its measurement |
| B | Linux x64 | #484 → #482 ambient → #492 → Phase F flakes (#495, #451) |
| C | Vulkan raster (Windows x64 with ray tracing off, or a second Linux x64 session) | #478 → #508 → #510 → #505 → #493 |
| D | any (no retail data) | decision 0006, the ledger (#529), the #469 pin PR (no Mesa), filing the issues from game #76's review |

Dependencies across lanes: game #76 before the engine pin. #510 before #493. #416's fix
before #418's re-test. #478 before #475's CPU work. `AreasAreConnected` stays a stub
(#317: no). All of Waves 1 to 4 before Phase F step 2.

## 10. Decisions

**Made (owner, 2026-12-27).** All in one cloud session, the one that wrote this plan:
https://claude.ai/code/session_013Hcu7HgKEhMSTh3oEhRVYa. Its questions were multiple choice; each answer below quotes the
question, the option the owner chose and that option's text.
- **Decision 0006:** "Waive all cross-platform local/screenshot tests that the docs say are
  required [...]". Then, on the author's own full suite: "waiver yes for tests".
- **Cloud-session PRs:** "What should happen to those?" (their targeted retail-data tests),
  chose "Defer to Phase F": "Widen 0006: PRs written in a cloud session add their targeted
  retail-data tests to the ledger, and merge on compile, unit tests, CI and review." Such a
  PR still runs its failing-without-the-fix test (decision 0006).
- **#317:** "317 no".
- **#475:** "475 sounds good" (the exit criterion, §6).
- **#416:** "416 please verify yourself in a container". Answered from retail's game code
  (§3.3).
- **#495:** "Rule 4 needs your OK for any change to a check. OK to change it?", chose "Yes,
  redesign it": "It measures over several connections or phases. The bound itself (3.3 ms
  + 1.0 ms) stays."
- **Merges:** "Should I merge PRs myself once their gates are met (CI green, review findings
  answered), starting with #521 and game #76?", chose "You merge them": "You delegate
  merging to me once each PR's gates are met. The GitHub proxy may still refuse a merge
  from here." The scope is that session's PRs for this plan, with #521 and game #76. It
  passes to no other session.
- **Branches:** chose "Per-fix branches": "You allow me to push branches named
  claude/<issue>-<topic>, one PR each."
- **The plan, in order:** "do all proposed work in the recommended order: use as many
  subagents as useful/necessary". That covers closing #436, #456 and #392 into the ledger
  (§3.4).

**Made (owner, 2026-12-27 and 2026-12-28)**, in the same session, during the burndown:
- **Stale branches:** "Watch PR #521 for CI and review comments, and delete the four stale
  branches?", chose "Watch and delete". The cloud session's deletes were refused; all five
  branches (with `feat/render-portal-culling`) were deleted on 2026-12-29.
- **#527 (#478):** "Should #527 merge as it is, or keep CPU-skinned surfaces unculled under
  ray tracing for now?", chose "Merge 527 as is". Its loss of off-view shadows became #536
  (ledger row 074, #537), which #541 fixed.
- **#532 (#505):** "For #532: hold it until someone checks retail on ark, or merge it as is
  with a compat-ledger note?", chose "Hold 532 for retail". Checked against retail 1.5 on
  2026-12-29 (flat ambient only); #532 and #505 closed unmerged (ledger row 090).
- **#531 (#510):** "Should #531 merge now with #535 to follow, or should I build #535's
  40-float shaders first?", chose "Merge 531 now".
- **#535:** "Should I start #535's 40-float lit shaders now, without a GPU to test them on?",
  chose "Start 535 now" (#538).
- **#538's ledger row:** "Add the compat-ledger row for the 40-float variant's retail
  difference to #538 before merging?", chose "Add the ledger row" (row 089).
- **#536:** "Start #536 (missing shadows from animated models just outside the view)
  next?", answered "Yes continue through to completion unless a blocking decision arises".
  #541 ships `r_offViewAnimatedShadows` on by default; Linux x64 32-player Canyon timing
  and RT shadow-only measurements were posted on #529 and #536 on 2026-12-29.
- **#542:** "Should I file an issue for the shared ray-tracing scene bug?", chose "File the
  TLAS issue". Fixed by #551 (`7823b0a`).

**Still owed (owner decisions):**
1. #475: the battle's length for the exit criterion (§6).
2. #541's open points, none blocking: whether ray tracing should take shadow-only meshes
   (confirmed on Linux x64 that retail vehicles/players cast little or no shadow under RT
   without them, #536), whether the game's render callback should run for animated models
   outside the view (determinism suite passed on Linux x64), and whether
   `r_offViewAnimatedShadows` stays on by default (32-player Canyon cost measured at
   +0.30 ms p50 / +0.58 ms p95 on Linux x64 RX 6400).

*(Completed on 2026-12-29/30: all five stale branches deleted; #469 SDL3 3.4.22 and Windows
vcpkg SDL3 3.5.2#1 / zlib 1.4 landed in #545; macOS Mesa 26.3.3 locked-display ABBA battle
measurement, cold-cache `.app` smoke, and bump landed in #556; #418 re-tested and closed;
#553/#554 and #555/#557 landed and closed; macOS arm64 Phase F leg posted on #529; #475
cuts #558 and #559 landed. Remaining #469 work — Windows and Linux-arm64 package smokes —
is Phase F execution.)*

## 11. Risks

- **Late regressions.** A platform-only regression is found weeks after its merge. Small
  PRs, merge commits and the ledger's per-PR platform lines keep the bisection short.
- **Unseen graphics changes.** Waves 1 and 2 are mostly renderer fixes, and nobody looks at
  the other platforms' screens until Phase F. The numeric tests in §2 are the guard until
  then.
- **Hosts offline at Phase F.** The arm64 hosts were offline in November. Phase F can't
  finish without them, so book them before step 2.
- **#475 may take a long time.** Refinery and ark are far from the criterion, and much of
  the cost is spread over many places.
- **Targeted tests miss more.** With the full suite deferred, a change can break a test its
  author didn't select. Phase F step 3 finds it. Naming the tests in each PR keeps the gap
  visible.
