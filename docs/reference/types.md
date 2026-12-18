# Types and Operators

## Typing

The language is **dynamically typed**. Types belong to values, not variables: a variable can hold a value of any type, and can hold a value of a different type later.

```
var x = 5       # x holds an int
x = 0.5         # now x holds a double
```

Type errors, such as applying an operator to a type it doesn't support, are reported when the program runs.

## Built-In Types

| Type | Description |
| --- | --- |
| `nil` | The absence of a value |
| `bool` | `true` or `false` |
| `int` | 64-bit signed integer |
| `double` | 64-bit floating point |
| `string` | Immutable sequence of bytes |
| `buffer` | Mutable, growable sequence of bytes |
| `table` | Maps any key to any value |

There is no separate unsigned integer or byte type. An `int` holds any 64-bit pattern, and a byte is an `int` from 0 to 255 (see [Bitwise operations](#bitwise-operations)).

## Number Literals

A number literal's type is decided by its form:

| Literal | Type |
| --- | --- |
| `5`, `0xFF` | `int` |
| `5.0`, `5.`, `.5` | `double` |

## Arithmetic

| Operation | Operands | Result |
| --- | --- | --- |
| `+` `-` `*` | both `int` | `int` |
| `+` `-` `*` | at least one `double` | `double`: the `int` is converted first |
| `/` | any | always `double` |
| `%` | both `int` | `int` |
| `%` | at least one `double` | `double` |

`%` gives a result with the sign of the left operand:

| Expression | Result |
| --- | --- |
| `7 / 2` | `3.5` |
| `6 / 2` | `3.0` |
| `7 % 3` | `1` |
| `-7 % 3` | `-1` |

Division by zero follows IEEE 754 and is never an error: `1 / 0` is infinity, and `0 / 0` is NaN. Integer remainder by zero (`7 % 0`) is a runtime error.

There is no power operator. Exponentiation is the built-in function `pow (x, y)`.

## Integer Overflow

Integer arithmetic wraps around on overflow (two's complement). For example, adding 1 to the largest `int` gives the smallest `int`. The smallest `int` `% -1` gives `0`.

## Bitwise Operations

The bitwise operators are:

| Operator | Operation |
| --- | --- |
| `&` | AND |
| `\|` | OR |
| `^` | XOR |
| `~` | NOT (unary) |
| `<<` | shift left |
| `>>` | shift right |

Bitwise operators work on `int`s and treat them as 64-bit patterns. Any other operand, including a `double`, is a runtime error. For 32-bit patterns, mask with `x & 0xFFFFFFFF`.

Where signed and unsigned readings differ, the signed reading is used:

| Operation | Behavior |
| --- | --- |
| `>>` | arithmetic: copies the sign bit, so `-8 >> 1` is `-4` |
| `<` `>` `<=` `>=` | signed; a library function compares as unsigned |
| Printing | signed; hex formatting shows the bits |

Shifting by 64 or more moves every bit out: `<<` gives `0`, and `>>` gives `0`, or `-1` for a negative number. Shifting by a negative amount is a runtime error.

Integer literals can be written in hex, with digits in either case: `0xFF`. A hex literal gives an `int`'s 64 bits, so `0xFFFFFFFFFFFFFFFF` is `-1`. More than 64 bits is an error.

## Operator Precedence

From highest to lowest:

| Level | Operators | Associativity |
| --- | --- | --- |
| 1 (highest) | unary `-` `~` `not` | right |
| 2 | `*` `/` `%` | left |
| 3 | `+` `-` | left |
| 4 | `..` | right |
| 5 | `<<` `>>` | left |
| 6 | `<` `<=` `>` `>=` | left |
| 7 | `==` `!=` | left |
| 8 | `&` | left |
| 9 | `^` | left |
| 10 | `\|` | left |
| 11 | `and` | left |
| 12 | `or` | left |
| 13 (lowest) | `if` … `then` … `else` | right |

`&` `^` and `|` bind more loosely than `==`, so `x & mask == 0` means `x & (mask == 0)`. Write `(x & mask) == 0`.

`and`, `or` and `not` always give a `bool`: `5 or 0` is `true`. Their operands can be any type, and are tested by [truthiness](#truthiness).

`and` and `or` short-circuit: `a and b` doesn't evaluate `b` if `a` is falsy, and `a or b` doesn't evaluate `b` if `a` is truthy.

## Conditional Expressions

A conditional expression uses `if`, `then` and `else`:

```
var gain = if muted then 0.0 else level
var sign = if x < 0 then -1 elseif x > 0 then 1 else 0
```

- The `else` branch is required, so the expression always has a value.
- `elseif` chains further conditions.
- Only the chosen branch is evaluated.
- The condition is tested by [truthiness](#truthiness).
- There is no `end`. The `else` branch extends as far right as possible, so `if c then a else b + 1` means `if c then a else (b + 1)`. Use brackets to end it sooner: `(if c then a else b) + 1`.

At the start of a statement, `if` begins an `if` statement. Anywhere an expression is expected, it begins a conditional expression.

## Truthiness

Only `nil` and `false` are falsy. Every other value is truthy, including `0`, `0.0` and the empty string.

## Equality

| Operands | `==` is true when |
| --- | --- |
| two numbers | they have the same mathematical value, across `int` and `double`: `1 == 1.0` is true |
| two `nil`s | always |
| two `bool`s | they are the same |
| two `string`s | they contain the same bytes |
| different types | never: `0 == false` and `nil == false` are false |

NaN is not equal to anything, including itself. Comparing an `int` with a `double` is exact: the `int` is not rounded to a `double` first, so `9007199254740993 == 9007199254740992.0` is false.

## Ordering

`<` `>` `<=` `>=` work on two numbers, with the same exact `int`/`double` comparison as `==`, and on two strings, which compare byte by byte. Ordering any other combination, such as `nil < 1` or `true < false`, is a runtime error.

## Strings

A string is a sequence of bytes. It can contain any byte, including `0`.

Strings are **immutable**: once created, a string never changes. Operations such as concatenation create a new string.

### String Literals

A string literal is written in double quotes: `"hi"`. It can't contain a newline; use `\n` instead.

| Escape | Byte |
| --- | --- |
| `\n` | newline |
| `\t` | tab |
| `\\` | backslash |
| `\"` | double quote |

Any other backslash sequence is an error, as is a literal with no closing quote before the end of the line.

`print` writes a string's bytes as they are, without quotes.

### Concatenation

`..` joins two strings into a new string: `"ab" .. "cd"` is `"abcd"`.

A number on either side is converted to text, written the same way `print` writes it: `"gain = " .. 0.5` is `"gain = 0.5"`, `"n = " .. 3` is `"n = 3"`, and `1 .. 2` is `"12"`. Concatenating `nil` or a `bool` is a runtime error.

`..` binds more loosely than `+` and `-`, so `"n = " .. 1 + 2` is `"n = 3"`. It's right-associative: `a .. b .. c` is `a .. (b .. c)`.

`+` never concatenates: `"a" + "b"` is a runtime error.

## Buffers

A buffer is a **mutable**, growable sequence of bytes, used for building strings and for binary data. Appending writes into spare capacity, and a buffer can be converted to a string.

A buffer can reserve capacity ahead of time, and can be cleared without freeing its memory. Appending within reserved capacity, and clearing, never allocate.
