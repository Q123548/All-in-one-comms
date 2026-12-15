set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# Use the Buildroot compiler and libraries that match the RK3566 image.
set(rk_sdk "$ENV{RK_SDK}")
if(rk_sdk STREQUAL "")
    set(rk_sdk "$ENV{HOME}/rk3566")
endif()
set(rk_output "${rk_sdk}/buildroot/output/rockchip_rk3566")
if(NOT IS_DIRECTORY "${rk_output}/staging")
    message(FATAL_ERROR "RK3566 Buildroot staging directory not found. Set RK_SDK to the SDK root.")
endif()

set(rk_compiler_prefix "${rk_output}/host/bin/aarch64-buildroot-linux-gnu-")
set(CMAKE_C_COMPILER "${rk_compiler_prefix}gcc")
set(CMAKE_CXX_COMPILER "${rk_compiler_prefix}g++")
set(CMAKE_SYSROOT "${rk_output}/staging")
set(CMAKE_C_FLAGS_INIT "-mcpu=cortex-a55")
set(CMAKE_CXX_FLAGS_INIT "-mcpu=cortex-a55")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
