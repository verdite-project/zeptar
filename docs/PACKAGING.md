# Packaging

How a Zeptar release is built and published, after Verdite1's (verdite-project/verdite1, its `docs/PACKAGING.md`).
A release holds the game and the launcher already built, no game data: the launcher asks the player for their own
disc ([LAUNCHER.md](LAUNCHER.md)).

## The packages

| Package | Made by | Holds |
|---|---|---|
| `Zeptar-VERSION-win-x64.zip` | `scripts/package-windows.sh` (on Windows, llvm-mingw's clang on PATH, as CI's windows job) | `Zeptar-VERSION-win-x64/`: `zeptar.exe`, `zeptar-launcher.exe`, `SDL3.dll`, the script engine (`libverdot.dll`, `libc++.dll`, `libunwind.dll`, `verdot/`), `README.txt`, `licenses/` |
| `Zeptar-VERSION-win-x64-setup.exe` | `packaging/windows/make-installer.ps1` (Inno Setup, `zeptar.iss`) from the zip | the same, installed per user in `%LOCALAPPDATA%\Programs\Zeptar` (no administrator); Start menu: Zeptar, and Zeptar launcher (`--launcher`) |
| `Zeptar-VERSION-x86_64.AppImage` | `scripts/package-linux.sh` (podman or docker; `packaging/appimage/Containerfile`, Ubuntu 22.04, glibc 2.35) | `zeptar`, `zeptar-launcher` (SDL3 and the C++ runtime linked in), the script engine (`libverdot.so`, `verdot/`), the README and licences; `AppRun` starts the launcher |

Each build is the test builds' optimisation (RelWithDebInfo) without debug info (`-s`), with `-DZEPTAR_VERSION=VERSION`
so the launcher knows its version (its updates; `zeptar-launcher --version` says `Zeptar launcher VERSION`, and the
package scripts check it). The scripts check that the programs need nothing the package does not carry. The
licences (`packaging/licenses.sh`): Zeptar's (MIT), the decomp's (MIT), SDL3, RmlUi, FreeType (FTL), Dear ImGui, Cabin, Noto Sans JP and Fusion Pixel (OFL), cJSON,
Monocypher. `docs/release/README.txt` is the player's README. The
icon (`packaging/appimage/zeptar.svg`) is our own drawing in the F1 menu's colours; once the player's disc is known,
the game's own save icon takes its place ([LAUNCHER.md](LAUNCHER.md), "The icon").

The installer's `AppId` (`zeptar.iss`) is Zeptar's alone: never change it, and never give another port this one.

## The script engine

Mods' scripts run in `libverdot`, Godot built as a library from the source and patches Verdot pins
(`third_party/verdot/runtime`). A package without it would play but run no mod's scripts, so `packaging/mods.sh` refuses
to make one. `release.yml`'s `engine` job builds both systems' (about 5 minutes each, kept until Verdot's pins change).
For a package made here, build it first into `out/verdot` (needs SCons; the Linux one on Ubuntu 22.04, so that it needs no
newer glibc than the AppImage; the Windows one with llvm-mingw on PATH):

    python3 third_party/verdot/tools/build_runtime.py --system linux --out out/verdot

## The tag is the version

`scripts/version.sh` prints the version: `ZEPTAR_VERSION` when set, else the newest `vMAJOR.MINOR.PATCH` tag HEAD
contains, else 0.0.0. A developer's build (no `ZEPTAR_VERSION`) never updates itself.

How a tag reaches every place that shows a version, for `v0.1.0`:

| Where | From | Says |
|---|---|---|
| `release.yml` | the pushed tag (`GITHUB_REF_NAME`, checked to be `vMAJOR.MINOR.PATCH`) | `0.1.0`, handed to every job |
| package names | the package scripts' argument | `Zeptar-0.1.0-win-x64.zip`, `-setup.exe`, `-x86_64.AppImage` |
| the launcher | `-DZEPTAR_VERSION=0.1.0` (`launcher/CMakeLists.txt`) | `zeptar-launcher --version`: `Zeptar launcher 0.1.0` (the package scripts and the installer job check it); compared with GitHub's `releases/latest` tag |
| the game's update notice, a problem report | the same `ZEPTAR_VERSION` (`port/report/update_notice.cpp`) | `0.1.0` |
| the F1 sidebar's foot, a problem report's build | `ST_BUILD_ID` (the top `CMakeLists.txt`) | `ZEPTAR v0.1.0`: a release built at its own tag is the tag, never a hash or `-dirty`; any other build is `git describe --always --dirty` (a release from a run by hand: its commit) |
| the installer | `ZEPTAR_VERSION` (`make-installer.ps1`, `zeptar.iss`) | `AppVersion=0.1.0` |
| the AppImage | `build.sh` | `X-AppImage-Version=0.1.0` |
| the draft release | `release.yml` | `Zeptar v0.1.0` |

A run by hand without a tag builds `0.0.0` (the newest tag's number once there is one): its launcher takes any
release as newer.

## Cutting a release

1. Once: the release key. `scripts/release-sign.sh new-key` makes the private key
   (`~/.config/zeptar-release/release-signing-key.pem`, kept by the owner, never in the repository or on GitHub) and
   prints its public half for `deploy/release-key.pub`, which is committed: a line for each maintainer who signs, and any
   one of them signs a release. Without it no launcher installs an update;
   `scripts/release.sh` and `release.yml` refuse to tag or build a release without it. Done 2026-12-14: the owner
   keeps the key (and a backup of it); losing it means no launcher already out can update again.
2. `scripts/release.sh 0.1.0` tags HEAD `v0.1.0` (above the newest tag; a clean tree). It commits and pushes nothing.
3. `git push origin v0.1.0` starts `.github/workflows/release.yml`: the AppImage, the Windows zip, the installer
   (installed silently and uninstalled as a check; then the zip and the installed copy each update themselves to a next
   version made for the test: LAUNCHER.md, "Testing"), then a **draft** release with every file and `SHA256SUMS`.
4. `scripts/release-sign.sh release v0.1.0` checks that `SHA256SUMS` lists exactly the draft's files, signs it and
   uploads `SHA256SUMS.sig`.
5. Publishing the draft is what players' launchers see (GitHub's `releases/latest`).

`release.yml` started by hand builds the three packages as artifacts and publishes nothing.

## Previews

A build for testers, as Holyland's: `scripts/prerelease.sh` on a pushed branch publishes its HEAD as the rolling
`preview` prerelease, replacing the last one (one preview at a time, links that never change). Each package (the
AppImage, the Windows zip, the installer) is in a zip locked with the `PREVIEW_PASSWORD` repository secret (AES-256),
the same password as Holyland's; the release notes say to ask on the Verdite Project Discord for it.

- It asks by pushing the tag `preview-<commit>`, which starts `release.yml` from that commit on any branch, and the
  job deletes it afterwards. (`gh workflow run release.yml --ref <branch> -f preview=true` also works, once this
  `release.yml` is on the default branch.)
- A prerelease is never GitHub's "latest": no launcher is told about a preview. A preview's own version is the last
  release's tag (0.0.0 before the first), so testers are offered the next release when it is out.
- A preview is built as the packages are (`ZEPTAR_VERSION` set), so it has no F12 renderer switch; its sidebar shows the
  commit, not a version.
- `preview-cleanup.yml` deletes the preview when a release is published.
- Change the password: `gh secret set PREVIEW_PASSWORD`, then a new preview.

## Dry run (2026-12-14)

Before the first tag, on `release/preview`:

- The release key made (step 1). `release-sign.sh sign` and `verify` agree; the launcher test with the key compiled
  in refuses an unsigned, an all-zero, another key's and a changed SHA256SUMS, and takes one signed with the key
  (`ZEPTAR_RELEASE_KEY_CHECK`).
- In a throwaway clone tagged `v0.1.0` locally (never pushed): `package-windows.sh 0.1.0` (zip, 5.7 MB),
  `package-linux.sh 0.1.0` in WSL with podman (AppImage, 6.8 MB) and `make-installer.ps1 -Version 0.1.0` (Inno
  Setup installed for one user; installer, 5.4 MB). Every program says 0.1.0 and the sidebar `ZEPTAR v0.1.0`; F12
  is gone; the launcher carries the key; `licenses/` has all ten files; no game data, no private key.
- Each package unpacked into a fresh folder with a fresh data folder: the launcher, run headless with the game's
  `--headless --no-audio` after `--`, found zeptar beside it, started it on the remembered disc, and the game loaded
  a quick save and exited 0 after 200 frames.
- `release.yml` run by hand on the branch: see WRAPUP.md, "Release packaging".

## Not done

- No release has been cut: no tag, and the workflow's release job has not run (it needs a tag).
- The installer was not installed here (release.yml's `windows-installer` job installs and uninstalls it).
- macOS, Android.
