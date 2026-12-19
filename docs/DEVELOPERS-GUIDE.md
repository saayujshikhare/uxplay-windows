# Multi-architecture developer guide

The x64 and ARM64 builds share one entry point for local development and CI:

```powershell
.\build.ps1 package -Architecture x64
.\build.ps1 package -Architecture arm64
```

It installs missing MSYS2 packages, builds the C++ application, the console
`uxplay.exe` engine and the Bluetooth beacon, deploys Qt and GStreamer,
discovers transitive DLL dependencies, runs the isolated runtime self-test,
and creates the portable ZIP and MSI. The console `uxplay.exe` is included in
both release bundles for debugging.

## Targets

- `uxplay-windows` is the Qt GUI app. It links the static `uxplay` library and
  includes the update checker.
- `uxplay-console` builds `uxplay.exe`, the console UxPlay engine. Its entry
  point is `src/uxplay_main.cpp`. It links the same static `uxplay` library and
  configures the bundled GStreamer paths when `lib\gstreamer-1.0` exists next to
  the executable. In a plain build folder it keeps the existing environment, so
  a development GStreamer installation can still be used.

The app version comes from `project(AirPlayGUI VERSION ...)` in `CMakeLists.txt`.
CMake passes it to the GUI as `UXPLAY_WINDOWS_VERSION` for the update checker.
`product.wxs` has its own `Version` value; update both files when you prepare a
release.

## Update checker

`src/updatechecker.cpp` uses Qt Network to request the latest stable GitHub
release for `leapbtw/uxplay-windows`. The app starts a silent check about
3 seconds after startup. The **Check for updates** button in the app window and
the tray menu action start a manual check and show a dialog with the result.

When a newer release exists, the button changes to **Download update (v...)**.
The button and the update dialog open the validated GitHub release page in the
default browser. The checker never downloads or runs an installer. Release tags
are compared by numeric parts. A leading `v` is optional, so tags such as
`v2.1.0` and `2.1.0.1736` work. Tags without a numeric prefix, such as `beta3`
or `release-2.2.0`, are ignored.

## One-time prerequisites

- Windows 10 or Windows 11
- [MSYS2](https://www.msys2.org/) installed in `C:\msys64`
- Python 3.14 for Windows, native to the target architecture for the WinRT Bluetooth beacon
- .NET 8 SDK for the WiX MSI (not needed with `-SkipInstaller`)
- Visual Studio Build Tools with the C++ workload, required to build the Bonjour components

If MSYS2 is installed elsewhere, pass its path:

```powershell
.\build.ps1 package -Architecture arm64 -MsysRoot D:\msys64
```

If native Python is not on `PATH`, select it explicitly:

```powershell
.\build.ps1 package -Architecture arm64 -BeaconPython C:\Python314-arm64\python.exe
```

## Commands

The examples below build x64; replace `x64` with `arm64` for the ARM64 build.

```powershell
# Install or update required MSYS2 and Python packages
.\build.ps1 bootstrap -Architecture x64

# Compile without creating a distributable bundle
.\build.ps1 build -Architecture x64

# Build, bundle, verify, and produce ZIP + MSI
.\build.ps1 package -Architecture x64

# Verify an existing release folder in an isolated runtime environment
.\build.ps1 test -Architecture x64

# Remove only the selected architecture's build outputs
.\build.ps1 clean -Architecture x64
```

For a faster developer package without WiX:

```powershell
.\build.ps1 package -Architecture x64 -SkipInstaller
```

## Output layout

```text
out/<arch>/build       CMake and Ninja build
out/<arch>/beacon      PyInstaller build
out/<arch>/artifacts   MSI and portable ZIP
release                verified runtime staging folder
Bonjour SDK            generated/cached SDK for the selected architecture
```

## How runtime bundling works

`packaging/gstreamer-features.txt` contains stable GStreamer element names. 
During every build, the installed GStreamer registry maps
those names to the current plugin DLLs.

The Bluetooth component is packaged using Python for Windows, 
while MSYS2 Python is used for GStreamer-related tasks.

After Qt and GStreamer plugins are staged, the dependency collector recursively
reads every PE import with `objdump` and copies the matching runtime DLL from
the active MSYS2 UCRT64 or CLANGARM64 environment. ABI filename changes such as
`libx265-215.dll` to `libx265-216.dll` therefore require no repository update.

The console `uxplay.exe` is copied from the build folder into `release`, so both
the portable ZIP and MSI include it. `scripts/verify-bundle.ps1` requires it and
runs `uxplay.exe -v` in the isolated environment. The runtime self-test also
checks that `uxplay.exe` is present.

The final self-test runs with system GStreamer paths disabled. A missing plugin
or non-system DLL makes both local packaging and CI fail.
