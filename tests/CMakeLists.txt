include(FetchContent)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
)
set(BUILD_GMOCK OFF)
set(INSTALL_GTEST OFF)
FetchContent_MakeAvailable(googletest)

add_executable(lang_tests
    interpreter_test.cpp
    parser_test.cpp
    scanner_test.cpp
    source_test.cpp
    stringtable_test.cpp
    value_test.cpp
)
target_link_libraries(lang_tests PRIVATE langcore lang_warnings GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(lang_tests)
