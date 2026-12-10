include(FetchContent)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.14.0
)

# For Windows MSVC: Ensure shared CRT compatibility
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(googletest)

add_executable(smart-ssh-tests
    test_main.cpp
)

target_link_libraries(smart-ssh-tests PRIVATE
    gtest_main
    smartssh_installer
    smartssh_modules
    smartssh_core
    smartssh_utils
)

set_target_properties(smart-ssh-tests PROPERTIES CXX_STANDARD 20)

include(GoogleTest)
gtest_discover_tests(smart-ssh-tests)
