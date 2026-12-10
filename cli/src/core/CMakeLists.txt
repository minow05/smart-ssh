add_library(smartssh_core STATIC
    configuration.cpp
    connection_manager.cpp
    key_manager.cpp
    ssh_config.cpp
    system_operations.cpp
)

target_include_directories(smartssh_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(smartssh_core PUBLIC
    smartssh_utils
)

if(WIN32)
    target_link_libraries(smartssh_core PUBLIC mpr)
endif()
