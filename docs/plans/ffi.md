# Calling C Libraries

This plan is for letting Lui code call functions in C libraries directly: the system's math library, audio libraries such as lilv, and C++ code through a thin C layer.

The first step is built: `extern` blocks that declare C functions taking and returning `int`, `double` and `bool`, found among the functions already in the program. [](../reference/c-functions.md) describes it. The rest of this plan isn't built yet.

## What It's For

A **foreign function interface**, or **FFI**, is a way for code in one language to call functions written in another. With it, a Lui file can declare a C function and call it, with no C++ written to connect the two:

```
extern
    function floor (x: double): double
end

print (floor (2.75))   # 2.0
```

Without an FFI, every C function a script uses has to be wrapped by hand in C++ inside Lui, as a built-in function. That's fine for a few functions, but a library like lilv has hundreds, and a GUI toolkit has more.

### Terms

- A **shared library** is a file of compiled functions that programs load while they run: `liblilv-0.dylib` on macOS, `liblilv-0.so` on Linux, `lilv-0.dll` on Windows.
- A **symbol** is the name a library gives a function, such as `lilv_world_new`. Loading a library and asking for a symbol gives the function's address in memory.
- The **ABI**, or application binary interface, is the set of rules for how a compiled function is called: which registers its arguments go in, and where its result comes back. Calling a C function correctly means following its ABI exactly.
- A **pointer** is a memory address. C functions take and return pointers to things they made, such as a `LilvWorld*`.

## Declaring C Functions

An `extern` block declares functions that are written in C. Each has a name, typed parameters and a result type, the same as a Lui function, but no body:

```
extern
    function pow (x: double, y: double): double
    function llabs (x: int): int
end
```

`extern` is always a block, ended with `end`. Lui doesn't use line breaks to end statements, so a one-line form, `extern function f ...`, couldn't be told apart from the start of a block.

The name is the C symbol. The type checker checks calls to it like calls to any function, so a wrong argument is an error before anything runs.

The types say how each value is passed to C:

| Lui type | C type |
|---|---|
| `int` | `int64_t` |
| `double` | `double` |
| `bool` | `bool` |
| `string` | `const char*` (see [Strings](#strings)) |
| an `extern type` | a pointer (see [Opaque Types](#opaque-types)) |

C has types Lui doesn't, such as 32-bit integers and `float`. Declarations need them, since `uint32_t` and `int64_t` are passed differently. The plan is a few types that can only be written in an `extern` declaration: `int32`, `uint32`, `float` and `pointer`. Lui code sees them as `int`, `double` and an opaque type, converted where the call is made.

## Libraries

A block names the library its declarations come from:

```
extern "lilv-0"
    type World
    function lilv_world_new(): World
    function lilv_world_load_all (world: World)
    function lilv_world_free (world: World)
end
```

- **Plain `extern`**, with no library, means a symbol that's already in the running program: the C standard library, the math library, or a function the host program exports.
- **A library's name** becomes a file name for each platform: `"lilv-0"` is `liblilv-0.dylib`, `liblilv-0.so` or `lilv-0.dll`. A full path is used as it is.
- **Renaming:** a declaration can give a shorter name, with the symbol after `=`: `function world_new(): World = "lilv_world_new"`. Bindings usually go in a module, so code then writes `lilv.world_new()`.

Bindings are written once, in a module, and imported:

```
import lv2.lilv
```

### Loading in the Interpreter

When a module with an `extern` block loads, the interpreter opens the library with `dlopen` and looks up every symbol it declares with `dlsym`, straight away. A missing library or a missing symbol is an error with the file and line, before any code runs. Each function's address is stored in the call nodes that call it, so calling it never looks anything up.

### Linking in Compiled Programs

`build/lui --compile` links the libraries the program declares. On Linux and macOS it asks **pkg-config** where each one is: `pkg-config --libs lilv-0` gives the linker flags that find it, wherever it's installed.

## How Calls Work

### In Compiled Programs

A compiled program declares the C function in its LLVM IR and calls it directly:

```
declare double @floor(double)
...
%r = call double @floor(double %x)
```

This is as fast as a call from C. LLVM knows the standard math functions, so some calls become a single instruction. On arm64 at `-O2`, `floor (x)` is one `frintm` instruction. A loop over an array calling `floor` is vectorized, two values per instruction.

### In the Interpreter

The interpreter only knows a function's signature when it reads the declaration, so it can't use a C++ function pointer type written in advance for each one. Instead it uses one fixed shape that fits every function with only number and pointer arguments.

On arm64, and on x86-64 everywhere but Windows, arguments use two separate groups of registers:
- **ints and pointers** go in the first group, in order: `x0`, `x1`, and so on
- **doubles** go in the second group, in order: `d0`, `d1`, and so on

A function taking `(double, int)` gets its double in `d0` and its int in `x0`, the same as a function taking `(int, double)`. So a call through a function pointer of the type

```cpp
double (*) (int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t,
            double, double, double, double, double, double, double, double)
```

fills all 16 registers, and the function reads the ones it uses. To call a C function, the interpreter puts each argument into the next int slot or the next double slot, then calls through one of three such types, chosen by what the function returns: an int or pointer, a double, or nothing.

Measured on an M-series Mac, a call through this shape takes about 1.1 nanoseconds, against 0.6 for a direct call through the right pointer type. The 0.5 nanosecond difference is loading the unused registers.

The shape doesn't work for:

| Case | Why | Plan |
|---|---|---|
| More than 8 int arguments, or more than 8 doubles | the extra ones are passed on the stack | an error in the interpreter; compiled programs call directly, so they allow it |
| `float` arguments | a `float` uses only the low half of its register | put the `float`'s bits in the low half of a double slot |
| Variadic functions, such as `printf` | on Apple's arm64, variadic arguments go on the stack | not allowed |
| Structs passed by value | see [Structs Passed by Value](#structs-passed-by-value) | not allowed at first |
| Windows x64 | the argument's position chooses its register, whatever its kind | generated shapes for each mix of ints and doubles: 16 for up to 4 arguments |

Calling a function through a pointer of the wrong type is undefined behaviour in C++. The shape works because the ABI is followed exactly, and because the compiler building Lui can't see the real function: its address comes from `dlsym` while the program runs. When the compiler can see the real function, it can get the call wrong, so the shape is kept in a file of its own, and only ever used with addresses that were looked up.

## Opaque Types

An **opaque type** is a pointer Lui passes around but never looks inside. A C library makes it, and gives it back to the library's functions:

```
extern "lilv-0"
    type World
    type Plugin
    function lilv_world_new(): World
end
```

- In the interpreter it's held in an int slot, and in compiled code it's an LLVM `ptr`. There's no layout to know, and the garbage collector has nothing to look at.
- Each opaque type is its own type, so passing a `World` where a `Plugin` is expected is a type error.
- **`NULL` is `nil`.** A function that can return `NULL` is declared with an optional result, `Plugin?`, and code checks it against `nil` before using it, as with any optional. A function declared to return a plain `Plugin` that returns `NULL` is an error where the call returns.

## Strings

**Lui to C:** a `string` parameter is passed as `const char*`, a pointer to the string's bytes. C reads a string up to its first `\0` byte, so the bytes have to end with one:
- Strings in the interpreter already end with a `\0`, not counted in their length.
- String literals in compiled programs don't yet, and need one added.

A string that contains a `\0` looks shorter to C. The C function mustn't keep the pointer after it returns, since the collector can free the string.

**C to Lui:** a `string` result is copied into a new Lui string, up to the first `\0`. The C string still belongs to the library: Lui never frees it. A function that can return `NULL` is declared `string?`.

## Ownership

Many C functions give back something the caller has to free:

```
extern "lilv-0"
    type Node
    function lilv_plugin_get_name (plugin: Plugin): Node   # the caller frees it
    function lilv_node_free (node: Node)
end
```

Lui code can call `lilv_node_free` itself, but forgetting is a leak, and calling it twice is a crash. The plan is a way to say, in the declaration, which function frees an opaque type, so the garbage collector calls it when the last reference is gone:

```
extern "lilv-0"
    type Node, freed by lilv_node_free
end
```

The exact syntax is open. Only some values of a type need freeing: `lilv_plugin_get_uri` returns a `Node` that lilv keeps. So the free function belongs to what a function returns, not to the type.

The collector frees at a time no one controls, which is wrong for something that must be closed at a known point, such as an audio device. The `scoped` idea from the memory open questions covers that: free when the block ends.

## Structs Through Pointers

Some C libraries share structs whose fields code reads and writes:

```
extern struct Feature {
    uri: string,
    data: pointer
}
```

- **Layout:** Lui works out where each field is, using C's rules: each field starts at a multiple of its own size, and the struct is padded to a multiple of its largest field.
- **Fields:** reading `f.uri` reads the bytes at that field's offset. In compiled code it's one load instruction.
- **Making one:** Lui allocates the struct as an object the collector frees: a header, then the struct's bytes. C gets a pointer to the bytes. The collector never looks inside, since a C struct can't hold Lui values.
- **Arrays:** an array of structs, or of pointers to structs, is a block of them in a row. LV2's features are a null-terminated array of pointers to `Feature`s.

### Buffers

Audio libraries read and write `float*` buffers, so Lui needs a block of floats or doubles whose address it can give to C. That's the buffers open question. A C function takes the buffer's address, and Lui code reads and writes its elements with `[i]`.

## Function Pointers and Callbacks

Two directions:

- **Calling a C function pointer:** some functions are only reachable through a pointer stored in a struct. LV2 plugins are run this way: a descriptor struct holds pointers to the plugin's `run` and `connect_port` functions. A struct field can have a function type, and calling it uses the same shape as any C call.
- **Callbacks:** a C library calls a function the program gives it, such as a GUI calling a click handler. C needs a plain function pointer, and usually takes a `void*` of user data with it.
  - A compiled Lui function can be given directly.
  - The interpreter needs a small set of fixed C functions that use the user data to find the Lui function, then run it.

## Structs Passed by Value

Passing a whole struct, not a pointer to one, has different rules on each platform. On arm64, a struct of up to four doubles is passed in `d` registers. On x86-64, a struct is split into 8-byte pieces, and each goes in an int or a double register. LLVM leaves this to the compiler of the language, so Lui would have to follow these rules itself, for both the interpreter and compiled programs. It's left until an API Lui needs passes a struct by value.

## Wrapping C++

Lui can't call C++ functions or classes directly:
- C++ symbols are **mangled**: `Button::set_text` becomes a symbol like `_ZN6Button8set_textEPKc`, which differs between compilers.
- Virtual methods are called through tables the compiler lays out.
- Constructors, destructors and exceptions don't fit C's ABI.

A C++ library is wrapped with a thin C layer: one `extern "C"` function for each method, with the object as an opaque type.

```cpp
extern "C" lui::Button* button_new (const char* label) { return new lui::Button (label); }
extern "C" void button_set_text (lui::Button* button, const char* text) { button->set_text (text); }
extern "C" void button_free (lui::Button* button) { delete button; }
```

```
extern "luigui"
    type Button, freed by button_free
    function button_new (label: string): Button
    function button_set_text (button: Button, text: string)
end
```

The C layer is mechanical, so a macro or a script can generate it from a class. With methods in Lui, `ok.set_text ("Done")` could call `button_set_text (ok, "Done")`; that's the methods and classes open question.

A binding module may need its own C or C++ file, for the C layer, or for `static inline` functions a header defines, which have no symbol to look up. So a module should be able to include source files, built into a library that the module loads.

## Safety

A wrong declaration can't be caught: if a C function takes a `float` and the declaration says `double`, the call passes garbage, and a wrong pointer type crashes the program. Lui trusts the declaration.

A host that runs scripts it doesn't trust, such as a plugin loading presets from the internet, needs to turn the FFI off. That's an option on the state, and a script using `extern` then fails to load. The host can still give scripts the functions it chooses, as built-in modules written in C++.

## Built-in Modules

Built-in modules, written in C++ inside Lui, stay for what C functions can't do:
- functions that make Lui values, such as strings and tables, which need the garbage collector
- functions a host gives scripts that are tied to one instance of the host, such as reading a plugin's parameters, since `dlsym` only finds global symbols
- functions for scripts that can't use the FFI

Functions that only take and return numbers, such as math, are C functions, so they're declared with `extern`. The `math` module will be a Lui file of `extern` declarations.

## Example: LV2 Plugins with Lilv

**Lilv** is a C library that finds and loads LV2 audio plugins. Binding it uses nearly every part of this plan, so it's the test that the plan works.

### Listing Plugins

This needs opaque types, optional results, strings, and freeing:

```
# lv2/lilv.lui
extern "lilv-0"
    type World
    type Plugins
    type Plugin
    type Iter
    type Node

    export function lilv_world_new(): World
    export function lilv_world_load_all (world: World)
    export function lilv_world_get_all_plugins (world: World): Plugins
    export function lilv_world_free (world: World)

    export function lilv_plugins_begin (plugins: Plugins): Iter
    export function lilv_plugins_is_end (plugins: Plugins, i: Iter): bool
    export function lilv_plugins_next (plugins: Plugins, i: Iter): Iter
    export function lilv_plugins_get (plugins: Plugins, i: Iter): Plugin

    export function lilv_plugin_get_uri (plugin: Plugin): Node
    export function lilv_plugin_get_name (plugin: Plugin): Node?   # the caller frees it
    export function lilv_node_as_string (node: Node): string
    export function lilv_node_free (node: Node)
end
```

```
# main.lui
from lv2.lilv import *    # importing every name isn't in the language yet

var world = lilv_world_new()
lilv_world_load_all (world)

var plugins = lilv_world_get_all_plugins (world)
var i = lilv_plugins_begin (plugins)
while not lilv_plugins_is_end (plugins, i) do
    var plugin = lilv_plugins_get (plugins, i)
    var name = lilv_plugin_get_name (plugin)
    if name != nil then
        print (lilv_node_as_string (name), lilv_node_as_string (lilv_plugin_get_uri (plugin)))
        lilv_node_free (name)
    end
    i = lilv_plugins_next (plugins, i)
end

lilv_world_free (world)
```

`LILV_FOREACH`, which C code uses for this loop, is a macro, so it has no symbol. The loop calls the functions the macro uses.

### Running a Plugin

This needs C-only types, buffers, structs and function pointers:

- `lilv_plugin_instantiate (plugin, sample_rate, features)` takes a null-terminated array of pointers to `LV2_Feature` structs.
- Ports are numbered with `uint32_t`.
- `lilv_instance_connect_port` gives the plugin a `float*` buffer for each port.
- `lilv_instance_run` and `lilv_instance_connect_port` are `static inline` functions in `lilv.h`, so they have no symbols. They call function pointers in the plugin's descriptor struct, so Lui either calls those pointers itself, or the binding module includes a C file that exports the two functions.

## Steps

Each step works on its own, in both the interpreter and compiled programs:

1. **`extern` blocks with numbers** *(built)*: the syntax, type checking, symbols in the running program, the interpreter's call shape, and direct calls in compiled programs. The `math` module can be written with it.
2. **`extern "library"` blocks:** loading with `dlopen`, looking up every symbol at load time, linking with pkg-config, and renaming with `=`.
3. **Opaque types and strings:** distinct pointer types, `NULL` as `nil`, strings in both directions, and a `\0` after compiled strings. *Milestone: list the installed LV2 plugins.*
4. **Freeing:** a function the collector calls for values a C function gives the caller to free.
5. **C-only types, structs through pointers, and buffers.**
6. **Function pointers and callbacks.** *Milestone: run an LV2 plugin over a buffer.*
7. **Source files in binding modules,** for C layers over C++ and for `static inline` functions.
8. **Structs passed by value,** if a library Lui needs requires them.

## Open Questions

- **The syntax:** `extern "library" ... end` blocks, renaming with `= "symbol"`, how a free function is named, and how C-only types are written.
- **Importing every name** from a module, for bindings with many functions.
- **Which functions free what they return:** attached to each function's result, or to the type with exceptions.
- **Turning the FFI off:** whether it's off by default for embedded states and on for `build/lui`.
- **Library search paths** beyond pkg-config, and libraries next to the script.
- **Windows:** the generated call shapes, and finding libraries.
