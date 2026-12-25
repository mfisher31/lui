// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <lui/widgets/widgets.h>

#include <cstring>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <lui/graphics/graphics.hpp>
#include <lui/widgets/main.hpp>
#include <lui/widgets/widget.hpp>

#define PUGL_DISABLE_DEPRECATED
#include <pugl/pugl.h>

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

// The key codes are pugl's, which the toolkit passes on as they are
constexpr bool same_key (int lui, int pugl) { return lui == pugl; }
static_assert (same_key (LUI_KEY_BACKSPACE, PUGL_KEY_BACKSPACE));
static_assert (same_key (LUI_KEY_TAB, PUGL_KEY_TAB));
static_assert (same_key (LUI_KEY_ENTER, PUGL_KEY_ENTER));
static_assert (same_key (LUI_KEY_ESCAPE, PUGL_KEY_ESCAPE));
static_assert (same_key (LUI_KEY_DELETE, PUGL_KEY_DELETE));
static_assert (same_key (LUI_KEY_PAGE_UP, PUGL_KEY_PAGE_UP));
static_assert (same_key (LUI_KEY_PAGE_DOWN, PUGL_KEY_PAGE_DOWN));
static_assert (same_key (LUI_KEY_END, PUGL_KEY_END));
static_assert (same_key (LUI_KEY_HOME, PUGL_KEY_HOME));
static_assert (same_key (LUI_KEY_LEFT, PUGL_KEY_LEFT));
static_assert (same_key (LUI_KEY_UP, PUGL_KEY_UP));
static_assert (same_key (LUI_KEY_RIGHT, PUGL_KEY_RIGHT));
static_assert (same_key (LUI_KEY_DOWN, PUGL_KEY_DOWN));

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
    Callback<LuiKey> on_key_down, on_key_up;
    Callback<LuiText> on_text;
    Callback<LuiFocus> on_focus;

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
    bool key_down (const KeyEvent& ev) override { return key (on_key_down, ev); }
    bool key_up (const KeyEvent& ev) override { return key (on_key_up, ev); }

    bool text_entry (const TextEvent& ev) override {
        return on_text && on_text.function (on_text.data, ev.body.c_str(), ev.mods.flags());
    }

    void focus_changed (bool focused) override {
        if (on_focus)
            on_focus.function (on_focus.data, focused);
    }

private:
    static void mouse (const Callback<LuiMouse>& callback, const Event& ev) {
        if (! callback)
            return;
        const LuiEvent event = event_of (ev);
        callback.function (callback.data, &event);
    }

    static bool key (const Callback<LuiKey>& callback, const KeyEvent& ev) {
        return callback && callback.function (callback.data, static_cast<uint32_t> (ev.key()), ev.mods().flags());
    }
};

template <class Function>
void set_callback (LuiWidget* widget, Callback<Function> ScriptWidget::* member, Function function, void* data) {
    // lui_widget_new makes every LuiWidget
    static_cast<ScriptWidget*> (widget_of (widget))->*member = { function, data };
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

void lui_widget_set_background (LuiWidget* widget, uint32_t argb) {
    Widget* const w = widget_of (widget);
    if (View* const view = w->find_view(); view != nullptr && &view->widget() == w)
        view->set_background (Color (argb));
}

void lui_widget_on_paint (LuiWidget* widget, LuiPaint paint, void* data) { set_callback (widget, &ScriptWidget::on_paint, paint, data); }
void lui_widget_on_resized (LuiWidget* widget, LuiNotify resized, void* data) { set_callback (widget, &ScriptWidget::on_resized, resized, data); }
void lui_widget_on_pressed (LuiWidget* widget, LuiMouse pressed, void* data) { set_callback (widget, &ScriptWidget::on_pressed, pressed, data); }
void lui_widget_on_released (LuiWidget* widget, LuiMouse released, void* data) { set_callback (widget, &ScriptWidget::on_released, released, data); }
void lui_widget_on_drag (LuiWidget* widget, LuiMouse drag, void* data) { set_callback (widget, &ScriptWidget::on_drag, drag, data); }
void lui_widget_on_motion (LuiWidget* widget, LuiMouse motion, void* data) { set_callback (widget, &ScriptWidget::on_motion, motion, data); }
void lui_widget_on_enter (LuiWidget* widget, LuiMouse enter, void* data) { set_callback (widget, &ScriptWidget::on_enter, enter, data); }
void lui_widget_on_exit (LuiWidget* widget, LuiMouse exit, void* data) { set_callback (widget, &ScriptWidget::on_exit, exit, data); }
void lui_widget_on_obstructed (LuiWidget* widget, LuiObstructed obstructed, void* data) { set_callback (widget, &ScriptWidget::on_obstructed, obstructed, data); }
void lui_widget_on_key_down (LuiWidget* widget, LuiKey key_down, void* data) { set_callback (widget, &ScriptWidget::on_key_down, key_down, data); }
void lui_widget_on_key_up (LuiWidget* widget, LuiKey key_up, void* data) { set_callback (widget, &ScriptWidget::on_key_up, key_up, data); }
void lui_widget_on_text (LuiWidget* widget, LuiText text, void* data) { set_callback (widget, &ScriptWidget::on_text, text, data); }
void lui_widget_on_focus (LuiWidget* widget, LuiFocus focus, void* data) { set_callback (widget, &ScriptWidget::on_focus, focus, data); }
void lui_widget_grab_focus (LuiWidget* widget) { widget_of (widget)->grab_focus(); }
void lui_widget_release_focus (LuiWidget* widget) { widget_of (widget)->release_focus(); }
bool lui_widget_focused (const LuiWidget* widget) { return widget_of (widget)->focused(); }
bool lui_widget_base_obstructed (LuiWidget* widget, int32_t x, int32_t y) { return widget_of (widget)->Widget::obstructed (x, y); }

} // extern "C"
