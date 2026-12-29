# Building OFP-VR on Windows

Build OFP-VR from this source tree, then place `OFP-VR.exe` alongside the game
data. The CWR-CE CI downloads are base-engine builds and do not include the
OFP-VR fork.

## Building manually

You may want to compile the code yourself, such as when testing changes made in local development or when you need binaries that aren't published elsewhere. In this case, [CMake](https://cmake.org/) presets can be used to quickly configure and build the project.

### Installing the dependencies

Before anything can be built, you must ensure that the dependencies are installed.

First, run the following commands in PowerShell to install most of the dependencies:

```powershell
winget install Ccache.Ccache Git.Git Kitware.CMake LLVM.LLVM Ninja-build.Ninja PolarGoose.ClangFormat
winget install Microsoft.VisualStudio.BuildTools --custom '"--add Microsoft.VisualStudio.Workload.VCTools;includeRecommended"'
$env:Path = [System.Environment]::GetEnvironmentVariable("Path","Machine") + ";" + [System.Environment]::GetEnvironmentVariable("Path","User")
```

After this has completed successfully, you will need to follow the instructions for [setting up vcpkg](https://learn.microsoft.com/en-us/vcpkg/get_started/get-started?pivots=shell-powershell#1---set-up-vcpkg):

```powershell
git clone https://github.com/microsoft/vcpkg.git $env:USERPROFILE\vcpkg
cd $env:USERPROFILE\vcpkg; .\bootstrap-vcpkg.bat
```

Once vcpkg is set up, the environment variables need to be set:

```powershell
$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg"
$env:PATH = "$env:VCPKG_ROOT;$env:PATH"
```

Note that these commands will only set the vcpkg environment variables for the current session. For the environment variables to persist, they must be set in the Windows System Environment Variables panel.

### Opening the source tree

Open PowerShell in the OFP-VR source directory before compiling:

```powershell
Set-Location C:\path\to\OFP-VR
```

### Compiling

The `win-x64-clang-rwdi` preset provides a simpler path for building most of the executable targets with debug symbols. To use the preset, run the following commands in PowerShell:

```powershell
cmake --preset win-x64-clang-rwdi
cmake --build build/win-x64-clang-rwdi
```

Note that these may take a while, especially the first time they are run. The
game binary is written to `dist\win-x64-clang-rwdi\OFP-VR.exe`.

## Install binaries alongside game data

The game expects to be run alongside remastered game data, including the [Steam game](https://store.steampowered.com/app/65790/Arma_Cold_War_Assault_Remastered/), [GOG game](https://www.gog.com/en/game/arma_cold_war_assault), and [Steam demo](https://store.steampowered.com/app/4819000/Arma_Cold_War_Assault_Remastered_Demo/). To install the binaries, you must:

1. Install the [game](https://store.steampowered.com/app/65790/Arma_Cold_War_Assault_Remastered/) or [demo](https://store.steampowered.com/app/4819000/Arma_Cold_War_Assault_Remastered_Demo/) within Steam, or the [game from GOG](https://www.gog.com/en/game/arma_cold_war_assault).
2. Copy the binaries into the `Remastered` folder in the game's files, or the top level of the demo's downloaded files. If you aren't sure how to find these on Steam, follow the instructions in the [Steam Support article for finding bonus content](https://help.steampowered.com/en/faqs/view/720F-F7D3-0EB2-059F).

Run `OFP-VR.exe` directly from the `Remastered` directory so it can find the
game data. The store launch entry still targets the original executable.
