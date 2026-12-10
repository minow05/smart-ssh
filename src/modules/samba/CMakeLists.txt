add_library(smartssh_module_samba STATIC
    samba_manager.cpp
)

target_include_directories(smartssh_module_samba PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../..
)

target_link_libraries(smartssh_module_samba PUBLIC
    smartssh_core
    smartssh_utils
)

if(WIN32)
    target_link_libraries(smartssh_module_samba PUBLIC mpr)
endif()
