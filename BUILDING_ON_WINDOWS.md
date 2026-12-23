# Building on Windows

Use MSVC x64, CMake 3.24 or newer, Ninja, Git, Python 3 and Conan 2. Run the build commands from the fork root in an x64 Native Tools Command Prompt.

## Prerequisites

### Visual Studio

Download and install [Visual Studio 2022 Community](https://visualstudio.microsoft.com/downloads/). In the installer, select "Desktop development with C++".

Notes:

- This installation will take about 8 GB of disk space
- You do not need to sign in with a Microsoft account after setup completes. You may simply exit the login dialog.

### Qt

1. Visit the [Qt Open Source Page](https://www.qt.io/download-open-source).
2. Scroll down to the bottom
3. Then select "Download the Qt Online Installer"
4. Within the installer, Qt will prompt you to create an account to access Qt downloads.

Notes:

- Installing the latest **stable** Qt version is advised for new installations, but if you want to use your existing installation please ensure you are running **Qt 6 MSVC x64** (CI uses 6.9.3).

#### Components

When prompted which components to install, do the following:

1. Unfold the tree element that says "Qt"
2. Unfold the top most tree element (latest stable Qt version, e.g. `Qt 6.9.3`)
3. Under this version, select the following entries:
   - `MSVC 2019 64-bit` (or `MSVC 2022 64-bit` from Qt 6.8 onwards)
   - `Additional Libraries` > `Qt Image Formats`
4. Under the "Tools" tree element (at the bottom), ensure that `Qt Creator X.X.X` and `Debugging Tools for Windows` are selected. (they should be checked by default)
5. Continue through the installer and let the installer finish installing Qt.

Note: This installation will take about 2 GB of disk space.

Once Qt is done installing, make sure you add its bin directory to your `PATH` (e.g. `C:\Qt\6.9.3\msvc2022_64\bin`)

<details>
   <summary>How to add Qt to PATH</summary>

1. Type "path" in the Windows start menu and click `Edit the system environment variables`.
2. Click the `Environment Variables...` button bottom right.
3. In the `User variables` (scoped to the current user) or `System variables` (system-wide) section, scroll down until you find `Path` and double click it.
4. Click the `New` button top right and paste in the file path for your Qt installation (e.g. `C:\Qt\6.9.3\msvc2022_64\bin` by default).
5. Click `Ok`

</details>

Conan supplies Boost and the video dependencies. Install NASM for codec builds if your Conan profile needs it.

## Building

### Using CMake

#### Install conan 2

Install [conan 2](https://conan.io/downloads.html) and make sure it's in your `PATH` (default setting).

<details>
   <summary>Adding conan to your PATH if you installed it with pip</summary>

_Note: This will add all Python-scripts to your `PATH`, conan being one of them._

1. Type "path" in the Windows start menu and click `Edit the system environment variables`.
2. Click the `Environment Variables...` button bottom right.
3. In the `System variables` section, scroll down until you find `Path` and double click it.
4. Click the `New` button top right.
5. Open up a terminal `where.exe conan` to find the file path (the folder that contains the conan.exe) to add.
6. Add conan 2's file path (e.g. `C:\Users\example\AppData\Roaming\Python\Python311\Scripts`) to the blank text box that shows up. This is your current Python installation's scripts folder.
7. Click `Ok`

</details>

If you have no default Conan profile, run the following in the x64 Native Tools Command Prompt.

1. Generate a new profile  
   `conan profile detect`

#### Build

Velopack updates are available for the Windows x64 MSVC build. Install the [.NET 8 runtime](https://dotnet.microsoft.com/download/dotnet/8.0) before packaging. `dotnet --list-runtimes` must include a `Microsoft.NETCore.App 8.` line.

Open a terminal with the Visual Studio environment variables (e.g. `x64 Native Tools Command Prompt for VS 2022`), cd to the cloned Chatterino OV directory and run the following commands. Ninja must be on your `PATH`. Replace the Qt path with your own MSVC 64-bit Qt install.

```cmd
git submodule update --init --recursive
mkdir build
cd build
conan install .. -s:a compiler.cppstd=20 -s:a build_type=Release -c tools.cmake.cmaketoolchain:generator=Ninja -b missing --output-folder=. -o with_openssl3=True -o "ffmpeg/*:with_libdav1d=False" -o "ffmpeg/*:enable_decoders=h264,hevc,vp8,vp9,mpeg4,mjpeg,png,gif,webp"
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="conan_toolchain.cmake" -DCMAKE_PREFIX_PATH="C:\Qt\6.12.1\msvc2022_64" -DMOLTORINO_VELOPACK=ON -DMOLTORINO_WINDOWS_APP_ID=OVTV.ChatterinoOV ..
cmake --build . --parallel
```

The configure output must include `Velopack 1.2.0: enabled`.
The app is `bin\ChatterinoOV.exe`. A Velopack build also writes `bin\velopack_libc.dll`, `bin\licenses\Velopack.txt`, and `bin\moltorino-build-identity.json`.

For Debug use a separate directory, change both Conan and CMake to Debug, and select the Debug MSVC runtime. Package only Release builds.

For internal update testing configure with `-DMOLTORINO_UPDATE_CHANNEL=internal -DMOLTORINO_WINDOWS_APP_ID=OVTV.ChatterinoOVUpdaterTest`. Use separate output directories and increasing project versions. The packager creates unsigned installers by default.

Windows ARM builds do not publish a Velopack feed.

#### Deploying Qt libraries

For incremental builds reuse the configured directory and run only `cmake --build . --parallel`. Rerun Conan when dependencies or profiles change. Use a fresh build directory for a release so stale files cannot enter the installer. Conan preloads Chatterino2 with OpenSSL and media files.

Once Chatterino OV has finished building, stage a runtime directory from the build directory:

```cmd
windeployqt bin\ChatterinoOV.exe --release --no-compiler-runtime --no-translations --no-opengl-sw --dir Chatterino2\ --force-openssl
copy bin\ChatterinoOV.exe Chatterino2\
xcopy /E /I /Y bin\licenses Chatterino2\licenses
xcopy /E /I /Y bin\support Chatterino2\support
copy bin\velopack_libc.dll Chatterino2\
copy bin\moltorino-build-identity.json Chatterino2\
powershell -ExecutionPolicy Bypass -File ..\.CI\deploy-crt.ps1 Chatterino2 -Architecture x64
```

Can't find windeployqt? You forgot to add your Qt bin directory (e.g. `C:\Qt\6.12.1\msvc2022_64\bin`) to your `PATH`

#### Packaging the updater

In PowerShell at the repository root, create the Velopack installer:

```powershell
.\.CI\package-velopack.ps1 -PackDir build\Chatterino2 -OutputDir build\velopack-windows
```

The installer is `build\velopack-windows\OVTV.ChatterinoOV-win-x64-stable-Setup.exe`.
Install Chatterino OV from that Setup file. A zip or a copied `ChatterinoOV.exe` will not receive automatic updates.
Keep `build\velopack-windows\releases.win-x64-stable.json` and `build\velopack-windows\OVTV.ChatterinoOV-<version>-win-x64-stable-full.nupkg` for the update upload.

### Developing in Qt Creator

Import the configured CMake build directory using the same MSVC x64 Qt kit. Use the deployment and packaging steps above from that build directory.

#### Formatting

To automatically format your code, do the following:

1. Download [LLVM 16.0.6](https://github.com/llvm/llvm-project/releases/download/llvmorg-16.0.6/LLVM-16.0.6-win64.exe)
2. During the installation, make sure to add it to your path
3. Enable Beautifier under `Extensions` on the left (check "Load on start" and restart)
4. In Qt Creator, Select `Tools` > `Options` > `Beautifier`
5. Under `General` select `Tool: ClangFormat` and enable `Automatic Formatting on File Save`
6. Under `Clang Format` select `Use predefined style: File` and `Fallback style: None`

### Building on MSVC with AddressSanitizer

Make sure you installed `C++ AddressSanitizer` in your VisualStudio installation like described in the [Microsoft Docs](https://learn.microsoft.com/en-us/cpp/sanitizers/asan#install-the-addresssanitizer).

To build Chatterino with AddressSanitizer on MSVC, you need to add `-DCMAKE_CXX_FLAGS=/fsanitize=address` to your CMake options.

When you start Chatterino, and it's complaining about `clang_rt.asan_dbg_dynamic-x86_64.dll` missing,
copy the file found in `<VisualStudio-installation-path>\VC\Tools\MSVC\<version>\bin\Hostx64\x64\clang_rt.asan_dbg_dynamic-x86_64.dll` to the `Chatterino` folder inside your `build` folder.

To learn more about AddressSanitizer and MSVC, visit the [Microsoft Docs](https://learn.microsoft.com/en-us/cpp/sanitizers/asan).

### Developing in CLion

Select MSVC x64 and Ninja. Run the Conan install command above in the CLion build directory first. Use the same CMake flags and Release profile as the command line, with the absolute path to that directory’s conan_toolchain.cmake.

#### Debugging

To visualize Qt types like `QString`, you need to inform CLion and LLDB
about these types.

1. Set `Enable NatVis renderers for LLDB option`
   in `Settings | Build, Execution, Deployment | Debugger | Data Views | C/C++` (should be enabled by default).
2. Use the official NatVis file for Qt from [`qt-labs/vstools`](https://github.com/qt-labs/vstools) by saving them to
   the project root using PowerShell:

<!--
We can't use Invoke-RestMethod here, because it will automatically convert the body to an xml document.
-->

```powershell
(iwr "https://github.com/qt-labs/vs-debugtools/raw/refs/heads/dev/natvis/qt6.natvis").Content.Replace('##NAMESPACE##::', '') | Out-File qt6.natvis
# [OR] using the permalink
(iwr "https://github.com/qt-labs/vs-debugtools/raw/4f002491c61714684a8c6cbbd7290c1d891d94eb/natvis/qt6.natvis").Content.Replace('##NAMESPACE##::', '') | Out-File qt6.natvis
```

Now you can debug the application and see Qt types rendered correctly.
If this didn't work for you, try following
the [tutorial from JetBrains](https://www.jetbrains.com/help/clion/qt-tutorial.html#debug-renderers).
