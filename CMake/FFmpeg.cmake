# FFmpeg as the imported target `FFmpeg` (avformat, avcodec, avfilter, swscale, swresample, avutil), LGPL, shared.
#
# Windows: a pinned build of the 8.1 branch from BtbN/FFmpeg-Builds, checked by its hash. Linux: the system's, by pkg-config.
# ffmpeg_copy_runtime(<target>) puts the libraries beside the program where the system does not find them itself.
add_library(FFmpeg INTERFACE)

if(WIN32)
    include(FetchContent)
    FetchContent_Declare(ffmpeg_prebuilt
        URL https://github.com/BtbN/FFmpeg-Builds/releases/download/autobuild-2026-12-20-12-53/ffmpeg-n8.1.4-43-gfc652537fd-win64-lgpl-shared-8.1.zip
        URL_HASH SHA256=3fb0f39d042aa5ad724ec7b32286dc25154c1b7843fa973cc46458648cdc022f
        DOWNLOAD_EXTRACT_TIMESTAMP FALSE)
    FetchContent_MakeAvailable(ffmpeg_prebuilt)
    set(FFMPEG_ROOT "${ffmpeg_prebuilt_SOURCE_DIR}" CACHE INTERNAL "")
    target_include_directories(FFmpeg SYSTEM INTERFACE "${FFMPEG_ROOT}/include")
    foreach(library avformat avcodec avfilter swscale swresample avutil)
        target_link_libraries(FFmpeg INTERFACE "${FFMPEG_ROOT}/lib/${library}.lib")
    endforeach()
    function(ffmpeg_copy_runtime target)
        file(GLOB libraries "${FFMPEG_ROOT}/bin/*.dll")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${libraries} "$<TARGET_FILE_DIR:${target}>"
            COMMENT "FFmpeg's libraries beside ${target}" VERBATIM)
    endfunction()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG_SYSTEM REQUIRED IMPORTED_TARGET libavformat libavcodec libavfilter libswscale libswresample libavutil)
    target_link_libraries(FFmpeg INTERFACE PkgConfig::FFMPEG_SYSTEM)
    function(ffmpeg_copy_runtime target)
    endfunction()
endif()
