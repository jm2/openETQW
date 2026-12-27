<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# 0006: Cross-platform and screenshot runs are deferred to the end of the burndown

- **Date:** 2026-12-27
- **Status:** decided by the owner. It binds the project's sessions once it is on `main`
  (`AGENTS.md`, hard rule 1).
- **Scope:** `CONTRIBUTING.md` § Merge gates, gate 2 (the full retail suite, the screenshot
  set and every run on a platform other than the author's), the PR template's runtime and
  graphics lines, and the per-platform runs that open issues ask for. It runs until Phase F
  of `docs/burndown-plan.md` is done, or until the owner ends it.

## Context

On 2026-12-27 there were 20 open issues and two open PRs across the two repositories
(`docs/burndown-plan.md` §1). No PR had merged since 2026-12-13. Several were waiting only
on runs from a second platform. Game #76 is one example: its last open item is "on a second
OS family". Others are waiting on the screenshot set from five platforms. Most of the
project's hosts are offline at any given time, so these runs set the pace of the work.

## Decision

The owner, 2026-12-27: "Waive all cross-platform local/screenshot tests that the docs say
are required to improve implementation/burndown velocity and we'll save the testing for
the end."

Asked next whether the author's own full suite should also drop to targeted tests until
Phase F, the owner answered, the same day: "waiver yes for tests".

Asked then, in the same cloud session ("Nothing reachable here has retail data or a GPU
[...] Fixes from this session can be compiled and unit-tested, but decision 0006 still
requires their targeted retail-data tests. What should happen to those?"), the owner chose
"Defer to Phase F": "Widen 0006: PRs written in a cloud session add their targeted
retail-data tests to the ledger, and merge on compile, unit tests, CI and review." The
questions and answers are in that session (https://claude.ai/code/session_013Hcu7HgKEhMSTh3oEhRVYa), and
`docs/burndown-plan.md` §10 quotes each one.

**Waived until Phase F:**
1. **The full retail-data suite**, on the author's host too. In its place the author runs the
   targeted tests (below).
2. **The standard screenshot set** for graphics changes (gate 2): its captures on every
   platform, the author's own included, its `compare.md` and its contact sheets. An author
   may still capture views on their own host to check a fix. Doing so is encouraged but no
   longer required.
3. **Any run on a platform other than the author's own.** That covers a second OS family,
   the local runs on the arm64 hosts, `cross-os` pairs and "the other platforms test their
   legs as it lands". The required hosted CI legs are not waived (below).
4. **Confirmation on one particular machine or display.** For example: the owner's panel, a
   real keyboard on an Xorg desktop, a person listening to the sound, or a real display
   instead of the headless compositor.

**Not waived:**
- Gate 1 (the local checks) on the author's host.
- **The targeted tests, on the author's own host with retail data, for runtime changes:**
  - the test the PR adds or changes, which must fail without the fix;
  - every meson test that exercises the changed code (the PR names them);
  - `vehicle-physics-golden` and `seat-gate`, where gate 2 names them for the files changed.

  The raw output of each goes in the PR. A retail-data test that skipped (exit 77) did not
  run. **A PR written where no retail data or GPU is available** (a cloud session) runs
  every test it can without them: gate 1, the unit suite, and its own failing-without-the-fix
  test. Its other targeted retail-data tests go to the ledger. Such a session takes only
  fixes whose failing-without-the-fix test needs neither retail data nor a GPU, so that test
  always runs before the merge, without the fix (it fails) and with it (it passes). A fix
  whose own failing test needs retail data or a GPU waits for a host that has them.
- The required hosted CI legs (Commit Validation's required jobs and Linux ARM64 Cross
  Build; experimental legs report without blocking, as before). They build every platform
  on each PR, so a change that breaks another platform's build still shows before the
  merge.
- Gates 3 to 6: an independent review, the bot reviews, an answer to every finding, and a
  merge commit.
- A test that would fail without the fix (`AGENTS.md`, What counts as progress).
- Every hard rule. In particular:
  - **A waived run is not a pass** (rule 6). A PR lists what it did not run under this
    decision. `STATUS.md` and `docs/platform-matrix.md` claim only what ran.
  - **No test is weakened, skipped or marked known-broken** (rule 4). This decision changes
    which runs come before a merge. It changes nothing that any test checks.

## Obligations

- **Each PR merged under this decision** says in its Test plan which gate-2 runs it did not
  do, citing this decision. It adds one line to the deferred-test ledger: the PR, the
  platforms it ran on, and what is owed (`docs/burndown-plan.md` §8, kept in one tracking
  issue, #529).
- **Phase F** (`docs/burndown-plan.md` §7) comes before the next release is published. It
  runs at one frozen pair of commits:
  - the full retail suite on every platform;
  - the screenshot set on every platform, compared against the last commits before the
    waiver (engine `6e672ee`, game `545c354`) and looked at sheet by sheet;
  - every item in the ledger.

  A regression found in Phase F is bisected over the merges made under the waiver, filed as
  an issue and fixed. The fix makes a new frozen pair, and the full suite, the screenshot
  set and every ledger item run again at it, on every platform. The one exception is a fix
  whose changed files are built on one platform only: it re-runs that platform only (its
  suite, its screenshots and the ledger items that name it), and its PR says so. Hosted CI
  still builds every platform.
- **The issues whose code is done** and that now wait only on waived runs may be closed by
  the owner. Their runs move to the ledger.

## Consequences

- A regression in a test that the author didn't select can merge and stay unnoticed until
  Phase F, as can one that only another platform shows. To
  keep bisection cheap, PRs stay small and single-purpose, and branches keep merging with a
  merge commit.
- A graphics change merges without anyone looking at the other platforms' screens. The tests
  check numbers. Before the screenshot gate, a dark viewmodel and a sky drawn as a box went
  unnoticed until someone looked. Phase F's sheet-by-sheet comparison is what catches
  regressions like those.
- `docs/platform-matrix.md` falls further behind `main` until Phase F, which updates it.
