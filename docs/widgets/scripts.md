# User Interfaces in Lui

A Lui script builds a user interface with two modules, split the same way as the C++ libraries:

- `graphics` draws: colors, rectangles, text and shapes. It calls **lui-graphics-c**.
- `widgets` makes windows and the widgets in them, and runs the event loop. It calls **lui-widgets-c**.

Each library is a set of C functions that its module calls (see [](../reference/c-functions.md)). They meet in one place: a widget's paint function is given graphics from the `widgets` module, and draws on them with the `graphics` module.

This page builds a small program step by step: a window with a pad that counts its clicks, and a button that quits.

The finished program is in `examples/widgets-hello/main.lui` in the repository. It opens a window, so run it yourself:

```sh
build/lui examples/widgets-hello/main.lui
```

The modules find their libraries where libraries are installed. To run the program from a build folder that isn't installed, say where both libraries are: on macOS, `DYLD_LIBRARY_PATH=build/src/graphics:build/src/widgets`, and on Linux, `LD_LIBRARY_PATH=build/src/graphics:build/src/widgets`.

## Importing the Modules

```
import graphics
import widgets
```

A script that only draws, such as one that builds paths, can import `graphics` alone. `widgets` imports `graphics` itself, because a paint function's graphics are a `graphics.Graphics`.

## The Main Object

Every program with windows has one **main** object, which talks to the operating system:

```
var main = widgets.main()
```

`widgets.main()` draws with the platform's own graphics. `widgets.main_with ("opengl")` picks a backend by name instead, and gives `nil` if that backend isn't built (see [](backends.md)).

## A Widget That Draws

`widgets.widget()` makes a widget that does nothing yet. What it does is set with functions: a function for drawing, one for each kind of mouse event, and one for when its size changes. Each is a Lui function that the toolkit calls when the time comes, which is called a **handler**.

```
var clicks = 0
var pad = widgets.widget()

widgets.on_paint (pad, function (g: graphics.Graphics)
    var w = widgets.width (pad)
    var h = widgets.height (pad)
    graphics.set_color (g, graphics.rgb (32, 40, 48))
    graphics.fill_rect (g, 0, 0, w, h)
    graphics.set_color (g, graphics.rgb (255, 255, 255))
    graphics.set_font_size (g, 24)
    graphics.draw_text (g, "Clicked " .. clicks .. " times", 0, 0, w, h, graphics.center | graphics.middle)
end)
```

Step by step:

1. `widgets.on_paint (pad, ...)` gives `pad` the function that draws it. The toolkit calls it whenever the pad has to be drawn: when its window opens, when it's resized, and after `widgets.repaint (pad)`.
2. The function is given `g`, the **graphics** to draw with. Everything it draws goes through the `graphics` module's functions, each taking `g` first. `g` is only good while the function runs, so it isn't kept anywhere.
3. `graphics.rgb (32, 40, 48)` makes a color from its red, green and blue amounts, each from 0 to 255: this one is a dark blue-grey. `graphics.rgba` takes a fourth amount, the **alpha**, which says how opaque the color is: 0 is invisible, and 255 hides what's underneath.
4. Coordinates are in pixels from the widget's top left corner, so `0, 0, w, h` fills the whole pad.
5. `graphics.center | graphics.middle` puts the text in the middle of its box, both across and down.

The function refers to `clicks` and `pad`, which it **captures**: it uses those variables, not copies of their values. So it draws the count as it is each time it runs.

## Answering the Mouse

A widget only gets the mouse's events where it says it takes them. Without a say of its own, it takes them only where one of its children covers the point, so the pad has to say it takes them everywhere:

```
widgets.on_obstructed (pad, function (x: int, y: int): bool
    return true
end)
```

The toolkit calls this function to ask whether the pad takes the mouse at `x` and `y`, in the pad's own coordinates. A widget shaped like a circle could answer `true` only inside the circle, so clicks outside it go to what's underneath.

Then the pad can count presses:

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
widgets.set_visible (pad, true)
widgets.set_size (pad, 320, 200)
widgets.elevate (main, pad)
widgets.run (main)
```

1. Widgets start hidden. `widgets.show_all (pad)` shows the pad's children: here, the button. It doesn't show the pad itself.
2. `widgets.set_visible (pad, true)` shows the pad. A window is shown only if the widget in it is, so without this line the window stays hidden.
3. `widgets.set_size` sets the pad's size, which runs its `on_resized` function and places the button. It's the window's size too.
4. `widgets.elevate (main, pad)` puts the pad in a window of its own. That's what **elevating** a widget means.
5. `widgets.run (main)` runs the **event loop**: it waits for events, such as clicks, and calls the handlers they're for, until `widgets.quit` is called. Then `run` returns, and the program ends.

## Keeping Widgets Alive

The collector frees a widget once nothing in Lui refers to it, and the widget disappears from its window. So everything on screen has to stay reachable:

- A widget keeps its handlers, and the children added to it, until they're replaced or removed.
- `widgets.elevate` keeps the widget it shows, and so the whole tree inside it, for as long as the program runs.
- A widget that isn't shown or added anywhere has to be kept in a variable or a table, like any other value.

The toolkit itself only refers to a handler **weakly**: it calls the function while Lui keeps it, but doesn't keep it from being collected. That's what lets a widget and its handlers be freed together, even though the handlers refer to the widget.

## Drawing Shapes

A **path** is a shape made of lines and curves, which can be filled or drawn as an outline:

```
var triangle = graphics.path()
graphics.move_to (triangle, 10, 50)
graphics.line_to (triangle, 50, 10)
graphics.line_to (triangle, 90, 50)
graphics.close (triangle)
```

Inside a paint function, `graphics.fill_path (g, triangle)` fills it, and `graphics.stroke_path (g, triangle)` draws its outline, as wide as `graphics.set_line_width` says. `graphics.add_ellipse` adds an ellipse that fits in a box, and `graphics.clear` empties a path to start again. A path needs no window, so it can be made before any widget, once, and drawn many times.
