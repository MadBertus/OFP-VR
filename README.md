# OFP-VR

![OFP-VR concept art](OFP-VR.jpg)

OFP-VR is an OpenXR VR-focused game fork based on CWR-CE 3.05. Its independent release sequence starts at **0.100 Alpha**;
the main menu shows both versions so the base and fork revisions stay clear.

This source tree carries the CWR-CE engine and game source code (codename *Poseidon*) with the recent OpenXR VR work. The upstream code has been modernized to C++20, built with CMake and Clang, with build configurations for Windows x64, macOS arm64/x64 and Linux arm64/x64/ppc64le. The runtime still depends on a working OpenXR loader and headset runtime on the host platform.

## Installation and launch

Copy `OFP-VR.exe` and `OpenAL32.dll` into the `Remastered` game folder for
**Arma: Cold War Assault Remastered**. No controller model folder is needed:
controller meshes and the thick 3D ray are disabled while their projection is
being corrected. Run the executable with `--vr` to start directly in VR. To
start in flat mode, launch it without that option and press **Scroll Lock** at
any time during the game to switch into or out of VR.

## Current Status

The current release is **OFP-VR 0.133 Alpha**, a Windows x64 AMD64 build.
It uses CWR-CE 3.05 as its engine and addon compatibility version; the main
menu displays the CWR-CE and OFP-VR versions separately. The Windows build uses
CMake and Ninja and is deployed with `OpenAL32.dll` to the `Remastered` game
folder.

Start directly in VR with `OFP-VR.exe --vr`, or launch flat and press
**Scroll Lock** during the game to switch modes. Testing so far has used
SteamVR with Steam Frame and Quest 3 through Virtual Desktop. The 0.133
executable was built and deployed; this release build has not had a separate
headset validation pass.

Controller meshes and the thick 3D controller ray remain disabled while
controller projection is being corrected, so the release package does not
need a controller-model folder. Controller input and the UI cursor remain
available. Remaining controller, optics, and stereo-rendering issues are
listed in [`KNOWN-ISSUES.txt`](KNOWN-ISSUES.txt).

Linux and macOS build presets are included in the source tree, but those
platforms have not been built or runtime-validated on this development host.
See [`CHANGELOG.txt`](CHANGELOG.txt) for release history.
## Quick Start

### Step-by-step Guides

There are installation/build guides for [Linux](docs/build/linux.md) and
[Windows](docs/build/win.md).

### Development Builds

Build OFP-VR from this source tree. CWR-CE development builds are useful as a
base-engine reference, but they do not contain the OFP-VR changes or fork
version.

### Build Requirements

- [Clang](https://clang.llvm.org/)
- [CMake](https://cmake.org/)
- [Ninja](https://ninja-build.org/)
- [vcpkg](https://vcpkg.io/)

On Windows, run the following commands:

```
winget install Ccache.Ccache Kitware.CMake LLVM.LLVM Ninja-build.Ninja PolarGoose.ClangFormat
winget install Microsoft.VisualStudio.BuildTools --custom '"--add Microsoft.VisualStudio.Workload.VCTools;includeRecommended"'
```

Then follow the instructions for [setting up
vcpkg](https://learn.microsoft.com/en-us/vcpkg/get_started/get-started?pivots=shell-powershell)
to get the required software.

### Compiling

```sh
cmake --preset win-x64-clang-rwdi
cmake --build build/win-x64-clang-rwdi
```

The Windows output is `dist/x64-win-rwdi/OFP-VR.exe`. Copy `OFP-VR.exe` and
`OpenAL32.dll` into the Remastered game folder; no controller-model assets are
required. The game data is supplied by the separate game installation.

On GNU/Linux, use the matching `linux-x64-clang-rwdi`, `linux-arm64-clang-rwdi` or `linux-ppc64le-clang-rwdi` preset.
On ppc64le, vcpkg also needs `VCPKG_FORCE_SYSTEM_BINARIES=1` set in the environment.

On macOS, use the matching `macos-arm64-clang-rwdi` or `macos-x64-clang-rwdi` preset.

### Testing

Copy game binaries from `dist/` into the [Steam](https://store.steampowered.com/app/65790/Arma_Cold_War_Assault_Remastered/)
or [GOG](https://www.gog.com/en/game/arma_cold_war_assault) game's Remastered folder,
or the [Steam demo folder](https://store.steampowered.com/app/4819000/Arma_Cold_War_Assault_Remastered_Demo/), and start.

> [!WARNING]
> Compiled binaries are not drop-in compatible with original game folder. See https://github.com/ofpisnotdead-com/CWR-CE/issues/8#issuecomment-4772323490 and https://github.com/ofpisnotdead-com/CWR-CE/issues/29#issuecomment-4803747960 for more info.

## Layout

- [Apps](apps/README.md) - executable targets
- [Engine](engine/README.md) - engine libraries and Rust Trident tooling
- [Master server tools](mserver/README.md) - Rust service and CLI crates
- [Tests](tests/README.md) - test source trees; CI currently compiles them only
- `cmake/` - presets, toolchains, vcpkg triplets, and overlay ports
- `docs/` - auxiliary documentation
- `docker/` - container support for service and runtime environments
- `packages/` - ignored local game data staging area
- `resources/` - application icon resources
- `thirdparty/` - vendored third-party headers and sources

## Project Notes

- [Contributing](CONTRIBUTING.md)
- [Credits](CREDITS.md)
- [Third-party notices](THIRD_PARTY_NOTICES.md)
- [Vendored dependencies](thirdparty/README.md)
- [VR implementation notes](docs/vr-architecture.md)

## License

The source in this repository is licensed under the **GNU General Public License
v3.0 *or later***, with additional terms under **Section 7** of the GPL. See [`LICENSE`](LICENSE) for the
full text.
This license does not grant you any right to use "ARMA" or any other Bohemia Interactive trademark.

The [`thirdparty/`](thirdparty) directory is **excluded** from the project's GPL
license: it contains vendored third-party code (glad, the RenderDoc API header)
under their own respective licenses — see [`thirdparty/README.md`](thirdparty/README.md).
Dependencies pulled in via vcpkg ([`vcpkg.json`](vcpkg.json)) likewise remain under
their own licenses.

*"ARMA" is a registered trademark of BOHEMIA INTERACTIVE a.s. "OPERATION FLASHPOINT" is a registered trademark of Electronic Arts Inc.
See [`LICENSE`](LICENSE) for information concerning trademarks. This credits file is
informational and does not constitute any grant and/or waiver of rights.*

### Game data / assets — Arma Public License Share Alike (APL-SA)

Game data and assets (models, textures, sounds, missions, etc.) are **not part of
this repository** and are **not** covered by the GPL. They are released separately
by Bohemia Interactive under the **Arma Public License Share Alike (APL-SA)**:

- APL-SA license text: <https://www.bohemia.net/community/licenses/arma-public-license-share-alike>

### Getting game data to run what you build

The compiled binaries need game data to run. You can obtain the **free demo game
data** or the paid full game on Steam or GOG:

- *Arma: Cold War Assault Remastered* demo on Steam: <https://store.steampowered.com/app/4819000>
- *Arma: Cold War Assault Remastered* full game on Steam: <https://store.steampowered.com/app/65790>
- *Arma: Cold War Assault Remastered* full game on GOG: <https://www.gog.com/en/game/arma_cold_war_assault>

The full game data ships with the retail game. Whatever you do with assets is
governed by the APL-SA linked above; whatever you do with this source is governed by
the GPL with additional terms per Section 7 in [`LICENSE`](LICENSE).


## Contributing

This is the community continuation of the official source release. Pull requests,
bug reports, ports, tooling improvements, documentation updates, and development
ideas are welcome here.

Please use issues for bugs and proposals, and open pull requests for source,
build, test, or documentation changes. See [`CONTRIBUTING.md`](CONTRIBUTING.md)
for contribution guidelines.
