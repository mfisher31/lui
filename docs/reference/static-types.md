# Static Types

**Status:** planned. This page describes the type system Lui is moving to. The language as it runs today is described in [](types.md).

## What a Static Type Is

A **type** says what kind of value something is: an `int`, a `string`, a table of numbers. In Lui, every variable, parameter and expression has a type that's known before the program runs, and it never changes. That's what **static** means here: fixed, and known from the program's text alone.

```
var count = 0         # count is an int, and always will be
count = count + 1     # fine
count = "many"        # error: count is an int, and "many" is a string
```

The last line is an error before anything runs, not when that line is reached.

Static types are there for two reasons:

- **Errors are found early.** A program with a type error doesn't run at all. For an audio patch, that means a mistake is reported when the patch loads, instead of halfway through processing sound.
- **Programs run faster.** When the type of every value is known ahead of time, the engine doesn't have to check it while running, and values can be stored in the smallest, simplest form. See [](#how-values-are-stored).

## Checking Before Running

Running a program takes four steps:

1. The **parser** reads the text and builds a syntax tree.
2. The **resolver** works out which declaration each name refers to.
3. The **type checker** works out the type of every expression, and reports any that don't fit together.
4. An engine runs the program.

If step 3 finds an error, step 4 never happens. Nothing in the program runs, not even the parts before the error.

## The Types

| Type | Values | Example |
| --- | --- | --- |
| `bool` | `true` or `false` | `true` |
| `int` | a 64-bit signed integer | `42` |
| `double` | a 64-bit floating-point number | `0.5` |
| `string` | an immutable sequence of bytes | `"osc"` |
| `[T]` | an **array**: a list of values of type `T`, numbered from 0 | `{ 60, 64, 67 }` is `[int]` |
| `{K: V}` | a **map**: values of type `V`, looked up by keys of type `K` | `{ ["osc"] = 0.5 }` is `{string: double}` |
| `{ name: T, ... }` | a **record**: a fixed set of named fields, each with its own type | `{ freq = 440.0 }` is `{ freq: double }` |
| `(A, B) -> R` | a **function** taking an `A` and a `B`, and returning an `R` | `(double) -> double` |
| `T?` | an **optional**: either a value of type `T`, or `nil` | `string?` |

The type of an array, map, record or function is built from other types, so there are as many of them as there are ways to combine types: `[[double]]` is an array of arrays of doubles, and `{string: (double) -> double}` is a map from names to functions.

## Writing Types

A type is written after a colon. A variable's type can be written in its declaration:

```
var gain: double = 0.5
```

A function's parameters and its result always have their types written:

```
function scale (x: double, by: double): double
    return x * by
end
```

A function that doesn't return a value leaves out the result type.

### Inference

A variable's type can usually be left out, because it's the type of the value it starts with. Working out a type from a value is called **inference**:

```
var gain = 0.5               # double
var count = 0                # int
var name = "osc"             # string
var notes = { 60, 64, 67 }   # [int]
var twice = scale (2.0, 2.0) # double: what scale returns
```

A type has to be written where the starting value doesn't say enough:

```
var empty: [int] = {}        # {} on its own could be any table
var name: string? = nil      # nil on its own could be any optional
```

Parameters and results are always written, even when they could be worked out. That keeps each function's type readable from its first line, and keeps an error in one function from showing up as a confusing error in another.

### Named Types

A type can be given a name with `type`, so a long type is written once:

```
type Voice = { freq: double, gain: double }

function louder (v: Voice): Voice
    return { freq = v.freq, gain = v.gain * 2.0 }
end
```

A name is only a shorter way to write the type: any record with the same fields, in any order, is a `Voice`.

## Numbers

`int` and `double` are different types, and arithmetic follows the same rules as now:

| Operation | Operands | Result |
| --- | --- | --- |
| `+` `-` `*` `%` | both `int` | `int` |
| `+` `-` `*` `%` | at least one `double` | `double` |
| `/` | any numbers | `double` |

An `int` can be used anywhere a `double` is expected, and is converted. The opposite loses the fraction, so it's never done on its own: a `double` has to be converted with a function that says how to round, such as `floor (x)` or `round (x)`.

```
var gain: double = 1    # fine: 1 becomes 1.0
var steps: int = 2.5    # error: a double isn't an int
```

## Optional Types and Nil

`nil` means "no value". Only an optional type can hold it: a `string` is always a string, and a `string?` is a string or `nil`.

An optional can't be used as the value it might hold until the program has checked that it isn't `nil`. Inside an `if` that checks, the type checker knows the value is there:

```
function greet (name: string?)
    if name != nil then
        print ("hi " .. name)   # name is a string here
    end
    print ("hi " .. name)       # error: name might be nil
end
```

This removes a whole kind of error: using a missing value is caught before the program runs.

## Tables

The same `{ ... }` constructor makes all three kinds of table. Which kind it makes depends on its entries:

| Entries | Kind | Example | Type |
| --- | --- | --- | --- |
| values on their own | array | `{ 1.0, 0.5 }` | `[double]` |
| `[key] = value` | map | `{ ["a"] = 1, ["b"] = 2 }` | `{string: int}` |
| `name = value` | record | `{ freq = 440.0, on = true }` | `{ freq: double, on: bool }` |

Mixing kinds in one constructor, such as `{ 1, 2, name = "x" }`, is an error. A record with an array field says the same thing: `{ items = { 1, 2 }, name = "x" }`.

### Arrays

Every element of an array has the array's element type. Elements are numbered from 0, and `len (a)` gives how many there are.

```
var notes = { 60, 64, 67 }
notes[0] = 62        # fine
notes[1] = "E"       # error: notes holds ints
```

Reading an element gives a value of the element type, never `nil`. So reading past the end can't give `nil` either: it's an error when the program runs.

### Maps

A map's keys all have one type, and its values all have one type. A key may be missing, so reading a map gives an optional:

```
var gains = { ["osc"] = 0.5, ["env"] = 1.0 }
var g = gains["lfo"]          # double?: there may be no "lfo"
if g != nil then
    print (g * 2.0)
end
```

### Records

A record's fields are fixed when it's made. Each field has its own type, and reading or writing a field that doesn't exist is an error before the program runs:

```
var voice = { freq = 440.0, gain = 0.8 }
voice.freq = 220.0    # fine
voice.frq = 220.0     # error: there's no field frq
voice.pan = 0.0       # error: there's no field pan
```

Because a record's fields are known ahead of time, reading one is fast. See [](#how-values-are-stored).

## Functions

A function value has a function type, written with its parameter types and its result type:

```
function double_it (x: double): double
    return x * 2.0
end

var f: (double) -> double = double_it
var g = function (x: double): double return x + 1.0 end   # also (double) -> double
```

A call is checked against the function's type: the number of arguments, and the type of each one, have to match.

```
double_it (2)          # fine: 2 becomes 2.0
double_it ("two")      # error: a string isn't a double
double_it (1.0, 2.0)   # error: double_it takes 1 argument
```

## Conditions

The condition of an `if`, a `while` or a conditional expression has to be a `bool`. So do the operands of `and`, `or` and `not`, which always give a `bool`.

```
var count = 3
if count then ... end        # error: count is an int
if count > 0 then ... end    # fine
```

An optional is tested by comparing it with `nil`: `if name != nil then`.

## Equality

`==` and `!=` compare two values of the same type. Numbers compare across `int` and `double`, as now: `1 == 1.0` is true. Comparing values of different types, such as `1 == "1"`, is an error before the program runs, since it could never be true.

## How Values Are Stored

Since every type is known before the program runs, a value doesn't have to carry its type with it. Each one is stored in the smallest form that holds it:

| Type | Stored as |
| --- | --- |
| `int`, `double` | 8 bytes: the number itself |
| `bool` | 1 byte |
| `string`, tables, functions | 8 bytes: a pointer to the object |
| `[double]`, `[int]` | the numbers one after another, 8 bytes each, with nothing in between |
| a record | its fields one after another, each at a fixed position |
| `T?` | a pointer type uses the null pointer for `nil`. A number type keeps one extra byte saying whether there's a value. |

That's where much of the speed comes from:

- **No checks while running.** Adding two `double`s is one machine instruction, because nothing has to check that they really are `double`s.
- **Packed arrays.** An array of `double`s is laid out exactly like an array of `double`s in C++, so a buffer of audio samples can be passed between a script and its host without copying, and the processor can work on several elements at once.
- **Fixed fields.** Reading `voice.freq` reads memory at a fixed position in the record, without looking the name up.

## Still Open

These parts of the design aren't decided yet. Each is described on [](open-questions.md):

- **Memory management with static types:** keeping the tracing garbage collector, or freeing memory at known points instead
- **An `any` type**, for values whose type is only known while running
- **Generic functions**, which work on arrays and maps of any element type
- **Native compilation:** when and how scripts are compiled to machine code
