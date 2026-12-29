cmake_minimum_required(VERSION 3.18)
project(rtp_telemetry LANGUAGES C)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
add_executable(rtp_telemetry receiver.c)
target_compile_features(rtp_telemetry PRIVATE c_std_99)
target_link_libraries(rtp_telemetry PRIVATE PkgConfig::GST)
