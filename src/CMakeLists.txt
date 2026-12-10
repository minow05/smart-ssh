add_subdirectory(utils)
add_subdirectory(core)
add_subdirectory(modules)
add_subdirectory(installer)

add_executable(smartssh-setup
    main.cpp
)

target_include_directories(smartssh-setup PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(smartssh-setup PRIVATE
    smartssh_installer
    smartssh_modules
    smartssh_core
    smartssh_utils
)
