add_executable(smartssh-pw-daemon
    main.cpp
)

target_include_directories(smartssh-pw-daemon PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
