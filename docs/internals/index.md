# Internals

## Execution

A program is parsed into a syntax tree, and then run by one of three execution engines:

| Stage | Engine | Status |
| --- | --- | --- |
| 1 | Tree-walking interpreter: runs the syntax tree directly | in progress |
| 2 | Bytecode virtual machine: the syntax tree is compiled to bytecode, which a register-based VM runs. Instructions name their operands' registers directly, such as `ADD r1, r2, r3` | planned |
| 3 | Native compilation: the syntax tree is compiled to machine code | planned |

```mermaid
---
title: Console - Run Script File
---
sequenceDiagram
    participant Console
    participant Parser
    activate Console
    create participant Interpreter
    Console->>Interpreter: create
    Console->>+Parser: parse(code, interp.strings())
    Parser-->>-Console: program
    Console->>+Interpreter: run(program)
    deactivate Interpreter
    deactivate Console
```

All three engines run every program with the same results. Each later engine is another pass over the same syntax tree, so the scanner, parser and syntax tree are shared by all of them.

Coroutines are implemented with the bytecode virtual machine. Its call frames are stored on the heap, so suspending a coroutine only means saving its frames. The tree-walking interpreter runs on the C++ call stack, which can't be suspended in the middle of a script call.

## Implementation Notes

These aren't part of the language.

- **Values** are a tag plus 8 bytes: a number, a bool, or a pointer to a heap object. Copying a value never copies a string or table.
- **A string** is one heap block: a header (length, hash, and two flags for the garbage collector) followed directly by its bytes and a terminating `0` byte. That's one allocation per string and no extra pointer to follow.
- **Strings are interned** by a string table: there is only ever one copy of each string, so equality is a pointer comparison and table lookups with string keys are fast. A string's hash is calculated once, when it's created.
- **Each interpreter owns its string table and its heap.** The garbage collector frees strings and objects that can't be reached any more. See [](garbage-collection.md).
- **Variables are found by number, not by name.** The resolver gives each local variable a slot, a numbered place in its function's frame, so reading a local is reading an array element. Globals can't be numbered that way, because a program run later can define more of them. So the interpreter numbers each global when it's first defined, and each place in the code that uses a global looks up its number by name the first time it runs and keeps it. Every use after that is an array element too: there's one name lookup per place in the code, not one per use.
- **Deep code is an error, not a crash.** Syntax trees are at most 200 levels tall, and the parser and interpreter check how much of the thread's stack is left. See [](stack-safety.md).
- **Planned:** only short strings are interned. Long strings compare by content, and their hash is calculated the first time it's needed.

```{toctree}
:hidden:

stack-safety
garbage-collection
```
