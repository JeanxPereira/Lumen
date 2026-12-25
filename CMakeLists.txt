cmake_minimum_required(VERSION 3.28)

project(Lumen VERSION 0.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(WIN32)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# Glassier, the interface's library: its source tree beside this one unless GLASSIER_DIR names another.
set(GLASSIER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Glassier" CACHE PATH "Glassier's source tree")
if(NOT EXISTS "${GLASSIER_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Glassier was not found at ${GLASSIER_DIR}: set GLASSIER_DIR to its source tree.")
endif()
add_subdirectory("${GLASSIER_DIR}" Glassier EXCLUDE_FROM_ALL)

include(CMake/FFmpeg.cmake)
include(CMake/Torrent.cmake)

# The player, for the program and its check.
add_library(LumenPlayer STATIC
    Source/AddOnSubtitles.cpp
    Source/Captions.cpp
    Source/FilmCard.cpp
    Source/Following.cpp
    Source/Library.cpp
    Source/NetworkNote.cpp
    Source/Player.cpp
    Source/PostPlay.cpp
    Source/Catalogue/Artwork.cpp
    Source/Catalogue/Catalogue.cpp
    Source/Catalogue/CatalogueScreen.cpp
    Source/Catalogue/FileName.cpp
    Source/Catalogue/Folders.cpp
    Source/Catalogue/Shelf.cpp
    Source/Catalogue/Told.cpp
    Source/Photon/AddOns.cpp
    Source/Photon/AddOnsPane.cpp
    Source/Photon/Catalogues.cpp
    Source/Photon/Client.cpp
    Source/Photon/Film.cpp
    Source/Photon/FilmAhead.cpp
    Source/Photon/FindStreams.cpp
    Source/Photon/FindSubtitles.cpp
    Source/Photon/Kept.cpp
    Source/Photon/Network.cpp
    Source/Photon/Protocol.cpp
    Source/Photon/Search.cpp
    Source/Photon/Streams.cpp
    Source/Photon/Torrents.cpp
    Source/Photon/Version.cpp
    Source/Showing.cpp
    Source/SkipButton.cpp
    Source/Skips.cpp
    Source/UpNext.cpp
    Source/Start/StartLayout.cpp
    Source/Start/StartScreen.cpp
    Source/Controls/AvControls.cpp
    Source/Controls/ChaptersPopover.cpp
    Source/Controls/Menus.cpp
    Source/Controls/SeekCard.cpp
    Source/Controls/Style.cpp
    Source/Controls/Targets.cpp
    Source/Controls/TvControls.cpp
    Source/Media/ChapterPictures.cpp
    Source/Media/Kinds.cpp
    Source/Media/SoundPrint.cpp
    Source/Media/SeekPictures.cpp
    Source/Media/StillReader.cpp
    Source/Media/Stills.cpp
    Source/Media/Media.cpp
    Source/Media/SubtitleStream.cpp
    Source/Media/Subtitles.cpp
    Source/Video/ToneMap.cpp
    Source/Video/VideoLayer.cpp)
if(WIN32)
    target_sources(LumenPlayer PRIVATE Source/Media/Audio_Win32.cpp Source/Media/Card_Win32.cpp Source/Video/VideoLayer_Win32.cpp Source/CommandLine_Win32.cpp Source/Pace_Win32.cpp Source/Photon/Sparse_Win32.cpp)
else()
    target_sources(LumenPlayer PRIVATE Source/Media/Audio_Linux.cpp Source/Media/Card_Linux.cpp Source/Video/VideoLayer_Linux.cpp Source/CommandLine_Linux.cpp Source/Pace_Linux.cpp Source/Photon/Sparse_Linux.cpp)
endif()
target_include_directories(LumenPlayer PUBLIC Source)
target_link_libraries(LumenPlayer PUBLIC GlassierApp FFmpeg PRIVATE Torrent)
# Apple's files Glassier draws from, for a run from the build tree; GLASSIER_ASSETS names another place at run time.
target_compile_definitions(LumenPlayer PRIVATE LUMEN_ASSETS_HINT="${GLASSIER_DIR}/Assets")
glassier_target_warnings(LumenPlayer)
glassier_kernels(LumenPlayer SOURCES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Kernels" HEADER LumenKernels.h NAMESPACE Lumen::Kernels)

add_executable(Lumen WIN32 Source/Main.cpp)
target_link_libraries(Lumen PRIVATE LumenPlayer)
glassier_target_warnings(Lumen)
glassier_program(Lumen)
if(WIN32)
    enable_language(RC)
    target_sources(Lumen PRIVATE Icon/Lumen.rc)
    # A program without a console keeps the portable main.
    target_link_options(Lumen PRIVATE -Wl,/ENTRY:mainCRTStartup)
endif()
ffmpeg_copy_runtime(Lumen)

# What looks at it, for the bench: it stays in the build tree.
add_executable(LumenCheck Source/Check.cpp)
target_link_libraries(LumenCheck PRIVATE LumenPlayer)
glassier_target_warnings(LumenCheck)
ffmpeg_copy_runtime(LumenCheck)

# The logic with no film, window or card: ctest --preset windows-release.
enable_testing()
add_executable(LumenTests Tests/TestCatalogue.cpp Tests/TestLibrary.cpp Tests/TestSubtitles.cpp Tests/TestTargets.cpp Tests/TestToneMap.cpp Source/Captions.cpp Source/Catalogue/Artwork.cpp Source/Catalogue/Catalogue.cpp Source/Catalogue/FileName.cpp Source/Catalogue/Folders.cpp Source/Catalogue/Shelf.cpp Source/Library.cpp Source/Media/Kinds.cpp Source/Photon/Film.cpp Source/Controls/Targets.cpp Source/Media/Subtitles.cpp Source/Video/ToneMap.cpp)
target_include_directories(LumenTests PRIVATE Source)
target_link_libraries(LumenTests PRIVATE GlassierApp doctest::doctest_with_main)
glassier_target_warnings(LumenTests)
# doctest numbers its test cases with __COUNTER__.
target_compile_options(LumenTests PRIVATE -Wno-c2y-extensions)
add_test(NAME LumenTests COMMAND LumenTests)

# The add-ons: what is read of them, and asked over the network of a server of the test's own, which needs Node.
add_executable(PhotonTests Tests/TestFollowing.cpp Tests/TestSkips.cpp Tests/TestPhotonAddOns.cpp Tests/TestPhotonCatalogues.cpp Tests/TestPhotonClient.cpp Tests/TestPhotonFilms.cpp Tests/TestPhotonLive.cpp Tests/TestPhotonNetwork.cpp Tests/TestPhotonProtocol.cpp Tests/TestTorrents.cpp Source/Catalogue/Artwork.cpp Source/Catalogue/Catalogue.cpp Source/Catalogue/FileName.cpp Source/Catalogue/Told.cpp Source/Following.cpp Source/Skips.cpp Source/Media/SoundPrint.cpp Source/Library.cpp Source/Media/Kinds.cpp Source/Photon/AddOns.cpp Source/Photon/Catalogues.cpp Source/Photon/Client.cpp Source/Photon/Film.cpp Source/Photon/FilmAhead.cpp Source/Photon/FindStreams.cpp Source/Photon/FindSubtitles.cpp Source/Media/Subtitles.cpp Source/Media/SubtitleStream.cpp Source/Photon/Kept.cpp Source/Photon/Network.cpp Source/Photon/Protocol.cpp Source/Photon/Search.cpp Source/Photon/Streams.cpp Source/Photon/Torrents.cpp Source/Photon/Version.cpp)
if(WIN32)
    target_sources(PhotonTests PRIVATE Source/Photon/Sparse_Win32.cpp)
else()
    target_sources(PhotonTests PRIVATE Source/Photon/Sparse_Linux.cpp)
endif()
target_include_directories(PhotonTests PRIVATE Source)
target_link_libraries(PhotonTests PRIVATE GlassierApp FFmpeg Torrent doctest::doctest_with_main)
glassier_target_warnings(PhotonTests)
target_compile_options(PhotonTests PRIVATE -Wno-c2y-extensions)
ffmpeg_copy_runtime(PhotonTests)
add_test(NAME photon-protocol COMMAND PhotonTests --test-suite=protocol,add-ons,told,following,skips)
find_program(NODE node)
if(NODE)
    # The clips the server gives: thirty seconds, made by FFmpeg.
    set(FFMPEG_PROGRAM ffmpeg)
    if(WIN32)
        set(FFMPEG_PROGRAM "${FFMPEG_ROOT}/bin/ffmpeg.exe")
    endif()
    set(CLIPS "${CMAKE_BINARY_DIR}/Clips")
    add_custom_command(OUTPUT "${CLIPS}/clip.mp4" "${CLIPS}/clip.mkv" "${CLIPS}/clip.ts" "${CLIPS}/clip.avi" "${CLIPS}/hls/index.m3u8"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CLIPS}/hls"
        COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestAddon/clip.srt" "${CLIPS}/clip.srt"
        COMMAND "${FFMPEG_PROGRAM}" -y -v error -f lavfi -i testsrc2=size=640x360:rate=25 -f lavfi -i sine=frequency=440 -t 30 -c:v mpeg4 -b:v 2M -g 25 -c:a aac -movflags +faststart "${CLIPS}/clip.mp4"
        COMMAND "${FFMPEG_PROGRAM}" -y -v error -i "${CLIPS}/clip.mp4" -c copy -f hls -hls_time 2 -hls_list_size 0 "${CLIPS}/hls/index.m3u8"
        COMMAND "${FFMPEG_PROGRAM}" -y -v error -i "${CLIPS}/clip.mp4" -c copy "${CLIPS}/clip.mkv"
        COMMAND "${FFMPEG_PROGRAM}" -y -v error -i "${CLIPS}/clip.mp4" -c copy "${CLIPS}/clip.ts"
        COMMAND "${FFMPEG_PROGRAM}" -y -v error -i "${CLIPS}/clip.mp4" -c copy "${CLIPS}/clip.avi"
        DEPENDS Tests/TestAddon/clip.srt VERBATIM)
    add_custom_target(Clips DEPENDS "${CLIPS}/clip.mp4")
    add_dependencies(PhotonTests Clips)
    foreach(suite client network add-ons-server catalogues films torrents)
        add_test(NAME photon-${suite} COMMAND "${NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestAddon/Run.mjs" "${CLIPS}" $<TARGET_FILE:PhotonTests> --test-suite=${suite})
        set_tests_properties(photon-${suite} PROPERTIES TIMEOUT 60)
    endforeach()
endif()
# Against add-ons and films on the internet: ctest -LE internet leaves them out.
foreach(suite live live-films)
    add_test(NAME photon-${suite} COMMAND PhotonTests --test-suite=${suite})
    set_tests_properties(photon-${suite} PROPERTIES LABELS internet TIMEOUT 60)
endforeach()
