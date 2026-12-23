#!/usr/bin/env bash
# Point a built ChatterinoOV.app at the bundled Velopack runtime.
# The upstream dylib install name is the absolute CI path of libvelopack_libc.dylib.

set -euo pipefail

_app_bundle="${1:-}"
if [ -z "${_app_bundle}" ] || [ ! -d "${_app_bundle}" ]; then
    echo "Usage: $0 ChatterinoOV.app" >&2
    exit 2
fi

_velopack_exe="${_app_bundle}/Contents/MacOS/ChatterinoOV"
_velopack_dylib="${_app_bundle}/Contents/Frameworks/velopack_libc_osx.dylib"
if [ ! -x "${_velopack_exe}" ] || [ ! -f "${_velopack_dylib}" ]; then
    echo "Stage ChatterinoOV and Frameworks/velopack_libc_osx.dylib before fixing library paths" >&2
    exit 1
fi

install_name_tool -id @rpath/velopack_libc_osx.dylib "${_velopack_dylib}"

_velopack_link="$(otool -L "${_velopack_exe}" | awk '
    /libvelopack_libc\.dylib|velopack_libc_osx\.dylib/ { print $1; exit }
')"
if [ -n "${_velopack_link}" ] && [ "${_velopack_link}" != "@rpath/velopack_libc_osx.dylib" ]; then
    install_name_tool -change "${_velopack_link}" @rpath/velopack_libc_osx.dylib "${_velopack_exe}"
fi

if ! otool -l "${_velopack_exe}" | grep -Fq "@executable_path/../Frameworks"; then
    install_name_tool -add_rpath @executable_path/../Frameworks "${_velopack_exe}"
fi
