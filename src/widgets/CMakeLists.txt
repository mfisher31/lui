# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# lui-widgets: windows, events, and the widgets drawn in them, on pugl. It
# draws with the platform's own graphics: Core Graphics on macOS, Direct2D
# and GDI on Windows. lui-widgets-cairo and lui-widgets-opengl add Cairo and
# OpenGL. CMake projects use them as lui::widgets, lui::widgets-cairo and
# lui::widgets-opengl.

find_package(Threads REQUIRED)
if(UNIX AND NOT APPLE)
    find_package(X11 REQUIRED COMPONENTS Xcursor Xext Xrandr)
endif()

# Roboto, for the backends that have no system font to fall back on
set(LUI_WIDGETS_GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(LUI_WIDGETS_FONTS)
foreach(font Roboto-Regular Roboto-Bold)
    string(REPLACE "-" "_" name "${font}_ttf")
    add_custom_command(
        OUTPUT ${LUI_WIDGETS_GENERATED}/${font}.h
        COMMAND ${CMAKE_COMMAND}
            -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/res/${font}.ttf
            -DOUTPUT=${LUI_WIDGETS_GENERATED}/${font}.h
            -DNAME=${name}
            -P ${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake
        DEPENDS res/${font}.ttf ${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake
        COMMENT "Embedding ${font}"
        VERBATIM
    )
    list(APPEND LUI_WIDGETS_FONTS ${LUI_WIDGETS_GENERATED}/${font}.h)
endforeach()

# The toolkit's own sources and the platform's, added to `target`
function(lui_widgets_core target)
    target_sources(${target} PRIVATE
        button.cpp
        dial.cpp
        embed.cpp
        entry.cpp
        main.cpp
        ranged.cpp
        slider.cpp
        style.cpp
        view.cpp
        widget.cpp
        pugl/src/common.c
        pugl/src/internal.c
    )
    if(APPLE)
        target_sources(${target} PRIVATE
            core_graphics.cpp
            embed_mac.mm
            mac_cg.m
            pugl/src/mac.m
        )
        target_link_libraries(${target} PRIVATE "-framework CoreVideo" "-framework Foundation")
    elseif(WIN32)
        target_sources(${target} PRIVATE
            direct2d.cpp
            embed_win32.cpp
            gdi.cpp
            win_direct2d.cpp
            win_gdi.c
            pugl/src/win.c
            ${LUI_WIDGETS_FONTS}
        )
        target_link_libraries(${target} PRIVATE d2d1 dwmapi dwrite gdi32 gdiplus user32 uuid)
    else()
        target_sources(${target} PRIVATE embed_x11.cpp pugl/src/x11.c)
        target_link_libraries(${target} PRIVATE X11::X11 X11::Xcursor X11::Xext X11::Xrandr)
        if(TARGET X11::Xsync)
            target_link_libraries(${target} PRIVATE X11::Xsync)
        endif()
    endif()
    target_link_libraries(${target} PRIVATE Threads::Threads)
endfunction()

# pugl uses AppKit calls that newer SDKs deprecate
if(APPLE)
    set_source_files_properties(mac_cg.m pugl/src/mac.m pugl/src/mac_cairo.m pugl/src/mac_gl.m
        PROPERTIES COMPILE_OPTIONS -Wno-deprecated-declarations)
endif()

add_library(lui-widgets)
lui_widgets_core(lui-widgets)
add_library(lui::widgets ALIAS lui-widgets)
include(GenerateExportHeader)
generate_export_header(lui-widgets
    BASE_NAME LUI_WIDGETS
    EXPORT_MACRO_NAME LUI_WIDGETS_API
    EXPORT_FILE_NAME ${PROJECT_BINARY_DIR}/include/lui/widgets/export.hpp
)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(lui-widgets PUBLIC LUI_WIDGETS_STATIC_DEFINE)
endif()
target_link_libraries(lui-widgets PUBLIC lui-graphics)

# Settings each library here shares: the backends are built on the
# internals of lui-widgets and pugl
function(lui_widgets_library target export_name)
    set_target_properties(${target} PROPERTIES
        EXPORT_NAME ${export_name}
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        POSITION_INDEPENDENT_CODE ON
    )
    target_compile_definitions(${target} PRIVATE PUGL_STATIC)
    target_include_directories(${target}
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/pugl/include
            ${LUI_WIDGETS_GENERATED}
    )
    target_link_libraries(${target} PRIVATE $<BUILD_INTERFACE:lui-warnings>)
    if(APPLE)
        # pugl's views are AppKit views
        target_link_libraries(${target} PRIVATE "-framework Cocoa" "-framework CoreGraphics")
    endif()
endfunction()
lui_widgets_library(lui-widgets widgets)

# Cairo, where it's installed
find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(LUI_CAIRO QUIET cairo>=1.16.0)
endif()
option(LUI_WIDGETS_CAIRO "Build lui-widgets-cairo, which draws with Cairo" ${LUI_CAIRO_FOUND})
function(lui_widgets_cairo target)
    target_sources(${target} PRIVATE cairo.cpp)
    if(APPLE)
        target_sources(${target} PRIVATE pugl/src/mac_cairo.m)
    elseif(WIN32)
        target_sources(${target} PRIVATE pugl/src/win_cairo.c)
    else()
        target_sources(${target} PRIVATE pugl/src/x11_cairo.c)
    endif()
    target_include_directories(${target} PRIVATE ${LUI_CAIRO_INCLUDE_DIRS})
    target_link_libraries(${target} PRIVATE ${LUI_CAIRO_LINK_LIBRARIES})
endfunction()
if(LUI_WIDGETS_CAIRO)
    if(NOT LUI_CAIRO_FOUND)
        message(FATAL_ERROR "LUI_WIDGETS_CAIRO needs Cairo 1.16 or later, found with pkg-config")
    endif()
    add_library(lui-widgets-cairo)
    lui_widgets_cairo(lui-widgets-cairo)
    add_library(lui::widgets-cairo ALIAS lui-widgets-cairo)
    lui_widgets_library(lui-widgets-cairo widgets-cairo)
    target_link_libraries(lui-widgets-cairo PUBLIC lui-widgets)
endif()

# OpenGL, drawn with NanoVG. On Linux, libepoxy loads OpenGL's functions.
set(LUI_OPENGL_FOUND OFF)
if(APPLE)
    set(LUI_OPENGL_FOUND ON)
elseif(UNIX AND PKG_CONFIG_FOUND)
    pkg_check_modules(LUI_EPOXY QUIET epoxy)
    find_package(OpenGL QUIET)
    if(LUI_EPOXY_FOUND AND OpenGL_FOUND)
        set(LUI_OPENGL_FOUND ON)
    endif()
endif()
option(LUI_WIDGETS_OPENGL "Build lui-widgets-opengl, which draws with OpenGL" ${LUI_OPENGL_FOUND})
# NanoVG's headers use anonymous structs, which -Wpedantic reports
set_source_files_properties(nanovg.cpp nanovglib.cpp PROPERTIES
    COMPILE_OPTIONS $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wno-pedantic>)
function(lui_widgets_opengl target)
    target_sources(${target} PRIVATE
        nanovg.cpp
        nanovglib.cpp
        opengl.cpp
        ${LUI_WIDGETS_FONTS}
    )
    # NanoVG reads fonts and images with the stb headers lui-graphics has
    target_include_directories(${target} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/nanovg
        ${PROJECT_SOURCE_DIR}/src/graphics
    )
    if(APPLE)
        target_sources(${target} PRIVATE pugl/src/mac_gl.m)
        target_compile_definitions(${target} PRIVATE NANOVG_GL2)
        target_link_libraries(${target} PRIVATE "-framework OpenGL")
    else()
        target_sources(${target} PRIVATE pugl/src/x11_gl.c)
        target_compile_definitions(${target} PRIVATE NANOVG_GL3)
        target_include_directories(${target} PRIVATE ${LUI_EPOXY_INCLUDE_DIRS})
        target_link_libraries(${target} PRIVATE ${LUI_EPOXY_LINK_LIBRARIES} OpenGL::GL X11::X11)
    endif()
endfunction()
if(LUI_WIDGETS_OPENGL)
    if(NOT LUI_OPENGL_FOUND)
        message(FATAL_ERROR "LUI_WIDGETS_OPENGL needs macOS, or OpenGL and libepoxy on Linux")
    endif()
    add_library(lui-widgets-opengl)
    lui_widgets_opengl(lui-widgets-opengl)
    add_library(lui::widgets-opengl ALIAS lui-widgets-opengl)
    lui_widgets_library(lui-widgets-opengl widgets-opengl)
    target_link_libraries(lui-widgets-opengl PUBLIC lui-widgets)
endif()

# lui-widgets-c: the widgets as C functions, for code that can call C but
# not C++, such as Lui's `widgets` module, which loads it while running. So
# it's always a shared library, built from the toolkit's sources and every
# backend's. It draws with lui-graphics-c, so a widget's paint callback can
# hand its graphics to lui-graphics-c's functions.
add_library(lui-widgets-c SHARED c_api.cpp)
add_library(lui::widgets-c ALIAS lui-widgets-c)
lui_widgets_core(lui-widgets-c)
lui_widgets_library(lui-widgets-c widgets-c)
# The toolkit stays inside, pugl too: only the C functions are exported
target_compile_definitions(lui-widgets-c PRIVATE LUI_WIDGETS_C_BUILDING LUI_WIDGETS_STATIC_DEFINE PUGL_API=)
set_target_properties(lui-widgets-c PROPERTIES
    C_VISIBILITY_PRESET hidden
    OBJC_VISIBILITY_PRESET hidden
    OBJCXX_VISIBILITY_PRESET hidden
)
target_link_libraries(lui-widgets-c PUBLIC lui-graphics-c)
if(APPLE OR WIN32)
    target_compile_definitions(lui-widgets-c PRIVATE LUI_WIDGETS_C_NATIVE=1)
else()
    target_compile_definitions(lui-widgets-c PRIVATE LUI_WIDGETS_C_NATIVE=0)
endif()
foreach(backend cairo opengl)
    string(TOUPPER ${backend} upper)
    if(TARGET lui-widgets-${backend})
        cmake_language(CALL lui_widgets_${backend} lui-widgets-c)
        target_compile_definitions(lui-widgets-c PRIVATE LUI_WIDGETS_C_${upper}=1)
    else()
        target_compile_definitions(lui-widgets-c PRIVATE LUI_WIDGETS_C_${upper}=0)
    endif()
endforeach()
