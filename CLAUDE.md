# Lui

A small, statically typed scripting language for realtime audio and user interfaces, written in C++20. Unreleased: there are no old versions to stay compatible with.

## Production

Lui is a professional, production code base. It's built to be installed, packaged by Linux distributions, and embedded in other projects as a CMake subproject, so everything has to hold up in all three.

- Every CMake target, option and cache variable starts with `lui` so it can't clash with a parent project's: targets are `lui-core`, `lui-docs`; options and variables are `LUI_BUILD_TESTS`, `LUI_SPHINX_BUILD`.
- Never change CMake state a parent project shares, such as global compile flags. Tests, examples and docs build by default only when Lui is the top-level project.
- Every file states its copyright and license for REUSE: a two-line SPDX header (`SPDX-FileCopyrightText: 2026 Michael Fisher`, `SPDX-License-Identifier: ISC`) where the file can hold a comment, otherwise an entry in `REUSE.toml`. `reuse lint` passes.
- Lui is ISC. `src/runtime/` is 0BSD, because every compiled program contains it, so distributing one needs no notice. Keep code that ends up in compiled programs there.

## Build and Test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build -j8
cmake --build build --target lui-docs   # HTML in build/docs/html; needs docs/.venv
python3 scripts/format.py    # clang-format src/; run before committing
```

`build/lui script.lui` runs a script; `build/lui` alone starts the console.

## Layout

- `include/lui/`: the public API for hosts, such as `lui::State`
- `src/`: the implementation: scanner, parser, resolver, type checker, syntax tree, state, garbage collector, tree-walking interpreter, compiler
- `src/runtime/`: the runtime library built into every compiled program
- `include/lui/graphics/`, `src/graphics/`: `lui-graphics`, in `lui::graphics`: colors, shapes, paths, fonts, images and drawing, and `lui-graphics-c`, the C functions `modules/graphics.lui` calls. lui-graphics-c is built from lui-graphics's sources and is the one copy of them lui-widgets-c uses
- `include/lui/widgets/`, `src/widgets/`: `lui-widgets`, in `lui::widgets`: windows, events and widgets, and the Cairo and OpenGL backends, and `lui-widgets-c`, the C functions `modules/widgets.lui` calls, built from the same sources and linking lui-graphics-c. `LUI_BUILD_WIDGETS` builds them
- `src/widgets/pugl/`, `src/widgets/nanovg/`, `src/graphics/stb/stb_*.h`: libraries copied in from elsewhere: leave them as they are
- `tests/`: GoogleTest, one file per component; `tests/widgets/` tests the toolkit
- `archive/demo/`: the C++ widgets demo, not built. `examples/demo/` is its Lui version, without the images page yet
- `examples/`: one folder per example, each a `main.lui` and the `expected.txt` it prints; ctest runs and compiles each
- `docs/`: Sphinx with MyST Markdown
- `editors/vscode/`: syntax highlighting

## Code

- Comments describe the code as it is now, never earlier versions or what it replaced.
- Public headers in `include/lui/` expose only what a host needs. Never make something public because an internal type uses it: keep it behind `State::Impl`, a d-pointer or a friend. Don't assume what hosts will need.
- Everything is in `namespace lui`.
- A language change updates the docs, the Pygments lexer in `docs/conf.py`, and the VSCode grammar along with the code.
- Lui code, in scripts, tests and docs, puts a space before `(` when there are arguments and none when the list is empty: `add (2, 3)`, `counter()`, `function bump()`, `function(): int`. The C++ follows the same rule.

## Docs

- The audience is learners. Define terms before using them, walk through small examples step by step, and say why something is needed, not only what it does.
- Headings use Capital Casing: "Stack Safety", not "Stack safety".
- The language is "Lui" when named as a thing: "Lui is a small scripting language". Code keeps lowercase: `build/lui`, `.lui`, `lui::State`.
- State the language's rules directly, without comparing it to other languages.
- Describe only the current design.
