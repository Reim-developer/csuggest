cmake_minimum_required(VERSION 3.16)
project(csuggest VERSION 1.1.0 LANGUAGES C CXX)

# The version macros are generated from the project version above, so
# the header and the package version cannot diverge.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/csuggest/version.h @ONLY)

include(cmake/embed_templates.cmake)
csu_embed_templates(${CMAKE_CURRENT_BINARY_DIR}/csu_templates.c
    ${CMAKE_CURRENT_SOURCE_DIR}/templates/bash.tmpl
    ${CMAKE_CURRENT_SOURCE_DIR}/templates/powershell.tmpl
    ${CMAKE_CURRENT_SOURCE_DIR}/templates/zsh_header.tmpl
    ${CMAKE_CURRENT_SOURCE_DIR}/templates/zsh_footer.tmpl
    ${CMAKE_CURRENT_SOURCE_DIR}/templates/fish_header.tmpl)

add_library(csuggest src/error.c src/parse.c src/state.c src/help.c
    src/config.c src/completion.c src/completion_bash.c src/completion_zsh.c
    src/completion_fish.c src/completion_powershell.c src/template.c
    ${CMAKE_CURRENT_BINARY_DIR}/csu_templates.c)
target_include_directories(csuggest PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(csuggest PUBLIC c_std_99)
if(MSVC)
    target_compile_options(csuggest PRIVATE /W4 /WX)
else()
    target_compile_options(csuggest PRIVATE -Wall -Wextra -Werror)
endif()
if(MSVC)
    # fopen/getenv are ISO C; MSVC deprecates them as C4996.
    target_compile_definitions(csuggest PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

include(GNUInstallDirs)
install(TARGETS csuggest
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/generated/csuggest/version.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/csuggest)

option(CSUGGEST_BUILD_EXAMPLES "Build csuggest examples" ON)

if(CSUGGEST_BUILD_EXAMPLES)
    add_executable(deploy examples/deploy.c)
    target_link_libraries(deploy PRIVATE csuggest)
    if(MSVC)
        target_compile_options(deploy PRIVATE /W4 /WX)
    else()
        target_compile_options(deploy PRIVATE -Wall -Wextra -Werror)
    endif()
    if(MSVC)
        # getenv is ISO C; MSVC deprecates it as C4996.
        target_compile_definitions(deploy PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()

    add_executable(todo examples/todo.c)
    target_link_libraries(todo PRIVATE csuggest)
    if(MSVC)
        target_compile_options(todo PRIVATE /W4 /WX)
    else()
        target_compile_options(todo PRIVATE -Wall -Wextra -Werror)
    endif()
    if(MSVC)
        # getenv/strtol are ISO C; MSVC deprecates them as C4996.
        target_compile_definitions(todo PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
endif()

option(CSUGGEST_BUILD_TESTS "Build csuggest tests" ON)

if(CSUGGEST_BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    # For Windows: prevent overriding the parent project's compiler/linker settings.
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    enable_testing()

    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)

    add_executable(csuggest_tests
        tests/test_parse.cxx
        tests/test_completion.cxx
        tests/test_config.cxx
        tests/test_state.cxx
    )
    target_link_libraries(csuggest_tests PRIVATE csuggest GTest::gtest_main)
    if(MSVC)
        target_compile_options(csuggest_tests PRIVATE /W4 /WX)
    else()
        target_compile_options(csuggest_tests PRIVATE -Wall -Wextra -Werror)
    endif()
    if(MSVC)
        # tmpfile/fopen are ISO C; MSVC deprecates them as C4996.
        target_compile_definitions(csuggest_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()

    include(GoogleTest)
    gtest_discover_tests(csuggest_tests)

    add_test(NAME shell_completion
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_shell.sh
                $<TARGET_FILE:deploy>)

    add_test(NAME shell_completion_todo
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_shell_todo.sh
                $<TARGET_FILE:todo>)
endif()
