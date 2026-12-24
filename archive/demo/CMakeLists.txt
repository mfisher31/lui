# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# The widgets demo: one program for each backend that's built, showing
# buttons, dials, sliders, text entry, shapes and images.

add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/lv2_logo.png.h
    COMMAND ${CMAKE_COMMAND}
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/res/lv2_logo.png
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/lv2_logo.png.h
        -DNAME=lv2_logo_png
        -P ${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake
    DEPENDS res/lv2_logo.png ${PROJECT_SOURCE_DIR}/cmake/embed_binary.cmake
    COMMENT "Embedding lv2_logo.png"
    VERBATIM
)

# The pages of the demo, which every backend's program shows
add_library(lui-widgets-demo-pages STATIC
    demo.cpp
    dials.cpp
    entry.cpp
    images.cpp
    shapes.cpp
    sliders.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/lv2_logo.png.h
)
target_include_directories(lui-widgets-demo-pages
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE ${CMAKE_CURRENT_BINARY_DIR}
)
target_link_libraries(lui-widgets-demo-pages PUBLIC lui-widgets PRIVATE lui-warnings)

# lui_widgets_demo(<target> <definition> [<backend library>])
function(lui_widgets_demo target definition)
    add_executable(${target} WIN32 MACOSX_BUNDLE main.cpp)
    target_compile_definitions(${target} PRIVATE ${definition}=1)
    target_link_libraries(${target} PRIVATE lui-widgets-demo-pages lui-warnings ${ARGN})
    if(APPLE)
        set_target_properties(${target} PROPERTIES
            MACOSX_BUNDLE_BUNDLE_NAME ${target}
            MACOSX_BUNDLE_GUI_IDENTIFIER "net.kushview.lui.${target}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
            MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
            MACOSX_BUNDLE_COPYRIGHT "Copyright (c) Michael Fisher"
            MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in
        )
    endif()
endfunction()

if(APPLE)
    lui_widgets_demo(lui-widgets-demo-cg LUI_DEMO_CG)
endif()
if(WIN32)
    lui_widgets_demo(lui-widgets-demo-d2d LUI_DEMO_D2D)
    lui_widgets_demo(lui-widgets-demo-gdi LUI_DEMO_GDI)
endif()
if(TARGET lui-widgets-cairo)
    lui_widgets_demo(lui-widgets-demo-cairo LUI_DEMO_CAIRO lui-widgets-cairo)
endif()
if(TARGET lui-widgets-opengl)
    lui_widgets_demo(lui-widgets-demo-opengl LUI_DEMO_OPENGL lui-widgets-opengl)
endif()
