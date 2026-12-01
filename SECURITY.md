<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Security

## Reporting a vulnerability

Report it privately through GitHub's private vulnerability reporting
(<https://github.com/jm2/openETQW/security/advisories/new>), not in a public issue. A
game server and the content it sends a client are untrusted input, so a crash or
memory error a server, a client or a downloaded file can trigger counts.

Fixes go into `main` and ship with the next release.

## Bundled libraries

Every package bundles libraries a player's system does not update: SDL3, zlib on
Windows, the Vulkan loader and Mesa's KosmicKrisp with its SPIRV-Tools on macOS,
glslangValidator and the AppImage runtime, each from a pinned tag or commit
([docs/releasing.md](docs/releasing.md#bundled-libraries)). When one of them publishes
a security fix, its pin is bumped and the packages are rebuilt and released.

## Automated checks

- **Bundled libraries**, daily ([bundled-libraries.yml](.github/workflows/bundled-libraries.yml)):
  compares the pins and upstream's releases with the versions the last release shipped
  (`tools/ci/bundled_versions.py`) and keeps one issue open listing what moved. The
  project has no package lockfile for an advisory database to scan, so this check is
  its advisory signal for the bundled code.
- **Dependabot**, daily ([dependabot.yml](.github/dependabot.yml)): the GitHub Actions
  the workflows use. Dependabot alerts and security updates are on, as are secret
  scanning and push protection.
