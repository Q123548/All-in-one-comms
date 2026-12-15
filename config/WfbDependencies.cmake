include(FindPackageHandleStandardArgs)

find_path(WFB_SODIUM_INCLUDE_DIR NAMES sodium.h)
find_library(WFB_SODIUM_LIBRARY NAMES sodium)
find_package_handle_standard_args(Sodium REQUIRED_VARS WFB_SODIUM_INCLUDE_DIR WFB_SODIUM_LIBRARY)
if(NOT Sodium_FOUND)
    message(FATAL_ERROR "libsodium development files are required")
endif()

find_path(WFB_PCAP_INCLUDE_DIR NAMES pcap.h)
find_library(WFB_PCAP_LIBRARY NAMES pcap)
find_package_handle_standard_args(Pcap REQUIRED_VARS WFB_PCAP_INCLUDE_DIR WFB_PCAP_LIBRARY)
if(NOT Pcap_FOUND)
    message(FATAL_ERROR "libpcap development files are required")
endif()

add_library(Wfb::Sodium UNKNOWN IMPORTED)
set_target_properties(Wfb::Sodium PROPERTIES
    IMPORTED_LOCATION "${WFB_SODIUM_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${WFB_SODIUM_INCLUDE_DIR}"
)
add_library(Wfb::Pcap UNKNOWN IMPORTED)
set_target_properties(Wfb::Pcap PROPERTIES
    IMPORTED_LOCATION "${WFB_PCAP_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${WFB_PCAP_INCLUDE_DIR}"
)
