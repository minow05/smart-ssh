add_library(smartssh_module_docker STATIC
    docker_manager.cpp
)

target_include_directories(smartssh_module_docker PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

target_link_libraries(smartssh_module_docker PUBLIC
    smartssh_core
    smartssh_utils
)
