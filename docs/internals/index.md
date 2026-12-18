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

## Implementation notes

These aren't part of the language.

- **Values** are a tag plus 8 bytes: a number, a bool, or a pointer to a heap object. Copying a value never copies a string or table.
- **A string** is one heap block: a header (length, hash) followed directly by its bytes and a terminating `0` byte. That's one allocation per string and no extra pointer to follow.
- **Strings are interned** by a string table: there is only ever one copy of each string, so equality is a pointer comparison and table lookups with string keys are fast. A string's hash is calculated once, when it's created.
- **Each interpreter owns its string table.** Until there is a garbage collector, the table owns every string and frees them all when the interpreter is destroyed.
- **Script calls nest on the C++ stack** in the tree-walking interpreter. Each call checks how much of the running thread's stack is left, and throws `stack overflow` when less than 128 KB remains, or half of what was left when the script started, on a small stack. That room is for the code that runs between two calls, native functions, and throwing the error. A release build uses under 1 KB per script call, and a debug build about 5 KB.
- **The syntax tree is at most 200 nodes deep.** Each node stores its height, and the parser checks it as each node is made, so a long chain such as `a + a + ...`, built by a loop without recursion, is limited as well. The resolver, the interpreter and the tree's destructor all recurse over the tree, and this keeps them safe without checks of their own. The parser's own recursion is limited to 200 levels too, and it checks the thread's stack the same way calls do, because each parenthesis goes through all twelve precedence levels: 200 of them take about 400 KB in a release build.
- **Planned:** with the garbage collector, the header gains GC information, and only short strings are interned. Long strings compare by content, and their hash is calculated the first time it's needed.
