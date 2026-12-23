# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

add_executable(lui-widgets-tests
    color_test.cpp
    fitment_test.cpp
    font_test.cpp
    observer_test.cpp
    path_test.cpp
    point_test.cpp
    range_test.cpp
    rectangle_test.cpp
    string_test.cpp
    transform_test.cpp
    weak_ref_test.cpp
)
target_link_libraries(lui-widgets-tests PRIVATE lui-widgets lui-warnings GTest::gtest_main)
gtest_discover_tests(lui-widgets-tests)

add_executable(lui-widgets-c-tests c_api_test.cpp)
target_link_libraries(lui-widgets-c-tests PRIVATE lui-widgets-c lui-warnings GTest::gtest_main)
gtest_discover_tests(lui-widgets-c-tests)

add_executable(lui-graphics-c-tests graphics_c_test.cpp)
target_link_libraries(lui-graphics-c-tests PRIVATE lui-graphics-c lui-warnings GTest::gtest_main)
gtest_discover_tests(lui-graphics-c-tests)
