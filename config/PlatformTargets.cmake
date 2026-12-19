# CMake selects compilers per build tree, so each platform uses its own cache.
if(COMMS_PLATFORM_SUBBUILD)
    return()
endif()

foreach(platform IN ITEMS pc rockchip rv1126b)
    set(toolchain_args)
    if(platform STREQUAL "rockchip")
        list(APPEND toolchain_args
            "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_CURRENT_LIST_DIR}/RockchipRK3566.cmake"
        )
    elseif(platform STREQUAL "rv1126b")
        list(APPEND toolchain_args
            "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_CURRENT_LIST_DIR}/RockchipRV1126B.cmake"
        )
    endif()

    set(platform_build_dir "${CMAKE_CURRENT_BINARY_DIR}/${platform}")
    add_custom_target(${platform}
        COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}" -B "${platform_build_dir}"
            -DCOMMS_PLATFORM_SUBBUILD=ON -DCMAKE_BUILD_TYPE=Release ${toolchain_args}
        COMMAND "${CMAKE_COMMAND}" --build "${platform_build_dir}" --config Release
        USES_TERMINAL
        VERBATIM
    )
endforeach()
