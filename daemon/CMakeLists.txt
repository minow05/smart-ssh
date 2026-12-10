add_executable(smartssh-pw-daemon
    src/main.cpp
)

target_include_directories(smartssh-pw-daemon PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
