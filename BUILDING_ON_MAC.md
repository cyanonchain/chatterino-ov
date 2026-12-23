# Building Chatterino OV on Apple Silicon

These instructions use a native arm64 shell, Homebrew Qt 6, Conan 2 and Ninja. The CMake deployment target is macOS 13.0.

## Update an existing Mac build

Start in the repository root on the `chatterino7` branch. If your terminal is already in `chatterino-ov/build`, run `cd ..` first.

```sh
git pull --ff-only
git submodule update --init --recursive
cd build
cmake -S .. -B .
cmake --build . --parallel
```

This reuses the existing CMake cache and regenerates `bin/ChatterinoOV.app` if an earlier deployment moved it. If `conanfile.py` changed, rerun the [Conan install command](#install-native-dependencies) from `build` before configuring CMake.

For the error `Velopack 1.2.0 requires the .NET 8 runtime`, follow [Install .NET 8](#install-net-8) once. Otherwise skip to [Deploy and package](#deploy-and-package).

## First build

Install Xcode, select its Command Line Tools in Xcode Settings under Locations, and install [Homebrew](https://brew.sh/). Run these commands from the repository root.

```sh
brew install cmake ninja conan nasm pkg-config rapidjson qt@6 p7zip
git submodule update --init --recursive
conan profile detect --exist-ok
mkdir -p build
cd build
```

### Install native dependencies

Run in `build` to generate the CMake toolchain and stage the media tools and licenses.

```sh
conan install .. \
  -s:a compiler.cppstd=20 \
  -s:a build_type=Release \
  -c tools.cmake.cmaketoolchain:generator=Ninja \
  -s:h arch=armv8 \
  -b missing \
  --output-folder=. \
  -o with_openssl3=True \
  -o "ffmpeg/*:with_libdav1d=False" \
  -o "ffmpeg/*:enable_decoders=h264,hevc,vp8,vp9,mpeg4,mjpeg,png,gif,webp"
```

### Configure and compile

```sh
cmake \
  -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=conan_toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)" \
  -DUSE_PRECOMPILED_HEADERS=OFF \
  -DCHATTERINO_NO_AVIF_PLUGIN=On \
  -DFORCE_JSON_GENERATION=Off \
  -DMOLTORINO_VELOPACK=ON ..
cmake --build . --parallel
```

Check for `Velopack 1.2.0: enabled` during configuration. The build should produce `bin/ChatterinoOV.app`, `bin/velopack_libc_osx.dylib`, `bin/licenses/Velopack.txt` and `bin/moltorino-build-identity.json`.

## Install .NET 8

Velopack packaging requires `Microsoft.NETCore.App 8.x`. Skip installation if `dotnet --list-runtimes` already lists it. For a local Arm64 runtime, run these commands in `build`.

```sh
curl -fsSL https://dot.net/v1/dotnet-install.sh -o dotnet-install.sh &&
  bash dotnet-install.sh --channel 8.0 --runtime dotnet --architecture arm64 --install-dir "$HOME/.dotnet"
"$HOME/.dotnet/dotnet" --list-runtimes
```

Look for a line beginning with `Microsoft.NETCore.App 8.`. The packaging script checks `$HOME/.dotnet` automatically. For a custom installation, set `DOTNET_ROOT` to the directory containing the `dotnet` executable.

## Deploy and package

Stay in `build`. Save the previous staged app before deploying a fresh copy from `bin`.

```sh
if [ -d ChatterinoOV.app ]; then
    mv ChatterinoOV.app "ChatterinoOV.app.backup-$(date +%s)"
fi
export Qt6_DIR="$(brew --prefix qt@6)"
export MACOS_CODESIGN_CERTIFICATE="-"
bash ../.CI/MacDeploy.sh
```

Check for `Staging Velopack runtime into the app bundle`. The deployment script skips optional PDF and virtual keyboard plugins. If you see `Cannot resolve rpath` or another Qt error, stop before packaging. A signature alone does not verify that Qt found every dependency.

After successful deployment, create the installer in a fresh output directory. Keep previous packages separate so the feed only contains the current build.

```sh
if [ -d velopack-macos ]; then
    mv velopack-macos "velopack-macos.backup-$(date +%s)"
fi
bash ../.CI/package-velopack-unix.sh --platform macos --pack-dir ChatterinoOV.app --output-dir velopack-macos
```

Install the `*-Setup.pkg` from `velopack-macos/` to test automatic updates. Keep `releases.osx-arm64-stable.json` and its matching `*-full.nupkg` together for the OVTV API uploader. Use a higher package version when testing an upgrade.

These commands use ad hoc signing for local testing. Public distribution needs Developer ID signing and notarization.
