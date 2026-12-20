# Backends and Plugins

## Choosing a Backend

A backend is the graphics library a program's windows draw with. Widgets draw the same way on every backend, through `Graphics`, so changing backends changes one line of a program: the one that creates its `Main`.

| Backend | Header | Library | Systems |
| --- | --- | --- | --- |
| `CoreGraphics` | `<lui/widgets/core_graphics.hpp>` | lui-widgets | macOS |
| `Direct2D` | `<lui/widgets/direct2d.hpp>` | lui-widgets | Windows |
| `GDI` | `<lui/widgets/gdi.hpp>` | lui-widgets | Windows |
| `Cairo` | `<lui/widgets/cairo.hpp>` | lui-widgets-cairo | macOS, Linux, Windows |
| `OpenGL` | `<lui/widgets/opengl.hpp>` | lui-widgets-opengl | macOS, Linux |

The first three are the systems' own graphics libraries, built into lui-widgets, so they need nothing more. Cairo and OpenGL are libraries of their own, so their backends are too, and a program that uses one links it as well: `lui::widgets-cairo` or `lui::widgets-opengl`.

A backend is passed to `Main` when it's created:

```cpp
#include <lui/widgets/opengl.hpp>

Main main (Mode::PROGRAM, std::make_unique<OpenGL>());
```

On Linux, Cairo and OpenGL are the choices, and Cairo is the simpler one to start with.

## Building the Backends

Lui builds the Cairo backend when it finds Cairo 1.16 or later with pkg-config, and the OpenGL backend on macOS, and on Linux when it finds OpenGL and libepoxy. The CMake options `LUI_WIDGETS_CAIRO` and `LUI_WIDGETS_OPENGL` turn them on or off. Turning one on when what it needs isn't installed stops the build with a message that says what's missing.

## Plugins

A plugin is a library another program, its **host**, loads: an audio plugin loaded by a music program, for example. A plugin's interface is shown inside a window the host made, and the host runs the event loop. Three things change from a program of its own:

1. `Main` is created with `Mode::MODULE`.
2. The plugin's widget is elevated into the host's window. The host gives the plugin that window's native handle, and it's passed to `elevate` in place of 0:

    ```cpp
    main.elevate (editor, 0, parent_handle);
    ```

3. The plugin never waits for events, because waiting would stop the host. The host calls the plugin regularly, often many times a second, and the plugin calls `main.loop (0.0)` each time. A timeout of 0 handles the events that have already arrived, and returns at once.

Because the toolkit keeps no global state, a host can load the same plugin several times, and each copy's `Main` and widgets are separate from the others'.
