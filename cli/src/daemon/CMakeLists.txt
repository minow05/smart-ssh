add_library(smartssh_daemon STATIC
    password_daemon.cpp
)

target_include_directories(smartssh_daemon PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(smartssh_daemon PUBLIC
    smartssh_core
    smartssh_utils
)
