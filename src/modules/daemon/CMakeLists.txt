add_library(smartssh_module_daemon STATIC
    password_daemon.cpp
    platform_autotype.cpp
    vault_client.cpp
)

target_include_directories(smartssh_module_daemon PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

target_link_libraries(smartssh_module_daemon PUBLIC
    smartssh_core
    smartssh_utils
)

if(WIN32)
    target_link_libraries(smartssh_module_daemon PUBLIC user32)
endif()
