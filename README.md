# Lui

Lui is a small, statically typed scripting language for realtime audio and user interfaces. Its syntax is close to Lua's, with C's operators, and it embeds in C++ programs.

Lui is in early development: parts of the language aren't implemented yet.

## Building

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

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
cmake --build build --target docs
```

The first two lines set up Sphinx, the tool that builds the docs, and only need to run once. Then open `build/docs/html/index.html`.

## Editor Support

[editors/vscode/](editors/vscode/) has syntax highlighting for VSCode.
