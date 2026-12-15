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

include("${CMAKE_CURRENT_LIST_DIR}/../config/PlatformTargets.cmake")
