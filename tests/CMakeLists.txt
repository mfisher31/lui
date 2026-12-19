include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
)
set(BUILD_GMOCK OFF)
set(INSTALL_GTEST OFF)
FetchContent_MakeAvailable(googletest)

add_executable(lui_tests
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
target_include_directories(lui_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(lui_tests PRIVATE luicore lui_warnings GTest::gtest_main)
# ffi_test.cpp defines C functions that scripts in the tests call, which
# have to be visible to dlsym
set_target_properties(lui_tests PROPERTIES ENABLE_EXPORTS ON)

include(GoogleTest)
gtest_discover_tests(lui_tests)

# Uses only the public API, with only include/ on its include path, as a host would
add_executable(lui_host_tests state_test.cpp)
target_link_libraries(lui_host_tests PRIVATE luicore lui_warnings GTest::gtest_main)
gtest_discover_tests(lui_host_tests)
