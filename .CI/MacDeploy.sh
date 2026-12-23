#!/usr/bin/env bash

# Bundle relevant Qt & system dependencies into the app bundle.

set -eo pipefail

_app_bundle="${APP_BUNDLE_PATH:-ChatterinoOV.app}"

# Keep the CMake output intact for incremental builds and packaging retries.
if [ -d "bin/${_app_bundle}" ] || [ -d bin/ChatterinoOV.app ]; then
    if [ -e "$_app_bundle" ]; then
        echo "Move the previous staged $_app_bundle aside before deploying again." >&2
        exit 1
    fi
    _source="bin/${_app_bundle}"
    [ -d "$_source" ] || _source=bin/ChatterinoOV.app
    ditto "$_source" "$_app_bundle"
elif [ -d bin/chatterino.app ] && [ ! -d "${_app_bundle}" ]; then
    >&2 echo "Moving legacy bin/chatterino.app to ${_app_bundle}"
    mv bin/chatterino.app "${_app_bundle}"
elif [ -d bin/Moltorino7.app ] && [ ! -d "${_app_bundle}" ]; then
    >&2 echo "Moving bin/Moltorino7.app to ${_app_bundle}"
    mv bin/Moltorino7.app "${_app_bundle}"
elif [ -d bin/Moltorino.app ] && [ ! -d "${_app_bundle}" ]; then
    >&2 echo "Moving bin/Moltorino.app to ${_app_bundle}"
    mv bin/Moltorino.app "${_app_bundle}"
fi

if [ ! -d "${_app_bundle}" ]; then
    echo "ERROR: No '${_app_bundle}' dir found in the build directory."
    exit 1
fi

# codesign treats Contents/MacOS as code. License texts belong in Resources.
_media_licenses="${_app_bundle}/Contents/MacOS/support/media/licenses"
if [ -d "${_media_licenses}" ]; then
    echo "Moving media licenses into Contents/Resources"
    mkdir -p "${_app_bundle}/Contents/Resources/support/media"
    rm -rf "${_app_bundle}/Contents/Resources/support/media/licenses"
    mv "${_media_licenses}" "${_app_bundle}/Contents/Resources/support/media/licenses"
fi

# Velopack files are staged next to the build tree, not always inside the bundle.
if [ -f bin/velopack_libc_osx.dylib ] ||
    [ -f "${_app_bundle}/Contents/Frameworks/velopack_libc_osx.dylib" ]; then
    echo "Staging Velopack runtime into the app bundle"
    mkdir -p "${_app_bundle}/Contents/Frameworks"
    mkdir -p "${_app_bundle}/Contents/Resources/licenses"
    if [ -f bin/velopack_libc_osx.dylib ]; then
        cp bin/velopack_libc_osx.dylib \
            "${_app_bundle}/Contents/Frameworks/velopack_libc_osx.dylib"
    fi
    if [ -f bin/licenses/Velopack.txt ]; then
        cp bin/licenses/Velopack.txt \
            "${_app_bundle}/Contents/Resources/licenses/Velopack.txt"
    fi
    if [ -f bin/moltorino-build-identity.json ]; then
        mkdir -p "${_app_bundle}/Contents/Resources"
        cp bin/moltorino-build-identity.json \
            "${_app_bundle}/Contents/Resources/moltorino-build-identity.json"
    fi
    # codesign treats Contents/MacOS as code. The identity file is not a binary.
    rm -f "${_app_bundle}/Contents/MacOS/moltorino-build-identity.json"
    if [ -f "${_app_bundle}/Contents/Frameworks/velopack_libc_osx.dylib" ]; then
        bash "$(cd "$(dirname "$0")" && pwd)/fix-velopack-macos.sh" "${_app_bundle}"
    fi
fi

if [ -n "$MACOS_CODESIGN_CERTIFICATE" ]; then
    for _helper in ffmpeg ffprobe; do
        _helper_path="${_app_bundle}/Contents/MacOS/support/media/${_helper}"
        if [ -f "${_helper_path}" ]; then
            echo "Codesigning ${_helper}"
            codesign -s "$MACOS_CODESIGN_CERTIFICATE" --force "${_helper_path}"
        fi
    done
fi

if [ -n "$Qt5_DIR" ]; then
    echo "Using Qt DIR from Qt5_DIR: $Qt5_DIR"
    _QT_DIR="$Qt5_DIR"
    _img_version="5.15.2"
elif [ -n "$Qt6_DIR" ]; then
    echo "Using Qt DIR from Qt6_DIR: $Qt6_DIR"
    _QT_DIR="$Qt6_DIR"
    _img_version="6.9.3"
fi

if [ -n "$_QT_DIR" ]; then
    export PATH="${_QT_DIR}/bin:$PATH"
else
    echo "No Qt environment variable set, assuming system-installed Qt"
fi

echo "Running MACDEPLOYQT"

_macdeployqt_args=()

if [ -n "$MACOS_CODESIGN_CERTIFICATE" ]; then
    _macdeployqt_args+=("-codesign=$MACOS_CODESIGN_CERTIFICATE")
fi

if [ -f kimg.zip ]; then
    echo "Extracting kimageformats plugins"
    rm -rf kimg
    7z x -okimg kimg.zip

    _karchive_dylib="$(find kimg -type f \( -name 'libKF6Archive.6.dylib' -o -name 'libKF5Archive.5.dylib' \) | head -n 1)"
    _kimg_avif_plugin="$(find kimg -type f \( -name 'kimg_avif.dylib' -o -name 'kimg_avif.so' \) | head -n 1)"

    if [ -z "${_karchive_dylib}" ]; then
        echo "ERROR: Could not find libKF Archive dylib in kimageformats archive."
        find kimg -type f
        exit 1
    fi

    if [ -z "${_kimg_avif_plugin}" ]; then
        echo "ERROR: Could not find kimg_avif plugin in kimageformats archive."
        find kimg -type f
        exit 1
    fi

    if [ -n "$MACOS_CODESIGN_CERTIFICATE" ]; then
        echo "Codesigning $(basename "${_karchive_dylib}")"
        codesign -s "$MACOS_CODESIGN_CERTIFICATE" --force "${_karchive_dylib}"
        echo "Codesigning kimg_avif"
        codesign -s "$MACOS_CODESIGN_CERTIFICATE" --force "${_kimg_avif_plugin}"
    fi

    mkdir -p "${_app_bundle}/Contents/Frameworks"
    mkdir -p "${_app_bundle}/Contents/PlugIns/imageformats"
    cp "${_karchive_dylib}" "${_app_bundle}/Contents/Frameworks/"
    cp "${_kimg_avif_plugin}" "${_app_bundle}/Contents/PlugIns/imageformats/"
else
    echo "No kimageformats archive provided; relying on Qt imageformats."
fi

# Homebrew splits Qt modules across prefixes. Avoid loading unrelated plugins
# whose PDF and virtual-keyboard dependencies are absent from the app's rpaths.
_help="$(macdeployqt -help 2>&1 || true)"
if [[ "$_help" == *"-exclude-plugins="* ]]; then
    _macdeployqt_args+=("-exclude-plugins=qpdf,qtvirtualkeyboard,qtvirtualkeyboardplugin,qvirtualkeyboard")
elif [[ "$_QT_DIR" == */opt/qt* || "$_QT_DIR" == */Cellar/qt* ]]; then
    # Older macdeployqt lacks plugin filters. Pass each bundled plugin as an
    # additional binary so its own linked libraries get deployed too.
    _plugins="$(qtpaths --query QT_INSTALL_PLUGINS)"
    _dest="$_app_bundle/Contents/PlugIns"
    _macdeployqt_args+=(-no-plugins)
    for _file in "$_plugins"/platforms/libqcocoa.dylib "$_plugins"/sqldrivers/libqsqlite.dylib \
        "$_plugins"/{imageformats,iconengines,styles,tls,networkinformation}/lib*.dylib; do
        [ -f "$_file" ] || continue
        case "$_file" in */libqpdf.dylib|*_debug.dylib) continue ;; esac
        _relative="${_file#"$_plugins"/}"
        mkdir -p "$_dest/${_relative%/*}"
        cp -L "$_file" "$_dest/$_relative"
        _macdeployqt_args+=("-executable=$_dest/$_relative")
    done
    for _required in platforms/libqcocoa.dylib sqldrivers/libqsqlite.dylib; do
        [ -f "$_dest/$_required" ] || { echo "Missing Qt plugin: $_required" >&2; exit 1; }
    done
    mkdir -p "$_app_bundle/Contents/Resources"
    printf '[Paths]\nPlugins = PlugIns\n' > "$_app_bundle/Contents/Resources/qt.conf"
fi

# Some macdeployqt versions log dependency errors and still exit successfully.
_log="$(mktemp)"
trap 'rm -f "$_log"' EXIT
macdeployqt "$_app_bundle" "${_macdeployqt_args[@]}" -verbose=1 2>&1 | tee "$_log"
if grep -Eq '^[[:space:]]*ERROR:' "$_log"; then
    echo "Qt deployment failed. Do not package this bundle." >&2
    exit 1
fi

# Chatterino only opens SQLite. The other SQL plugins depend on client
# libraries that are not part of this app, and macdeployqt copies them anyway.
_sqldrivers="${_app_bundle}/Contents/PlugIns/sqldrivers"
if [ -d "${_sqldrivers}" ]; then
    find "${_sqldrivers}" -type f -name 'libqsql*.dylib' ! -name 'libqsqlite.dylib' -delete
fi

if [ -n "$MACOS_CODESIGN_CERTIFICATE" ]; then
    if [ -f "${_app_bundle}/Contents/Frameworks/velopack_libc_osx.dylib" ]; then
        echo "Codesigning Velopack runtime"
        codesign -s "$MACOS_CODESIGN_CERTIFICATE" --force \
            "${_app_bundle}/Contents/Frameworks/velopack_libc_osx.dylib"
    fi
    # Plugin removal changes the bundle seal, so sign the app again.
    codesign -s "$MACOS_CODESIGN_CERTIFICATE" --force "${_app_bundle}"
    # Validate that the app bundle was codesigned correctly
    codesign -v "${_app_bundle}"
fi
