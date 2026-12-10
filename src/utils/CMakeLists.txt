add_library(smartssh_utils STATIC
    exec.cpp
    terminal.cpp
)

target_include_directories(smartssh_utils PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
