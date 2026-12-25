# Static Types

**Status:** the type checker checks every program, and covers everything on this page. The parts of the design that aren't decided yet are listed in [](#still-open).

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
| `[T, N]` | a **fixed-size array**: exactly `N` numbers of type `T`, stored in its variable | `[float, 256]` |
| `[K: V]` | a **map**: values of type `V`, looked up by keys of type `K` | `{ ["osc"] = 0.5 }` is `[string: double]` |
| `{ name: T, ... }` | a **record**: a fixed set of named fields, each with its own type | `{ freq = 440.0 }` is `{ freq: double }` |
| `(A, B) -> R` | a **function** taking an `A` and a `B`, and returning an `R` | `(double) -> double` |
| `(A) -> ()` | a **function** that returns no value | `(string) -> ()` |
| `T?` | an **optional**: either a value of type `T`, or `nil` | `string?` |
| a class's name | an **object** of that class: see [](classes.md) | `Counter` |

The type of an array, map, record or function is built from other types, so there are as many of them as there are ways to combine types: `[[double]]` is an array of arrays of doubles, and `[string: (double) -> double]` is a map from names to functions.

Brackets group a type, the same way they group an expression. They're needed to make a function type optional: `(int) -> int?` is a function that returns an `int?`, and `((int) -> int)?` is a function or `nil`.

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

A function that doesn't return a value leaves out the result type. Its type has `()`, meaning "no value", as its result: `function log (s: string)` has the type `(string) -> ()`.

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

Types are declared at the top level of a file, and in any order. A type, or a function's parameter, can use a name declared further down the file.

### Types That Name Themselves

Some data holds more of itself. A tree is made of **nodes**, and each node holds other nodes, its **children**. The type of a node names itself:

```
type Node = { value: int, children: [Node] }
```

A `Node` holds an `int`, and an array of `Node`s. A node with no children holds an empty array, so the tree ends there. Here's a small tree, and a function that adds up every value in it:

```
var leaf: Node = { value = 2, children = {} }
var root: Node = { value = 1, children = { leaf, { value = 3, children = {} } } }

function sum (n: Node): int
    var total = n.value
    var i = 0
    while i < len (n.children) do
        total += sum (n.children[i])
        i += 1
    end
    return total
end

print (sum (root))    # 6
```

Step by step:

1. `leaf` is a node with the value 2 and no children: `{}` is an empty `[Node]`.
2. `root` has the value 1 and two children: `leaf`, and a node with the value 3 made right inside the array.
3. `sum` adds a node's own value to the sum of each of its children. A child's sum adds its own children's, and so on down the tree. Each leaf's array is empty, so the calls stop there.

**A type names itself only inside an array, a map, an optional or a function type.** Each of those can be empty or absent, so a value can be made without first having another one. Without one, there'd be no way to make the first value:

```
type Node = { next: Node }    # error: 'Node' can't hold itself directly
```

To make a `Node` here, the program would need a `Node` for `next`, which would need another one, without end. An optional ends the chain with `nil`, which is how a list of links is written:

```
type Link = { name: string, next: Link? }

var c: Link = { name = "c", next = nil }
var b: Link = { name = "b", next = c }
var a: Link = { name = "a", next = b }
```

**A record type that names itself is matched by its name**, not its fields. Writing out its fields would never end, since they name the type again, so the type checker uses the name instead. A record is a `Node` only when it's made as one, which happens wherever a `Node` is expected: a variable whose type is `Node`, a `Node` parameter or result, a `Node` field, or an element of a `[Node]`. It has to give every field. A record made anywhere else is matched by its fields, as any record is, and isn't a `Node`:

```
var r = { value = 1, children = leaf.children }
var n: Node = r    # error: 'n' is a Node, so it can't hold a value of type { children: [Node], value: int }
```

Writing the type where the record is made, as in `var r: Node = { ... }`, makes it a `Node`.

**Types can name each other** too, the same way: a `Tree` holds `Branch`es, and each `Branch` can hold a `Tree`:

```
type Tree = { branches: [Branch] }
type Branch = { leaves: int, tree: Tree? }
```

Both are record types that name themselves, through each other, so both are matched by their names.

**Only a record type names itself.** `type List = [List]` is an error, since a name that only stands for another type has nothing of its own to match by. A record holds the array instead: `type List = { items: [List] }`.

## Numbers

`int` and `double` are different types. Arithmetic gives an `int` only when both operands are `int`s:

| Operation | Operands | Result |
| --- | --- | --- |
| `+` `-` `*` `%` | both `int` | `int` |
| `+` `-` `*` `%` | at least one `double` | `double` |
| `/` | any numbers | `double` |

An `int` can be used anywhere a `double` is expected, and is converted. The opposite loses the fraction, so it's never done on its own: a `double` has to be converted with a function that says how to round. Those functions don't exist yet: see [](open-questions.md).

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

Working out that an optional holds a value is called **narrowing**: inside the `if`, the type `string?` narrows to `string`. The type checker narrows in these places:

- inside `if x != nil then`, and in the `else` of `if x == nil then`
- on the right of `and` and `or`: `x != nil and x > 3` is fine, and so is `x == nil or x > 3`
- in the branches of a conditional expression: `if x != nil then x * 2 else 0`
- after an `if` that leaves when the value is missing, with `return`, `break` or `continue`:

```
function twice (x: int?): int
    if x == nil then
        return 0
    end
    return x * 2    # x is an int here: the function has already left if it was nil
end
```

Narrowing stops where it could be wrong:

- **Assigning the variable** inside the `if` undoes it, so the variable is optional again there.
- **A call undoes it for a global**, or for a local variable a function has captured. Any function could change one of those, so after a call to a script function the checker can't be sure it still isn't `nil`. Calling `print` is fine, since it can't change a variable. Arguments are evaluated before the call, so they still see the narrowed type:

```
var level: double? = 0.5

function mute()
    level = nil
end

if level != nil then
    print (level * 2.0)   # fine: nothing has been called yet
    mute()
    print (level * 2.0)   # error: mute might have set level to nil
end
```

- **In a loop with a call in it**, narrowing from before the loop doesn't hold, for the same variables. On the loop's second pass, the call has already run once. The loop's own condition is tested again before each pass, so narrowing from it still works.
- **Inside a function's body**, narrowing from outside doesn't hold for those variables either, since the function can be called later, after they've changed.

## Tables

The same `{ ... }` constructor makes all three kinds of table. Which kind it makes depends on its entries:

| Entries | Kind | Example | Type |
| --- | --- | --- | --- |
| values on their own | array | `{ 1.0, 0.5 }` | `[double]` |
| `[key] = value` | map | `{ ["a"] = 1, ["b"] = 2 }` | `[string: int]` |
| `name = value` | record | `{ freq = 440.0, on = true }` | `{ freq: double, on: bool }` |

Mixing kinds in one constructor, such as `{ 1, 2, name = "x" }`, is an error. A record with an array field says the same thing: `{ items = { 1, 2 }, name = "x" }`.

An empty `{}` has no entries to say what kind of table it is, so it takes its type from where it's stored: a variable with a written type, a parameter, a `return`, or a field of a record whose type is known. Anywhere else, it's an error.

```
var notes: [int] = {}                # an empty [int]
var gains: [string: double] = {}     # an empty map
var t = {}                           # error: {} could be any kind of table
```

A constructor stored as a known type takes that type, so its entries are converted the way a variable's value is: `var gains: [double] = { 1, 2 }` holds `1.0` and `2.0`.

### Arrays

Every element of an array has the array's element type. Elements are numbered from 0, and `len (a)` gives how many there are.

```
var notes = { 60, 64, 67 }
notes[0] = 62        # fine
notes[1] = "E"       # error: notes holds ints
```

Reading an element gives a value of the element type, never `nil`. So reading past the end can't give `nil` either: it's an error when the program runs.

An array grows by storing just past its last element, at index `len (a)`. Storing any further along would leave a gap with no elements in it, so that's an error when the program runs too:

```
var notes = { 60, 64 }
notes[len (notes)] = 67    # notes is { 60, 64, 67 }
notes[5] = 72              # error: index 5 is out of range for an array of length 3
```

### Fixed-Size Arrays

A **fixed-size array** has its length written in its type: `[float, 256]` is exactly 256 floats. Its elements are numbers: `int`s, `double`s, or one of C's number types such as `float` or `uint8` (see [C's Own Types](c-functions.md#cs-own-types)).

It's declared without a value, and every element starts at zero:

```
var samples: [double, 4]
samples[1] = 0.5
print (samples[0], samples[1], len (samples))   # 0.0   0.5   4
```

An ordinary array is a table, made on the heap and found through a reference, and it grows as elements are added. A fixed-size array is different: it's stored in its variable itself, the way a number is. A local one is in its function's frame, and a top-level one is in the program's memory. So making one never allocates, and the garbage collector never has to look at it. That matters for audio code, which mustn't allocate while it processes sound, and for embedded code, which often has little memory to spare.

Being stored in its variable has a cost: a local fixed-size array is gone once its function returns, so nothing may refer to it after that. The type checker makes sure nothing can. A fixed-size array can only be:

- **indexed**, to read or write an element, as in `samples[i]`. An index outside the array is an error when the program runs, the same as for any array;
- **given to `len`**, which gives its length;
- **passed to a function**, whose parameter has the same type. The function works on the caller's array, where it's stored, so what it writes is there after it returns:

```
function silence (block: [double, 4])
    var i = 0
    while i < len (block) do
        block[i] = 0.0
        i += 1
    end
end

var block: [double, 4]
block[2] = 1.0
silence (block)
print (block[2])   # 0.0
```

Anything that would keep it after its variable is gone is an error: assigning it to another variable, assigning a new value to it as a whole, returning it, storing it in a table, or using it inside a function written inside its own. To copy one, copy it element by element.

A local fixed-size array goes back to zero each time its declaration runs, so one declared inside a loop starts empty on every pass.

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

A field is named in the program's text, as `voice.freq` or `voice["freq"]`. A record can't be read with a name worked out while the program runs, such as a string in a variable, since the type checker couldn't tell which field it is.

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

A function value has to match a function type exactly. A function that returns an `int` isn't a `(double) -> double`, even though an `int` can become a `double`: the conversion happens where a value is stored, and a function's result is stored by whoever calls it.

### Returns

A function with a result type has to return a value of that type on every path through its body. The type checker follows each path and reports a function whose end can be reached without a `return`:

```
function sign (x: int): int
    if x < 0 then
        return -1
    end
end    # error: when x isn't negative, sign reaches its end without a return
```

A loop written as `while true do` with no `break` in it never ends on its own, so nothing is needed after it:

```
function first_over (limit: int): int
    var i = 0
    while true do
        if i * i > limit then return i end
        i++
    end
end
```

A function without a result type can't return a value, and a call to it can't be used as one: `var r = log ("hi")` is an error.

### Built-In Functions

`len` takes a string or an array, and gives an `int`: how many bytes or elements it has. `print` takes any number of values of any type. No function type can describe either one, so the type checker checks their calls itself. The string functions, such as `substr` and `find`, are built in too: [](types.md#taking-strings-apart) shows how to use them.

A built-in function can only be called, not stored in a variable or passed to a function. Where a function value is needed, write a function that makes the call:

```
var f = len                                                   # error: len can only be called
var size = function (s: string): int return len (s) end       # fine
```

A name declared at the top level of a program can't be the same as a built-in function's. A local variable's can.

## Conditions

The condition of an `if`, a `while` or a conditional expression has to be a `bool`. So do the operands of `and`, `or` and `not`, which always give a `bool`.

```
var count = 3
if count then ... end        # error: count is an int
if count > 0 then ... end    # fine
```

An optional is tested by comparing it with `nil`: `if name != nil then`.

## Equality

`==` and `!=` compare two values of the same type. Numbers compare across `int` and `double`: `1 == 1.0` is true. Comparing values of different types, such as `1 == "1"`, is an error before the program runs, since it could never be true.

## Programs and the Console

A host can run several programs on one state, and the console runs each line as a program. A global keeps its type from one program to the next: after `var count = 0`, a later `count = "many"` is an error. So does a name declared with `type`.

A program with a type error doesn't run at all, so it declares nothing either. After an error in `var a = 1 print (nil + 1)`, there's no `a`, and a later program can declare it with any type.

A `type` declaration has to be at the top level of a program, not inside a block or a function.

## How Values Are Stored

The native compiler stores values this way. The interpreter still keeps each value's type alongside it.

Since every type is known before the program runs, a value doesn't have to carry its type with it. Each one is stored in the smallest form that holds it:

| Type | Stored as |
| --- | --- |
| `int`, `double` | 8 bytes: the number itself |
| `bool` | 1 byte |
| `string`, tables, functions | 8 bytes: a pointer to the object |
| `[double]`, `[int]` | the numbers one after another, 8 bytes each, with nothing in between |
| a record, an object | its fields one after another, each at a fixed position |
| `T?` | a pointer type uses the null pointer for `nil`. A number type keeps one extra byte saying whether there's a value. |

That's where much of the speed comes from:

- **No checks while running.** Adding two `double`s is one machine instruction, because nothing has to check that they really are `double`s.
- **Packed arrays.** An array of `double`s is laid out exactly like an array of `double`s in C++, so the processor can work on several elements at once. The same layout is what would let a host hand a script a block of audio samples without copying it: see Buffers in [](open-questions.md).
- **Fixed fields.** Reading `voice.freq` reads memory at a fixed position in the record, without looking the name up.

## Still Open

These parts of the design aren't decided yet. Each is described on [](open-questions.md):

- **Memory management with static types:** keeping the tracing garbage collector, or freeing memory at known points instead
- **An `any` type**, for values whose type is only known while running
- **Generic functions**, which work on arrays and maps of any element type
- **Native compilation in a host:** compiling scripts while a host runs, or into a library a host is built with
