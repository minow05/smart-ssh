add_subdirectory(daemon)
add_subdirectory(samba)
add_subdirectory(docker)

add_library(smartssh_modules INTERFACE)
target_link_libraries(smartssh_modules INTERFACE
    smartssh_module_daemon
    smartssh_module_samba
    smartssh_module_docker
)
