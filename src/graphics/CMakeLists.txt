# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# lui-graphics: colors, shapes, paths, fonts and images, and the Graphics
# class that draws them. It knows nothing of windows or widgets. CMake
# projects use it as lui::graphics.
set(LUI_GRAPHICS_SOURCES
    fitment.cpp
    font.cpp
    graphics.cpp
    image.cpp
)

# Settings lui-graphics and lui-graphics-c share
function(lui_graphics_library target export_name)
    set_target_properties(${target} PROPERTIES
        EXPORT_NAME ${export_name}
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
        # Only what's marked LUI_GRAPHICS_API is part of a shared library
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
    target_include_directories(${target}
        PUBLIC
            $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
            $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_link_libraries(${target} PRIVATE $<BUILD_INTERFACE:lui-warnings>)
endfunction()

add_library(lui-graphics ${LUI_GRAPHICS_SOURCES})
add_library(lui::graphics ALIAS lui-graphics)
lui_graphics_library(lui-graphics graphics)

if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(lui-graphics PUBLIC LUI_GRAPHICS_STATIC_DEFINE)
endif()

# lui-graphics-c: the graphics as C functions, for code that can call C but
# not C++, such as Lui's `graphics` module, which loads it while running. So
# it's always a shared library. It's built from lui-graphics's sources and
# exports their C++ too, so lui-widgets-c draws with this one copy of them.
add_library(lui-graphics-c SHARED ${LUI_GRAPHICS_SOURCES} c_api.cpp)
add_library(lui::graphics-c ALIAS lui-graphics-c)
lui_graphics_library(lui-graphics-c graphics-c)
set_target_properties(lui-graphics-c PROPERTIES DEFINE_SYMBOL lui_graphics_EXPORTS)
target_compile_definitions(lui-graphics-c PRIVATE LUI_GRAPHICS_C_BUILDING)

# lui/graphics/export.hpp defines LUI_GRAPHICS_API. It's made for
# lui-graphics-c, which is always shared: made for a static library, its
# macros would be empty. Both libraries define lui_graphics_EXPORTS when
# they're shared, and the static one LUI_GRAPHICS_STATIC_DEFINE.
include(GenerateExportHeader)
generate_export_header(lui-graphics-c
    BASE_NAME LUI_GRAPHICS
    EXPORT_MACRO_NAME LUI_GRAPHICS_API
    EXPORT_FILE_NAME ${PROJECT_BINARY_DIR}/include/lui/graphics/export.hpp
)
