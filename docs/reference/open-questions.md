# Open Questions

- **Integer division:** an operator, `//`, rounding down (`-7 // 2` is `-4`); or a function, `div (a, b)`, truncating toward zero to match `%`
- **String literals:** more escape sequences, such as `\0`, `\r` and `\x41`; and whether single quotes are also allowed
- **Short string length:** the cut-off for interning
- **Coroutine syntax:** library functions (`coroutine.create`, `coroutine.resume`, `coroutine.yield`) or keywords built into the language (such as `yield`); and whether promises get an `await` keyword
- **Native compilation:** ahead of time, before the program runs, or just in time, while it runs; and the code generator, such as LLVM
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
- **Walking a table:** how a loop visits every entry of a table, including keys outside the array part:
  - loops built into the language: `for v in t` (the array part's values, in order), `for i, v in t` (its indexes and values) and `for k, v in pairs (t)` (every key, the array part first, then the rest in no set order). The interpreter walks the table's storage directly, with no function calls and nothing allocated
  - a function, `next (t, k)`, that gives the key after `k`, or `nil` after the last one, used with `while`. It keeps no position of its own, so any number of loops can walk one table at once. The value takes a second lookup, `t[k]`
  - a function, `keys (t)`, that returns a new array of the keys. It's simple, but it allocates a table on every call
  - an assignment as a `while` condition, `while k = next (t, k) do`, which runs while the assigned value isn't `nil`. Assignment is otherwise a statement with no value, and `=` in a condition is easily mistaken for `==`
  - loops that call a function for each step until it returns `nil`, so scripts can write their own iterators. Each step is a script call, and the function usually needs a closure to remember its position

  Also what happens when a loop changes the table it's walking: changing values of existing keys is safe, and adding or removing keys needs a rule
