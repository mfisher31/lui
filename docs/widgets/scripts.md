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

Text can be measured too, which helps when something has to line up with it. `graphics.text_width (g, text)` gives how wide the text is in the current font, in pixels, counting any spaces at its end. `graphics.text_height (g)` gives how high a line of text is. Both depend on the font, so call `set_font_size` first. This draws a line under a word:

```
graphics.set_font_size (g, 24)
var wide = graphics.text_width (g, "Pads")
var high = graphics.text_height (g)
graphics.draw_text (g, "Pads", 10, 10, wide, high, graphics.left | graphics.top)
graphics.fill_rect (g, 10, 10 + high, wide, 2)
```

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

[Built-In Widgets](#built-in-widgets) below lists the others.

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

## Built-In Widgets

The `widgets` module comes with these widgets. Each is a class extending `Widget`, written in Lui, so it can be read in `modules/widgets.lui` and extended like any class. The demo in `examples/demo/main.lui` has a page for each, and runs the same way as the program on this page.

**`widgets.Button`** is something to click. It calls its `clicked` method when it's pressed and then released over the button. Releasing the mouse somewhere else doesn't count, so a press can be taken back by moving off before letting go. A button can also be **toggled** on and off, for things like a mute switch: `button.toggle (true)` turns it on, and its `toggled` field says whether it's on. Toggling only changes how it's drawn, so `clicked` decides what a click does to it.

**`widgets.TextButton`** is a button that shows a line of text, given when it's made, as in `widgets.TextButton ("Play")`, and changed with `set_text`.

**`widgets.Slider`** and **`widgets.Dial`** hold a number, which someone changes by dragging. A slider is moved along its length, and a dial is turned by dragging right to raise it or left to lower it. Both extend `widgets.Ranged`, which holds the number:

- `set_range (min, max)` sets the lowest and highest the value can be. It's 0 to 1 at first. A range whose minimum isn't below its maximum is ignored.
- `value()` gives the value, and `set_value` sets it. A value outside the range is kept inside it: past the maximum, it's the maximum.
- `value_changed()` is called when someone moves it, and a class extending it overrides it to answer.

Setting the value from code doesn't call `value_changed`. A program often sets a slider to show a value it already has, such as a gain it loaded from a file, and answering that as if someone had moved the slider would set the gain again for nothing. Here a slider prints its value as it's dragged:

```
class Gain : widgets.Slider
    override function value_changed()
        print ("gain " .. self.value())
    end
end

var gain = Gain()
gain.set_range (0, 2)
gain.set_value (1)      # prints nothing
gain.set_vertical (false)
gain.set_bar (false)
```

A slider is vertical, with its maximum at the top, and is drawn as a bar that fills up to its value. `set_vertical (false)` makes it horizontal, with its maximum on the right, and `set_bar (false)` draws a thumb on a track instead of a bar.

**`widgets.Entry`** is a box to type one line of text into. Clicking it gives it the **focus**, which means that typing goes to it, and shows its **caret**, the line that marks where typing goes in. The left and right arrow keys, Home and End move the caret, and so does clicking between two characters. Backspace removes the character before the caret, and Delete the one after it.

`entry.text` is the text, and `set_text` replaces it. To follow what's typed, override `text_changed`, which is called when someone changes the text, but not when `set_text` does:

```
class NameEntry : widgets.Entry
    override function text_changed()
        print ("Hello, " .. self.text)
    end
end

var name = NameEntry()
name.set_text ("Ada")      # prints nothing
```

`entry.caret` is where the caret is, as a position in the text: how many bytes come before it (see [](../reference/types.md#taking-strings-apart)). An entry only ever puts it where a character starts, or at the end, so typing never splits a character.

An entry doesn't use the Enter key, so a class can give it a meaning by overriding `key_down`, and leaving every other key to `super`:

```
    override function key_down (key: int, mods: int): bool
        if key == widgets.key_enter then
            print ("done")
            return true
        end
        return super.key_down (key, mods)
    end
```

`key_down` returns whether the widget used the key.

A class that extends a built-in widget can override any of its methods. A built-in widget draws itself in `paint`, and does what it does in the mouse's methods, such as `pressed`. A class that overrides one of those and still wants what the widget does calls `super`'s first:

```
class Shy : widgets.TextButton
    override function enter (event: widgets.Event*)
        super.enter (event)
        self.set_text ("Hi")
    end
end
```

## Styles

The built-in widgets don't choose their own colors. Each draws with a **style**, an object of the class `widgets.Style`, which holds the colors and does the drawing. That keeps the look of a program in one place: changing a style changes every widget that uses it.

A style's colors are fields, which can be changed like any field. Colors are numbers in the form `0xAARRGGBB`, as `graphics.rgb` and `graphics.rgba` make them:

| Field | What it colors |
| --- | --- |
| `foreground` | what's on or active, such as a toggled button's outline |
| `view_background` | behind everything in a window. The window's own widget's style decides it |
| `button_base`, `button_on` | a button, and a toggled one |
| `button_text_off`, `button_text_on` | a text button's text, and a toggled one's |
| `slider_base`, `slider_track`, `slider_thumb` | behind a bar, the track a thumb moves on, and the bar or thumb |
| `dial_base`, `dial_outline`, `dial_pointer` | a dial's circle, its edge, and the line that points at its value |
| `entry_base`, `entry_outline`, `entry_text`, `entry_caret` | an entry's background, its edge, its text, and its caret |

Three more fields are sizes, in pixels: `entry_font_size`, `entry_inset`, the space between an entry's sides and its text, and `entry_caret_width`.

### Which Style a Widget Uses

Every widget finds its style the same way:

1. Its own, if it's been given one with `set_style`.
2. Otherwise, its parent's style, found the same way, so a style given to a widget is used by every widget inside it.
3. At the top of the tree, the **global** style, set with `widgets.set_style`.

So a program sets its overall look once, and changes it for one part of a window, or one widget, where it needs to:

```
var warm = widgets.Style()
warm.foreground = graphics.rgb (255, 96, 64)
warm.slider_thumb = graphics.darker (warm.foreground, 0.5)
widgets.set_style (warm)

var dark = widgets.Style()
dark.button_base = graphics.rgb (24, 24, 24)
var panel = widgets.Widget()
panel.set_style (dark)       # panel, and every widget in it
panel.add (gain)
```

1. `widgets.Style()` makes a style with the default colors, and the next two lines change two of them. `graphics.darker` moves a color toward black, and `graphics.brighter` toward white: the larger the amount, the further.
2. `widgets.set_style (warm)` makes `warm` the global style. Widgets already on screen use it the next time they're drawn, so a program that changes it while a window is open calls `repaint()` on the window's widget.
3. `panel.set_style (dark)` gives `panel` its own style, which `gain`, inside it, uses too. `gain.set_style (nil)` would go back to its parent's style if it had one of its own, and `widget.find_style()` says which style a widget uses.

### Drawing Differently

A style draws each part of a widget in a method of its own, so a class that extends `widgets.Style` changes how a part looks by overriding its method:

| Method | Draws |
| --- | --- |
| `draw_button_shape (g, button, highlight, down)` | a button's background. `highlight` is true while the mouse is over it or pressing it, and `down` while it's pressing it |
| `draw_button_text (g, button, highlight, down)` | a text button's text, over its shape |
| `draw_slider (g, slider, position)` | a slider. `position` is how many pixels along it the value is: from the left, or from the top for a vertical slider |
| `draw_slider_track (g, slider, position)`, `draw_slider_thumb (g, slider, position)` | a slider that isn't a bar: `draw_slider` calls them |
| `draw_dial (g, dial)` | a dial |
| `draw_entry_background (g, entry)`, `draw_entry_outline (g, entry)` | what's behind an entry's text, and the edge drawn over it |
| `draw_entry_text (g, entry, x)`, `draw_entry_caret (g, entry, x)` | an entry's text, starting `x` pixels from its left side, and its caret at `x`, while it has the focus. The font is already set. `x` is negative when text too long for the entry is scrolled |

Here buttons are drawn as plain rectangles, and everything else as the default style draws it:

```
class Flat : widgets.Style
    override function draw_button_shape (g: graphics.Graphics, button: widgets.Button, highlight: bool, down: bool)
        graphics.set_color (g, if button.toggled then self.button_on else self.button_base)
        graphics.fill_rect (g, 0, 0, button.width(), button.height())
    end
end

widgets.set_style (Flat())
```

Each method draws in the widget's own coordinates, with (0, 0) at its top left corner, as `paint` does.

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

## Drawing Images

`graphics.load_image` reads a picture from a PNG or JPEG file. The file might not be there, or might not be a picture, so its result is a `graphics.Image?`: `nil` if it couldn't be loaded. Checking for `nil` comes first, as with any optional (see [](../reference/static-types.md#optional-types-and-nil)):

```
class Picture : widgets.Widget
    image: graphics.Image? = graphics.load_image ("logo.png")

    override function paint (g: graphics.Graphics)
        var image = self.image
        if image != nil then
            graphics.draw_image (g, image, 0, 0, self.width(), self.height(), graphics.no_grow)
        end
    end
end
```

1. The image is loaded once, when the `Picture` is made, and kept in a field. Loading reads and unpacks the whole file, which is too slow to do each time `paint` runs.
2. A path such as `"logo.png"` starts from the folder the program is run in.
3. `draw_image` draws it in a box: here, the whole widget.

The last argument says how the image is sized to its box. An image keeps its own shape and is made as big as fits, in the middle of the box, unless these say otherwise:

| Name | What it does |
| --- | --- |
| `graphics.no_grow` | never draws it bigger than its own size, so a small image stays sharp |
| `graphics.no_shrink` | never draws it smaller |
| `graphics.fill` | covers the whole box, even if part of the image is outside it |
| `graphics.stretch` | gives it the box's shape |
| `graphics.left`, `right`, `top`, `bottom` | puts it along that side of the box |

They combine with `|`, as in `graphics.no_grow | graphics.top`. `0` is none of them. With `fill` or `no_shrink`, the part outside the box is drawn too: `graphics.clip` keeps drawing inside a box.

`graphics.image_width (image)` and `graphics.image_height (image)` give an image's own size, in pixels.
