# Bundle a portable Streamlink + streamlink-ttvlol Twitch plugin for Windows
# installs so live previews work out of the box.

if(NOT WIN32)
    return()
endif()

option(MOLTORINO_BUNDLE_STREAMLINK
    "Download and ship a portable Streamlink (+ ttvlol Twitch plugin) with the app"
    ON)

if(NOT MOLTORINO_BUNDLE_STREAMLINK)
    return()
endif()

include(FetchContent)

set(MOLTORINO_STREAMLINK_VERSION "8.6.3-1" CACHE STRING
    "streamlink/windows-builds release tag to bundle")
set(MOLTORINO_STREAMLINK_ZIP
    "streamlink-${MOLTORINO_STREAMLINK_VERSION}-py315-x86_64.zip")
set(MOLTORINO_STREAMLINK_URL
    "https://github.com/streamlink/windows-builds/releases/download/${MOLTORINO_STREAMLINK_VERSION}/${MOLTORINO_STREAMLINK_ZIP}")
set(MOLTORINO_STREAMLINK_SHA256
    "3b1f1470d4b135080a8107ca2917379ca3ff5acadbcdc215568b79eea1450497")

set(MOLTORINO_TTVLOL_PLUGIN_URL
    "https://github.com/2bc4/streamlink-ttvlol/releases/download/8.3.0-20260701/twitch.py")
set(MOLTORINO_TTVLOL_PLUGIN_SHA256
    "4d465380159ec59f7caef6cb6a28368bbbbd3abcf80886138182184c30f2fad0")

message(STATUS "Fetching portable Streamlink ${MOLTORINO_STREAMLINK_VERSION}…")
FetchContent_Declare(moltorino_streamlink
    URL "${MOLTORINO_STREAMLINK_URL}"
    URL_HASH "SHA256=${MOLTORINO_STREAMLINK_SHA256}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(moltorino_streamlink)

set(MOLTORINO_STREAMLINK_ROOT "${moltorino_streamlink_SOURCE_DIR}")
if(NOT EXISTS "${MOLTORINO_STREAMLINK_ROOT}/bin/streamlink.exe")
    file(GLOB _moltorino_streamlink_candidates
        "${MOLTORINO_STREAMLINK_ROOT}/*/bin/streamlink.exe")
    list(LENGTH _moltorino_streamlink_candidates _moltorino_streamlink_count)
    if(_moltorino_streamlink_count GREATER 0)
        list(GET _moltorino_streamlink_candidates 0 _moltorino_streamlink_exe)
        get_filename_component(_moltorino_streamlink_bin
            "${_moltorino_streamlink_exe}" DIRECTORY)
        get_filename_component(MOLTORINO_STREAMLINK_ROOT
            "${_moltorino_streamlink_bin}" DIRECTORY)
    endif()
endif()

if(NOT EXISTS "${MOLTORINO_STREAMLINK_ROOT}/bin/streamlink.exe")
    message(FATAL_ERROR
        "Bundled Streamlink is missing bin/streamlink.exe under ${moltorino_streamlink_SOURCE_DIR}")
endif()

set(MOLTORINO_STREAMLINK_PLUGIN_DIR
    "${CMAKE_BINARY_DIR}/support/streamlink-plugins")
file(MAKE_DIRECTORY "${MOLTORINO_STREAMLINK_PLUGIN_DIR}")
set(MOLTORINO_STREAMLINK_PLUGIN
    "${MOLTORINO_STREAMLINK_PLUGIN_DIR}/twitch.py")
if(NOT EXISTS "${MOLTORINO_STREAMLINK_PLUGIN}")
    message(STATUS "Fetching streamlink-ttvlol Twitch plugin…")
    file(DOWNLOAD
        "${MOLTORINO_TTVLOL_PLUGIN_URL}"
        "${MOLTORINO_STREAMLINK_PLUGIN}"
        EXPECTED_HASH "SHA256=${MOLTORINO_TTVLOL_PLUGIN_SHA256}"
        SHOW_PROGRESS
        STATUS _moltorino_ttvlol_status)
    list(GET _moltorino_ttvlol_status 0 _moltorino_ttvlol_code)
    if(NOT _moltorino_ttvlol_code EQUAL 0)
        message(FATAL_ERROR "Failed to download streamlink-ttvlol twitch.py")
    endif()
endif()

message(STATUS "Bundled Streamlink root: ${MOLTORINO_STREAMLINK_ROOT}")
