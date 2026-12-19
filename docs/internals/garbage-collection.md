# Garbage Collection

A script makes strings, tables and functions as it runs, and never says when it's done with them. The **garbage collector** finds the ones that can't be used any more, the **garbage**, and frees them. Without it, a script that runs for a long time would use more and more memory until it ran out.

This page explains how Lui's collector works: how it finds garbage, when it runs, and the one rule the interpreter has to follow so that it never frees something still in use. A compiled program has a collector of its own, which works the same way: [](#in-compiled-programs) explains what's different about it.

## Heap Objects

Memory that a running script allocates is in the **heap**. Each state has its own. The heap holds three kinds of **object**:

- **tables**
- **closures**, the values of functions that capture variables
- **cells**, the boxes that hold captured variables

Every object starts with the same small **header**:

| Field | What it's for |
| --- | --- |
| `next` | The next object in the heap's list of every object |
| `kind` | Table, closure or cell, so the collector knows how to free it |
| `marked` | Set while collecting, on objects that can still be reached |
| `fixed` | Never collected |

Strings aren't in the object list. They're in the string table, and each string has its own `marked` and `fixed` flags.

## Mark and Sweep

The collector is a **mark and sweep** collector. It works in two phases.

**Mark.** It starts from the **roots**, the values the interpreter can use directly:

- the call stack, which holds every local variable of every call in progress, and every value an expression is still using
- the global variables
- the last result returned to the host

It marks each object it finds there, then each object those objects refer to, and so on: a table's keys and values, a closure's captured values, a cell's value. When it runs out of objects to follow, every object that's marked can be reached.

**Sweep.** It walks the list of every object, and frees each one that isn't marked. Then it clears the marks, ready for next time. The string table is swept the same way.

Here's a small example. Before collecting, the global `a` refers to a table, which refers to another table. A third table was used once and dropped:

```{mermaid}
flowchart LR
    G["global a"] --> T1["table 1"]
    T1 --> T2["table 2"]
    T3["table 3"]
```

Marking starts at the global `a`, and marks table 1, then table 2. Nothing leads to table 3, so it stays unmarked, and the sweep frees it.

A **cycle**, two tables that refer to each other, is freed too when nothing else leads to it. Marking never reaches either table, so neither is marked.

### Marking Without Recursion

The simplest way to mark would be a function that marks an object, then calls itself on each object it refers to. But a script can build a linked list a million tables long, and that recursion would go a million levels deep and run off the end of the C++ stack. See [](stack-safety.md) for why that's a crash.

So marking uses a list of its own instead, the **gray list**: objects that are marked, but whose contents haven't been looked at yet. Marking an object adds it to the gray list. The collector then takes objects off the list one at a time and marks what each refers to, until the list is empty. A long chain of tables makes the list longer for a moment, but never makes the C++ stack deeper.

## When It Runs

Collecting takes time, so it shouldn't happen too often. It also can't happen just anywhere: it has to happen where the collector can see every value in use.

### Safe Points

The collector only runs at a **safe point**:

- when a script function is called
- at the start of each pass of a `while` loop

Every loop and every chain of calls goes through one of these, so a script can't run for long without reaching one.

### How Much Allocation Starts It

The heap counts the bytes in use. After each collection it sets a **threshold**: twice the bytes still in use, and at least 256 KB. At a safe point, the collector runs only if the bytes in use have reached the threshold.

So the amount of garbage collected each time grows with the amount of live data, and a script that keeps 10 MB of tables doesn't collect every few kilobytes. And code that doesn't allocate never reaches the threshold, so it never collects.

The host can turn automatic collection off, and call `collect()` at times it chooses. See [](../reference/memory.md).

## The Root Rule

The collector only sees values that are reachable from the roots. A value held only in a C++ local variable inside the interpreter isn't a root, so the collector can't see it.

That's a problem whenever the interpreter holds a value while it evaluates more code. Take this expression:

```lui
"left " .. make_right()
```

The interpreter evaluates the left side first, and gets the string `"left "`. Then it calls `make_right`. The call is a safe point, so the collector might run inside it. If the left string were only in a C++ variable, nothing would mark it, the sweep would free it, and the concatenation afterwards would read freed memory.

So the interpreter follows one rule:

> A value held in a C++ variable while more code is evaluated must be pushed on the call stack first.

The call stack is a root, so anything on it survives a collection. These places follow the rule:

| Expression or statement | What's pushed |
| --- | --- |
| A binary operator, like `a + b` or `a .. b` | the left side, while the right is evaluated |
| Indexing, `t[k]` | the table, while the key is evaluated |
| Assigning to an index, `t[k] = v` | the table and the key, while the value is evaluated |
| Updating an index, `t[k] += v` | the table, the key and the old value, while the value is evaluated |
| A table constructor, `{ [k] = v }` | the new table, and each key while its value is evaluated |
| A call, `f (x)` | the function, so a running closure is never collected |

Pushing every left side, even a number that the collector would ignore, is faster than checking whether it needs pushing. A push is a single store to memory, while a check is a branch the processor has to predict.

The interpreter doesn't push values that it only holds while allocating, because an allocation is never a safe point. Concatenating two strings, for example, holds both while it allocates the result, and no collection can happen in between.

## Strings in the Program

The syntax tree holds strings too: string literals, and the field names in `t.name`. The tree isn't a root, so the parser makes these strings **fixed**, and the collector never frees them. They live as long as the interpreter.

The same goes for the names of global variables. Strings made while the script runs, like the result of `"a" .. 1`, aren't fixed, and are freed like any other garbage.

## Where Memory Comes From

Every block of memory the heap uses comes from an **allocator**, an object with two functions: one that hands out a block of a given size, and one that takes it back. That includes objects, strings, the storage inside tables, and the string table itself. Every block is aligned to 16 bytes, so any value can be stored in it.

The host can give the state its own allocator, for example one that hands out memory from a pool reserved in advance. That matters for realtime threads, where asking the operating system for memory can take an unpredictable amount of time.

Only a few things don't come from the allocator, and none of them allocate while a script runs:

- the call stack, allocated once when the state is created
- the gray list, which keeps its size between collections
- the parser and the syntax tree

## In Compiled Programs

A program built with `lui --compile` has no interpreter and no state, so it carries its own collector, in the runtime library that's built into every binary. It marks and sweeps the same way, and collects at the same kind of safe points: where a function starts, and at the start of each pass of a `while` loop. Only a function or loop whose own code makes objects gets one, though. A loop that only does arithmetic on samples never stops to check, so it runs as fast as it would with no collector at all. Three more things are different.

### Every Object Says Where Its Pointers Are

In the interpreter, every value carries its type, so the collector can look at a value and tell whether it points to an object. Compiled code stores values without their types: an `int` is just 8 bytes, and so is a pointer to a string. The collector can't tell them apart by looking.

So every object starts with a **header**, and the header points to a **layout**: a small table, made by the compiler, that lists where in the object the pointers are. A closure's layout lists the captures that are pointers. A record's lists its fields that are strings, tables or functions. An array's says whether its elements are pointers, and a map's says whether its keys and its values are. A string has no layout, since it holds no pointers.

### Functions Keep Their Pointers in a Frame

Compiled code keeps most values in the processor's registers, where the collector can't see them. So a function that holds pointers also has a **frame**: an array of slots on its stack, linked into a chain with the frame of the function that called it. The collector walks the chain from the running function back to `main`, and marks what every slot points to. The frames and the globals that hold pointers are the roots.

A local variable that's a string or a table lives in its slot. A pointer that an expression is still working with, before it lands in a variable, only needs a slot if a call to a script function comes before it's used, since a call is where a collection can happen. Take the case from [](#the-root-rule), `"left " .. make_right()`. The left string is put in a slot before `make_right` is called, because `make_right` might collect. In `"left " .. name`, nothing can collect between reading the two strings, so neither goes in a slot. Making an object never collects, and neither do the built-in functions such as `print` and `len`.

A running function also needs its own closure, since that's where its captured variables are. The caller might not keep it anywhere: in `add (1) (2)`, the closure `add (1)` returns is called straight away. So a function that captures variables, and can collect while it runs, puts its own closure in a slot first.

Keeping a pointer in a slot is a single store. Values that aren't pointers, such as the numbers in a loop that processes samples, never use slots at all. A function that holds no pointers has no frame, so it costs nothing extra.

### Constants Are Never Collected

A string written in the program, or a function that captures nothing, is a constant built into the binary. It has a header like any other object, so the collector can read it, but the header says the object is **permanent**: the collector never marks it or frees it. That also keeps the collector from writing to it, which would crash, since constants are in memory the program can only read.

## Finding Mistakes

A missing push is a hard mistake to find. The script only goes wrong if a collection happens at exactly the wrong moment, and then it reads freed memory, which may still hold the right bytes and seem to work.

To make such mistakes show up, Lui can be built with `-DLUI_GC_STRESS=ON`. Then every safe point collects, whatever has been allocated. Running the tests in that build means every value that should have been pushed, and wasn't, is freed the first time the mistake is reached.

Running the same build under a memory checker, such as Guard Malloc on macOS, makes reading freed memory crash immediately, instead of seeming to work.

A compiled program collects at every safe point when the `LUI_GC_STRESS` environment variable is set while it runs:

```sh
build/lui --compile script.lui -o script
LUI_GC_STRESS=1 ./script
```

The compiler's tests run their programs that way too, to check that every pointer is in a slot.
