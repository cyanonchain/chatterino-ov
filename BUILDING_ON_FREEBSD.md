# Chatterino OV on FreeBSD

Experimental native build without Velopack. Install dependencies as root, then build as a regular user. The commands disable TikTok login to avoid the Linux WebKit helper.

```sh
pkg install bash git cmake ninja pkgconf boost-libs libnotify qt6-base qt6-svg qt6-5compat qt6-imageformats qtkeychain-qt6 webp libsecret curl perl5 gmake nasm meson python3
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
  -DSKIP_JSON_GENERATION=ON -DUSE_SYSTEM_QTKEYCHAIN=ON -DMOLTORINO_TIKTOK_ACCOUNTS=OFF -DMOLTORINO_VELOPACK=OFF
cmake --build build --parallel
```

Run `build/bin/ChatterinoOV`. For incremental builds repeat just the last command. Limit parallelism with `--parallel 4` if memory is tight.
