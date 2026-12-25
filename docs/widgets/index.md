# User Interfaces

Lui comes with a toolkit for building user interfaces: windows, widgets, text entry, and drawing of your own. It's made for audio programs and plugins, so it keeps no global state, and any number of copies of it can run in one process.

The toolkit's core is written in C++: windows, the tree of widgets, mouse and keyboard events, and drawing. A C++ program can use it directly. Buttons, sliders, dials, text entries and the styles that draw them are written in Lui, in the `widgets` module, so a script can read them, extend them, or draw them differently (see [](scripts.md)).

The toolkit is two libraries:

- **lui-graphics** draws. It has colors, rectangles, paths, fonts and images, and the `Graphics` class that draws them. It knows nothing about windows. Its names are in the namespace `lui::graphics`, and its headers are in `<lui/graphics/...>`.
- **lui-widgets** puts drawings in windows, and lets people interact with them. Its names are in `lui::widgets`, and its headers are in `<lui/widgets/...>`. It uses lui-graphics, so linking it links both.

## Terms

These words come up on every page of this section:

**Widget**
: A rectangle on screen that draws itself and answers to the mouse and keyboard. A button is a widget, and so is a whole window's content. Widgets hold other widgets, their **children**, so a window's content is a tree of widgets.

**View**
: The connection between a widget and the operating system: a window, or a region inside another program's window. Showing a widget in a view is called **elevating** it.

**Main**
: The object that talks to the operating system for a program. It creates views and runs the **event loop**, which collects mouse, keyboard and window events and hands each one to the widget it's for.

**Backend**
: The graphics library a view draws with, such as Core Graphics or OpenGL. A program picks one when it creates its `Main`. See [Backends](backends.md).

## Adding the Toolkit to a Build

The toolkit is built with Lui unless the CMake option `LUI_BUILD_WIDGETS` is off. When Lui is part of your project's build, link the targets you use:

```cmake
add_subdirectory(lui)
target_link_libraries(my_program PRIVATE lui::widgets)
```

As a subproject, Lui leaves the toolkit out unless you turn it on, so set `LUI_BUILD_WIDGETS` before adding it:

```cmake
set(LUI_BUILD_WIDGETS ON)
add_subdirectory(lui)
```

When Lui is installed, `find_package` gives the same targets:

```cmake
find_package(lui 0.1 REQUIRED)
target_link_libraries(my_program PRIVATE lui::widgets-cairo)
```

Builds that don't use CMake use pkg-config:

```sh
c++ -std=c++20 main.cpp $(pkg-config --cflags --libs lui-widgets)
```

| Target | pkg-config | What it has |
| --- | --- | --- |
| `lui::graphics` | `lui-graphics` | drawing, without windows |
| `lui::widgets` | `lui-widgets` | windows and widgets, drawn with the platform's own graphics |
| `lui::widgets-cairo` | `lui-widgets-cairo` | the Cairo backend |
| `lui::widgets-opengl` | `lui-widgets-opengl` | the OpenGL backend |
| `lui::graphics-c` | `lui-graphics-c` | drawing, as C functions, which Lui's `graphics` module calls |
| `lui::widgets-c` | `lui-widgets-c` | windows and widgets, with every backend that's built, as C functions, which Lui's `widgets` module calls |

The two C libraries are always shared libraries, because Lui loads them while a script runs. lui-widgets-c draws with lui-graphics-c, so a program that uses both has one copy of the graphics code.

The toolkit's headers need C++20.

```{toctree}
:maxdepth: 1

first-window
drawing
widgets
backends
scripts
```
