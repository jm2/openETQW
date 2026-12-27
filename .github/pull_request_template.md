<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Summary

## Test plan
- [ ] CI green (required legs), or while hosted CI is unavailable: the local checks in CONTRIBUTING.md (results:)
- [ ] Independent review of the diff and raw test output
- [ ] Bot review: CodeRabbit and Codex findings answered (or bot quota noted)
- [ ] Runtime change: full meson suite with retail data (result:, or "waived: decision 0006" while it is in force)
- [ ] Any bug fix: the PR's own test that fails without the fix, run without the fix and with it (name and both results:; never deferred, from a cloud session too)
- [ ] While decision 0006 is in force: the other targeted tests with retail data on the author's host (names and result:; from a cloud session, the results of those that ran, and "deferred: no retail data" or "deferred: no GPU" for each that could not)
- [ ] Waived until Phase F (decision 0006): the full suite, the runs on other platforms and the screenshot set this PR did not do, each added to the deferred-test ledger, #529 (list:)
- [ ] Graphics change (or "waived: decision 0006" while it is in force): `tools/validation/screenshot_set.py` sets from Windows x64 (RT on/off), Windows arm64, Linux and macOS, compared against main and looked at (compare.md posted; sheets on the private ops repo, never here:)
- [ ] Ledger / STATUS updated for any deviation or new claim
- [ ] No private detail: hosts named by platform only, no host names, LAN addresses, user names, home paths or e-mails (`python3 tools/ci/check_no_pii.py --diff origin/main`)
