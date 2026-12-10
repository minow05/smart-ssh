add_subdirectory(cpp)

find_program(SMARTSSH_PYTHON_EXE NAMES python python3)
if(SMARTSSH_PYTHON_EXE)
    add_test(
        NAME rpi_vault_service_tests
        COMMAND ${SMARTSSH_PYTHON_EXE} -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR}/rpi -v
    )
endif()
