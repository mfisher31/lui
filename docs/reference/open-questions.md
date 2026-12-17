# Open questions

- **Integer division:** an operator, `//`, rounding down (`-7 // 2` is `-4`); or a function, `div (a, b)`, truncating toward zero to match `%`
- **Shifting by 64 or more, or by a negative amount:** mask the amount to its low 6 bits (`n & 63`), or give `0`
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
