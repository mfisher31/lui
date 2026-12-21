# User Interfaces in Lui

A Lui script builds a user interface with the `widgets` module. It uses the same toolkit as C++, through **lui-widgets-c**, a library of C functions that the module calls (see [](../reference/c-functions.md)). This page builds a small program step by step: a window with a pad that counts its clicks, and a button that quits.

The finished program is in `examples/widgets-hello/main.lui` in the repository. It opens a window, so run it yourself:

```sh
build/lui examples/widgets-hello/main.lui
```

The module finds lui-widgets-c where libraries are installed. To run it from a build folder that isn't installed, say where the library is: on macOS, `DYLD_LIBRARY_PATH=build/src/widgets`, and on Linux, `LD_LIBRARY_PATH=build/src/widgets`.

## The Main Object

Every program with windows has one **main** object, which talks to the operating system:

```
import widgets

var main = widgets.main()
```

`widgets.main()` draws with the platform's own graphics. `widgets.main_with ("opengl")` picks a backend by name instead, and gives `nil` if that backend isn't built (see [](backends.md)).

## A Widget That Draws

`widgets.widget()` makes a widget that does nothing yet. What it does is set with functions: a function for drawing, one for each kind of mouse event, and one for when its size changes. Each is a Lui function that the toolkit calls when the time comes, which is called a **handler**.

```
var clicks = 0
var pad = widgets.widget()

widgets.on_paint (pad, function (g: widgets.Graphics)
    var w = widgets.width (pad)
    var h = widgets.height (pad)
    widgets.set_color (g, 0xff202830)
    widgets.fill_rect (g, 0, 0, w, h)
    widgets.set_color (g, 0xffffffff)
    widgets.set_font_size (g, 24)
    widgets.draw_text (g, "Clicked " .. clicks .. " times", 0, 0, w, h, widgets.center | widgets.middle)
end)
```

Step by step:

1. `widgets.on_paint (pad, ...)` gives `pad` the function that draws it. The toolkit calls it whenever the pad has to be drawn: when its window opens, when it's resized, and after `widgets.repaint (pad)`.
2. The function is given `g`, the **graphics** to draw with. It's only good while the function runs, so it isn't kept anywhere.
3. A color is written as `0xAARRGGBB`: `ff` for fully opaque, then the red, green and blue amounts. `0xff202830` is a dark blue-grey.
4. Coordinates are in pixels from the widget's top left corner, so `0, 0, w, h` fills the whole pad.
5. `widgets.center | widgets.middle` puts the text in the middle of its box, both across and down.

The function refers to `clicks` and `pad`, which it **captures**: it uses those variables, not copies of their values. So it draws the count as it is each time it runs.

## Answering the Mouse

```
widgets.on_pressed (pad, function (event: widgets.Event*)
    clicks += 1
    widgets.repaint (pad)
end)
```

The toolkit calls this when a mouse button is pressed over the pad. `event` tells where: `event.x` and `event.y` are in the pad's own coordinates, and `event.clicks` is 2 for a double click. Changing `clicks` doesn't redraw anything by itself, so `widgets.repaint (pad)` asks for the pad to be drawn again.

`on_released`, `on_drag`, `on_motion`, `on_enter` and `on_exit` take the same kind of function, for the other mouse events.

## Children and Layout

A widget holds other widgets, its **children**, which are drawn inside it:

```
var quit = widgets.text_button ("Quit")
widgets.on_clicked (quit, function()
    widgets.quit (main)
end)
widgets.add (pad, quit)

widgets.on_resized (pad, function()
    widgets.set_bounds (quit, widgets.width (pad) - 90, widgets.height (pad) - 40, 80, 30)
end)
```

1. `widgets.text_button ("Quit")` makes a built-in button. `widgets.on_clicked` gives it the function to run when it's clicked, which here stops the program.
2. `widgets.add (pad, quit)` makes the button a child of the pad.
3. A widget doesn't place its children by itself. The function given to `on_resized` runs each time the pad's size changes, and puts the button 10 pixels from the bottom right corner, whatever the size.

`widgets.slider()`, `widgets.dial()` and `widgets.entry()` make the other built-in widgets. A slider and a dial hold a value, read with `widgets.value` and changed with `widgets.set_value`, in a range set with `widgets.set_range`. `widgets.on_value_changed` sets the function to run when someone moves one.

## Showing the Window

```
widgets.show_all (pad)
widgets.set_size (pad, 320, 200)
widgets.elevate (main, pad)
widgets.run (main)
```

1. Widgets start hidden. `widgets.show_all (pad)` shows the pad's children: here, the button.
2. `widgets.set_size` sets the pad's size, which runs its `on_resized` function and places the button.
3. `widgets.elevate (main, pad)` shows the pad in a window of its own. That's what **elevating** a widget means.
4. `widgets.run (main)` runs the **event loop**: it waits for events, such as clicks, and calls the handlers they're for, until `widgets.quit` is called. Then `run` returns, and the program ends.

## Keeping Widgets Alive

The collector frees a widget once nothing in Lui refers to it, and the widget disappears from its window. So everything on screen has to stay reachable:

- A widget keeps its handlers, and the children added to it, until they're replaced or removed.
- `widgets.elevate` keeps the widget it shows, and so the whole tree inside it, for as long as the program runs.
- A widget that isn't shown or added anywhere has to be kept in a variable or a table, like any other value.

The toolkit itself only refers to a handler **weakly**: it calls the function while Lui keeps it, but doesn't keep it from being collected. That's what lets a widget and its handlers be freed together, even though the handlers refer to the widget.

## Drawing Shapes

A **path** is a shape made of lines and curves, which can be filled or drawn as an outline:

```
var triangle = widgets.path()
widgets.move_to (triangle, 10, 50)
widgets.line_to (triangle, 50, 10)
widgets.line_to (triangle, 90, 50)
widgets.close (triangle)
```

Inside a paint function, `widgets.fill_path (g, triangle)` fills it, and `widgets.stroke_path (g, triangle)` draws its outline, as wide as `widgets.set_line_width` says. `widgets.add_ellipse` adds an ellipse that fits in a box, and `widgets.clear` empties a path to start again. A path can be made once and drawn many times.
