# Building PanelForge Studio

Run commands from the repository root unless stated otherwise. These instructions
cover the desktop editor, compiler, C and MicroPython exporters, Protobuf viewer, device SDK inputs,
and the supported release installer formats:

| Target | Build argument | Installer |
| --- | --- | --- |
| Windows 64-bit | `x64` | `PanelForge-Studio-1.0.2-windows-x64-setup.exe` |
| Windows 32-bit | `x86` (`x32` is a build alias) | `PanelForge-Studio-1.0.2-windows-x86-setup.exe` |
| Linux x86_64 | `x86_64` | `PanelForge-Studio-1.0.2-Linux-x86_64.deb` |
| Linux ARM64 / Raspberry Pi | `aarch64` | `PanelForge-Studio-1.0.2-Linux-arm64.deb` |
| macOS Intel | `x86_64` | `PanelForge-Studio-1.0.2-macOS-x86_64.pkg` |
| macOS Apple Silicon | `arm64` | `PanelForge-Studio-1.0.2-macOS-arm64.pkg` |

Linux packaging can also produce a portable `.tar.gz` for each architecture;
these archives are not installer-only release assets. ARM64 means
64-bit Raspberry Pi OS/Linux, not ARMv7 or a 32-bit Raspberry Pi installation.

Figma importing needs no additional compiler or development package. Online import
uses Windows WinHTTP or the system `libcurl.so.4` library on Linux, with the system
CA certificates. The desktop package also includes the local Figma export plugin
in `integrations/figma`; its JavaScript and HTML run directly in Figma. See the
[Figma import guide](Integrations/Figma/README.md) for **File → Import Figma design…**
usage. Online import requires a Figma personal access token with `file_content:read`;
local plugin imports require no token.

SquareLine project import runs in the native C++ application and needs no
SquareLine installation or additional build dependency. Use **File → Import
SquareLine project…** with a `.spj` project and its companion metadata/assets;
see the [SquareLine import guide](Integrations/SquareLine/README.md).

The optional Corpus Workbench source tools are in the pinned
`3rdParty/AdvancedKeyboard/tools` dependency. Their Windows GUI
requires the .NET 8 SDK to build; crawler, Wikipedia and managed trie command-line
tools also support .NET on Linux. Build the GUI with
`dotnet build 3rdParty/AdvancedKeyboard/tools/CorpusWorkbench/CorpusWorkbench.csproj -c Release`.
See [the tool guide](Tools/README.md) for workspace output paths, OpenNLP setup
for the original language profiles and Unicode fallback sentence extraction for
the additional languages. New-language fallback mode does not require Java.

To create self-contained Windows x64/x86 Corpus Workbench and Keyboard Simulator
companion ZIPs after building the matching native Windows payloads, run
`./Packaging/BuildCorpusTools.ps1 -Architecture both`. These CPack archives include
the .NET runtime, matching native model generator and keyboard layouts. Users can
extract the archive and run `CorpusWorkbench.exe` or `KeyboardSimulator.exe`;
enable **Numeric** in the simulator toolbar to test numeric entry. Output defaults
to `build/corpus-tools-packages`. Use `-NativePayloadRoot`, `-PublishRoot` and
`-OutputDirectory` for isolated release directories; the publish directory must
be unused. These Windows Forms tools run on Windows; the Linux/macOS packages
contain the native editor and language-model tools.

Corpus Workbench prefers the native `UICreatorModelGen` helper when found.
Normal desktop builds include it. To build just the standalone helper, use
`cmake -S 3rdParty/AdvancedKeyboard/tools/NativeTrieGenerator -B build/native-trie -DCMAKE_BUILD_TYPE=Release`
followed by `cmake --build build/native-trie --config Release --parallel` from a
Visual Studio developer shell or a Linux C++17 toolchain. This creates the helper
in `3rdParty/AdvancedKeyboard/tools/NativeTrieGenerator/bin` for discovery. See
[native backend options](3rdParty/AdvancedKeyboard/tools/NativeTrieGenerator/README.md).

Radix/Patricia NGTR v4 generation and modified Kneser–Ney training use the same
C++17 helper, with no additional machine-learning dependency. The editor and
Corpus Workbench default to radix with count scoring; Kneser–Ney is optional.
Use `--format radix --memory-mib 512 --trie-size 262144 --profile-sizes 16384`
to train once and export both combined model/index budgets. Use a separate
`--cache-directory` and `--scratch-directory` on a local disk. The training RAM
setting bounds the algorithm's workspace; it is not a process address-space
limit. Managed simulators require the .NET 8 SDK as above.

The native statistical trainer, runtime, legacy compatibility and editor tests
are registered with CTest when `BUILD_TESTING=ON`. For the reproducible French
corpus performance/quality benchmark, see
[the benchmark guide](Tests/Benchmarks/LanguageModels/README.md). It reads the
original corpus and writes derived splits, models and measurements under an
ignored output directory; do not use a corpus directory as its output.

## Source checkout and tools

Use a complete checkout containing the supplied `3rdParty` dependencies.
Initialize the pinned AdvancedKeyboard submodule with
`git submodule update --init --recursive`, then run
`python Integrations/AdvancedKeyboard/dependency.py --check`. Source ZIPs can
use that helper with `--init` to fetch the exact locked dependency. All keyboard
source/tools/tries are maintained in [AdvancedKeyboard](https://github.com/rohmer/AdvancedKeyboard);
see [dependency maintenance](Integrations/AdvancedKeyboard/README.md).
LVGL, SDL3, FreeType, nanopb, JSON and
the editor's other native dependencies are supplied in the repository; do not
replace them with arbitrary system LVGL/SDL releases.

The root CMake minimum is 3.24; the release build and CPack workflows are verified
with **CMake 4.5.1**. Keep CMake, CTest and CPack from the same installation.
Older vendored projects use the existing `CMAKE_POLICY_VERSION_MINIMUM=3.5`
compatibility floor; this does not lower the editor's CMake requirement.

Initial preparation needs internet access for pinned Python, Cargo and
Linux tool/sysroot downloads. Keep separate build trees for each architecture
and compiler. Do not move a configured CMake build tree to a different machine.

### Windows build host

Use a 64-bit Windows 10/11 development machine with:

- Visual Studio 2022/2026 or Build Tools, including **Desktop development with
  C++**, MSVC x86/x64 compilers and a Windows SDK.
- CMake 4.5.1 and Ninja on PATH, or an explicit CMake executable path.
- Python 3.10+ with pip and venv; Python 3.12+ is a convenient host choice.
- Rust/Cargo through rustup, including both Windows target standard libraries.
- NSIS **3.12** for the tested CPack setup builds.

```powershell
rustup target add x86_64-pc-windows-msvc i686-pc-windows-msvc
cmake --version
ctest --version
cpack --version
ninja --version
python --version
cargo --version
```

Font and image conversion run in-process in C++17. FreeType/Brotli handle fonts;
native PNG, LZ4, imagequant and resvg libraries handle image codecs and SVG.
Node.js, npm, Pillow and Python conversion processes are not needed to build or
run the converters. Rust/Cargo builds the linked imagequant and resvg libraries.

CMake prepares a separate Python environment with pinned PyInstaller solely for
the firmware project-creation helper. x86 builds prepare a verified CPython
3.14.10 x86 helper under `build/windows-helper-tools/x86`; metadata and hashes
remain in `cmake-helpers.json`. Application users need no interpreter installation.
NSIS is a CPack backend; Inno Setup is not used.

Windows packages support Windows 10 or newer. The converter code is compiled
with the editor's selected x86/x64 toolchain and also exposed through
`UICreatorConverter.exe`; it has the same architecture as the editor.

### Linux build host

The release frontend supports **Ubuntu x86_64**, either a Linux machine or WSL2
on Windows. The verified host is Ubuntu 26.04 x86_64 under WSL; the Ubuntu 22.04
sysroots describe the target baseline, not a claim of testing every host distro.
ARM64 applications are cross-compiled on that host; the bootstrap is
not a native ARM-host build frontend. The host needs Python **3.10.12+**.

Install the host prerequisites once:

```sh
sudo apt update
sudo apt install build-essential ninja-build pkg-config python3 ca-certificates \
  ubuntu-keyring binutils binutils-aarch64-linux-gnu qemu-user qemu-user-binfmt \
  dpkg-dev fakeroot zenity libwayland-bin
```

The prepare step downloads checksum-verified CMake 4.5.1,
standalone CPython 3.11.18, Rust 1.85.1, and authenticated Ubuntu 22.04 target
sysroot/compiler packages, including GCC 11.4. It keeps these in its private
cache instead of replacing system tools. Download-only APT preparation works as
a normal user with a writable cache; only installing the host prerequisites
above needs administrator privileges.

QEMU/binfmt support is needed for ARM tests and their ARM child executables.
The prepared targets include X11 and Wayland desktop support. A visible desktop
or WSLg is needed for interactive GUI use; automated smoke checks use SDL's
dummy video driver.

## Build Windows x64 and x86

For Visual Studio's CMake support, open the repository folder containing the root
`CMakeLists.txt`. The checked-in `UICreator.sln` also provides Debug and Release
configurations for x86 and x64; its x86 solution configuration maps to the native
projects' `Win32` platform. Reload the solution after project-file updates so
Visual Studio refreshes project references and newly registered source files.
Use the CMake packaging workflow below to create release payloads and installers.

From ordinary PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File Packaging/BuildWindows.ps1 -Architecture both
```

The script finds Visual Studio, loads the matching compiler environment, builds
the editor/tools/Windows display SDK, stages the application and checks native
PE architectures recursively, including native Python modules, CRTs and
SDK ZIP entries. Each architecture stage is recreated to remove stale helper
files. It writes `architecture-manifest.json` with file hashes, a native PE inventory and
the selected CMake toolset. x64 is the default for a single-architecture build.

```powershell
./Packaging/BuildWindows.ps1 -Architecture x64
./Packaging/BuildWindows.ps1 -Architecture x86
```

Defaults:

- Native build trees: `build/windows-architectures/x64` and `x86`.
- Verified application stages: `build/windows-installer/payload/x64` and `x86`.
- Shared device SDK input directory: `build/professional/packages`.

The CMake entry points build both Windows architectures, then create their two
separate CPack installers. Run these commands sequentially from the repository
root, using an already configured Windows build tree:

```powershell
cmake --build build/windows-architectures/x64 --config Release --target UICreatorWindowsBoth
cmake --build build/windows-architectures/x64 --config Release --target UICreatorWindowsInstaller
```

`UICreatorWindowsInstaller` consumes the verified payloads produced by the first
target. The normal `package` target creates a ZIP for its configured architecture.

For an isolated release, configure a separate controller tree from an x64 Visual
Studio developer shell. This keeps its orchestration separate from the native
build trees and preserves previous installer files:

```powershell
cmake -S . -B build/release-controller -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DUICREATOR_WINDOWS_BUILD_ROOT=build/windows-architectures `
  -DUICREATOR_INSTALLER_STAGE_ROOT=build/release-output/windows/payload `
  -DUICREATOR_RELEASE_SDK_DIRECTORY=build/release-sdk-inputs `
  -DUICREATOR_WINDOWS_PACKAGE_BUILD_ROOT=build/release-output/windows/cpack `
  -DUICREATOR_WINDOWS_PACKAGE_DIRECTORY=build/release-output/windows/packages `
  -DUICREATOR_RELEASE_JOBS=6
cmake --build build/release-controller --config Release --target UICreatorWindowsBoth
cmake --build build/release-controller --config Release --target UICreatorWindowsInstaller
```

Populate the SDK input directory with the current archives listed below before
running these targets. `UICREATOR_RELEASE_CONFIGURATION` defaults to `Release`.
Both targets share `UICREATOR_INSTALLER_STAGE_ROOT` so custom staging paths remain
consistent. The package output and CPack build directories are independently
configurable. The PowerShell frontends below accept equivalent path overrides.

Optional parameters include `-BuildRoot`, `-StageRoot`, `-SdkDirectory`,
`-X86BuildDirectory`, `-Configuration Release|RelWithDebInfo|Debug`, and `-Jobs`.
Use `-CMakeExecutable` to select a portable installation explicitly:

```powershell
$cmakeTool = 'C:\Program Files\CMake\bin\cmake.exe'
./Packaging/BuildWindows.ps1 -Architecture both -CMakeExecutable $cmakeTool -Jobs 6
```

For direct CMake use, open the matching Visual Studio Native Tools command
prompt first. Ninja's compiler architecture must match the option:

```sh
cmake -S . -B build/manual-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DUICREATOR_WINDOWS_ARCH=x64 -DBUILD_TESTING=ON
cmake --build build/manual-x64 --parallel 6
```

For a 32-bit compiler environment use a separate directory and
`-DUICREATOR_WINDOWS_ARCH=x86`; `x32` is accepted as an alias. Existing caches can
use `auto`, but new builds default to x64. A mismatch is rejected.

### Build the checked-in Visual Studio solution

The native projects in `UICreator.sln` use the **v145** toolset. Install Visual
Studio 2026 or Build Tools with that toolset, the x86/x64 C++ tools, and a Windows
10/11 SDK. SDK version `10.0` selects an installed compatible SDK. The Visual
Studio 2022 option above applies to the CMake workflow; it does not supply v145
for the checked-in solution.

From a Visual Studio 2026 Developer PowerShell or Developer Command Prompt, run
each full-solution build in sequence:

```powershell
msbuild UICreator.sln /t:Build /m:4 /p:Configuration=Debug /p:Platform=x86
msbuild UICreator.sln /t:Build /m:4 /p:Configuration=Release /p:Platform=x86
msbuild UICreator.sln /t:Build /m:4 /p:Configuration=Debug /p:Platform=x64
msbuild UICreator.sln /t:Build /m:4 /p:Configuration=Release /p:Platform=x64
```

Use `x86` at the solution level; it maps to the projects' `Win32` platform.
Editor executables are written to `Debug/UICreator.exe`,
`Release/UICreator.exe`, `x64/Debug/UICreator.exe`, and
`x64/Release/UICreator.exe`. Keep the projects' normal intermediate and output
directories; dependencies and post-build steps use these paths.

These builds include the solution's native libraries and test executables.
Font and image sources compile into the editor. A small CMake adapter builds
their native codec libraries for the matching architecture and configuration;
the project helper's post-build step prepares its own Python environment.
Python, Rust/Cargo and initial download access remain required. Put `cmake` and
`python` on PATH for these hooks. Use CMake/CPack for complete SDK payloads and
installers.

## Create the two Windows installers

After staging the payloads:

```powershell
./Packaging/BuildInstaller.ps1 -Architecture both -CorpusWorkbenchInstaller 'C:\release\CorpusWorkbench-1.0.2-windows-x64-setup.exe' -CorpusWorkbenchInstallerX86 'C:\release\CorpusWorkbench-1.0.2-windows-x86-setup.exe' -TestInstaller -SmokeApplications
```

This invokes actual CPack/NSIS and produces two independent installers. Use
`-Architecture x64` or `x86` for only one; that needs only its matching stage.
There is no architecture-selection page in these separate packages. The older
combined backend remains available through `-Architecture combined`.

Portable tool selection:

```powershell
./Packaging/BuildInstaller.ps1 -Architecture both -CorpusWorkbenchInstaller 'C:\release\CorpusWorkbench-1.0.2-windows-x64-setup.exe' -CorpusWorkbenchInstallerX86 'C:\release\CorpusWorkbench-1.0.2-windows-x86-setup.exe' -CMakeExecutable $cmakeTool -NsisExecutable 'C:\Program Files (x86)\NSIS\makensis.exe' -TestInstaller -SmokeApplications
```

Outputs are in `build/windows-installer/packages`: setup executables, SHA256
sidecars, per-package manifests and `installer.manifest.json`. Test mode installs
into isolated workspace directories, verifies all payload hashes, runs the
installed editor/compiler/codegen/viewer, and verifies uninstall and user-file
preservation without changing normal application registration or shortcuts.

The matching Workbench setup, its `.exe.sha256` checksum and `.exe.manifest.json`
producer record are required inputs. Both installer backends embed the verified
setup and run it silently before replacing Creator. Normal installation shares
`%LOCALAPPDATA%\Programs\CorpusWorkbench` with ESP-OS; Creator's uninstaller
leaves it installed. Each package uses the matching x86 or x64 Workbench;
the x86 installer supports 32-bit Windows. Direct CMake packaging
requires `CORPUS_WORKBENCH_INSTALLER`; the main project's
`UICreatorWindowsInstaller` target uses `UICREATOR_CORPUS_WORKBENCH_INSTALLER`
and `UICREATOR_CORPUS_WORKBENCH_INSTALLER_X86` for its two child setups.

Tests use `/TESTMODE=1`, which installs Workbench with `/ISOLATED` in an owned
sibling directory ending in `-CorpusWorkbench`. Tests verify that the parent
alone installs Workbench, upgrades it, preserves shared files on uninstall, and
fails safely when its child refuses a foreign directory. Pass
`-PreviousCorpusWorkbenchInstaller` to `TestInstaller.ps1` to exercise a real
version update from an older matching-architecture setup. Test results include
`dependency-installation.json`; optional application smokes open all six
Workbench tool pages using its bundled .NET runtime.

## SDK inputs for complete release packages

Complete installers include these published SDK archives and their `.sha256`
sidecars in a flat input directory:

```text
LVGLProtobuf-ESP32-Toolkit.zip
LVGLProtobuf-Arduino-Toolkit.zip
LVGLProtobuf-Pico-Toolkit.zip
LVGLProtobuf-Linux-Toolkit.zip
LVGLProtobuf-Linux-Keyboard-Profile.zip
LVGLProtobuf-Linux-aarch64-keyboard.tar.gz
LVGLProtobuf-Linux-x86_64.tar.gz
LVGLProtobufDisplay-windows.zip
```

Use SDK inputs from the matching release/CI artifacts. An existing Linux release
contains them and can supply a Linux-only build machine without a Windows build:

```sh
mkdir -p build/sdk-inputs build/sdk-extracted
dpkg-deb -x /path/to/PanelForge-Studio-1.0.2-Linux-x86_64.deb build/sdk-extracted
find build/sdk-extracted/usr/lib/lvgl-ui-creator/sdk -type f \
  \( -name '*.zip' -o -name '*.tar.gz' -o -name '*.sha256' \) \
  -exec cp -t build/sdk-inputs -- {} +
SDK_DIR=$(realpath build/sdk-inputs)
```

Building the Linux application itself does not require rebuilding a Windows
SDK. These archives are release-package inputs. For a local development build
and package that intentionally omits them, pass `--without-sdks` to
`BuildLinux.sh`; it sets `UICREATOR_LINUX_REQUIRE_SDKS=OFF`. Omit the option for
release builds to restore the complete SDK requirement.
Do not substitute stale ESP32/Arduino keyboard-profile ZIPs for current toolkits.

## Build on Linux, including ARM64 cross-compilation

In an Ubuntu terminal, change to the repository. On Windows use the same commands
inside WSL2, for example after `cd /mnt/e/source/LVGL_UI_Creator`.

```sh
sh Packaging/BuildLinux.sh --prepare --architecture x86_64 --jobs 6 --sdk-directory "$SDK_DIR"
sh Packaging/BuildLinux.sh --prepare --architecture aarch64 --jobs 6 --skip-sync --sdk-directory "$SDK_DIR"
```

Run the commands sequentially when sharing the default source mirror. `--prepare`
prepares pinned tools and the selected sysroot; omit it for incremental builds
after preparation. A normal build synchronizes source into a Linux filesystem
mirror. `--skip-sync` reuses that mirror, so omit it after changing source files.
This avoids compiling directly on a slow Windows-mounted filesystem.

For example, a fresh Linux-only checkout can build without release SDK inputs:

```sh
sh Packaging/BuildLinux.sh --prepare --architecture x86_64 --without-sdks --jobs 6
```

The default cache is `/var/tmp/lvgl-ui-desktop`. Use `--base` consistently on all
build/check commands to select another writable Linux directory. The default
builds are `build-x86_64-gcc11` and `build-aarch64-gcc11` below that base; executables
are in each `bin` directory. Generated toolchain files, logs, tool checksums and
`build-metadata.json` record the actual compiler/sysroot/options.

The frontend intentionally uses the matching GCC 11 compiler, headers and target
libraries. Mixing host GCC 15 headers or libraries into these builds can raise
the runtime ABI requirement or fail compilation. ARM uses generic ARMv8 code.

## Verify and package Linux

Run the prepared architecture checks:

```sh
python3 Packaging/BuildLinuxCheck.py --architecture x86_64
python3 Packaging/BuildLinuxCheck.py --architecture aarch64
```

The ARM checks use QEMU. They verify the actual target binaries and converters;
they do not replace testing on Raspberry Pi hardware.

Create DEB and portable archives using matching CMake/CPack:

```sh
BASE=/var/tmp/lvgl-ui-desktop
CMAKE_TOOL="$BASE/tools/cmake-4.5.1-linux-x86_64/bin/cmake"
python3 Packaging/PackageLinux.py --build-directory "$BASE/build-x86_64-gcc11" --architecture x86_64 --cmake "$CMAKE_TOOL" --output "$PWD/build/linux-desktop/packages"
python3 Packaging/PackageLinux.py --build-directory "$BASE/build-aarch64-gcc11" --architecture aarch64 --cmake "$CMAKE_TOOL" --emulator qemu-aarch64 --sysroot "$BASE/sysroots/arm64" --output "$PWD/build/linux-desktop/packages"
```

Within the prepared Linux build environment, each configured architecture also
provides the CMake target `UICreatorLinuxPackages`:

```sh
"$CMAKE_TOOL" --build "$BASE/build-x86_64-gcc11" --target UICreatorLinuxPackages --parallel 6
"$CMAKE_TOOL" --build "$BASE/build-aarch64-gcc11" --target UICreatorLinuxPackages --parallel 6
```

Refresh the source mirror with `BuildLinux.sh` after source changes. The
`PackageLinux.py` frontend restores the recorded toolchain environment and adds
payload audits and execution checks to CPack generation, making it the release
verification path.

Use `--output` for a shared artifact directory and `--jobs` to control build
parallelism. CPack stages on a Linux filesystem to preserve permissions; only
completed archives are copied to a Windows-mounted output directory.

Artifacts and verification reports are written to `--output`
(`build/linux-desktop/packages` above); without `--output`, they default to
`<build-directory>/packages`. These include DEB/TGZ files, SHA256 sidecars and a
`Linux-*.manifest.json`. Verification checks hashes, Unix permissions, ELF architecture, required helper resources,
desktop integration and runtime dependency metadata. It runs the packaged editor,
compiler, exporter, viewer and conversion helpers, natively or through QEMU.

The application ships its own SDL3 and helper runtimes. The operating system
supplies glibc, libstdc++, libgcc and its graphics-driver stack; the DEB declares
the measured requirements and desktop/Zenity dependencies. Check the final
package manifest for authoritative ABI requirements rather than assuming all
Linux distributions or 32-bit Raspberry Pi installations are compatible.

Install on the matching Linux architecture:

```sh
sudo apt install ./PanelForge-Studio-1.0.2-Linux-x86_64.deb
# On 64-bit Raspberry Pi OS, use the Linux-arm64.deb instead.
lvgl-ui-creator
```

Or extract the architecture's `.tar.gz` and run its `usr/bin/lvgl-ui-creator`
launcher. Keep the extracted `usr` tree together; the launcher locates private
libraries and resources relative to itself.

## Tests and launching Windows development builds

The Windows staging script builds release tools, not every test executable.
To run the complete native suite, enable tests in the existing x64 build cache
and build the default target from the matching developer environment:

```sh
cmake -S . -B build/windows-architectures/x64 -DBUILD_TESTING=ON
cmake --build build/windows-architectures/x64 --config Release --parallel 6
ctest --test-dir build/windows-architectures/x64 -C Release --output-on-failure --parallel 4
```

The suite includes serialization, generated code, device runtimes and editor
workflows: persistent settings, Clock and font memory, docking, widget clipboard,
canvas layout menus, native project dialogs and undo/redo, alongside keyboard,
themes, responsive layouts and performance replay.

Release compatibility checks also require the pinned older-LVGL source
checkouts. Run `python Tests/Integration/CodeGeneration/Versions/DownloadSources.py`
and configure the same cache with `-DUICREATOR_TEST_LVGL_VERSIONS=ON` before the
build. A missing checkout leaves its version-specific tests unregistered; check
`ctest --test-dir build/windows-architectures/x64 -C Release -N` before claiming
matrix coverage. Native MicroPython execution additionally requires its configured
interpreter (and WSL distribution on Windows); see `Tests/README.md`.
Visual baselines are updated explicitly, never automatically because a baseline
is missing; see `Tests/Visual/README.md`.

Launch a verified Windows stage in an isolated live copy:

```powershell
./Packaging/Launch.ps1 -ApplicationDirectory build/windows-installer/payload/x64 -Project path/to/project.json -KeepOpen
```

This keeps running app files separate from build outputs and uses an isolated
session directory. It does not close other copies or discard unsaved projects.

## Device libraries and firmware tools

ESP-IDF and Arduino CLI are not prerequisites for building the desktop editor.
Install and configure them when compiling/flashing those firmware targets.
The validated Arduino board is Nano ESP32 (`arduino:esp32:nano_nora`).

The Windows build script creates the matching Windows display SDK. Source
toolkits generate project-specific LVGL source lists from Protobuf inputs.
For complete generation/build commands and hardware settings, use:

- `Runtime/esp32/README.md` — ESP-IDF component and SPI example.
- `Runtime/arduino/README.md` — Arduino library generation and board setup.
- `Runtime/linux/README.md` — native Linux/Raspberry Pi runtime and board/display adapters.
- `Runtime/windows/README.md` — Windows display library and viewer.

## Collect installer-only releases

Once the selected desktop installers pass verification:

```sh
python3 Packaging/collect_release.py --version 1.0.2 --windows-packages build/windows-installer/packages --linux-packages build/linux-desktop/packages --macos-packages build/macos-installers --corpus-workbench-installer /path/to/CorpusWorkbench-1.0.2-windows-x64-setup.exe --corpus-workbench-installer-x86 /path/to/CorpusWorkbench-1.0.2-windows-x86-setup.exe --output build/releases/1.0.2 --metadata-output build/release-evidence/1.0.2
```

In Windows PowerShell, use `python` instead of `python3` if that is the installed
host interpreter command.

For a release built and verified only for Windows x64:

```sh
python3 Packaging/collect_release.py --version 1.0.2 --windows-packages build/windows-installer/packages --windows-architectures x64 --corpus-workbench-installer /path/to/CorpusWorkbench-1.0.2-windows-x64-setup.exe --output build/releases/1.0.2 --metadata-output build/release-evidence/1.0.2
```

Each supplied platform defaults to both of its supported architectures. Select
available subsets explicitly with `--windows-architectures x64` or
`--linux-architectures x86_64,arm64` or `--macos-architectures arm64`; omitted platforms are not required. A
selected installer must exist and pass its source `.sha256` check before any
files are copied. The collector supports three- and four-component versions.

Every release must also include the matching self-contained Corpus Workbench
setup, supplied with `--corpus-workbench-installer`. The collector checks its
versioned filename, Windows PE header and adjacent `.sha256` file, and records
its product, platform, bytes and SHA-256 in the external manifest. Missing or
invalid Workbench installers fail collection. Releases selecting Windows x86
also require its matching `--corpus-workbench-installer-x86` setup. These
Windows setups do not claim a native Linux/macOS Workbench GUI build.

Only the matching `*-setup.exe`, `.deb` and `.pkg` files enter `--output`. Publish these
installers as release assets. Portable archives, SDKs, source trees, unpacked
payloads, checksums, manifests and logs stay outside this directory. Audit hashes
and `release.json` go to `--metadata-output`, which defaults to a sibling
`<output>-metadata` directory and cannot be placed inside the installer output.
Existing unexpected files or different installers are preserved and cause a
clear error; choose a new output directory rather than mixing release contents.

Version 1.0.2 uses a three-component release tag, compatible with the updater
in older releases. Help > Check for Update selects the matching operating
system and architecture installer.

## Cross-build macOS with OSXCross

The macOS frontend runs on **Linux x86_64**, including Ubuntu under WSL2 on
Windows. It produces separate Intel `x86_64` and Apple Silicon `arm64` builds.
The application deployment target remains **macOS 13.5 or newer**.
Mac binaries cannot be executed by this Linux build host.

No existing Mac SDK or Xcode installation is required. The prepare command
downloads the pinned Apple SDK 15.4 from Apple's public software-update service,
OSXCross, CMake 4.5.1, isolated Rust 1.85.1 with both Apple
targets, and the separate native Mac Python project-helper runtime. Download versions,
source URLs and hashes are recorded in the private cache. The bootstrap can
install the versioned LLVM 21.1.8 build prerequisites on a supported Ubuntu
host after checking the package plan; it refuses plans that upgrade or remove
existing packages. Python 3.12 or newer and Git are host prerequisites.

From the repository in an Ubuntu terminal:

```sh
sh Packaging/BuildMacOS.sh --prepare --install-dependencies --architecture both --jobs 6 --package --output "$PWD/build/macos-desktop/packages"
```

On Windows, open an Ubuntu WSL2 terminal and change to the checkout, for example
`cd /mnt/e/source/LVGL_UI_Creator`, then run the same command. The prepared
toolchain and source mirror live in `/var/tmp/lvgl-ui-macos` by default; use
`--base` consistently to choose another Linux filesystem cache.

Use `--architecture x86_64` or `--architecture arm64` for one target. Omit
`--prepare` on later builds to reuse the tools and helper runtimes. The normal
build refreshes the source mirror. `--skip-sync` deliberately reuses that mirror
and should only be used while building an unchanged source snapshot.

Published device SDK inputs are downloaded and checked against the matching
release manifest, or extracted from the checksum-verified Linux x64 DEB when the
release contains only installers. To use already verified release inputs, pass
`--sdk-directory /absolute/path/to/sdk-inputs`. Development builds can use
`--without-sdks`; the editor still embeds its project-creation toolkits.
`--configure-only` validates the configuration without compiling, and
`--sdk-release 0.9.6` selects existing SDK inputs for an unreleased source tree.

Each architecture has a `build-<architecture>` directory under the cache, with
its generated CMake toolchain, configure/build logs and `build-metadata.json`.
The frontend configures the actual Darwin C, C++, Objective-C and Objective-C++
compilers and selects the matching Apple Rust target. Host Python runs build
steps; converter libraries are cross-compiled and linked into the application.

The cross-build archives contain a conventional `PanelForge Studio.app`, its display library
and CLI tools, bundled converters and project resources. Packaging relocates
private dylibs, checks Mach-O architecture/deployment/load paths, and applies
ad-hoc signatures. These builds are not Developer ID signed or notarized.
Runtime and Gatekeeper testing requires an actual Mac. Apple SDK/toolchain
inputs stay in the build cache and are not included in application packages.

To produce the release installer, run the **macOS native installers** workflow
against the exact source commit and verified transfer inputs. Its disposable
GitHub Mac runner invokes the native wrapper against the cross-build ZIP and
its architecture manifest. Use CMake/CPack 4.5.1;
`pkgbuild`, `productbuild`, `pkgutil` and `codesign` come from macOS:

```sh
python3 Packaging/MacOSInstaller.py --archive /path/to/PanelForge-Studio-1.0.2-macOS-arm64.zip --manifest /path/to/macOS-arm64.manifest.json --version 1.0.2 --architecture arm64 --expected-source-commit FULL_SOURCE_SHA --output build/macos-installer-arm64
```

The command above is the workflow's runner command. Use `x86_64` and its
matching archive/manifest on the Intel runner. This invokes
CPack's `productbuild` generator, audits the expanded payload, installs into
`/Applications`, and runs the installed editor, converters, exporters, viewer
and language-model helper. Run it on a disposable build Mac with no existing
Creator installation. The wrapper requires `GITHUB_ACTIONS=true` for its
installation check and is intended for those disposable runners. The PKG is
unsigned and its app is ad-hoc signed; no
Developer ID or notarization is claimed. The **macOS native installers** GitHub
workflow performs the same checks on Intel and Apple Silicon runners using
exact-source private transfer inputs. Only the resulting `.pkg` files are public
release binaries; ZIP/TGZ inputs and audit evidence remain build artifacts.

See [Packaging/MACOS.md](Packaging/MACOS.md) for bundle layout, verification,
signing details and troubleshooting. The frontend follows the upstream
[OSXCross workflow](https://github.com/tpoechtrager/osxcross).

## Automatic builds and tests

GitHub Actions builds and tests every push and pull request across Windows
x86/x64 Debug and Release, Linux x64/ARM64, and macOS Intel/Apple Silicon.
Separate jobs compile ESP32, Arduino, Pico 1 and Pico 2 firmware and test the
managed corpus tools. See [Docs/CI.md](Docs/CI.md) for coverage, logs, artifacts
and local reproduction commands.

## Troubleshooting

- **Architecture/compiler mismatch:** use a separate build directory and the
  matching developer environment; do not relabel an existing binary.
- **CMake/CPack selection:** pass `-CMakeExecutable` on Windows or `--cmake` on
  Linux. Keep sibling CTest/CPack at the same version.
- **NSIS not found:** install it or pass `-NsisExecutable` explicitly.
- **Converter build failures:** check the FreeType/Brotli and native codec
  build logs, Cargo toolchain/target, and `UICreatorConverter --help`. Project
  helper Python is separate from the converter libraries.
- **ARM exec-format errors:** check QEMU/binfmt and the configured target
  sysroot. Do not copy x86 helper executables into an ARM package.
- **Missing/incompatible Linux libraries:** use the launchers and a distribution
  meeting the package's recorded ABI requirements; do not replace the system
  glibc with bundled libraries.
- **No Linux file chooser:** install Zenity. DEB dependencies install it; portable
  archives rely on the host's desktop runtime packages.
- **Changed toolchain/cache:** use a fresh build tree. The Linux frontend tracks
  its toolchain signature and refreshes compiler detection when it changes.

Additional details: `Packaging/WINDOWS.md`, `Packaging/LINUX.md`,
`Docs/Professional-workflows.md`, and `Tests/README.md`.

## Raspberry Pi Pico 1 and Pico 2 firmware

These are native Pico SDK targets, separate from the Linux ARM64 desktop app.
In the editor choose **Export > Create firmware project > Raspberry Pi**, then
**Raspberry Pi Pico 1** or **Raspberry Pi Pico 2**. C output links the exported
UI directly; Protobuf output includes the project-specific display library.

On Windows or Linux, install Pico SDK 2.3.1 or newer, Arm GNU bare-metal GCC,
Ninja, CMake 3.24+ and Python 3.10+. The SDK's `picotool` must be installed or
available to its normal extra-output build step. Put the compiler and Ninja on
PATH. The editor's **Build this project** handoff detects the board; set
**Pico SDK folder**, then Build. Tool version and SDK paths are saved with the
device target. UF2 flashing remains an explicit copy to the board's BOOTSEL drive.

The source generators work on both Windows and Linux:

```sh
python Runtime/pico/make_sdk.py project.pb --board pico --output build/pico-display --zip
python Runtime/pico/make_sdk.py project.pb --board pico2 --output build/pico2-display --zip
cmake -S build/pico-display -B build/pico-display/firmware -G Ninja -DPICO_SDK_PATH=/absolute/path/pico-sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build/pico-display/firmware --parallel
```

On Windows, use an SDK path such as `C:/pico/pico-sdk`. Build the `pico2-display`
folder separately for Pico 2. The outputs are `lvgl_pico_display.elf`, `.bin`
and `.uf2`. Pico 1 selects RP2040; Pico 2 selects RP2350 Arm Secure. The example
has display/touch callbacks for your own panel and a small partial draw buffer.
Configure the callbacks before expecting visible output on physical hardware.
See `Runtime/pico/README.md` for direct C input, source pruning, stack/heap
layout, memory budgets and integration into another firmware project.

## MicroPython source export

The editor and compiler include a MicroPython exporter. The normal Windows and
Linux builds above embed its runtime; no separate Python package is needed to
export a project. In the editor choose **Export > MicroPython project...**.
The command-line forms are:

```sh
UICreatorCodeGen --format micropython project.json generated_micropython
LVGLCompiler --format micropython --target 9.3 project.pb generated_micropython
```

The output requires LVGL-enabled MicroPython from the official
[lvgl/lv_binding_micropython](https://github.com/lvgl/lv_binding_micropython)
source. It targets binding revision
`032dda4b7e8419702a4b9c4c8748a4d85d51be61` and that revision's LVGL 9.3.0
submodule, independently of the editor's LVGL. Use the upstream
[lv_micropython](https://github.com/lvgl/lv_micropython) instructions for your
MicroPython port and board. Merge the generated `lv_conf.defaults.h` into the
binding's configuration, keeping its garbage collector and allocator settings,
then rebuild firmware to regenerate the enabled Python APIs.

Upload the generated scripts, `ui.json` and assets. Initialize your board's
display/input drivers and event loop, then call `ui.create()`. The exported
README includes setup and application variable-access examples. Preflight
reports custom native widgets or unsupported styles that require C/Protobuf
output. Barcode and QR content is exported as bitmap assets.
See [MicroPython export](CodeGeneration/MicroPython/README.md) for compatibility
and lifecycle details.

## UI Creator XML export and runtime loading

The standard build includes UI Creator XML, our typed XML representation of
the existing Protobuf project model. Select **Export > UI Creator XML (.xml)...**,
or run:

```sh
LVGLCompiler project.json --format xml --target 9.6 --output screen.xml
UICreatorViewer screen.xml --frames 20
ctest --test-dir build/release -L xml --output-on-failure
```

The existing runtime memory/file entry points detect either format. No extra
XML dependency, separate widget engine or Pro tool is needed. Full builds set
`LVSERIAL_USE_XML=ON`; disable it to remove the codec. Device profiles keep it
off by default and can opt in with their generator's `--enable-xml` option.
See [XML export and runtime integration](CodeGeneration/XML.md) for the schema,
platform settings, memory tradeoffs and conversion commands.
