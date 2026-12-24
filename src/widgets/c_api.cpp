// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <lui/widgets/widgets.h>

#include <cstring>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <lui/graphics/graphics.hpp>
#include <lui/widgets/button.hpp>
#include <lui/widgets/dial.hpp>
#include <lui/widgets/entry.hpp>
#include <lui/widgets/main.hpp>
#include <lui/widgets/ranged.hpp>
#include <lui/widgets/slider.hpp>
#include <lui/widgets/widget.hpp>

#if defined(__APPLE__)
#    include <lui/widgets/core_graphics.hpp>
#elif defined(_WIN32)
#    include <lui/widgets/direct2d.hpp>
#    include <lui/widgets/gdi.hpp>
#endif
#if LUI_WIDGETS_C_CAIRO
#    include <lui/widgets/cairo.hpp>
#endif
#if LUI_WIDGETS_C_OPENGL
#    include <lui/widgets/opengl.hpp>
#endif

using namespace lui::graphics;
using namespace lui::widgets;

// A main object, and the widgets shown in its windows. Each window belongs
// to its widget, and needs the main object while it's open, so the main
// object is only deleted once it's been freed and every one of them has
// been too.
struct LuiMain {
    std::unique_ptr<Main> main;
    std::unordered_set<Widget*> shown;
    bool freed { false };
};

namespace {

// The main object each shown widget's window belongs to
std::unordered_map<Widget*, LuiMain*> shown_in;

Widget* widget_of (LuiWidget* widget) { return reinterpret_cast<Widget*> (widget); }
const Widget* widget_of (const LuiWidget* widget) { return reinterpret_cast<const Widget*> (widget); }
LuiWidget* handle_of (Widget* widget) { return reinterpret_cast<LuiWidget*> (widget); }

std::unique_ptr<Backend> backend_named (std::string_view name) {
#if defined(__APPLE__)
    if (name == "default" || name == "core_graphics")
        return std::make_unique<CoreGraphics>();
#elif defined(_WIN32)
    if (name == "default" || name == "direct2d")
        return std::make_unique<Direct2D>();
    if (name == "gdi")
        return std::make_unique<GDI>();
#endif
#if LUI_WIDGETS_C_CAIRO
    if (name == "cairo" || (name == "default" && ! LUI_WIDGETS_C_NATIVE))
        return std::make_unique<Cairo>();
#endif
#if LUI_WIDGETS_C_OPENGL
    if (name == "opengl" || (name == "default" && ! LUI_WIDGETS_C_NATIVE && ! LUI_WIDGETS_C_CAIRO))
        return std::make_unique<OpenGL>();
#endif
    return nullptr;
}

// A callback C code set: a function and its user data
template <class Function>
struct Callback {
    Function function { nullptr };
    void* data { nullptr };

    explicit operator bool() const noexcept { return function != nullptr; }
};

LuiEvent event_of (const Event& ev) {
    return { ev.pos.x, ev.pos.y, ev.clicks, ev.mods.flags() };
}

// A widget that does what its callbacks say
class ScriptWidget final : public Widget {
public:
    Callback<LuiPaint> on_paint;
    Callback<LuiNotify> on_resized;
    Callback<LuiMouse> on_pressed, on_released, on_drag, on_motion, on_enter, on_exit;

    Callback<LuiObstructed> on_obstructed;

    // Asks the script, if it's said, and the toolkit's default if it hasn't
    bool obstructed (int x, int y) override {
        if (on_obstructed)
            return on_obstructed.function (on_obstructed.data, x, y);
        return Widget::obstructed (x, y);
    }

protected:
    void paint (Graphics& g) override {
        if (on_paint)
            on_paint.function (on_paint.data, reinterpret_cast<LuiGraphics*> (&g));
    }
    void resized() override {
        if (on_resized)
            on_resized.function (on_resized.data);
    }
    void pressed (const Event& ev) override { mouse (on_pressed, ev); }
    void released (const Event& ev) override { mouse (on_released, ev); }
    void drag (const Event& ev) override { mouse (on_drag, ev); }
    void motion (const Event& ev) override { mouse (on_motion, ev); }
    void enter (const Event& ev) override { mouse (on_enter, ev); }
    void exit (const Event& ev) override { mouse (on_exit, ev); }

private:
    static void mouse (const Callback<LuiMouse>& callback, const Event& ev) {
        if (! callback)
            return;
        const LuiEvent event = event_of (ev);
        callback.function (callback.data, &event);
    }
};

ScriptWidget* script_widget (LuiWidget* widget) { return dynamic_cast<ScriptWidget*> (widget_of (widget)); }

template <class Function>
void set_callback (LuiWidget* widget, Callback<Function> ScriptWidget::* member, Function function, void* data) {
    if (auto* script = script_widget (widget))
        script->*member = { function, data };
}

// Deletes a main object that's been freed once nothing's shown in it
void release (LuiMain* main) {
    if (main->freed && main->shown.empty())
        delete main;
}

} // namespace

extern "C" {

LuiMain* lui_main_new (const char* backend) {
    auto chosen = backend_named (backend != nullptr ? backend : "default");
    if (chosen == nullptr)
        return nullptr;
    auto* main = new LuiMain();
    main->main = std::make_unique<Main> (Mode::PROGRAM, std::move (chosen));
    return main;
}

void lui_main_free (LuiMain* main) {
    if (main == nullptr)
        return;
    main->freed = true;
    release (main);
}

void lui_main_loop (LuiMain* main, double timeout) { main->main->loop (timeout); }
bool lui_main_running (const LuiMain* main) { return main->main->running(); }
void lui_main_quit (LuiMain* main) { main->main->quit(); }

bool lui_main_elevate (LuiMain* main, LuiWidget* widget) {
    Widget* const w = widget_of (widget);
    if (shown_in.contains (w))
        return false;
    if (main->main->elevate (*w, View::RESIZABLE, 0) == nullptr)
        return false;
    main->shown.insert (w);
    shown_in[w] = main;
    return true;
}

LuiWidget* lui_widget_new (void) { return handle_of (new ScriptWidget()); }

void lui_widget_free (LuiWidget* widget) {
    if (widget == nullptr)
        return;
    Widget* const w = widget_of (widget);
    LuiMain* main   = nullptr;
    if (const auto it = shown_in.find (w); it != shown_in.end()) {
        main = it->second;
        shown_in.erase (it);
        main->shown.erase (w);
    }
    delete w; // closes its window, while the main object is still there
    if (main != nullptr)
        release (main);
}

void lui_widget_add (LuiWidget* parent, LuiWidget* child) { widget_of (parent)->add (*widget_of (child)); }
void lui_widget_remove (LuiWidget* parent, LuiWidget* child) { widget_of (parent)->remove (widget_of (child)); }
void lui_widget_set_bounds (LuiWidget* widget, int32_t x, int32_t y, int32_t width, int32_t height) { widget_of (widget)->set_bounds (x, y, width, height); }
void lui_widget_set_size (LuiWidget* widget, int32_t width, int32_t height) { widget_of (widget)->set_size (width, height); }
int32_t lui_widget_x (const LuiWidget* widget) { return widget_of (widget)->x(); }
int32_t lui_widget_y (const LuiWidget* widget) { return widget_of (widget)->y(); }
int32_t lui_widget_width (const LuiWidget* widget) { return widget_of (widget)->width(); }
int32_t lui_widget_height (const LuiWidget* widget) { return widget_of (widget)->height(); }
void lui_widget_set_visible (LuiWidget* widget, bool visible) { widget_of (widget)->set_visible (visible); }
bool lui_widget_visible (const LuiWidget* widget) { return widget_of (widget)->visible(); }
void lui_widget_show_all (LuiWidget* widget) { widget_of (widget)->show_all(); }
void lui_widget_repaint (LuiWidget* widget) { widget_of (widget)->repaint(); }

void lui_widget_on_paint (LuiWidget* widget, LuiPaint paint, void* data) { set_callback (widget, &ScriptWidget::on_paint, paint, data); }
void lui_widget_on_resized (LuiWidget* widget, LuiNotify resized, void* data) { set_callback (widget, &ScriptWidget::on_resized, resized, data); }
void lui_widget_on_pressed (LuiWidget* widget, LuiMouse pressed, void* data) { set_callback (widget, &ScriptWidget::on_pressed, pressed, data); }
void lui_widget_on_released (LuiWidget* widget, LuiMouse released, void* data) { set_callback (widget, &ScriptWidget::on_released, released, data); }
void lui_widget_on_drag (LuiWidget* widget, LuiMouse drag, void* data) { set_callback (widget, &ScriptWidget::on_drag, drag, data); }
void lui_widget_on_motion (LuiWidget* widget, LuiMouse motion, void* data) { set_callback (widget, &ScriptWidget::on_motion, motion, data); }
void lui_widget_on_enter (LuiWidget* widget, LuiMouse enter, void* data) { set_callback (widget, &ScriptWidget::on_enter, enter, data); }
void lui_widget_on_exit (LuiWidget* widget, LuiMouse exit, void* data) { set_callback (widget, &ScriptWidget::on_exit, exit, data); }
void lui_widget_on_obstructed (LuiWidget* widget, LuiObstructed obstructed, void* data) { set_callback (widget, &ScriptWidget::on_obstructed, obstructed, data); }
bool lui_widget_base_obstructed (LuiWidget* widget, int32_t x, int32_t y) { return widget_of (widget)->Widget::obstructed (x, y); }

LuiWidget* lui_text_button_new (const char* text) { return handle_of (new TextButton (text != nullptr ? text : "")); }

void lui_button_set_text (LuiWidget* button, const char* text) {
    if (auto* b = dynamic_cast<TextButton*> (widget_of (button)))
        b->set_text (text != nullptr ? text : "");
}

void lui_button_on_clicked (LuiWidget* button, LuiNotify clicked, void* data) {
    if (auto* b = dynamic_cast<Button*> (widget_of (button))) {
        if (clicked == nullptr)
            b->on_clicked = nullptr;
        else
            b->on_clicked = [clicked, data]() { clicked (data); };
    }
}

LuiWidget* lui_slider_new (void) { return handle_of (new Slider()); }
LuiWidget* lui_dial_new (void) { return handle_of (new Dial()); }

void lui_ranged_set_range (LuiWidget* ranged, double min, double max) {
    if (auto* r = dynamic_cast<Ranged*> (widget_of (ranged)))
        r->set_range (min, max);
}

double lui_ranged_value (const LuiWidget* ranged) {
    const auto* r = dynamic_cast<const Ranged*> (widget_of (ranged));
    return r != nullptr ? r->value() : 0.0;
}

void lui_ranged_set_value (LuiWidget* ranged, double value) {
    if (auto* r = dynamic_cast<Ranged*> (widget_of (ranged)))
        r->set_value (value, Notify::NONE);
}

void lui_ranged_on_value_changed (LuiWidget* ranged, LuiNotify changed, void* data) {
    if (auto* r = dynamic_cast<Ranged*> (widget_of (ranged))) {
        if (changed == nullptr)
            r->on_value_changed = nullptr;
        else
            r->on_value_changed = [changed, data]() { changed (data); };
    }
}

LuiWidget* lui_entry_new (void) { return handle_of (new Entry()); }

} // extern "C"
