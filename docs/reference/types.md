# Types and Operators

## Typing

Lui is **statically typed**: every variable and expression has a type that's known before the program runs, and a variable keeps its type.

```
var x = 5       # x is an int
x = 7           # fine
x = 0.5         # error: x is an int, and 0.5 is a double
```

Type errors, such as applying an operator to a type it doesn't support, are found by the type checker before the program runs, and a program with one doesn't run at all. [](static-types.md) describes the type system in full.

## Built-In Types

| Type | Description |
| --- | --- |
| `nil` | The absence of a value, held only by an optional type such as `int?` |
| `bool` | `true` or `false` |
| `int` | 64-bit signed integer |
| `double` | 64-bit floating point |
| `string` | Immutable sequence of bytes |
| `[T]`, `[K: V]`, `{ name: T }` | Tables: an array, a map or a record. See [](static-types.md#tables) |
| `(A) -> R` | A function. See [](static-types.md#functions) |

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

There is no power operator. The `math` module has `pow`, and functions to round a `double` to an `int`: see [](math.md).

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

Bitwise operators work on `int`s and treat them as 64-bit patterns. Any other operand, including a `double`, is a type error. For 32-bit patterns, mask with `x & 0xFFFFFFFF`.

Where signed and unsigned readings differ, the signed reading is used:

| Operation | Behavior |
| --- | --- |
| `>>` | arithmetic: copies the sign bit, so `-8 >> 1` is `-4` |
| `<` `>` `<=` `>=` | signed |
| Printing | signed |

Comparing as unsigned and printing in hex need functions that don't exist yet. See [](open-questions.md).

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

`and`, `or` and `not` take `bool`s and give a `bool`. Any other operand, such as `5 or 0`, is a type error.

`and` and `or` short-circuit: `a and b` doesn't evaluate `b` if `a` is false, and `a or b` doesn't evaluate `b` if `a` is true.

## Conditional Expressions

A conditional expression uses `if`, `then` and `else`:

```
var gain = if muted then 0.0 else level
var sign = if x < 0 then -1 elseif x > 0 then 1 else 0
```

- The `else` branch is required, so the expression always has a value.
- `elseif` chains further conditions.
- Only the chosen branch is evaluated.
- The condition has to be a `bool`, and both branches have to give values of the same type.
- When the value is stored where its type is already known, such as a variable with a written type, a function's result or an argument, each branch only has to fit that type. In `var gain: double = if muted then 0 else level`, the `0` is an `int`, and it's stored as `0.0`. In `var name: string? = if found then key else nil`, one branch is a `string` and the other is `nil`, and both fit a `string?`.
- The condition narrows optionals in each branch, the same way an `if` statement does: `if name != nil then name else "none"` is a `string`. See [](static-types.md#optional-types-and-nil).
- There is no `end`. The `else` branch extends as far right as possible, so `if c then a else b + 1` means `if c then a else (b + 1)`. Use brackets to end it sooner: `(if c then a else b) + 1`.

At the start of a statement, `if` begins an `if` statement. Anywhere an expression is expected, it begins a conditional expression.

## Equality

`==` and `!=` compare two values of the same type:

| Operands | `==` is true when |
| --- | --- |
| two numbers | they have the same mathematical value, across `int` and `double`: `1 == 1.0` is true |
| two `bool`s | they are the same |
| two `string`s | they contain the same bytes |
| an optional and `nil` | the optional holds no value |
| two functions | they are the same function value |
| two tables | they are the same table: two tables with the same contents are different tables |

Comparing values of different types, such as `0 == false`, is a type error: it could never be true. So is comparing `nil` with a type that isn't optional, such as `1 != nil`.

NaN is not equal to anything, including itself. Comparing an `int` with a `double` is exact: the `int` is not rounded to a `double` first, so `9007199254740993 == 9007199254740992.0` is false.

## Ordering

`<` `>` `<=` `>=` work on two numbers, with the same exact `int`/`double` comparison as `==`, and on two strings, which compare byte by byte. Ordering any other combination, such as `1 < "2"` or `true < false`, is a type error.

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

A number on either side is converted to text, written the same way `print` writes it: `"gain = " .. 0.5` is `"gain = 0.5"`, `"n = " .. 3` is `"n = 3"`, and `1 .. 2` is `"12"`. Concatenating `nil` or a `bool` is a type error.

`..` binds more loosely than `+` and `-`, so `"n = " .. 1 + 2` is `"n = 3"`. It's right-associative: `a .. b .. c` is `a .. (b .. c)`.

`+` never concatenates: `"a" + "b"` is a type error.

### Taking Strings Apart

These built-in functions look inside a string. They find their way around it by **position**: how many bytes come before the place you mean. The first byte is at position 0, and `len (s)`, the number of bytes, is the position just past the last one.

| Call | Result |
| --- | --- |
| `len (s)` | how many bytes `s` has |
| `substr (s, from, to)` | the bytes from `from` up to, but not including, `to` |
| `find (s, part, from)` | the position where `part` first appears at or after `from`, or `-1` if it doesn't |
| `byte (s, i)` | the byte at `i`, an `int` from 0 to 255 |

Together, `find` and `substr` split a string in two:

```
var setting = "gain=0.5"
var equals = find (setting, "=", 0)                 # 4
print (substr (setting, 0, equals))                 # gain
print (substr (setting, equals + 1, len (setting))) # 0.5
```

1. `find` looks for `"="` from the start, and gives its position, 4.
2. The first `substr` takes positions 0 to 3. Position 4 isn't included, so the `=` is left out.
3. The second starts just after the `=`, and goes to the end of the string.

Because `to` isn't included, `to - from` is the length of the result, and `substr (s, i, i)` is an empty string.

A position outside the string is an error when the program runs: `substr ("abc", 2, 9)` stops with `substr from 2 to 9 is out of range for a string of length 3`.

### Characters

Text is stored as **UTF-8**, which writes each character as one to four bytes. The letters, digits and punctuation of English take one byte each, and other characters take more: `é` takes two, so `len ("é")` is 2. Cutting a string between those two bytes would leave half a character on each side.

These built-in functions keep characters whole:

| Call | Result |
| --- | --- |
| `next_char (s, i)` | the position where the character after the one at `i` starts, or `len (s)` after the last one |
| `prev_char (s, i)` | the position where the character before `i` starts |
| `char (code)` | the character with that Unicode code, as a string |

**Unicode** gives every character a number, its code: `a` is 97 and `é` is 233. `char (233)` is `"é"`.

To go through a string a character at a time, start at 0 and let `next_char` find each next position:

```
var word = "né!"
var i = 0
while i < len (word) do
    var after = next_char (word, i)
    print (substr (word, i, after))    # n, then é, then !
    i = after
end
```

`next_char` needs a character at `i`, and `prev_char` needs one before it, so `next_char (s, len (s))` and `prev_char (s, 0)` are errors when the program runs. So is `char` with a number that isn't a character's code.

