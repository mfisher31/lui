# A First Window

This page builds a small program, one step at a time: a window that says "Hello, Lui", with a button that quits. It runs on macOS as written; [Backends](backends.md) says what to change for other systems.

## The Whole Program

```cpp
#include <lui/widgets/button.hpp>
#include <lui/widgets/core_graphics.hpp>
#include <lui/widgets/main.hpp>
#include <lui/widgets/widget.hpp>

#include <memory>

using namespace lui::graphics;
using namespace lui::widgets;

class Hello : public Widget {
public:
    Hello() {
        add (quit_button);
        quit_button.set_text ("Quit");
        quit_button.on_clicked = [this]() {
            if (auto view = find_view())
                view->main().quit();
        };
        show_all();
        set_size (320, 200);
    }

protected:
    void resized() override {
        quit_button.set_bounds (width() - 90, height() - 40, 80, 30);
    }

    void paint (Graphics& g) override {
        g.set_color (Color (0xff202830));
        g.fill_rect (frame());

        g.set_color (Color (0xffffffff));
        g.set_font (24.0);
        g.draw_text ("Hello, Lui", frame().as<float>(), Justify::CENTERED);
    }

private:
    TextButton quit_button;
};

int main() {
    Main main (Mode::PROGRAM, std::make_unique<CoreGraphics>());

    Hello hello;
    main.elevate (hello, View::RESIZABLE, 0);

    do {
        main.loop (-1.0);
    } while (main.running());

    return main.exit_code();
}
```

Build it with CMake, linking `lui::widgets`, or with pkg-config:

```sh
c++ -std=c++20 hello.cpp -o hello $(pkg-config --cflags --libs lui-widgets)
```

The rest of this page goes through it in order.

## A Widget of Your Own

Everything on screen is a widget, and a program makes its own kinds of widget by deriving from `Widget`. `Hello` is the content of the whole window.

A widget is a rectangle. `set_size (320, 200)` makes this one 320 pixels wide and 200 tall. When the window opens, it's this size.

## Children

`quit_button` is a `TextButton`, a widget that shows a line of text and can be clicked. `add (quit_button)` makes it a child of `Hello`: it's drawn on top of `Hello`, inside its rectangle, and gets the mouse events that land on it.

A parent doesn't own its children. `quit_button` is a member of `Hello`, so it's created and destroyed along with it. A widget removes itself from its parent when it's destroyed.

New widgets are hidden. `show_all()` makes `Hello`'s children visible. Without it, the button would never appear.

## Answering a Click

`on_clicked` is a function the button calls when it's clicked. Here it finds the view `Hello` is shown in, gets that view's `Main`, and asks it to quit. `find_view()` gives back a null pointer when the widget isn't shown anywhere, so the code checks it first.

## Layout

`resized()` is called whenever the widget's size changes, including the first time it's given one. It's where a widget places its children. A child's position is measured from its parent's top-left corner, so `set_bounds (width() - 90, height() - 40, 80, 30)` keeps the button 10 pixels from the bottom-right corner, however big the window gets.

## Drawing

`paint` is called whenever the widget needs drawing. It's given a `Graphics`, which draws inside the widget's rectangle. `frame()` is that rectangle with its top-left corner at (0, 0), which is where drawing starts.

The code fills the frame with a dark color, then draws the text centered in it. `Color (0xff202830)` gives the color as one hexadecimal number: two digits each for alpha (how opaque it is), red, green and blue. `ff` alpha is fully opaque. [Drawing](drawing.md) covers the rest of what `Graphics` can draw.

A widget doesn't draw its children: after `Hello`'s `paint`, the toolkit draws the button by calling the button's own `paint`.

## Showing the Window

`Main` connects the program to the operating system. It's created first, and has to outlive every widget it shows. It takes two arguments:

- `Mode::PROGRAM`, because this is a program of its own. A plugin, which runs inside another program, uses `Mode::MODULE`.
- The backend to draw with. `CoreGraphics` is macOS's own graphics library.

`main.elevate (hello, View::RESIZABLE, 0)` shows `hello` in a new window that can be resized. The last argument is the native window to put it inside, and 0 means none: it gets a window of its own.

## The Event Loop

Each call to `main.loop` waits for events from the operating system, such as a mouse click or a window being resized, and passes them to the widgets they're for. The argument is how long to wait, in seconds. -1 waits until an event comes, so the program uses no processor time while nothing happens.

`running()` is false until the first call to `loop`, so the loop calls `loop` before it checks. After `quit()`, `running()` turns false and the loop ends. `exit_code()` is 0 unless the program set another with `set_exit_code`.
