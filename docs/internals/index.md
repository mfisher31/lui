# Internals

## Execution

A program is parsed into a syntax tree, which the type checker checks, and then run by one of three execution engines:

| Stage | Engine | Status |
| --- | --- | --- |
| 1 | Tree-walking interpreter: runs the syntax tree directly | in progress |
| 2 | Bytecode virtual machine: the syntax tree is compiled to bytecode, which a register-based VM runs. Instructions name their operands' registers directly, such as `ADD r1, r2, r3` | planned |
| 3 | Native compilation: the syntax tree is translated to LLVM IR, which clang builds into a binary | started: everything the type checker covers |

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
    State->>State: parse and type check
    State->>State: keep the program
    create participant Interpreter
    State->>Interpreter: create
    State->>+Interpreter: run(program)
    Interpreter-->>-State: result
    State-->>-Console: done
    deactivate Console
```

All three engines run every program with the same results.

The native compiler (`src/compiler.cpp`) writes **LLVM IR**, the text form of the code LLVM optimizes and turns into machine code, and `clang++` builds it into a binary together with a small runtime library. The runtime prints values and reports runtime errors, and it does the few operations where LLVM's own instructions follow different rules than Lui, such as shifting by 64 or more, or comparing an `int` with a `double` exactly. A function value is a pointer to its **closure**: a small block of memory that holds the address of the function's code, followed by the variables it captured. Every compiled function takes its closure as a hidden first argument, which is how it reaches those variables. A captured variable that can change, or that more than one closure shares, lives in a **cell**, a separate block that each closure points to, so a change made through one closure is seen by all of them. A string is a pointer to a block that holds its length, followed by its bytes. A string written in the script is a constant built into the binary, and `..` makes a new block. An optional `string`, or an optional function, uses the null pointer for `nil`, since a real pointer is never null. An optional `int`, `double` or `bool` has no spare value like that, so it's a pair: a flag saying whether there's a value, then the value. A variable is stored as the type it was declared with, so where the type checker has narrowed an optional, the compiler reads the optional and takes the value out of it. An array is its length, how many elements there's room for, and a pointer to the elements, which sit one after another. Reading an element checks the index against the length and then reads memory directly, and storing at the length makes the array grow, with room for more made ahead of time. A record is its fields one after another, so reading `voice.freq` is a single read at a fixed position. A map is a hash table in the runtime library, which keeps each key's value in a slot of 16 bytes, enough for any value. Compiled code never frees closures, cells, strings or tables yet, so a script that creates many of them keeps growing until it ends. Each later engine is another pass over the same syntax tree, so the scanner, parser and syntax tree are shared by all of them.

## Type Checking

The **type checker** (`src/checker.cpp`) walks the syntax tree after the resolver, and works out the type of every expression. It runs before any engine sees the program, so an engine never has to check a type: by the time a program runs, every type is known to fit.

Three things make it work:

- **Each type is made once.** The state's type table (`src/types.hpp`) holds every type that's been used, such as `int?` or `(double) -> double`, and asking it for one that already exists returns the same object. So two types are the same exactly when they're the same object, and comparing types is comparing two pointers.
- **The checker leaves notes in the tree.** An `int` stored where a `double` is expected has to be converted while the program runs. The checker knows where that happens, so it marks those places in the syntax tree, such as a `var` declaration or a function's `double` parameters. The engine converts the value wherever it finds a mark, and nowhere else.
- **A failed check changes nothing.** The checker collects what a program declares, its globals and type names, on the side. They're added to the state's types only once the whole program has checked. A program with a type error doesn't run, so it mustn't declare anything either.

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
- **Only `State` is public.** A host includes `<lui/state.hpp>`, which declares `State` and nothing else from the implementation. Everything inside, including values, tables and the engines, is in `State::Impl`, which only Lui's own code can see. That's called a **d-pointer**: the public class holds a pointer to a private one. It lets the inside change without changing what hosts compile against.

Coroutines are implemented with the bytecode virtual machine. Its call frames are stored on the heap, so suspending a coroutine only means saving its frames. The tree-walking interpreter runs on the C++ call stack, which can't be suspended in the middle of a script call.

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
