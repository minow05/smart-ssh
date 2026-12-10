add_library(smartssh_installer STATIC
    feature_toggle.cpp
    password_manager_installer.cpp
    setup_wizard.cpp
)

target_include_directories(smartssh_installer PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(smartssh_installer PUBLIC
    smartssh_modules
    smartssh_core
    smartssh_utils
)
