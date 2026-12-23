# Building on macOS

Chatterino OV is built in CI as an Apple Silicon macOS 13+ app.
Local updater builds use the same arm64 target and Velopack.

## Installing dependencies

1. Install Xcode and Xcode Command Line Utilities
1. Start Xcode, go into Settings -> Locations, and activate your Command Line Tools
1. Install [Homebrew](https://brew.sh/#install)  
   We use this for dependency management on macOS
1. Install the build tools:  
   `brew install cmake ninja conan nasm pkg-config rapidjson qt@6 p7zip`
1. Install the .NET 8 runtime used by Velopack packaging:  
   [Download the macOS Arm64 runtime](https://dotnet.microsoft.com/download/dotnet/8.0).
   `dotnet --list-runtimes` must include a `Microsoft.NETCore.App 8.` line.

## Building

### Building from terminal

1. Open a terminal
1. Go to the project directory where you cloned Chatterino OV and its submodules
1. Run `git submodule update --init --recursive` in the repository root.
1. Create a Conan profile if you do not already have one:  
   `conan profile detect`
1. Create a build directory and go into it:  
   `mkdir build && cd build`
1. Install the native dependencies, including the bundled media tools:  
   `conan install .. -s:a compiler.cppstd=20 -s:a build_type=Release -c tools.cmake.cmaketoolchain:generator=Ninja -s:h arch=armv8 -b missing --output-folder=. -o with_openssl3=True -o "ffmpeg/*:with_libdav1d=False" -o "ffmpeg/*:enable_decoders=h264,hevc,vp8,vp9,mpeg4,mjpeg,png,gif,webp"`
1. Run CMake with Velopack enabled. To enable Lua plugins in your build add `-DCHATTERINO_PLUGINS=ON` to this command.  
   `cmake -G Ninja -DCMAKE_TOOLCHAIN_FILE=conan_toolchain.cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)" -DUSE_PRECOMPILED_HEADERS=OFF -DCHATTERINO_NO_AVIF_PLUGIN=On -DFORCE_JSON_GENERATION=Off -DMOLTORINO_VELOPACK=ON ..`  
   The configure output must include `Velopack 1.2.0: enabled`.
1. Build:  
   `cmake --build . --parallel`

The app bundle is `bin/ChatterinoOV.app`. A Velopack build also writes `bin/velopack_libc_osx.dylib`, `bin/licenses/Velopack.txt`, and `bin/moltorino-build-identity.json`.

### Packaging the updater

Stay in the `build` directory.

1. Remove any previously deployed bundle so deploy uses the new build:  
   `rm -rf ChatterinoOV.app`
1. Deploy Qt and the Velopack runtime into the app:  
   `export Qt6_DIR="$(brew --prefix qt@6)"`

   `export MACOS_CODESIGN_CERTIFICATE="-"`  
   `../.CI/MacDeploy.sh`  
   This step must print `Staging Velopack runtime into the app bundle`.
1. Create the Velopack installer:  
   `bash ../.CI/package-velopack-unix.sh --platform macos --pack-dir ChatterinoOV.app --output-dir velopack-macos`

This command uses ad hoc signing for local tests. Public distribution needs Developer ID signing and notarization.

The installer is `velopack-macos/OVTV.ChatterinoOV-osx-arm64-stable-Setup.pkg`.
Install Chatterino OV from that package. A copied `.app` or a DMG will not receive automatic updates.
Keep `velopack-macos/releases.osx-arm64-stable.json` and the matching `*-full.nupkg` for the update upload.

### Other building methods

You can achieve similar results by using an IDE like Qt Creator, although this is undocumented but if you know the IDE you should have no problems applying the terminal instructions to your IDE. The IDE build still needs `-DMOLTORINO_VELOPACK=ON` and `-DCMAKE_OSX_ARCHITECTURES=arm64`.
