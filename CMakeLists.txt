# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

cmake_minimum_required(VERSION 3.24)
project(lui
    VERSION 0.1.0
    DESCRIPTION "A small, statically typed scripting language for realtime audio and user interfaces"
    LANGUAGES CXX
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/include/lui/version.h"
)

# Set here, they apply to Lui's own targets, not to a project that includes Lui
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

include(GNUInstallDirs)

option(LUI_BUILD_TESTS "Build the unit tests and the examples' tests" ${PROJECT_IS_TOP_LEVEL})
option(LUI_INSTALL "Install lui, its library, headers and CMake and pkg-config files" ${PROJECT_IS_TOP_LEVEL})

# Warning flags, shared by every target that links this
add_library(lui-warnings INTERFACE)
if(MSVC)
    target_compile_options(lui-warnings INTERFACE /W4)
else()
    target_compile_options(lui-warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Everything except main(): the library hosts embed, which the executable
# and the tests use too. It's static or shared as BUILD_SHARED_LIBS says.
# Installed, it's liblui, and CMake projects use it as lui::lui.
add_library(lui-core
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
add_library(lui::lui ALIAS lui-core)
set_target_properties(lui-core PROPERTIES
    OUTPUT_NAME lui
    EXPORT_NAME lui
    VERSION ${PROJECT_VERSION}
    # Before 1.0, each minor version can change the library's ABI
    SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
)
# Hosts see only include/: src/ is the implementation. The public headers
# need C++17; Lui itself is built as C++20.
target_include_directories(lui-core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/include")

target_compile_features(lui-core PUBLIC cxx_std_17)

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
target_include_directories(lui-core
    PRIVATE
        ${LUI_GENERATED_DIR}
        "${CMAKE_CURRENT_BINARY_DIR}/include"
)

# Collects at every safe point, so a value the collector can't reach from a
# root is freed right away, and tests that use it fail
option(LUI_GC_STRESS "Collect garbage at every safe point" OFF)
if(LUI_GC_STRESS)
    target_compile_definitions(lui-core PUBLIC LUI_GC_STRESS)
endif()
target_link_libraries(lui-core
    PRIVATE $<BUILD_INTERFACE:lui-warnings>
    PUBLIC ${CMAKE_DL_LIBS} # dlsym, for C functions
)

add_executable(lui src/main.cpp)
target_include_directories(lui
    PRIVATE
        src
        "${CMAKE_CURRENT_BINARY_DIR}/include"
) # the console prints values, which are internal

target_link_libraries(lui PRIVATE lui-core lui-warnings)

# lui finds the modules that come with it from where it's installed, so an
# install can be moved
file(RELATIVE_PATH LUI_BIN_TO_MODULES "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_DATADIR}/lui/modules")
target_compile_definitions(lui PRIVATE LUI_BIN_TO_MODULES="${LUI_BIN_TO_MODULES}")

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

if(LUI_INSTALL)
    include(CMakePackageConfigHelpers)
    set(LUI_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/lui)

    # A shared liblui is found from where lui is, so an install can be moved.
    # Not when it's in a directory the system searches anyway, such as
    # /usr/lib, where distributions don't allow a run path.
    if(BUILD_SHARED_LIBS)
        list(FIND CMAKE_PLATFORM_IMPLICIT_LINK_DIRECTORIES "${CMAKE_INSTALL_FULL_LIBDIR}" LUI_SYSTEM_LIBDIR)
        if(LUI_SYSTEM_LIBDIR EQUAL -1)
            file(RELATIVE_PATH LUI_BIN_TO_LIB "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
            if(APPLE)
                set_target_properties(lui PROPERTIES INSTALL_RPATH "@loader_path/${LUI_BIN_TO_LIB}")
            else()
                set_target_properties(lui PROPERTIES INSTALL_RPATH "$ORIGIN/${LUI_BIN_TO_LIB}")
            endif()
        endif()
    endif()
    install(TARGETS lui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(TARGETS lui-core EXPORT lui-targets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
    install(DIRECTORY include/lui DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(DIRECTORY modules/ DESTINATION ${CMAKE_INSTALL_DATADIR}/lui/modules)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/include/lui/version.h"
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/lui)

    # find_package(lui) gives lui::lui
    install(EXPORT lui-targets NAMESPACE lui:: DESTINATION ${LUI_CMAKE_DIR})
    configure_package_config_file(cmake/lui-config.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/lui-config.cmake
        INSTALL_DESTINATION ${LUI_CMAKE_DIR}
    )
    # Before 1.0, only the same minor version is compatible
    write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/lui-config-version.cmake
        COMPATIBILITY SameMinorVersion
    )
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/lui-config.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/lui-config-version.cmake
        DESTINATION ${LUI_CMAKE_DIR}
    )

    # pkg-config --cflags --libs lui. The prefix is found from where lui.pc is,
    # so it's right wherever the files are installed.
    if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
        set(LUI_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
    else()
        file(RELATIVE_PATH LUI_PC_UP "/prefix/${CMAKE_INSTALL_LIBDIR}/pkgconfig" "/prefix")
        string(REGEX REPLACE "/$" "" LUI_PC_UP "${LUI_PC_UP}")
        set(LUI_PC_PREFIX "\${pcfiledir}/${LUI_PC_UP}")
    endif()
    if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
        set(LUI_PC_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
    else()
        set(LUI_PC_LIBDIR "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
    endif()
    if(IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
        set(LUI_PC_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}")
    else()
        set(LUI_PC_INCLUDEDIR "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
    endif()
    set(LUI_PC_LIBS_PRIVATE "")
    foreach(lib IN LISTS CMAKE_DL_LIBS)
        string(APPEND LUI_PC_LIBS_PRIVATE " -l${lib}")
    endforeach()
    configure_file(cmake/lui.pc.in ${CMAKE_CURRENT_BINARY_DIR}/lui.pc @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lui.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)

    install(FILES README.md LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR})
    install(DIRECTORY LICENSES DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()
