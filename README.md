
## Grammar

```ebnf
program         → statement*
statement       → print | varDecl | assignment
print           → "print" expression
varDecl         → "var" IDENTIFIER "=" expression
assignment      → IDENTIFIER "=" expression

expression      → additive
additive        → multiplicative ( ("+" | "-") multiplicative )*
multiplicative  → primary ( ("*" | "/" ) primary)*
primary         → NUMBER | IDENTIFIER | "(" expression ")"
```

| Precedence | Operators | Associativity | Rule |
| --- | --- | --- | --- |
| 1 (lowest) | `+` `-` | left | `additive` |
| 2 (highest) | `*` `/` | left | `multiplicative` |

## Typing

The language is **dynamically typed**. Types belong to values, not variables: a variable can hold a value of any type, and can hold a value of a different type later.

```
var x = 5       // x holds an int
x = 0.5         // now x holds a double
```

Type errors, such as applying an operator to a type it doesn't support, are reported when the program runs.

### Built-in types

| Type | Description |
| --- | --- |
| `int` | 64-bit signed integer |
| `double` | 64-bit floating point |
| `table` | Lua-style table: maps any key to any value |

### Number literals

A number literal's type is decided by its form:

| Literal | Type |
| --- | --- |
| `5` | `int` |
| `5.0`, `5.`, `.5` | `double` |

### Arithmetic

Arithmetic follows Lua.

| Operation | Operands | Result |
| --- | --- | --- |
| `+` `-` `*` | both `int` | `int` |
| `+` `-` `*` | at least one `double` | `double`: the `int` is converted first |
| `/` | any | always `double`: `4 / 2` is `2.0` |

Because `/` always produces a `double`, division by zero follows IEEE 754 and is never an error: `1 / 0` is infinity, and `0 / 0` is NaN.

### Integer overflow

Integer arithmetic wraps around on overflow (two's complement). For example, adding 1 to the largest `int` gives the smallest `int`.

### Open questions

- **Comments:** the examples use `//`; Lua uses `--`