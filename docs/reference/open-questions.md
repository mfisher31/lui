# Open Questions

- **Integer division:** an operator, `//`, rounding down (`-7 // 2` is `-4`); or a function, `div (a, b)`, truncating toward zero to match `%`
- **Math functions:** built-in functions for what the operators don't cover: powers (`pow (x, y)`), turning a `double` into an `int` with a choice of rounding (`floor`, `round`), comparing `int`s as unsigned, and writing an `int` in hex. They'll be a module, `math`, that code imports. Which functions it has is open.
- **String literals:** more escape sequences, such as `\0`, `\r` and `\x41`; and whether single quotes are also allowed
- **Short string length:** the cut-off for interning
- **Coroutine syntax:** library functions (`coroutine.create`, `coroutine.resume`, `coroutine.yield`) or keywords built into the language (such as `yield`); and whether promises get an `await` keyword
- **Native compilation in a host:** `lui --compile` compiles a script, and the modules it imports, into a program of its own: Lui writes LLVM IR, and `clang++` builds it. A host can't run compiled code yet. Open:
  - **just in time:** compiling inside the host when a script loads, on a thread other than the audio thread, while the interpreter runs the script until the compiled code is ready. Some platforms don't allow it: iOS never does, and on macOS the host app needs permission, which a plugin gets only if the app it runs in has it
  - **ahead of time:** compiling scripts to a library when the host is built, so the host doesn't contain the code generator. It works everywhere, but scripts can't be changed while the host runs
  - linking the LLVM libraries instead of running `clang++`, which compiling just in time would need. They're a large dependency, so they would be a build option, with the interpreter always available
  - whether a bytecode virtual machine is still needed alongside the interpreter and compiled code
- **Variable arguments:** a `...` parameter that collects extra arguments, expands into a call's argument list to forward them, and is read with count and index functions, without allocating; a named rest parameter (`...rest`) holding the extra arguments as a table, which allocates on every call; or both. Also whether `...` and multiple return values (`return a, b`) come together
- **Methods and `self`:** how a function called through a table, as in `c.add (5)`, gets that table:
  - closures only: a function captures the table as a variable. Each object has its own closure for every method
  - a separate call syntax, `c:add (5)`, which passes `c` as the first argument
  - a hidden `self` in every function written into a table field
  - a `method` keyword: `method (n) ... end` gets a hidden `self`, the value before the `.` in the call, and `function` never does. Calling a method without an object is an error
  - a class type: its fields and methods are declared up front, so an instance stores its fields at fixed positions, and all instances share the methods. Also whether fields can be added later, and whether classes can inherit
- **Increments as expressions:** whether `++i` is allowed, and whether `i++` and `++i` have a value (the old and the new one). A newline doesn't end a statement, so with values, `x = y` followed by `++i` on the next line reads as `x = y++` unless `++` has to be on the same line as its variable
- **Counting loops:** the form of a loop that counts, and whether its end is included:
  - `for i = 0, n do ... end`, with a rule for whether `n` is included
  - `for i in range (n) do ... end`, where `range (n)` counts 0 to n - 1, `range (a, b)` counts a to b - 1, and `range (a, b, step)` counts by `step`. The parser treats it as part of the loop, not as a function call, so nothing is allocated
  - an inclusive form next to `range`, for loops that name both ends, such as counting down to 0: `irange (len (t) - 1, 0, -1)`, or `upto (1, 10)` and `downto (len (t) - 1, 0)`, which put the direction in the name and need no step for counting by 1
  - a C-style loop, `for (var i = 0; i < n; i++)`

  Also whether the counter can be a `double`. Adding a fractional step over and over builds up rounding error, so `0.1` added ten times is `0.9999999999999999`, and a loop to `1.0` can stop one value short. Calculating each value as `start + i * step` keeps the ends exact. Otherwise counters are ints only, and a loop over fractions calculates them: `var x = i / 10`. In every form, each pass gets a new loop variable, the ends and step are evaluated once before the first pass, and assigning to the loop variable doesn't change the count
- **Inferring a function's result type:** leaving it out and letting the type checker work it out from the function's `return`s, so a function that builds a record doesn't have to write the record's whole type. A function without a result type returns no value, so inference would need its own marker, such as `: auto`. It also makes a function's type harder to see from its first line, and can turn a mistake in one function into an error in the code that calls it
- **A type name as a constructor:** `Person { name = "michael", age = 44 }`, which checks the fields against `Person` without a function that only returns them. It overlaps with methods and classes, so it would be decided along with them
- **Making an array at full size:** an array only grows one element at a time, by storing at `len (a)`, and growing past the room it has allocates. Audio code can't allocate while it processes sound, so it needs to make its arrays at full size ahead of time. That could be a function, such as `array (512, 0.0)` for 512 zeros, or a way to write a length in the type. The plan for calling C has fixed-size arrays, such as `[float, 256]`, which are never on the heap: see [](../plans/ffi.md)
- **Buffers:** the plan for calling C has arrays of C's types, such as `[float]`, and fixed-size arrays. What's still open here is a block of audio samples with a fixed length, stored as 32- or 64-bit floating point numbers and read and written as `double`s, so a script can work on samples its host hands it without copying them into an array first. What it's called, how its type is written, and how the sample size is chosen. Also whether there's a separate growable sequence of bytes, for building strings and for binary data, that can reserve room ahead of time and be cleared without freeing its memory, so that adding to it doesn't allocate
- **Removing a map key:** a map's value type is never `nil` unless it's optional, so storing `nil` can't remove a key. A function such as `remove (m, k)` could, and could give back the value it removed
- **Walking a table:** how a loop visits every entry of a table, including keys outside the array part:
  - loops built into the language: `for v in t` (the array part's values, in order), `for i, v in t` (its indexes and values) and `for k, v in pairs (t)` (every key, the array part first, then the rest in no set order). The interpreter walks the table's storage directly, with no function calls and nothing allocated
  - a function, `next (t, k)`, that gives the key after `k`, or `nil` after the last one, used with `while`. It keeps no position of its own, so any number of loops can walk one table at once. The value takes a second lookup, `t[k]`
  - a function, `keys (t)`, that returns a new array of the keys. It's simple, but it allocates a table on every call
  - an assignment as a `while` condition, `while k = next (t, k) do`, which runs while the assigned value isn't `nil`. Assignment is otherwise a statement with no value, and `=` in a condition is easily mistaken for `==`
  - loops that call a function for each step until it returns `nil`, so scripts can write their own iterators. Each step is a script call, and the function usually needs a closure to remember its position

  Also what happens when a loop changes the table it's walking: changing values of existing keys is safe, and adding or removing keys needs a rule
- **Memory management with static types:** how memory is freed once every type is known ahead of time:
  - keep the tracing garbage collector. It pauses the script while it runs, and compiled code needs to tell it where pointers are kept
  - **reference counting:** each object counts the references to it, and is freed the moment the count reaches 0. There are no pauses, and the type checker can leave out most of the counting. Objects that refer to each other in a loop never reach 0, so they need weak references, which don't count, or a small collector just for loops
  - **value semantics:** tables and records behave like numbers: assigning one makes an independent copy, made lazily, only when one of them changes. Nothing is ever shared, so reference counting always works. Sharing on purpose needs an explicit reference type
  - **ownership:** every value has exactly one owner, and is freed when its owner goes out of scope. Other code borrows it, and the type checker proves no borrow outlives the owner. There are no pauses and no counting, but the rules are the hardest to learn and to implement

  Also whether a `scoped` keyword frees or closes a value at the end of its block, whichever way memory is managed
- **An `any` type:** a type that can hold a value of any type, for values from the host or from data read while running. Using one needs a check while running, such as `x is double`. Without it, every value's type is always known
- **Generic functions:** functions that work on any element type, such as one `reverse` for `[int]` and `[string]`, written with a type parameter: `function reverse<T> (a: [T]): [T]`. Without them, only built-in functions such as `len` work on any array
