cmake_minimum_required(VERSION 3.24)
project(lang LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LANG_BUILD_TESTS "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})

# Warning flags, shared by every target that links this
add_library(lang_warnings INTERFACE)
if(MSVC)
    target_compile_options(lang_warnings INTERFACE /W4)
else()
    target_compile_options(lang_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Everything except main(): used by both the executable and the tests
add_library(langcore STATIC
    src/scanner.cpp
    src/parser.cpp
)
target_include_directories(langcore PUBLIC src)
target_link_libraries(langcore PRIVATE lang_warnings)

add_executable(lang src/main.cpp)
target_link_libraries(lang PRIVATE langcore lang_warnings)

if(LANG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
