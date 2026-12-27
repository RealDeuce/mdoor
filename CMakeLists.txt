# SPDX-License-Identifier: GPL-2.0-or-later

cmake_minimum_required(VERSION 3.28)
project(mdoor LANGUAGES C)

include(CTest)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(telnet STATIC src/telnet.c)
target_include_directories(telnet PUBLIC src)

option(MDOOR_TESTS_ONLY "Build only portable Telnet tests without libdosbox" OFF)
if(NOT MDOOR_TESTS_ONLY AND (WIN32 OR CMAKE_SYSTEM_NAME MATCHES "^(Linux|FreeBSD)$"))
    enable_language(CXX)
    include(FetchContent)
    function(add_libdosbox)
        set(BUILD_TESTING OFF)
        set(CMAKE_C_EXTENSIONS ON) # The emulator uses GNU inline assembly.
        if(MINGW)
            # Keep libdosbox from adding an explicit -lgcc_s to the static link.
            list(REMOVE_ITEM CMAKE_CXX_IMPLICIT_LINK_LIBRARIES gcc_s)
        endif()
        set(rev 2324ce7b4a6c1809279b17c5bf7e8f26087a7729)
        FetchContent_Declare(libdosbox EXCLUDE_FROM_ALL
            URL "https://gitlab.synchro.net/Deuce/libdosbox/-/archive/${rev}/libdosbox-${rev}.tar.gz"
            URL_HASH SHA256=3ed0a4a967d79e4b9c3de1941c4efe8d2b77374c5fea805f3d1a507cf632d78d)
        FetchContent_MakeAvailable(libdosbox)
        install(FILES "${libdosbox_SOURCE_DIR}/AUTHORS" "${libdosbox_SOURCE_DIR}/CREDITS.md"
                DESTINATION libdosbox COMPONENT mdoor)
    endfunction()
    add_libdosbox()

    add_executable(mdoor src/bridge.c src/drop.c)
    target_link_libraries(mdoor PRIVATE telnet)
    if(WIN32)
        set_target_properties(mdoor PROPERTIES WIN32_EXECUTABLE TRUE)
        target_sources(mdoor PRIVATE src/main.c src/listener.c)
        target_compile_definitions(mdoor PRIVATE _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0a00)
        target_link_libraries(mdoor PRIVATE libdosbox::libdosbox_static ws2_32 shell32 winmm)
        set(example examples/mdoor.mps)
    else()
        target_sources(mdoor PRIVATE src/posix.c)
        target_compile_definitions(mdoor PRIVATE _GNU_SOURCE)
        target_link_libraries(mdoor PRIVATE libdosbox::libdosbox)
        set_target_properties(mdoor PROPERTIES INSTALL_RPATH "$ORIGIN/libdosbox")
        install(FILES "$<TARGET_FILE:libdosbox::libdosbox>" DESTINATION libdosbox COMPONENT mdoor)
        set(example examples/linux/mdoor.mps)
    endif()
    install(TARGETS mdoor RUNTIME DESTINATION . COMPONENT mdoor)
    install(FILES README.md LICENSE DESTINATION . COMPONENT mdoor)
    install(FILES ${example} DESTINATION examples COMPONENT mdoor)
    if(MINGW)
        target_link_options(mdoor PRIVATE -municode -static)
    endif()
else()
    message(STATUS "Building only the portable Telnet tests.")
endif()

if(BUILD_TESTING)
    add_executable(test_telnet tests/telnet.c)
    target_link_libraries(test_telnet PRIVATE telnet)
    add_test(NAME telnet COMMAND test_telnet)
endif()

if(TARGET mdoor AND WIN32 AND BUILD_TESTING)
    # Always run the serial test, including on Windows builders without NASM.
    set(session_dir "${CMAKE_CURRENT_BINARY_DIR}/session")
    set(guest "${session_dir}/game files/ECHO256.COM")
    file(MAKE_DIRECTORY "${session_dir}/node files")
    configure_file(tests/echo.com "${guest}" COPYONLY)
    add_executable(test_session tests/session.c)
    target_include_directories(test_session PRIVATE src)
    target_compile_definitions(test_session PRIVATE _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0a00)
    target_link_libraries(test_session PRIVATE ws2_32)
    add_dependencies(test_session mdoor)
    add_test(NAME session COMMAND test_session WORKING_DIRECTORY "${session_dir}")
    set_tests_properties(session PROPERTIES TIMEOUT 90)
endif()

if(TARGET mdoor AND BUILD_TESTING)
    find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
    add_test(NAME sharing COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/sharing.py" "$<TARGET_FILE:mdoor>")
    set_tests_properties(sharing PROPERTIES TIMEOUT 90)

    find_program(NASM nasm)
    if(NASM)
        foreach(test IN ITEMS echo sharing)
            set(fixture "${CMAKE_CURRENT_SOURCE_DIR}/tests/${test}")
            add_custom_target(check_${test} ALL
                COMMAND ${NASM} -f bin -o "${test}.com" "${fixture}.asm"
                COMMAND ${CMAKE_COMMAND} -E compare_files "${test}.com" "${fixture}.com"
                VERBATIM)
        endforeach()
    endif()
endif()

if(TARGET mdoor AND UNIX AND BUILD_TESTING)
    add_test(NAME session COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/session.py"
        "$<TARGET_FILE:mdoor>")
    set_tests_properties(session PROPERTIES TIMEOUT 90)
endif()
