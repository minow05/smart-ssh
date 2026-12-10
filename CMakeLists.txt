cmake_minimum_required(VERSION 3.16)
project(smart-ssh VERSION 2.0.0 LANGUAGES CXX)

# Set global C++20 Standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Direct all compiled executable binaries to the 'out' folder inside build directory
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/out")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/out")

# Export compile commands for language servers
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Configure strict compiler warnings
if(MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# 2.0 Modular Build Options
option(BUILD_CLI "Build smartssh-setup CLI Installer" ON)
option(BUILD_DAEMON "Build smartssh-pw-daemon PC Hotkey Daemon" ON)
option(BUILD_TESTS "Build Unit Tests" ON)
option(ENABLE_CLANG_TIDY "Enable clang-tidy analysis during build" OFF)

if(ENABLE_CLANG_TIDY)
    find_program(CLANG_TIDY_EXE NAMES "clang-tidy")
    if(CLANG_TIDY_EXE)
        set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_EXE}")
        message(STATUS "Clang-Tidy enabled: ${CLANG_TIDY_EXE}")
    else()
        message(WARNING "Clang-Tidy requested but executable not found.")
    endif()
endif()

if(BUILD_CLI)
    add_subdirectory(cli)
endif()

if(BUILD_DAEMON)
    add_subdirectory(daemon)
endif()
