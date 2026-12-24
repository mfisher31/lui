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

Every widget is an object of a class that extends `widgets.Widget` (see [](../reference/classes.md)). `Widget` on its own draws nothing and ignores the mouse. A class that extends it says what its widgets do by overriding `Widget`'s methods: `paint` to draw, `pressed` and the others for the mouse, and `resized` for when its size changes. The toolkit calls these methods when the time comes, which makes them **handlers**.

Here is the start of the pad, a class with one field and one handler:

```
class Pad : widgets.Widget
    clicks: int = 0

    override function paint (g: graphics.Graphics)
        var w = self.width()
        var h = self.height()
        graphics.set_color (g, graphics.rgb (32, 40, 48))
        graphics.fill_rect (g, 0, 0, w, h)
        graphics.set_color (g, graphics.rgb (255, 255, 255))
        graphics.set_font_size (g, 24)
        graphics.draw_text (g, "Clicked " .. self.clicks .. " times", 0, 0, w, h, graphics.center | graphics.middle)
    end
end
```

Step by step:

1. `clicks` is a field: each pad has its own count, starting at 0.
2. `override function paint` replaces `Widget`'s `paint`, which draws nothing. The toolkit calls it whenever the pad has to be drawn: when its window opens, when it's resized, and after `self.repaint()`.
3. `paint` is given `g`, the **graphics** to draw with. Everything it draws goes through the `graphics` module's functions, each taking `g` first. `g` is only good while `paint` runs, so it isn't kept anywhere.
4. `self.width()` and `self.height()` are methods `Pad` gets from `Widget`. They give the pad's size in pixels.
5. `graphics.rgb (32, 40, 48)` makes a color from its red, green and blue amounts, each from 0 to 255: this one is a dark blue-grey. `graphics.rgba` takes a fourth amount, the **alpha**, which says how opaque the color is: 0 is invisible, and 255 hides what's underneath.
6. Coordinates are in pixels from the widget's top left corner, so `0, 0, w, h` fills the whole pad.
7. `graphics.center | graphics.middle` puts the text in the middle of its box, both across and down.

`Pad()` makes a pad, the same as any class. The toolkit's own widget behind it is made the first time it's needed, so making a `Pad` is cheap until it's shown or sized.

## Answering the Mouse

A widget only gets the mouse's events where it says it takes them. `Widget`'s own `obstructed` method takes them only where one of the widget's children covers the point, so the pad overrides it to take them everywhere:

```
    override function obstructed (x: int, y: int): bool
        return true
    end
```

The toolkit calls `obstructed` to ask whether the pad takes the mouse at `x` and `y`, in the pad's own coordinates. A widget shaped like a circle could answer `true` only inside the circle, so clicks outside it go to what's underneath. Its own version can still ask `super.obstructed (x, y)` for the toolkit's answer.

Then the pad can count presses:

```
    override function pressed (event: widgets.Event*)
        self.clicks += 1
        self.repaint()
    end
```

The toolkit calls `pressed` when a mouse button is pressed over the pad. `event` tells where: `event.x` and `event.y` are in the pad's own coordinates, and `event.clicks` is 2 for a double click. Changing `clicks` doesn't redraw anything by itself, so `self.repaint()` asks for the pad to be drawn again.

`released`, `drag`, `motion`, `enter` and `exit` take an event the same way, for the other mouse events.

## Children and Layout

A widget holds other widgets, its **children**, which are drawn inside it. The pad holds a button that quits.

The toolkit's built-in widgets are classes in the `widgets` module too. `widgets.TextButton` is a button showing some text, and it calls its `clicked` method when it's clicked. To make a button do something, extend it and override `clicked`:

```
class QuitButton : widgets.TextButton
    override function clicked()
        widgets.quit (main)
    end
end
```

`QuitButton ("Quit")` makes one: `QuitButton` has no `init` of its own, so it uses `TextButton`'s, which takes the text to show.

The pad makes its button in its `init`, keeps it in a field, and places it when its size changes:

```
class Pad : widgets.Widget
    clicks: int = 0
    quit: QuitButton

    function init()
        self.quit = QuitButton ("Quit")
        self.add (self.quit)
    end

    override function resized()
        self.quit.set_bounds (self.width() - 90, self.height() - 40, 80, 30)
    end

    # paint, obstructed and pressed as above
end
```

1. `quit` has no starting value, so `init` sets it first, before using `self` in any other way.
2. `self.add (self.quit)` makes the button a child of the pad.
3. A widget doesn't place its children by itself. `resized` runs each time the pad's size changes, and puts the button 10 pixels from the bottom right corner, whatever the size. `set_bounds` takes the left, top, width and height, in the parent's coordinates.

The other built-in widgets are `widgets.Slider`, `widgets.Dial` and `widgets.Entry`, a box to type text in. A slider and a dial hold a value, read with `value()` and changed with `set_value`, in a range set with `set_range`. They call their `value_changed` method when someone moves them, which a class extending them overrides.

## Showing the Window

```
var pad = Pad()
pad.show_all()
pad.set_visible (true)
pad.set_size (320, 200)
widgets.elevate (main, pad)
widgets.run (main)
```

1. Widgets start hidden. `pad.show_all()` shows the pad's children: here, the button. It doesn't show the pad itself.
2. `pad.set_visible (true)` shows the pad. A window is shown only if the widget in it is, so without this line the window stays hidden.
3. `pad.set_size` sets the pad's size, which calls its `resized` and places the button. It's the window's size too.
4. `widgets.elevate (main, pad)` puts the pad in a window of its own. That's what **elevating** a widget means.
5. `widgets.run (main)` runs the **event loop**: it waits for events, such as clicks, and calls the handlers they're for, until `widgets.quit` is called. Then `run` returns, and the program ends.

## Keeping Widgets Alive

The collector frees a widget once nothing in Lui refers to it, and the widget disappears from its window. So everything on screen has to stay reachable:

- A widget keeps the children added to it, until they're removed.
- `widgets.elevate` keeps the widget it shows, and so the whole tree inside it, for as long as the program runs.
- A widget that isn't shown or added anywhere has to be kept in a variable, a field or an array, like any other object.

The toolkit itself only refers to a widget's handlers **weakly**: it calls them while Lui keeps the widget, but doesn't keep the widget from being collected. That's what lets a widget be freed when nothing uses it, even though the toolkit holds handlers that call its methods.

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
