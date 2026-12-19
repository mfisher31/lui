# Internals

## Execution

A program is parsed into a syntax tree, which the resolver and the type checker go over, and then run by one of three execution engines:

| Stage | Engine | Status |
| --- | --- | --- |
| 1 | Tree-walking interpreter: runs the syntax tree directly | built: runs everything the type checker allows |
| 2 | Bytecode virtual machine: the syntax tree is compiled to bytecode, which a register-based VM runs. Instructions name their operands' registers directly, such as `ADD r1, r2, r3` | planned |
| 3 | Native compilation: the syntax tree is translated to LLVM IR, which clang builds into a binary | built: compiles everything the type checker allows except calls to built-in modules' functions, and doesn't check for stack overflow yet |

```mermaid
---
title: Console - Run Script File
---
sequenceDiagram
    participant Console
    activate Console
    create participant State
    Console->>State: create
    Console->>+State: run_file(path)
    State->>State: parse
    State->>State: load the modules it imports
    State->>State: resolve and type check
    State->>State: keep the program
    create participant Interpreter
    State->>Interpreter: create
    State->>Interpreter: run each module not run yet
    State->>+Interpreter: run(program)
    Interpreter-->>-State: result
    State-->>-Console: done
    deactivate Console
```

Every engine has to give the same results for every program. The compiler's tests check that: each program they compile is run by the interpreter too, and both have to print the same.

The native compiler (`src/compiler.cpp`) writes **LLVM IR**, the text form of the code LLVM optimizes and turns into machine code, and `clang++` builds it into a binary together with a small runtime library. The runtime prints values and reports runtime errors, and it does the few operations where LLVM's own instructions follow different rules than Lui, such as shifting by 64 or more, or comparing an `int` with a `double` exactly. A function value is a pointer to its **closure**: a small block of memory that holds the address of the function's code, followed by the variables it captured. Every compiled function takes its closure as a hidden first argument, which is how it reaches those variables. A captured variable that can change, or that more than one closure shares, lives in a **cell**, a separate block that each closure points to, so a change made through one closure is seen by all of them. A string is a pointer to a block that holds its length, followed by its bytes. A string written in the script is a constant built into the binary, and `..` makes a new block. An optional `string`, or an optional function, uses the null pointer for `nil`, since a real pointer is never null. An optional `int`, `double` or `bool` has no spare value like that, so it's a pair: a flag saying whether there's a value, then the value. A variable is stored as the type it was declared with, so where the type checker has narrowed an optional, the compiler reads the optional and takes the value out of it. An array is its length, how many elements there's room for, and a pointer to the elements, which sit one after another. Reading an element checks the index against the length and then reads memory directly, and storing at the length makes the array grow, with room for more made ahead of time. A record is its fields one after another, so reading `voice.freq` is a single read at a fixed position. A map is a hash table in the runtime library, which keeps each key's value in a slot of 16 bytes, enough for any value. Compiled programs have a garbage collector of their own, which [](garbage-collection.md#in-compiled-programs) explains. The modules a script imports are compiled into the same binary, and their top-level code runs before the script's, in the order the interpreter would run them. Each later engine is another pass over the same syntax tree, so the scanner, parser and syntax tree are shared by all of them.

## Type Checking

The **type checker** (`src/checker.cpp`) walks the syntax tree after the resolver, and works out the type of every expression. It runs before any engine sees the program, so an engine never has to check a type: by the time a program runs, every type is known to fit.

Three things make it work:

- **Each type is made once.** The state's type table (`src/types.hpp`) holds every type that's been used, such as `int?` or `(double) -> double`, and asking it for one that already exists returns the same object. So two types are the same exactly when they're the same object, and comparing types is comparing two pointers.
- **The checker leaves notes in the tree.** An `int` stored where a `double` is expected has to be converted while the program runs. The checker knows where that happens, so it marks those places in the syntax tree, such as a `var` declaration or a function's `double` parameters. The engine converts the value wherever it finds a mark, and nowhere else.
- **A failed check changes nothing.** The checker collects what a program declares, its globals and type names, on the side. They're added to the state's types only once the whole program has checked. A program with a type error doesn't run, so it mustn't declare anything either.

## Modules

A module's names are kept apart from every other file's by renaming them. The **resolver** (`src/resolver.cpp`) renames each top-level name of a module to a global whose name starts with the module's: `lowpass`, at the top level of `filters.biquad`, becomes the global `filters.biquad.lowpass`. In a file that imports the module, `biquad.lowpass`, and a `lowpass` brought in with `from`, become that same global.

After the resolver, a module's names are ordinary globals. The type checker, the interpreter and the compiler don't know modules exist, and calling a module's function costs the same as calling any other.

The state loads modules (`src/state.cpp`). Before resolving a file, it loads each module the file imports: it reads the module's source, loads the modules that one imports, then resolves and type checks it. A list of the modules being loaded catches a circle: a module that's already on the list is importing itself, through the others. Loaded modules are kept by name, so each loads once, and they run in the order they finished loading, which puts each one after the modules it imports.

Error messages show a name the way the file that declares it writes it: `'x'`, not `'broken.x'`.

## Built-in Modules

A built-in module is a module written in C++. Its parts are described in `src/builtins.hpp`, and the modules every state has are listed in `standard_library()`, in `src/library.cpp`.

### Writing One

A `BuiltinModule` is a name, a list of functions and a list of constants. Each function, a `BuiltinFunction`, has three parts:

- **Its name** within the module: `twice` for `demo.twice`.
- **Its type**, written as it is in Lui: `"(double) -> double"`. The state parses it with the parser and works out what it means with the type checker, so it's written the way scripts write types.
- **The C++ the interpreter runs.** It gets the arguments as `Value`s of the types the type says, and returns the result. An `int` argument for a `double` parameter has already been converted.

Put together, a module with one function:

```cpp
BuiltinModule demo_module() {
    return { "demo", {
        { "twice", "(double) -> double",
          +[] (State::Impl&, std::span<const Value> args) -> Value { return args[0].as_double() * 2; } },
    }, {} };
}
```

Listing it in `standard_library()` gives it to every state. The `+` before the lambda turns it into a plain function pointer, which is what `call` holds.

To **overload** a function, list its name again with another type. To add a **constant**, list a `BuiltinConstant`: a name and a `Value`, which has to be a `bool`, an `int` or a `double`.

The state checks a module as it's added, and throws `std::logic_error` if a type doesn't parse or isn't a function type, if a name is both a function and a constant, or if a function is listed twice with the same type. These are mistakes in Lui's own C++, not in a script, so they're found the first time any state is made.

### How Calls Work

Adding a module loads it the way a module file is loaded, except that there's no code to check or run. The resolver sees it as one more loaded module, so `import`, `from` and renaming work as they do for files: `demo.twice` is a global named `demo.twice`.

The type checker gives that global the type `builtin`, and keeps the list of its forms. A call to it is checked by choosing a form for its arguments, and the checker records the choice in the `Call` node, along with which arguments are `int`s to convert to `double`s. The interpreter sees the recorded function and calls it straight away, without looking anything up.

A constant is a global holding its value in the interpreter. The compiler writes the value itself wherever the constant is used.

Compiled programs can't call built-in functions yet, since the C++ is part of `lui`, not of the program. Once the compiler's runtime is a library that compiled programs link, each built-in function will also have a C symbol for compiled code to call.

## C Functions

An `extern` block declares C functions (see [](../reference/c-functions.md)). Each one goes through the stages like this:

- **The resolver** treats each function's name as a top-level name of its file, so a module's C functions are renamed like its other names, and can be exported.
- **The state** looks up each function's address with `dlsym` when the file is loaded, before the file is checked, and keeps it in the declaration. A missing function is an error before anything runs.
- **The type checker** gives each function a function type, and checks calls to it like calls to any function. It records the declaration in each `Call` node that calls it, along with which `int` arguments become `double`s.
- **The interpreter** calls the address it finds in the `Call` node.
- **The compiler** declares the function in its LLVM IR, by its C name, and calls it directly.

The interpreter knows a C function's type only from its declaration, so it can't call it through a function pointer type written for that type. `src/ffi.cpp` has one pointer type that fits every C function with up to 8 `int` or `bool` parameters and 8 `double` ones. On arm64, and on x86-64 outside Windows, ints and doubles are passed in two separate sets of registers, each filled in order. The interpreter puts each argument in the next slot of one of two arrays, then calls through a pointer type that takes all 16, so every register is filled and the function reads the ones it uses. There are two such types, one for each kind of result: an `int` or `bool`, or a `double`. A function with no result is called through the first.

Calling a function through a pointer of another type is undefined behaviour in C++. This works because the compiler building Lui can't see the function being called, since its address only comes from `dlsym` while the program runs, and so it follows the calling rules exactly. That's why it's in a file of its own.

## The State and the Engines

An **engine** is the part that runs a program. Running a program also needs a lot that has nothing to do with how it's run: the global variables, the memory, the garbage collector, the string table, and the values of the calls in progress. All of that lives in a **state**, `lui::State`. An engine holds nothing of its own: it's made for one run, works on the state it's given, and is thrown away afterwards.

Keeping the two apart is what lets more than one engine exist. The bytecode virtual machine will be a second engine over the same state, so a global defined by one engine is there for the other, and the same collector frees the memory either one allocates.

```mermaid
flowchart TB
    Host["Host program"] -->|"run (code)"| State
    subgraph State["lui::State"]
        Globals["Globals"]
        Heap["Heap and garbage collector"]
        Strings["String table"]
        Stack["Call stack"]
        Programs["Kept programs"]
    end
    State --> Interpreter["Tree-walking interpreter"]
    State -.-> VM["Bytecode VM (planned)"]
```

A few parts of the state are worth knowing about:

- **The types.** The state keeps the type of every global, and every name declared with `type`, so a later program is checked against what earlier ones declared.

- **The call stack** holds the values of every call in progress: each function's parameters and local variables, one call after another, and the values expressions are still using. The garbage collector reads it to find what's still in use. While an engine runs, it keeps its own copy of where the stack's top is, which is faster to reach, and writes it back wherever the collector can run.
- **Kept programs.** A function value points into the syntax tree it was written in. So the state keeps every program it runs, as long as it exists. A function defined by one call to `run` can be called by a later one, even if the code was a temporary string.
- **Only `State` is public**, along with `Allocator`, the interface a host implements to give a state its memory. A host includes `<lui/state.hpp>`, and `<lui/allocator.hpp>` if it supplies an allocator. Neither declares anything else from the implementation. Everything inside, including values, tables and the engines, is in `State::Impl`, which only Lui's own code can see. That's called a **d-pointer**: the public class holds a pointer to a private one. It lets the inside change without changing what hosts compile against.

Coroutines are planned for the bytecode virtual machine. Its call frames will be stored on the heap, so suspending a coroutine will only mean saving its frames. The tree-walking interpreter runs on the C++ call stack, which can't be suspended in the middle of a script call.

## Implementation Notes

These aren't part of the language.

- **Values** are a tag plus 8 bytes: a number, a bool, or a pointer to a heap object. Copying a value never copies a string or table.
- **A string** is one heap block: a header (length, hash, and two flags for the garbage collector) followed directly by its bytes and a terminating `0` byte. That's one allocation per string and no extra pointer to follow.
- **Strings are interned** by a string table: there is only ever one copy of each string, so equality is a pointer comparison and table lookups with string keys are fast. A string's hash is calculated once, when it's created.
- **Each state owns its string table and its heap.** The garbage collector frees strings and objects that can't be reached any more. See [](garbage-collection.md).
- **Variables are found by number, not by name.** The resolver gives each local variable a slot, a numbered place in its function's frame, so reading a local is reading an array element. Globals can't be numbered that way, because a program run later can define more of them. So the interpreter numbers each global when it's first defined, and each place in the code that uses a global looks up its number by name the first time it runs and keeps it. Every use after that is an array element too: there's one name lookup per place in the code, not one per use.
- **Deep code is an error, not a crash.** Syntax trees are at most 200 levels tall, and the parser and interpreter check how much of the thread's stack is left. See [](stack-safety.md).
- **Planned:** only short strings are interned. Long strings compare by content, and their hash is calculated the first time it's needed.

```{toctree}
:hidden:

stack-safety
garbage-collection
```
