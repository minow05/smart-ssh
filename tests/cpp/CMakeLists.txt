add_executable(smartssh-tests
    test_main.cpp
)

target_link_libraries(smartssh-tests PRIVATE
    smartssh_installer
    smartssh_modules
    smartssh_core
    smartssh_utils
)

add_test(NAME cpp_unit_tests COMMAND smartssh-tests)
