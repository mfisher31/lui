# Lui

A small, statically typed scripting language for realtime audio and user interfaces, written in C++20. Unreleased: there are no old versions to stay compatible with.

## Build and Test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build -j8
cmake --build build --target docs   # HTML in build/docs/html; needs docs/.venv
python3 scripts/format.py    # clang-format src/; run before committing
```

`build/lui script.lui` runs a script; `build/lui` alone starts the console.

## Layout

- `include/lui/`: the public API for hosts, such as `lui::State`
- `src/`: the implementation: scanner, parser, resolver, type checker, syntax tree, state, garbage collector, tree-walking interpreter
- `tests/`: GoogleTest, one file per component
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
