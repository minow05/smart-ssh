add_executable(smartssh-setup
    src/main.cpp
    src/utils/exec.cpp
    src/utils/terminal.cpp
    src/core/configuration.cpp
    src/core/connection_manager.cpp
    src/core/key_manager.cpp
    src/core/ssh_config.cpp
    src/core/system_operations.cpp
    src/installer/feature_toggle.cpp
    src/installer/host_wizard.cpp
    src/installer/setup_wizard.cpp
)

target_include_directories(smartssh-setup PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(WIN32)
    target_link_libraries(smartssh-setup PRIVATE mpr)
endif()
