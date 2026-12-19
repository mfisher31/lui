# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

cmake_minimum_required(VERSION 3.24)
project(lui LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LUI_BUILD_TESTS "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})

# Warning flags, shared by every target that links this
add_library(lui-warnings INTERFACE)
if(MSVC)
    target_compile_options(lui-warnings INTERFACE /W4)
else()
    target_compile_options(lui-warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Everything except main(): used by both the executable and the tests
add_library(lui-core STATIC
    src/scanner.cpp
    src/parser.cpp
    src/resolver.cpp
    src/threadstack.cpp
    src/heap.cpp
    src/state.cpp
    src/checker.cpp
    src/compiler.cpp
    src/library.cpp
    src/ffi.cpp
)
# Hosts see only include/: src/ is the implementation
target_include_directories(lui-core PUBLIC include PRIVATE src)

# The runtime library that compiled programs are built with. Its source is
# built into lui as a string, which the compiler writes out next to each
# program it builds.
set(LUI_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_command(
    OUTPUT ${LUI_GENERATED_DIR}/runtime_source.hpp
    COMMAND ${CMAKE_COMMAND}
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/runtime.cpp
        -DOUTPUT=${LUI_GENERATED_DIR}/runtime_source.hpp
        -DNAME=runtime_source
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS src/runtime/runtime.cpp cmake/embed.cmake
    COMMENT "Embedding the runtime library's source"
    VERBATIM
)
target_sources(lui-core PRIVATE ${LUI_GENERATED_DIR}/runtime_source.hpp)
target_include_directories(lui-core PRIVATE ${LUI_GENERATED_DIR})

# Collects at every safe point, so a value the collector can't reach from a
# root is freed right away, and tests that use it fail
option(LUI_GC_STRESS "Collect garbage at every safe point" OFF)
if(LUI_GC_STRESS)
    target_compile_definitions(lui-core PUBLIC LUI_GC_STRESS)
endif()
target_link_libraries(lui-core PRIVATE lui-warnings PUBLIC ${CMAKE_DL_LIBS}) # dlsym, for C functions

add_executable(lui src/main.cpp)
target_include_directories(lui PRIVATE src) # the console prints values, which are internal
target_link_libraries(lui PRIVATE lui-core lui-warnings)

if(LUI_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)

    # Each folder in examples/ is run, and compiled if clang++ is installed,
    # and has to print what its expected.txt says
    find_program(LUI_CLANGXX clang++)
    file(GLOB examples LIST_DIRECTORIES true ${CMAKE_CURRENT_SOURCE_DIR}/examples/*)
    foreach(example IN LISTS examples)
        if(NOT EXISTS ${example}/main.lui)
            continue()
        endif()
        get_filename_component(name ${example} NAME)
        add_test(NAME Example.${name}
            COMMAND ${CMAKE_COMMAND} -DLUI=$<TARGET_FILE:lui> -DEXAMPLE=${example}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_example.cmake)
        if(LUI_CLANGXX)
            add_test(NAME Example.${name}.compiled
                COMMAND ${CMAKE_COMMAND} -DLUI=$<TARGET_FILE:lui> -DEXAMPLE=${example}
                    -DBINARY=${CMAKE_CURRENT_BINARY_DIR}/example-${name}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_example.cmake)
        endif()
    endforeach()
endif()

# The documentation: `cmake --build build --target lui-docs` writes the HTML to
# build/docs/html. Not part of the default build, since it needs Sphinx.
# The virtual environment in docs/.venv is used when it's there.
find_program(LUI_SPHINX_BUILD sphinx-build
    HINTS ${CMAKE_CURRENT_SOURCE_DIR}/docs/.venv/bin
    NO_CACHE
)
if(LUI_SPHINX_BUILD)
    add_custom_target(lui-docs
        COMMAND ${LUI_SPHINX_BUILD} -W -q -b html
            -d ${CMAKE_CURRENT_BINARY_DIR}/docs/doctrees
            ${CMAKE_CURRENT_SOURCE_DIR}/docs
            ${CMAKE_CURRENT_BINARY_DIR}/docs/html
        COMMENT "Building the documentation in ${CMAKE_CURRENT_BINARY_DIR}/docs/html"
        VERBATIM
    )
else()
    add_custom_target(lui-docs
        COMMAND ${CMAKE_COMMAND} -E echo "sphinx-build not found: see README.md to set up docs/.venv"
        COMMAND ${CMAKE_COMMAND} -E false
        VERBATIM
    )
endif()
