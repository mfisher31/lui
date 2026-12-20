// SPDX-FileCopyrightText: 2022 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <atomic>

#define PUGL_DISABLE_DEPRECATED
#include <pugl/pugl.h>

#include <lui/widgets/button.hpp>
#include <lui/widgets/main.hpp>
#include <lui/widgets/slider.hpp>
#include <lui/widgets/view.hpp>

#include "detail/view.hpp"

namespace lui::widgets {
using namespace lui::graphics;
namespace detail {

static inline PuglWorldType world_type (Mode mode) {
    if (mode == Mode::PROGRAM)
        return PUGL_PROGRAM;
    else if (mode == Mode::MODULE)
        return PUGL_MODULE;
    return PUGL_MODULE;
}

static inline PuglWorldFlags world_flags() {
    return 0;
}

class Main {
public:
    Main (lui::widgets::Main& o, const Mode m, std::unique_ptr<lui::widgets::Backend> b);
    std::unique_ptr<lui::widgets::View> create_view (lui::widgets::Widget& widget, ViewFlags flags, uintptr_t parent);

    bool running() const noexcept {
        return first_loop_called
               && last_update_status == PUGL_SUCCESS
               && ! quit_flag;
    }

    bool loop (double timeout);

private:
    friend class lui::widgets::Main;
    friend class lui::widgets::View;
    friend class detail::View;

    lui::widgets::Main& owner;
    const Mode mode;
    PuglWorld* world { nullptr };
    std::unique_ptr<lui::widgets::Backend> backend;
    std::vector<lui::widgets::View*> views;
    std::unique_ptr<lui::widgets::Style> style;
    bool quit_flag { false };
    std::atomic<int> exit_code { 0 };

    bool first_loop_called { false };
    PuglStatus last_update_status = PUGL_UNKNOWN_ERROR;
};

} // namespace detail
} // namespace lui::widgets
