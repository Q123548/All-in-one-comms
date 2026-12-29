cmake_minimum_required(VERSION 3.18)

set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_LIST_DIR}/config/RockchipRV1126B.cmake"
    CACHE FILEPATH "RV1126B cross-compilation toolchain")
project(air_video LANGUAGES CXX)

find_package(Threads REQUIRED)
find_path(MPP_INCLUDE_DIR rockchip/rk_mpi.h REQUIRED)
find_path(AVFORMAT_INCLUDE_DIR libavformat/avformat.h REQUIRED)
find_library(MPP_LIBRARY rockchip_mpp REQUIRED)
find_library(AVFORMAT_LIBRARY avformat REQUIRED)
find_library(AVCODEC_LIBRARY avcodec REQUIRED)
find_library(AVUTIL_LIBRARY avutil REQUIRED)

add_executable(air_video air_video/air_video.cpp)
target_compile_features(air_video PRIVATE cxx_std_11)
target_include_directories(air_video PRIVATE "${MPP_INCLUDE_DIR}" "${AVFORMAT_INCLUDE_DIR}")
target_link_libraries(air_video PRIVATE Threads::Threads "${MPP_LIBRARY}"
    "${AVFORMAT_LIBRARY}" "${AVCODEC_LIBRARY}" "${AVUTIL_LIBRARY}")
