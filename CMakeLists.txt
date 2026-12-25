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

# The player, for the program and its check.
add_library(LumenPlayer STATIC
    Source/Captions.cpp
    Source/Library.cpp
    Source/Player.cpp
    Source/Catalogue/Artwork.cpp
    Source/Catalogue/Catalogue.cpp
    Source/Catalogue/CatalogueScreen.cpp
    Source/Catalogue/FileName.cpp
    Source/Catalogue/Folders.cpp
    Source/Catalogue/Service.cpp
    Source/Catalogue/Shelf.cpp
    Source/Showing.cpp
    Source/Start/StartLayout.cpp
    Source/Start/StartScreen.cpp
    Source/Controls/AvControls.cpp
    Source/Controls/ChaptersPopover.cpp
    Source/Controls/Menus.cpp
    Source/Controls/Style.cpp
    Source/Controls/Targets.cpp
    Source/Controls/TvControls.cpp
    Source/Media/ChapterPictures.cpp
    Source/Media/Kinds.cpp
    Source/Media/StillReader.cpp
    Source/Media/Stills.cpp
    Source/Media/Media.cpp
    Source/Media/SubtitleStream.cpp
    Source/Media/Subtitles.cpp
    Source/Net/Fetch.cpp
    Source/Video/ToneMap.cpp
    Source/Video/VideoLayer.cpp)
if(WIN32)
    target_sources(LumenPlayer PRIVATE Source/Media/Audio_Win32.cpp Source/Media/Card_Win32.cpp Source/Video/VideoLayer_Win32.cpp Source/CommandLine_Win32.cpp Source/Pace_Win32.cpp Source/Net/Fetch_Win32.cpp)
    target_link_libraries(LumenPlayer PRIVATE winhttp)
else()
    target_sources(LumenPlayer PRIVATE Source/Media/Audio_Linux.cpp Source/Media/Card_Linux.cpp Source/Video/VideoLayer_Linux.cpp Source/CommandLine_Linux.cpp Source/Pace_Linux.cpp Source/Net/Fetch_Linux.cpp)
    find_package(CURL REQUIRED)
    target_link_libraries(LumenPlayer PRIVATE CURL::libcurl)
endif()
target_include_directories(LumenPlayer PUBLIC Source)
target_link_libraries(LumenPlayer PUBLIC GlassierApp FFmpeg)
# Apple's files Glassier draws from, for a run from the build tree; GLASSIER_ASSETS names another place at run time.
target_compile_definitions(LumenPlayer PRIVATE LUMEN_ASSETS_HINT="${GLASSIER_DIR}/Assets")
glassier_target_warnings(LumenPlayer)
glassier_kernels(LumenPlayer SOURCES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Kernels" HEADER LumenKernels.h NAMESPACE Lumen::Kernels)

add_executable(Lumen WIN32 Source/Main.cpp)
target_link_libraries(Lumen PRIVATE LumenPlayer)
glassier_target_warnings(Lumen)
glassier_program(Lumen)
if(WIN32)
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
add_executable(LumenTests Tests/TestCatalogue.cpp Tests/TestLibrary.cpp Tests/TestSubtitles.cpp Tests/TestTargets.cpp Tests/TestToneMap.cpp Source/Captions.cpp Source/Catalogue/Artwork.cpp Source/Catalogue/Catalogue.cpp Source/Catalogue/FileName.cpp Source/Catalogue/Folders.cpp Source/Catalogue/Service.cpp Source/Catalogue/Shelf.cpp Source/Library.cpp Source/Net/Fetch.cpp Source/Media/Kinds.cpp Source/Controls/Targets.cpp Source/Media/Subtitles.cpp Source/Video/ToneMap.cpp)
target_include_directories(LumenTests PRIVATE Source)
target_link_libraries(LumenTests PRIVATE GlassierApp doctest::doctest_with_main)
glassier_target_warnings(LumenTests)
if(WIN32)
    target_sources(LumenTests PRIVATE Source/Net/Fetch_Win32.cpp)
    target_link_libraries(LumenTests PRIVATE winhttp)
else()
    target_sources(LumenTests PRIVATE Source/Net/Fetch_Linux.cpp)
    target_link_libraries(LumenTests PRIVATE CURL::libcurl)
endif()
# doctest numbers its test cases with __COUNTER__.
target_compile_options(LumenTests PRIVATE -Wno-c2y-extensions)
add_test(NAME LumenTests COMMAND LumenTests)
