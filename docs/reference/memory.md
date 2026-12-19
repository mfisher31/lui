# Memory Management

Memory is managed by a **tracing garbage collector**. A script never frees anything itself. This page describes the interpreter's collector. A compiled program has one of its own, which works the same way but collects at 4 MB rather than 256 KB, and no host controls it: see [](../internals/garbage-collection.md#in-compiled-programs). Strings, tables and functions are freed by the collector once nothing can reach them any more, and an object that can still be reached is never freed.

## What Can Be Reached

A value can be reached if the script could still use it:

- It's in a global variable.
- It's in a local variable, or a parameter, of a function that hasn't returned yet.
- A function that can be reached captured it.
- It's a key or a value in a table that can be reached.
- It's part of an expression that is still being evaluated.

Everything else is garbage. Two tables that refer to each other, but that nothing else refers to, are garbage too, and are freed together.

```lui
var keep = { "kept" }

function make(): int
    var temp = { "made", "then dropped" }
    return len (temp)
end

make()
```

After `make` returns, its table can't be reached: `temp` was a local, and its function has returned. The table in `keep` can be reached through the global, so it stays.

Strings written in a program's text, like `"kept"` above, are never collected: they live as long as the state that ran them.

## When Collection Runs

Collection only runs at a **safe point**: when a script function is called, and at the start of each pass of a `while` loop. It runs there only when enough memory has been allocated since the last collection. The amount is twice the memory still in use after that collection, and at least 256 KB.

So code that doesn't allocate never collects. A loop that only does arithmetic on numbers runs without the collector ever starting, however long it runs.

## Control from the Host

The host program, the C++ program running Lui, controls collection with three functions on its `lui::State`:

| Function | What it does |
| --- | --- |
| `collect()` | Collects now, whatever has been allocated |
| `set_automatic_collection (on)` | Turns collection at safe points on or off. It's on by default. |
| `memory_in_use()` | The bytes in use for strings, tables, functions and their contents |

A collection pauses the script until it finishes, and the pause grows with the amount of memory still in use. A host with a realtime thread, such as an audio thread, can turn automatic collection off on that thread and call `collect()` itself at times it chooses, for example between audio blocks. With automatic collection off, memory only shrinks when `collect()` is called.

Every block of memory comes from an allocator the host can supply when it creates the state. Each block is aligned to 16 bytes.
