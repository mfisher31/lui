// SPDX-FileCopyrightText: 2019-2024 Michael Fisher
// SPDX-License-Identifier: ISC

#include <iostream>

#include <lui/widgets/main.hpp>
#include <lui/widgets/view.hpp>

#if LUI_DEMO_CAIRO
#    include <lui/widgets/cairo.hpp>
#    define LUI_DEMO_TITLE "LUI Cairo Demo"
#elif LUI_DEMO_OPENGL
#    include <lui/widgets/opengl.hpp>
#    define LUI_DEMO_TITLE "LUI OpenGL Demo"
#elif LUI_DEMO_CG
#    include <lui/widgets/core_graphics.hpp>
#    define LUI_DEMO_TITLE "LUI Core Graphics Demo"
#elif LUI_DEMO_D2D
#    include <lui/widgets/direct2d.hpp>
#    define LUI_DEMO_TITLE "LUI Direct2D Demo"
#elif LUI_DEMO_GDI
#    include <lui/widgets/gdi.hpp>
#    define LUI_DEMO_TITLE "LUI GDI Demo"
#endif

#include "demo.hpp"

namespace lui::widgets {
using namespace lui::graphics;
namespace demo {

template <class Wgt>
static int run (lui::widgets::Main& context) {
    try {
        auto content = std::make_unique<Wgt>();
        content->set_name (LUI_DEMO_TITLE);
        if (auto view = context.elevate (*content, lui::widgets::View::RESIZABLE, 0)) {
            view->set_position ((1920 / 2) - (view->bounds().width / 2),
                                (1080 / 2) - (view->bounds().height / 2));
        }

        while (true) {
            context.loop (1.0 / 60.0);
            if (! context.running())
                break;
        }
    } catch (const std::exception& e) {
        std::cerr << "[demo] fatal error in main loop" << std::endl
                  << "[demo] " << e.what() << std::endl;
        context.set_exit_code (-1);
    }

    std::clog << "[demo] exiting with code: " << context.exit_code() << std::endl;
    return context.exit_code();
}

} // namespace demo
} // namespace lui::widgets

#ifdef _WIN32
#    include <windows.h>
int WinMain (HINSTANCE hInstance,
             HINSTANCE hPrevInstance,
             LPSTR lpCmdLine,
             int nShowCmd) {
    (hInstance, hPrevInstance, lpCmdLine, nShowCmd);

    struct ClogBuf : public std::stringbuf {
        ~ClogBuf() { sync(); }
        int sync() {
            ::OutputDebugStringA (str().c_str());
            str (std::string()); // Clear the string buffer
            return 0;
        }
    } dbgbuf;

    auto clogbuf = std::clog.rdbuf (&dbgbuf);

#    if LUI_DEMO_CAIRO
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::Cairo>());
#    elif LUI_DEMO_VULKAN
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::Vulkan>());
#    elif LUI_DEMO_D2D
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::Direct2D>());
#    elif LUI_DEMO_GDI
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::GDI>());
#    else
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::OpenGL>());
#    endif

    auto ret = lui::widgets::demo::run<lui::widgets::demo::Content> (context);

    std::clog.rdbuf (clogbuf);
    return ret;
}
#else
int main (int argc, char** argv) {
#    if LUI_DEMO_CAIRO
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::Cairo>());
#    elif LUI_DEMO_CG
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::CoreGraphics>());
#    else
    lui::widgets::Main context (lui::widgets::Mode::PROGRAM, std::make_unique<lui::widgets::OpenGL>());
#    endif
    return lui::widgets::demo::run<lui::widgets::demo::Content> (context);
}
#endif
