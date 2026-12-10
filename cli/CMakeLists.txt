add_executable(smartssh-setup
    src/main.cpp
)

target_include_directories(smartssh-setup PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
