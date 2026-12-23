# User Interfaces in Lui

## What It's For

Scripts build user interfaces with two modules, `graphics` and `widgets`, which call the toolkit's C libraries, lui-graphics-c and lui-widgets-c (see [](../widgets/scripts.md)). They're enough for a window with custom widgets, buttons, sliders and dials. This plan lists what's still missing, and the order to build it in.

## An Event Loop of Its Own

The **event loop** waits for events and calls the functions that handle them. Now it's part of `lui::widgets::Main`, which also makes windows, so only a program with windows has one. Console programs need an event loop too:

- a server, such as a web API, that waits for requests on a socket
- a program that runs a function on a timer
- a program whose audio thread hands work to another thread, which runs it

So the loop becomes a module of its own, `events`, with no windows in it: waiting with a timeout, timers, sockets and files that are ready to read, and functions handed in from other threads. `lui::widgets::Main` uses it for its windows' events, and a console program uses it alone. On macOS, a program with windows has to run the system's own loop, so `events` runs inside that one when there's a window.

The C functions for the loop, `lui_main_new`, `lui_main_loop` and the rest, are kept apart from the widget functions in `widgets.h` already, so they can move to the new library without the widget functions changing.

`Notify::ASYNC`, which asks for a value-changed function to run later rather than straight away, needs a queue the loop runs, so it comes with this module.

## Keyboard and Focus

The widget that has **focus** gets the keyboard's events. The C++ toolkit has `key_down`, `key_up` and `text_entry` for them, and `grab_focus` and `release_focus` for focus, but lui-widgets-c doesn't pass them on yet:

- `lui_widget_on_key_down`, `lui_widget_on_key_up` and `lui_widget_on_text`, and the same three in the `widgets` module, with a key event that holds the key and the modifier keys held
- `lui_widget_grab_focus`, `lui_widget_release_focus` and `lui_widget_focused`

A key goes only to the focused widget. Passing a key the focused widget doesn't use on to its parent is a change to the toolkit, decided apart from this plan.

## Text Entry

An entry can be typed into, but nothing reads what's typed. The toolkit's `Entry` needs a way to get and set its text, and a function it calls when the text changes. Then lui-widgets-c and the module get the same.

## Windows

`widgets.elevate` shows a widget in a window, and keeps the widget until the program ends, so a window can't be closed from Lui. Missing:

- closing a window, which hands its widget back, so it's freed when nothing else refers to it
- a function called when someone closes a window, which can quit the program or keep the window open
- a window's title

The toolkit has none of these in C++ yet either, so each starts there.

## Images and Fonts

The `graphics` module draws rectangles, text and paths. lui-graphics has images and fonts too, which the C functions and the module don't have yet:

- loading an image from a file or from bytes, drawing it in a rectangle, and freeing it with `gc`
- choosing a font by name and size, and measuring text, so a script can lay text out itself

## Children Without the Workaround

A record type can't name itself (see [](../reference/open-questions.md)), so a `Widget` record can't hold a `[Widget]`. The module keeps each child through a function that captures it, next to its handle. Once a record can hold its own type, `children` becomes a `[Widget]`, and the functions go.

## Classes

A widget is now a record of functions that handle its events: its **handlers**, set with `on_paint`, `on_pressed` and the rest. Once Lui has methods and classes (see [](../reference/open-questions.md)), a class could stand for a kind of widget, with its methods as its handlers. That would be written as a class, and work as the records do now: making one sets each method as the handler of the same name. So nothing under the module changes.

## Platforms

The toolkit and its C libraries are built and run on macOS only. Linux, with X11, Cairo, and OpenGL through libepoxy, and Windows, with Direct2D and GDI, have their CMake written but haven't been built or run.

## Steps

1. **Keyboard and focus,** in the C functions and the module.
2. **Text entry:** reading and setting an entry's text, and a function called when it changes.
3. **Windows:** closing, a function called on closing, and a title.
4. **Images and fonts** in the `graphics` module.
5. **Linux and Windows:** building and running the toolkit, the C libraries and the example on each.
6. **The `events` module,** with `widgets` running on it, and `Notify::ASYNC`.
7. **Children as a `[Widget]`,** once a record type can name itself.
8. **Widget classes,** once methods and classes are decided.
