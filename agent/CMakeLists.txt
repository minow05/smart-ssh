add_executable(smartssh-pw-agent
    src/main.cpp
)

target_include_directories(smartssh-pw-agent PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
