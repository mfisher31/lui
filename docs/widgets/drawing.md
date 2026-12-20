# Drawing

A widget draws itself in its `paint` function, with the `Graphics` it's given. This page covers what `Graphics` draws and the types it draws with. They all come from lui-graphics, in the namespace `lui::graphics`.

## Coordinates

Positions are measured in pixels from the top-left corner: x grows to the right, and y grows down. In `paint`, (0, 0) is the top-left corner of the widget being drawn, wherever the widget is in its window.

A `Point` is a position, with members `x` and `y`. A `Rectangle` is a position and a size, with members `x`, `y`, `width` and `height`. Both are templates over their number type, such as `Point<float>` and `Rectangle<int>`. `Bounds` is another name for `Rectangle<int>`, the type widgets use for their own position and size. `as<T>()` converts between number types:

```cpp
Rectangle<int> r { 10, 20, 100, 50 };
Rectangle<float> rf = r.as<float>();
```

Inside `paint`, `frame()` is the widget's rectangle with its corner at (0, 0): the whole area it can draw in.

## Splitting Rectangles

Laying out and drawing are mostly a matter of cutting a rectangle into pieces. Rectangle has functions for that:

- `reduced (n)` gives a copy that's `n` pixels smaller on every side, for padding.
- `slice_top (n)`, `slice_bottom (n)`, `slice_left (n)` and `slice_right (n)` cut `n` pixels off one side. They give back the piece that was cut off, and shrink the rectangle they're called on to what's left.

So this splits a widget into a 30-pixel strip at the bottom and the area above it:

```cpp
auto area = frame();                 // the whole widget
auto footer = area.slice_bottom (30); // the bottom 30 pixels
// area is now everything above the footer
```

## Colors

`Color` holds red, green, blue and alpha. Alpha is how opaque a color is: 0 is invisible, and 255 hides what's under it completely. A color can be made from four numbers from 0 to 255, three (with alpha 255), or one hexadecimal number written as `0xAARRGGBB`:

```cpp
Color red (255, 0, 0);
Color half_blue (0, 0, 255, 128);
Color gray (0xff808080);
```

`brighter()`, `darker()` and `with_alpha (a)` give changed copies of a color.

## Filling and Outlining

`set_color` chooses the color for what's drawn next. Functions starting with `fill_` paint a shape's inside, and functions starting with `draw_` paint its outline:

```cpp
void paint (Graphics& g) override {
    g.set_color (Color (0xff303030));
    g.fill_rect (frame());

    g.set_color (Color (0xffe0e0e0));
    g.draw_rounded_rect (frame().reduced (4), 6.f);
}
```

`fill_rounded_rect` and `draw_rounded_rect` take one more argument, the size of the corners' curve.

## Paths

A `Path` is any shape made of lines and curves. It's built one step at a time: `move_to` starts a line at a point, `line_to` draws a straight line to the next point, `quad_to` and `cubic_to` draw curves, and `close_path` joins the end back to the start. `add_ellipse` adds a whole circle or oval.

This draws a triangle:

```cpp
Path triangle;
triangle.move_to (50.f, 10.f);
triangle.line_to (90.f, 80.f);
triangle.line_to (10.f, 80.f);
triangle.close_path();

g.set_color (Color (0xff00c0ff));
g.fill_path (triangle);
```

`fill_path` paints the inside, and `stroke_path` paints the outline. The outline's thickness is set on the drawing context, which `Graphics` passes drawing on to: `g.context().set_line_width (3.0)`.

## Text

`draw_text` draws a line of text in a rectangle, placed by a `Justify`, which says where in the rectangle the text goes. `Justify::CENTERED` centers it, and others such as `Justify::MID_LEFT` and `Justify::TOP_RIGHT` put it along an edge or in a corner:

```cpp
g.set_font (16.0);
g.set_color (Color (0xffffffff));
g.draw_text ("Volume", frame().as<float>(), Justify::MID_LEFT);
```

`set_font` takes a height in pixels, or a `Font`, which also has a style: `Font (16.f, Font::BOLD)`.

## Images

`Image::load` reads a PNG or JPEG image, from a file or from bytes in memory. `draw_image` draws it in a rectangle, sized and placed by a `Fitment`:

```cpp
Image logo = Image::load ("logo.png");
g.draw_image (logo, frame().as<double>(), Fitment::CENTERED | Fitment::NO_GROW);
```

`Fitment::CENTERED` scales the image to fit inside the rectangle, keeping its shape, and centers it. `NO_GROW` keeps it from being drawn bigger than it is, so a small image stays sharp.

Loading an image reads and decodes the whole file, so load it once, for example in the widget's constructor, rather than in every `paint`.

## Saving and Restoring

`translate` moves where (0, 0) is for what's drawn next, and `clip` limits drawing to a rectangle. Both last until they're undone, so code that uses them saves the graphics state first and restores it after:

```cpp
g.save();
g.translate ({ 20, 20 });
g.clip ({ 0, 0, 100, 100 });
// draw here
g.restore();
```
