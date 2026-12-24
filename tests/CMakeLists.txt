# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

include(FetchContent)
# An installed GoogleTest is used if there is one, so building the tests
# doesn't need the network, as when a distribution packages Lui
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
    URL_HASH SHA256=40d4ec942217dcc84a9ebe2a68584ada7d4a33a8ee958755763278ea1c5e18ff
    FIND_PACKAGE_ARGS NAMES GTest
)
set(BUILD_GMOCK OFF)
set(INSTALL_GTEST OFF)
FetchContent_MakeAvailable(googletest)

add_executable(lui-tests
    interpreter_test.cpp
    parser_test.cpp
    resolver_test.cpp
    scanner_test.cpp
    source_test.cpp
    stringtable_test.cpp
    table_test.cpp
    value_test.cpp
    gc_test.cpp
    checker_test.cpp
    compiler_test.cpp
    module_test.cpp
    ffi_test.cpp
)
# The tests check internals too
target_include_directories(lui-tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lui-tests PRIVATE lui-core lui-warnings GTest::gtest_main)
# ffi_test.cpp defines C functions that scripts in the tests call, which
# have to be visible to dlsym
set_target_properties(lui-tests PROPERTIES ENABLE_EXPORTS ON)

# A shared library the tests load by its path, with extern "library"
add_library(lui-test-library SHARED library.cpp)
target_link_libraries(lui-test-library PRIVATE lui-warnings)
add_dependencies(lui-tests lui-test-library)
target_compile_definitions(lui-tests PRIVATE LUI_TEST_LIBRARY="$<TARGET_FILE:lui-test-library>")
# The modules that come with Lui, from the source tree
target_compile_definitions(lui-tests PRIVATE LUI_MODULES_DIR="${PROJECT_SOURCE_DIR}/modules")
# lui-graphics-c and lui-widgets-c, which the graphics and widgets modules
# load, by their paths
if(TARGET lui-widgets-c)
    add_dependencies(lui-tests lui-graphics-c lui-widgets-c)
    # For graphics that record what's drawn on them, which scripts draw on
    target_link_libraries(lui-tests PRIVATE lui-graphics-c)
    target_compile_definitions(lui-tests PRIVATE
        LUI_GRAPHICS_C_LIBRARY="$<TARGET_FILE:lui-graphics-c>"
        LUI_WIDGETS_C_LIBRARY="$<TARGET_FILE:lui-widgets-c>"
    )
endif()

include(GoogleTest)
gtest_discover_tests(lui-tests)

# Uses only the public API, with only include/ on its include path, as a host would
add_executable(lui-host-tests state_test.cpp)
target_link_libraries(lui-host-tests PRIVATE lui-core lui-warnings GTest::gtest_main)
gtest_discover_tests(lui-host-tests)

if(LUI_BUILD_WIDGETS)
    add_subdirectory(widgets)
endif()
