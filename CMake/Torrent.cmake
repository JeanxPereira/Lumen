# libtorrent (BSD) as the target `Torrent`, static, for the films of torrents.
#
# Windows: its release and Boost's, whose headers alone it needs, both checked by their hashes. No OpenSSL: a tracker is reached by udp and
# http, and peers by the DHT; one at https is left out. Linux: the system's, by pkg-config.
add_library(Torrent INTERFACE)

if(WIN32)
    include(FetchContent)
    # Headers alone: SOURCE_SUBDIR names no directory, so that Boost's own build is not taken in.
    FetchContent_Declare(boost_headers
        URL https://github.com/boostorg/boost/releases/download/boost-1.93.0/boost-1.93.0-b2-nodocs.tar.xz
        URL_HASH SHA256=1baff5ff15cf3a36b09711761b2487bab4ad8a32b752419e60ea0c99ee04320f
        DOWNLOAD_EXTRACT_TIMESTAMP FALSE SOURCE_SUBDIR none)
    FetchContent_Declare(libtorrent
        URL https://github.com/arvidn/libtorrent/releases/download/v2.0.16/libtorrent-rasterbar-2.0.16.tar.gz
        URL_HASH SHA256=8463b8d786141c3923dbf54ab34e5c3312af9913b591239cb0e30f66ead34b9b
        DOWNLOAD_EXTRACT_TIMESTAMP FALSE EXCLUDE_FROM_ALL SYSTEM)
    FetchContent_MakeAvailable(boost_headers)
    function(lumen_add_libtorrent)
        set(BUILD_SHARED_LIBS OFF)
        set(CMAKE_POLICY_DEFAULT_CMP0167 OLD)   # FindBoost, which takes a folder of headers
        set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
        set(CMAKE_CXX_STANDARD 17)
        set(CMAKE_EXPORT_COMPILE_COMMANDS OFF)
        set(Boost_INCLUDE_DIR "${boost_headers_SOURCE_DIR}" CACHE PATH "" FORCE)
        set(Boost_NO_BOOST_CMAKE ON)
        set(encryption ON CACHE BOOL "" FORCE)
        set(static_runtime OFF CACHE BOOL "" FORCE)
        set(build_tests OFF CACHE BOOL "" FORCE)
        set(build_examples OFF CACHE BOOL "" FORCE)
        set(build_tools OFF CACHE BOOL "" FORCE)
        set(python-bindings OFF CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(libtorrent)
    endfunction()
    lumen_add_libtorrent()
    # It calls popcnt and crc32 after it asks the processor, which Clang compiles only where they are allowed; its own warnings are its own.
    target_compile_options(torrent-rasterbar PRIVATE -msse4.2 -mpopcnt -w)
    target_link_libraries(Torrent INTERFACE torrent-rasterbar)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(TORRENT_SYSTEM REQUIRED IMPORTED_TARGET libtorrent-rasterbar)
    target_link_libraries(Torrent INTERFACE PkgConfig::TORRENT_SYSTEM)
endif()
