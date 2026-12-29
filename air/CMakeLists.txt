cmake_minimum_required(VERSION 3.16)
project(drone LANGUAGES C CXX)

include("${CMAKE_CURRENT_LIST_DIR}/../config/WfbDependencies.cmake")

set(WFB_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../lib/wfb-ng/src")
# Give the bundled CLI entry point a distinct symbol for this target.
set_source_files_properties("${WFB_SOURCE_DIR}/tx.cpp" PROPERTIES
    COMPILE_DEFINITIONS "main=wfb_tx_cli_main;WFB_VERSION=\"bundled\""
)

add_executable(drone
    main.cpp
    "${WFB_SOURCE_DIR}/tx.cpp"
    "${WFB_SOURCE_DIR}/wifibroadcast.cpp"
    "${WFB_SOURCE_DIR}/zfex.c"
)
set_target_properties(drone PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED YES
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED YES
)
target_include_directories(drone PRIVATE "${WFB_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/../include")
target_compile_options(drone PRIVATE -fno-strict-aliasing -UNDEBUG)
target_compile_definitions(drone PRIVATE
    ZFEX_UNROLL_ADDMUL_SIMD=8
    ZFEX_USE_INTEL_SSSE3
    ZFEX_USE_ARM_NEON
    ZFEX_INLINE_ADDMUL
    ZFEX_INLINE_ADDMUL_SIMD
)
target_link_libraries(drone PRIVATE Wfb::Sodium Wfb::Pcap rt)

# The RV1126B image SDK provides FFmpeg. Plain transmitters can build without it.
find_path(AVFORMAT_INCLUDE_DIR libavformat/avformat.h)
find_library(AVFORMAT_LIBRARY avformat)
find_library(AVCODEC_LIBRARY avcodec)
find_library(AVUTIL_LIBRARY avutil)
if(AVFORMAT_INCLUDE_DIR AND AVFORMAT_LIBRARY AND AVCODEC_LIBRARY AND AVUTIL_LIBRARY)
    add_executable(osd_source osd_source.cpp)
    target_compile_features(osd_source PRIVATE cxx_std_11)
    target_include_directories(osd_source PRIVATE "${AVFORMAT_INCLUDE_DIR}")
    target_link_libraries(osd_source PRIVATE "${AVFORMAT_LIBRARY}" "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}")
    if(rv_buildroot)
        find_library(RV1126B_MPP_LIBRARY rockchip_mpp
            PATHS "${CMAKE_SYSROOT}/usr/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
        if(NOT RV1126B_MPP_LIBRARY)
            message(FATAL_ERROR "Missing rockchip_mpp in the RV1126B SDK sysroot")
        endif()
        find_package(Threads REQUIRED)
        add_executable(mpp_camera mpp_camera.cpp)
        target_compile_features(mpp_camera PRIVATE cxx_std_11)
        target_include_directories(mpp_camera PRIVATE "${AVFORMAT_INCLUDE_DIR}")
        target_link_libraries(mpp_camera PRIVATE Threads::Threads "${RV1126B_MPP_LIBRARY}" "${AVFORMAT_LIBRARY}" "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}")
    endif()
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../config/PlatformTargets.cmake")
