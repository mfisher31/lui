# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# lui-graphics: colors, shapes, paths, fonts and images, and the Graphics
# class that draws them. It knows nothing of windows or widgets. CMake
# projects use it as lui::graphics.
add_library(lui-graphics
    fitment.cpp
    font.cpp
    graphics.cpp
    image.cpp
)
add_library(lui::graphics ALIAS lui-graphics)
set_target_properties(lui-graphics PROPERTIES
    EXPORT_NAME graphics
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    # Only what's marked LUI_GRAPHICS_API is part of the shared library
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

# lui/graphics/export.hpp defines LUI_GRAPHICS_API
include(GenerateExportHeader)
generate_export_header(lui-graphics
    BASE_NAME LUI_GRAPHICS
    EXPORT_MACRO_NAME LUI_GRAPHICS_API
    EXPORT_FILE_NAME ${PROJECT_BINARY_DIR}/include/lui/graphics/export.hpp
)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(lui-graphics PUBLIC LUI_GRAPHICS_STATIC_DEFINE)
endif()

target_include_directories(lui-graphics
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)
target_compile_features(lui-graphics PUBLIC cxx_std_20)
target_link_libraries(lui-graphics PRIVATE $<BUILD_INTERFACE:lui-warnings>)
