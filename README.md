# Lui

Lui is a small, statically typed scripting language for realtime audio and user interfaces. Its syntax is close to Lua's, with C's operators, and it embeds in C++ programs.

Lui is in early development: parts of the language aren't implemented yet.

## Building

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

## Installing

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix /usr/local
```

This installs:

- `bin/lui`
- the library, `liblui`, and its headers in `include/lui/`, for programs that embed Lui
- the user interface toolkit's libraries, `liblui-graphics`, `liblui-widgets`, and `liblui-widgets-cairo` and `liblui-widgets-opengl` when they're built, with their headers in `include/lui/graphics/` and `include/lui/widgets/`
- `liblui-graphics-c` and `liblui-widgets-c`, the toolkit as C functions, which the `graphics` and `widgets` modules call
- `lib/cmake/lui/`, so CMake projects can `find_package(lui)`, and a pkg-config file in `lib/pkgconfig/` for each library
- the README and the licenses, in `share/doc/lui/`

The library is static unless the build is configured with `-DBUILD_SHARED_LIBS=ON`. Packagers can stage an install with `DESTDIR`, and building the tests uses an installed GoogleTest when there is one, so it needs no network. Options:

| Option | Default | What it does |
|---|---|---|
| `LUI_BUILD_TESTS` | on, unless Lui is a subproject | builds the tests, and the tests of the examples |
| `LUI_INSTALL` | on, unless Lui is a subproject | adds the install rules |
| `LUI_GC_STRESS` | off | collects garbage at every safe point, to find values the collector misses |
| `LUI_BUILD_WIDGETS` | on, unless Lui is a subproject | builds the user interface toolkit, `lui-graphics` and `lui-widgets` |
| `LUI_BUILD_WIDGETS_DEMO` | on, unless Lui is a subproject | builds the widgets demo, one program for each backend |
| `LUI_WIDGETS_CAIRO` | on, when Cairo is found | builds `lui-widgets-cairo`, which draws with Cairo |
| `LUI_WIDGETS_OPENGL` | on, on macOS, and on Linux when OpenGL and libepoxy are found | builds `lui-widgets-opengl`, which draws with OpenGL |

On Linux, the toolkit needs the X11 development files: Xlib, Xcursor, Xext and Xrandr.

`build/lui --version` prints the version.

## Running

```sh
build/lui script.lui                       # run a script
build/lui                                  # start the console
build/lui --compile script.lui -o script   # build a native binary (needs clang++)
build/lui --emit-llvm script.lui           # print the LLVM IR the binary is built from
```

[examples/](examples/) has small programs to run and change, such as `build/lui examples/modules/main.lui`.

## Documentation

The guide, the language reference and the C++ API are in [docs/](docs/index.md). To build them as HTML:

```sh
python3 -m venv docs/.venv
docs/.venv/bin/pip install -r docs/requirements.txt
cmake --build build --target lui-docs
```

The first two lines set up Sphinx, the tool that builds the docs, and only need to run once. Then open `build/docs/html/index.html`.

## Editor Support

[editors/vscode/](editors/vscode/) has syntax highlighting for VSCode.

## License

Lui is under the [ISC license](LICENSE): use it, change it and share it for any purpose. Scripts written in Lui, and what they make, are your own, and owe Lui nothing. A copy of Lui's own code, such as an app that embeds Lui, keeps the copyright notice.

Programs built with `lui --compile` contain Lui's runtime library, from `src/runtime/`. It's under the [0BSD license](LICENSES/0BSD.txt), which needs no notice, so a compiled program can be shared with no notice at all.

Each file states its license in the [REUSE](https://reuse.software) format: `reuse lint` checks them.
