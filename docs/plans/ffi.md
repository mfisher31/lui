# Calling C Libraries

This plan is for letting Lui code call functions in C libraries directly: the system's math library, audio libraries such as lilv, and C++ code through a thin C layer.

The first four steps are built, and the fifth except for structs that point to their own type: `extern` blocks that declare C functions taking and returning `int`, `double`, `bool`, `string` and opaque types, found among the functions already in the program or in a library the block names, with renaming with `=`, `NULL` as `nil`, freeing what C gives by hand or through the collector with `gc`, and C's own types such as `int32`, `float` and `pointer`, fixed-size arrays, structs, and arrays of structs and of pointers. [](../reference/c-functions.md) describes them. The rest of this plan isn't built yet.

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

C has types Lui doesn't, such as 32-bit integers and `float`. Declarations need them, since `uint32_t` and `int64_t` are passed differently. A few types can only be written in an `extern` declaration: `int32`, `uint32`, `float` and `pointer`. Lui code sees them as `int`, `double` and an opaque type, converted where the call is made. A parameter of type `pointer` takes a value of any opaque type.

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

When a module with an `extern` block loads, the interpreter opens the library with `dlopen` and looks up every symbol it declares with `dlsym`, straight away. A missing library or a missing symbol is an error with the file and line, before any code runs. Each function's address is stored in its declaration, which every call to it points to, so calling it never looks anything up. A library is opened once, however many blocks name it, and closed when the state is destroyed.

### Library Names

A library's name becomes one file name, `"lilv-0"` as `liblilv-0.so`, and the system's loader looks for that file in its own folders. That works for a library given as a path, and for system libraries on macOS, but not for every library given by name:

- **Linux distributions** put the plain `liblilv-0.so` only in the development package, which programs are built with. A computer that only runs programs has `liblilv-0.so.0`, with the library's version in its name. On glibc, `libm.so` isn't a library at all: it's a text file for the linker.
- **Homebrew on macOS** installs libraries in `/opt/homebrew/lib`, which the loader doesn't search, so the interpreter can't find them by name. A compiled program can, through pkg-config.
- **pkg-config's names** aren't always the library's file name: the package `zlib` is the file `libz`. So the interpreter and the compiler can need different names for the same library.

Lui's own libraries run into this too. The `graphics` and `widgets` modules name `lui-graphics-c` and `lui-widgets-c`, which are installed in Lui's own `lib` folder:

- **The interpreter** only finds them when that folder is one the loader searches, such as `/usr/lib`. Installed anywhere else, or run from a build folder, a script needs `DYLD_LIBRARY_PATH` on macOS or `LD_LIBRARY_PATH` on Linux.
- **A compiled program** links them by `@rpath` on macOS, and is given no run path, so it needs the same variable to start.

Lui knows where it installed them, so the interpreter could look in its own `lib` folder for a library it doesn't find elsewhere, the way it finds its modules, and the compiler could give a program a run path to that folder.

The fix is one rule for turning a name into a file that both the interpreter and the compiler follow, such as asking pkg-config for the library's folder and file, trying versioned files on Linux, and allowing a name to be given for each.

### Linking in Compiled Programs

`build/lui --compile` links the libraries the program declares. On Linux and macOS it asks **pkg-config** where each one is: `pkg-config --libs lilv-0` gives the linker flags that find it, wherever it's installed. A library pkg-config doesn't know is linked with `-l`, and one given as a path is linked from its file, with a run path to its folder.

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
| `float` arguments and results | a `float` uses only the low half of its register | its bits go in the low half of a double slot, and come back from there |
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

- In the interpreter it's a value of its own kind, a `Pointer`, passed to C in an int slot, and in compiled code it's an LLVM `ptr`. There's no layout to know, and the garbage collector has nothing to look at.
- Each opaque type is its own type, so passing a `World` where a `Plugin` is expected is a type error.
- **`NULL` is `nil`.** A function that can return `NULL` is declared with an optional result, `Plugin?`, and code checks it against `nil` before using it, as with any optional. A function declared to return a plain `Plugin` that returns `NULL` is an error where the call returns.

## Strings

**Lui to C:** a `string` parameter is passed as `const char*`, a pointer to the string's bytes. C reads a string up to its first `\0` byte, so the bytes have to end with one:
- Strings in the interpreter end with a `\0`, not counted in their length.
- So do compiled programs' strings: literals, the empty string, and strings made while running.

A string that contains a `\0` looks shorter to C. The C function mustn't keep the pointer after it returns, since the collector can free the string.

**C to Lui:** a `string` result is copied into a new Lui string, up to the first `\0`. The C string still belongs to the library: Lui never frees it. A function that can return `NULL` is declared `string?`.

## Ownership

Many C functions give back something the caller has to free, such as a `Node` from `lilv_plugin_get_name`. Others give back something the library keeps, such as the `Node` from `lilv_plugin_get_uri`, of the same type. So freeing is decided for each value, not for a type or a declaration.

- **By hand** is the default. Lui code calls the free function itself, such as `lilv_node_free (name)`.
- **`gc (value, free)`** hands a value to the collector, which calls the C function `free` with it once nothing refers to it, and gives the value back. Whatever is left is freed when the state is destroyed, or a compiled program exits.
- **`gc (value, nil)`** takes it back, so `lilv_node_free (gc (name, nil))` frees it by hand straight away.

The collector finds what's still referred to by address, so every copy of a pointer keeps it. Handing pointers to the collector costs nothing on a C call:
- **The interpreter** keeps a table from address to free function. While marking, a pointer value marks its address. Afterwards, every address in the table that wasn't marked is freed and taken out.
- **Compiled programs** do the same in the runtime. The collector only needs to see pointers when a program calls `gc`, so only then are they kept where it looks: frame slots of their own, after the ones for objects, and layouts that list them apart from pointers to objects, since a pointer from C has no header.

Free functions run inside a collection, on the thread that collects. A free function that locks, or frees memory with the system's allocator, isn't realtime-safe, so on an audio thread they should be queued and run later, at a point the host chooses. That's the `scoped` and deferred ideas from the memory open questions.

## Memory Laid Out as C Lays It Out

C code reads and writes blocks of memory directly: an array of `float` samples, a struct of fields, a buffer of bytes to read a file into. Three kinds of value give Lui code memory laid out the way C expects, so C can be handed its address with nothing copied:

- **Arrays of C's types**, such as `[float]`: like any array, on the heap, but with each element stored as C stores it.
- **Fixed-size arrays**, such as `[float, 256]`: a length that's part of the type, stored in place, with nothing allocated on the heap.
- **Structs**, declared with `extern struct`: fields laid out by C's rules.

The three are designed together because they're built from the same parts: C's types as elements and fields, a layout worked out by C's rules, and handing C the address of the first byte.

### Arrays of C's Types

An array whose elements are one of C's types stores them as C does, one after another: a `[float]` of 512 samples is 2048 bytes in a row, exactly what a C function taking a `float*` reads.

```
extern "filters"
    function filters_gain (samples: [float], count: uint32, gain: float)
end

var samples: [float] = { 0.5, -0.25, 1.0 }
filters_gain (samples, len (samples), 0.5)
print (samples[0])   # 0.25
```

- **Elements** are read as Lui's own type, an `int` or a `double`, and converted when written, the same as at a call: a `float` is rounded, and an `int32` cut to 32 bits.
- **Handing it to C:** a parameter written `[float]` gives C the address of the first element. A `pointer` parameter doesn't take one yet: a C function such as `memcpy`, which takes any pointer, is declared with the array type it's used with.
- **Element types:** `float`, `int32` and `uint32`, and the 8 and 16-bit types embedded code needs for bytes and registers: `int8`, `uint8`, `int16` and `uint16`. These are new C types, written only in declarations and in these arrays' types. `[double]` and `[int]` can't be handed to C: compiled code stores their elements as C's `double` and `int64_t`, but the interpreter keeps a whole Lui value in each element. Handing them to C would need the interpreter to store them as C does too.
- **Growing** moves the elements, so C mustn't keep their address after the call that's given it. Code that gives C an address it keeps, as LV2's `connect_port` does, uses a fixed-size array, or an array made at full size and never grown.
- **In the interpreter**, these arrays are tables that keep their elements' bytes as C does, in place of the whole Lui values the interpreter's other arrays hold. In compiled code they're the arrays there already, with a smaller element.

### Fixed-Size Arrays

A **fixed-size array** has its length in its type, `[float, 256]`, and is stored in place: in the function's stack frame for a local, in the program's static memory for a global, and inside a struct for a field. Making one allocates nothing on the heap, and the collector never looks at it. Its elements start at zero.

That suits code that mustn't allocate:
- **Audio**, while it processes sound.
- **Embedded** code, which often has no heap to spare, or none at all.
- **Reading from C**, such as reading what a file, a socket or a serial port has after `poll` says it's ready, into a buffer that's there before and after.

```
extern
    function read (fd: int32, into: [uint8], size: int): int
end

var buffer: [uint8, 1024]
var got = read (fd, buffer, len (buffer))
var i = 0
while i < got do
    handle (buffer[i])
    i += 1
end
```

A fixed-size array is the variable's storage, not a reference to storage elsewhere, so it can't outlive its variable. A local one is gone when its function returns, so the type checker keeps anything from referring to it after that:
- It can be read and written with `[i]`, its length is `len`, and indexes are checked against the length.
- It can be handed to a C function, which gets the address of its first element for the call, or to a Lui function whose parameter has the same type, which works on it in place.
- It can't be assigned as a whole, returned, stored in a table, or captured by a function, since any of those would keep a reference after its variable is gone. Copying one is done element by element.

The length is a constant, so `len` costs nothing, and a loop over it can be unrolled or vectorized. The checks on indexes can be left out where the checker can see the index is in range.

- **In compiled code** a local is an `alloca`, a global an LLVM global, and a field part of the struct's LLVM type.
- **In the interpreter** a local's bytes are in a fixed area of 1 MB beside the state's call stack. Each call takes what its function's arrays need from it on entry and gives it back when it returns, so nothing is allocated, and needing more than the area holds is a stack overflow. The variable holds the address, which the collector ignores. A global's bytes are allocated once, when its declaration runs, and kept as long as the state.
- **Elements** can also be `int`s and `double`s, which are plain numbers too, stored as C's `int64_t` and `double`. A parameter written `[double, 64]` hands one to C in both engines.

### Structs

Some C libraries share structs whose fields code reads and writes. An `extern struct` declares one:

```
extern "lilv-0"
    struct Feature
        uri: string
        data: pointer
    end
end
```

- **Layout:** each field starts at a multiple of its own size, and the struct is padded to a multiple of its largest field, as C lays it out.
- **Fields** are any of C's types, a pointer of an opaque type, another struct, which is stored inside it, or a fixed-size array, also stored inside it, such as `name: [uint8, 32]`. Reading `f.data` reads the bytes at that field's offset, and in compiled code it's one load.
- **Where one lives:** a struct variable is stored in place, the same as a fixed-size array, with the same rules. Handing it to C gives the address of its first byte.
- **Structs C makes:** a C function that gives a pointer to a struct gives a value of the type `Feature*`, which reads and writes C's struct through the pointer. It's a pointer, so it's compared, kept and freed like any other.
- **Strings in fields:** a `string` field holds a `const char*`. Reading it copies the string. Storing a Lui string there hands C the address of its bytes, so the string has to stay referred to while C uses the struct.
- **Arrays of structs:** an array of structs is a fixed-size array, such as `[Feature, 4]`, with the structs in a row; a growing array would move them. An array of pointers to structs, growing or fixed, holds their addresses in a row. LV2's features are a null-terminated array of pointers to `Feature`s, a `[Feature*?]` with `nil` last.
- **Pointers to their own type**, such as `next: Node*` inside `Node`, aren't built yet either: a field's type has to be declared before the struct.
- **Passing a struct to C:** a parameter written `Feature*` takes a `Feature*`, or a `Feature` variable by its address. A parameter written `Feature` would pass it by value, which is step 8.

## Function Pointers and Callbacks

Two directions:

- **Calling a C function pointer:** some functions are only reachable through a pointer stored in a struct. LV2 plugins are run this way: a descriptor struct holds pointers to the plugin's `run` and `connect_port` functions. A struct field or a C function's result can have a function type, and calling it uses the same shape as any C call. Its value is the address, a type of its own, so calling one allocates nothing.
- **Callbacks:** a C library calls a function the program gives it, such as a GUI calling a click handler. C needs a plain function pointer, and usually takes a `void*` of user data with it.
  - A compiled program has a C function compiled for each way of calling, which reads the closure from the user data and calls it.
  - The interpreter has two fixed C functions, one for a result in an int register and one for a double, that use the user data to find the Lui function, then run it.
  - The user data is a handle that refers to the Lui function weakly, so a function that refers to the C object it's given to can still be collected. A collection clears the handle, and a call after that does nothing.

Not built yet:

- **User data in another place:** C has to give the user data back as the callback's first argument. A library that gives it last, or gives none, such as `qsort`'s compare function or `atexit`, needs a small C function in between, which takes it first. Allowing the user data's place to be written in the declaration would remove those.
- **Callbacks through a C function's address:** a C function's address, such as a descriptor's field, can't take a callback, and a C function's address can't be handed to a parameter of a function type. Both take the same work as callbacks to declared functions.
- **Other threads:** a callback must run on the thread that called into C, or one the script's state already runs on. Audio libraries call back from their own threads, so that needs a queue the callback adds to, which the script's thread runs, or a script state per thread.
- **Handles that outlast their function:** each Lui function given to C keeps a handle of a few bytes until the state is destroyed or the program exits, even after the function is collected, since C may still call it. A program that gives C new functions in a loop keeps adding handles. Giving one back needs to know C won't call it again, such as when the C object it was given to is freed.
- **C calls in compiled code:** any C call can run Lui code now, through a callback, and a collection can happen in that code. So compiled code keeps every value it's using where the collector sees it, around every C call, not only around calls to Lui functions. That's slower for C functions that never call back, such as `sqrt`. A mark on a declaration saying the function never calls back would let the compiler skip it.
- **Testing the collector:** a test checks that what's handed to C survives a collection inside a callback, but freed memory still holds its old bytes for a while, so the test passes even when nothing keeps the value alive. The address sanitizer, which would catch it, hangs while starting on recent macOS. A test that overwrites memory when it's freed, or a build of the collector that does, would catch it on every platform.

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

This needs C-only types, arrays of C's types, structs and function pointers:

- `lilv_plugin_instantiate (plugin, sample_rate, features)` takes a null-terminated array of pointers to `LV2_Feature` structs.
- Ports are numbered with `uint32_t`.
- `lilv_instance_connect_port` gives the plugin a `float*` buffer for each port.
- `lilv_instance_run` and `lilv_instance_connect_port` are `static inline` functions in `lilv.h`, so they have no symbols. They call function pointers in the plugin's descriptor struct, so Lui either calls those pointers itself, or the binding module includes a C file that exports the two functions.

## Steps

Each step works on its own, in both the interpreter and compiled programs:

1. **`extern` blocks with numbers** *(built)*: the syntax, type checking, symbols in the running program, the interpreter's call shape, and direct calls in compiled programs. The `math` module can be written with it.
2. **`extern "library"` blocks** *(built)*: loading with `dlopen`, looking up every symbol at load time, linking with pkg-config, and renaming with `=`.
3. **Opaque types and strings** *(built)*: distinct pointer types, `NULL` as `nil`, strings in both directions, and a `\0` after compiled strings. *Milestone: list the installed LV2 plugins, which also needs importing every name from a module.*
4. **Freeing** *(built)*: `gc (value, free)` hands a value to the collector, and `gc (value, nil)` takes it back. Freeing by hand needs nothing.
5. **C's types and memory laid out as C lays it out:**
   1. **C-only types** *(built)*: `int32`, `uint32`, `float` and `pointer`.
   2. **Arrays of C's types** *(built)*: `[float]` and the rest, with `int8`, `uint8`, `int16` and `uint16`.
   3. **Fixed-size arrays** *(built)*: `[float, 256]`, in place and never on the heap.
   4. **Structs** *(built)*: `extern struct`, in place, and `Feature*` for C's own, and arrays of structs and of pointers to them. Not yet:
      - a struct whose fields point to its own type, such as a list's `next: Node*`, or one of whose functions takes it, as LV2's `instantiate` takes the descriptor it's in.
      - storing the address of a struct Lui made in a list of pointers or a pointer field, such as a host written in Lui making LV2 features. A list of pointers can only hold pointers C made now.
6. **Function pointers and callbacks** *(built)*. *Milestone: run an LV2 plugin over a buffer.* A test plugin shaped like an LV2 one stands in for it, run through its descriptor's function pointers with a list of features, in the interpreter and compiled. Its descriptor is passed to `instantiate` as a `pointer`, since a struct's field can't name its own struct yet.
   1. **Calling C functions' addresses** *(built)*: a struct field or a C function's result of a function type, such as `run: (Handle, uint32) -> ()`, called the same way as a declared C function.
   2. **Callbacks** *(built)*: a C function's parameter of a function type takes a Lui function, given to C as a function's address and user data, which C gives back first. C refers to it weakly. The interpreter runs it through two fixed C functions, and a compiled program through one compiled for each way of calling. What's left is in [Function Pointers and Callbacks](#function-pointers-and-callbacks).
7. **Source files in binding modules,** for C layers over C++ and for `static inline` functions.
8. **Structs passed by value,** if a library Lui needs requires them.
9. **Library names:** one rule for finding a library's file from its name, which both the interpreter and the compiler follow, for versioned files on Linux, libraries outside the system's folders, and pkg-config names that differ from file names. See [Library Names](#library-names).

## Open Questions

- **The syntax:** `extern "library" ... end` blocks, renaming with `= "symbol"`, how a free function is named, and how C-only types are written.
- **Importing every name** from a module, for bindings with many functions.
- **Running free functions later:** queued, rather than run inside a collection, for audio threads.
- **Structs:** how a pointer to a struct is written (`Feature*` here), and whether a struct can be copied as a whole.
- **Memory C owns:** reading an array C gives, such as a host's buffer of samples, through a pointer and a length, without copying it first.
- **Turning the FFI off:** whether it's off by default for embedded states and on for `build/lui`.
- **Library search paths** beyond pkg-config, and libraries next to the script: part of step 9.
- **Windows:** the generated call shapes, and finding libraries.
