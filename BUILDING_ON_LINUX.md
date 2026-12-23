# Chatterino OV on Linux

For the x86-64 release environment use the Ubuntu container and Qt toolchain in [Build](.github/workflows/build.yml). For a native build use a recent compiler with C++20 support, Qt 6 including SVG, SQL, SQLite, private headers and image formats, Boost with JSON, OpenSSL, WebP, libnotify and libsecret. TikTok login needs WebKitGTK 4.1 >= 2.42 and JSON-GLib.

Example dependencies for Ubuntu 24.04 with a compatible Qt kit installed separately if needed:

```sh
sudo apt install build-essential git cmake ninja-build pkg-config python3 curl unzip perl nasm meson zlib1g-dev libboost-all-dev libssl-dev libwebp-dev libnotify-dev libsecret-1-dev libwebkit2gtk-4.1-dev libjson-glib-dev qt6-base-dev qt6-base-private-dev qt6-svg-dev qt6-image-formats-plugins libqt6sql6-sqlite
```

Run from the fork root in Bash with CMake 3.24 or newer. Initialize the submodules and prepare the pinned video libraries, FFmpeg tools and licenses once per dependency change. Reuse the build tree for source edits.

```sh
git submodule update --init --recursive
export MOLTORINO_VIDEO_WORKSPACE="$PWD/build/video"
export MOLTORINO_VIDEO_PREFIX="$MOLTORINO_VIDEO_WORKSPACE/install"
bash .CI/build-video-dependencies.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$MOLTORINO_VIDEO_PREFIX" \
  -DMOLTORINO_MEDIA_TOOLS_DIR="$MOLTORINO_VIDEO_PREFIX/support/media" \
  -DSKIP_JSON_GENERATION=ON -DMOLTORINO_VELOPACK=ON
cmake --build build --parallel
```

Run `build/bin/ChatterinoOV`. For incremental builds repeat just the last command. Limit parallelism with `--parallel 4` if memory is tight.

## AppImage and updates

Use glibc x86-64 for the pinned updater. Set `-DMOLTORINO_VELOPACK=OFF` for a regular build without updates. For distribution use the CI container with FUSE or AppImage extraction support. Set `QT_ROOT_DIR` to the Qt installation prefix for a non-system kit. Check that `dotnet --list-runtimes` includes Microsoft.NETCore.App 8.x.

```sh
(cd build && sh ../.CI/CreateAppImage.sh)
bash .CI/package-velopack-unix.sh --platform linux --pack-dir build/ChatterinoOV.AppDir --output-dir build/velopack-linux
```

Use the Velopack output for updates. Keep `releases.linux-x64-stable.json` and its referenced full package together. Test on a clean target before publishing.
