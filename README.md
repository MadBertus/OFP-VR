# OFP-VR

![OFP-VR concept art](OFP-VR.jpg)

OFP-VR is an VR support focused game fork based on the CWR-CE 3.05 . The OFP-VR release sequence starts at **0.100 Alpha**;
the main menu shows both versions so the base and fork revisions stay clear.

This source tree carries the CWR-CE engine and game source code (codename *Poseidon*) with the recent OpenXR VR work. The upstream code has been modernized to C++20, built with CMake and Clang, with build configurations for Windows x64, macOS arm64/x64 and Linux arm64/x64/ppc64le. The runtime still depends on a working OpenXR loader and headset runtime on the host platform.

## Installation and launch

Copy `OFP-VR.exe` and `OpenAL32.dll` into the `Remastered` game folder for
**Arma: Cold War Assault Remastered**. Keep the matching
`BIN/VR/ControllerModels` folder from
the release package in that game folder too; it contains the bundled Quest
Touch models used when an OpenXR runtime does not provide controller models.
Run the executable with `--vr` to start directly in VR. To start in flat mode,
launch it without that option and press **Scroll Lock** at any time during the
game to switch into or out of VR.

## Current Status

The current deployed development build is **OFP-VR 0.124 Alpha**. It is built for
Windows x64 as a 64-bit AMD64 executable and deployed locally to the
`Remastered` game folder with `OpenAL32.dll`. A 0.105 `--vr` smoke preview under
the local Monado QWERTY runtime reached RUNNING and captured both eyes at
57–60 FPS. The 0.106 build restores the numeric-leading
CWR-CE 3.05 compatibility version for addon and mission `requiredVersion`
checks, while the main menu shows both the CWR-CE and OFP-VR versions. A Quest 3
test through Virtual Desktop confirmed the existing VR path; the Touch menu
button maps to Escape on tap and player-view toggle when held. The 0.110 build
includes bundled Quest Touch Plus and Touch V3 controller models selected from
the active OpenXR profile, a controller-based floating aim marker, separate
weapon-direction marker, and muzzle-axis alignment for head-based optics
firing. In the new map controls, Quest left Y or Steam Frame left D-pad-right
opens/closes the map; hold the right stick click and move the controller ray to
pan, and push the right stick down to zoom in. Left X now toggles weapons.
Height calibration spans -5 m to +5 m in 0.2 m steps. Full movement vignette
coverage is set to 90% of the eye image and the Quest 3 user confirmed it is
usable. Right-stick click also selects the right controller ray while held.
Right-hand irons/scope aiming is the default;
the active Remastered config is set to that mode. New VR configs default the HUD plane to 6.5 m,
the distance the Quest 3 user found comfortable. The Quest 3 user also
confirmed that controller models are textured and lit. Build 0.114 adds paired
eye capture on the left trigger, map-context routing for held right-stick
click, full-eye clears, and cutscene-specific controller/vignette handling.
Build 0.117 keeps controller meshes on the raw tracked grip orientation while
the game hand and weapon retain their calibrated pose. Build 0.120 keeps
controller models limited to menu/map UI, fixes software clipping for the
asymmetric right and bottom sides of each eye's OpenXR frustum, reorganizes VR
code, fixes first-run migration of older VR settings, and clears stale XR axis
events when their context changes. Build 0.121 moves subtitles, action menu,
and weapon status in the VR HUD, shares the actual muzzle ray between eye
markers, hides controllers in mission cutscenes, removes secondary 2D sun
ghosts in stereo, and fades cutscene vignette over two seconds. Build 0.122
holds cutscene vignette strength for half a second before easing out, moves the
VR HUD farther toward center, and hides controller meshes plus the thick 3D
ray while projection and cutscene display are being corrected. Build 0.123
removes a duplicate tracked-hand transform from the firing ray and weapon
cursor, corrects the stereo horizon backdrop's asymmetric width and combined
pitch/FOV bottom extent, and logs the bracket cursor's final per-eye
projection during captures. Build 0.124 eases the vignette for both locomotion
and cutscene motion, moves the action menu and full weapon-status panel toward
the center in the correct directions, and enlarges the action menu in VR.
Build 0.124 reached RUNNING under the local Monado QWERTY runtime and saved
paired eye images in `Remastered/logs/vr-eye-pair-0001-*.png`. That capture
shows the main-menu view at roughly 56–60 FPS; it confirms stereo startup, but
does not contain the in-mission action menu or weapon status. Monado rejected
the available controller profiles in this run, so no mission input was
available. Those HUD changes and the remaining screen-edge gaps still need
mission and headset review. Controller projection, subtitle registration, and
the bracket cursor offset remain open for headset validation.
Captures 2–4 show the Quest controller aim origin about 10 cm from its grip
pose; that ray offset is not applied to the whole controller model.

Windows uses the WGL OpenXR binding. Linux source now selects an Xlib/GLX or
Wayland binding based on SDL's active video backend, but those paths have not
yet been built or runtime-validated on Linux. macOS currently builds through a
flat-mode fallback; VR is unavailable there. Linux and macOS build presets are
present, but their builds have not been produced on the Windows development
host. See [`CHANGELOG.txt`](CHANGELOG.txt) for the fork's changes and
[`KNOWN-ISSUES.txt`](KNOWN-ISSUES.txt) for remaining validation gaps.
Bohemia Interactive released it to the community that has kept this game alive for more than two decades — to study it, build on it, fix it, and create from it. Three things are worth keeping separate:

**Source code (this repository)**

The engine and game executables, licensed under GPL-3.0-or-later with additional terms under Section 7. You may use, study, modify, and redistribute it, provided it stays GPL and you follow those terms.

**The name and brand**

"ARMA", "Operation Flashpoint", and the logos are *not* granted. The trademarks stay with their owners ("ARMA" is Bohemia Interactive's). A fork must be renamed and must not present itself as "Arma" or as an official Bohemia Interactive product.

**Game data (separate)**

Models, textures, sounds, missions, and voices. These are not in this repository and are not GPL; they ship separately under the APL-SA license. A free Demo is available on Steam.

In short: the code is free software, the name is not, and the game data comes separately. This license covers the source code only and grants no rights to the trademarks.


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

The Windows output is `dist/x64-win-rwdi/OFP-VR.exe`. To run it with the game,
place `OFP-VR.exe`, `OpenAL32.dll`, and the staged `BIN/VR/ControllerModels`
folder in the Remastered game folder, then launch with that folder as the
working directory. The game data is supplied by the separate game installation.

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
