# Widgets and Events

A widget is a rectangle that draws itself and answers to the mouse and keyboard. This page covers how widgets fit together, how they learn about input, and the widgets the toolkit comes with.

## The Widget Tree

A widget can hold other widgets, its children. `add` makes one widget the child of another, and `remove` takes it away again. A window's content is a widget, its children are the parts of the window, and their children are parts of those parts: a tree.

The tree decides two things:

- **Where a widget is.** A child's position, set with `set_bounds`, is measured from its parent's top-left corner. Moving a parent moves its children with it.
- **What's on top.** A parent is drawn first and its children over it, in the order they were added.

A parent doesn't own its children. Usually they're members of the parent, so they live exactly as long as it does. Here a `Sketch` holds a line of text to type a name into, and a `Pad` to draw on, which [Mouse Events](#mouse-events) below writes:

```cpp
class Sketch : public Widget {
public:
    Sketch() {
        add (name);
        add (pad);
        show_all();
    }

private:
    Entry name;
    Pad pad;
};
```

A widget that's destroyed removes itself from its parent first, so the tree never points to a widget that's gone.

## Showing and Hiding

A new widget is hidden. `set_visible (true)` shows one widget, and `show_all()` shows all of a widget's children. A hidden widget isn't drawn and gets no events, and neither do its children.

## Layout

`resized()` is called whenever a widget's size changes. It's where a widget sets its children's bounds, so they follow the size of the window:

```cpp
void resized() override {
    auto area = frame().reduced (8);
    name.set_bounds (area.slice_top (30));
    pad.set_bounds (area);
}
```

[Drawing](drawing.md) explains `frame()`, `reduced` and `slice_bottom`.

## Drawing Again

The toolkit calls `paint` when a widget needs drawing: when its window first appears, when it's resized, and when something on top of it moves away. When a widget's own state changes, such as a value it shows, it calls `repaint()` to be drawn again.

## Mouse Events

The toolkit tells a widget about the mouse by calling functions the widget can override. Each gets an `Event`, whose `pos` is where the mouse is, measured from the widget's top-left corner:

| Function | Called when |
| --- | --- |
| `pressed (const Event&)` | a mouse button goes down over the widget |
| `released (const Event&)` | the button comes back up |
| `drag (const Event&)` | the mouse moves while a button is down |
| `motion (const Event&)` | the mouse moves with no button down |
| `enter (const Event&)` | the mouse moves onto the widget |
| `exit (const Event&)` | the mouse moves off it |

A widget only gets mouse events where it says it wants them. `obstructed (x, y)` is asked with a position in the widget, and returns `true` where the widget takes events. `Widget`'s own version returns `true` only where one of its visible children takes them, which lets events through to the children of a widget that only arranges them. A widget that handles the mouse itself overrides it:

```cpp
class Pad : public Widget {
protected:
    bool obstructed (int, int) override { return true; }

    void pressed (const Event& ev) override {
        hit = ev.pos;
        repaint();
    }

    void paint (Graphics& g) override {
        g.set_color (Color (0xff404040));
        g.fill_rect (frame());
        Path dot;
        dot.add_ellipse (hit.x - 5.f, hit.y - 5.f, 10.f, 10.f);
        g.set_color (Color (0xffffffff));
        g.fill_path (dot);
    }

private:
    Point<float> hit;
};
```

`Event` also has `clicks`, the number of clicks in a row (2 for a double click), `down_pos`, where the button went down, and `mods`, which says whether keys like Shift were held.

## Keyboard Events

The keyboard goes to one widget at a time, the one that has **focus**. A widget takes focus with `grab_focus()`, usually when it's clicked, and gives it up with `release_focus()`. `focus_changed (bool focused)` is called when it gets or loses it. When the window itself loses the keyboard, because someone switched to another window, the widget loses focus too, and gets it back when they return.

`key_down (const KeyEvent&)` and `key_up (const KeyEvent&)` are called for each key pressed and released, and `text_entry (const TextEvent&)` for each character typed, with the keyboard layout already applied. Each returns `true` when it used the event and `false` when it didn't.

## Built-In Widgets

**`Embed`** is a widget that holds a native view, one made by the operating system's own toolkit or by another library, so it can sit among other widgets.

Buttons, sliders, dials, text entries and the styles that draw them are written in Lui, in the `widgets` module, on top of the same `Widget` (see [](scripts.md)). A C++ program draws its own, as the quit button in [A First Window](first-window.md) does.
