# Windows with vcpkg

Use the [Windows Conan and Ninja guide](BUILDING_ON_WINDOWS.md) for Chatterino OV builds and Velopack installers.

The inherited `vcpkg.json` alone cannot reproduce this fork's build. CMake requires libvpx, libwebm, libyuv, WebP and a directory containing ffmpeg.exe, ffprobe.exe and licenses. The Conan recipe stages the converter bundle and OpenSSL DLLs for deployment. A vcpkg experiment must supply those dependencies separately and set `MOLTORINO_MEDIA_TOOLS_DIR`. Use a separate build directory to avoid mixing toolchains.
