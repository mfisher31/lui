# Open questions

- **Comments:** `//` or `--`. The examples use `//`
- **Integer division:** an operator, `//`, rounding down (`-7 // 2` is `-4`), which rules out `//` for comments; or a function, `div (a, b)`, truncating toward zero to match `%`
- **Shifting by 64 or more, or by a negative amount:** mask the amount to its low 6 bits (`n & 63`), or give `0`
- **String literals:** more escape sequences, such as `\0`, `\r` and `\x41`; and whether single quotes are also allowed
- **Short string length:** the cut-off for interning
- **Coroutine syntax:** library functions (`coroutine.create`, `coroutine.resume`, `coroutine.yield`) or keywords built into the language (such as `yield`); and whether promises get an `await` keyword
- **Native compilation:** ahead of time, before the program runs, or just in time, while it runs; and the code generator, such as LLVM
- **Variable arguments:** a `...` parameter that collects extra arguments, expands into a call's argument list to forward them, and is read with count and index functions, without allocating; a named rest parameter (`...rest`) holding the extra arguments as a table, which allocates on every call; or both. Also whether `...` and multiple return values (`return a, b`) come together
