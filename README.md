# lui

This is the lui language spec. It describes the language as designed, and parts of it aren't implemented yet.

## Grammar

```ebnf
program         → block
block           → ";"* ( statement ";"* )* ( return ";"* )?
statement       → print | varDecl | assignment | if
return          → "return" expression?
if              → "if" expression "then" block
                  ( "elseif" expression "then" block )*
                  ( "else" block )? "end"
print           → "print" expression
varDecl         → "var" IDENTIFIER "=" expression
assignment      → IDENTIFIER "=" expression

expression      → or
or              → and ( "or" and )*
and             → equality ( "and" equality )*
equality        → comparison ( ("==" | "!=") comparison )*
comparison      → concat ( ("<" | "<=" | ">" | ">=") concat )*
concat          → additive ( ".." concat )?
additive        → multiplicative ( ("+" | "-") multiplicative )*
multiplicative  → unary ( ("*" | "/" | "%") unary )*
unary           → ("-" | "not") unary | primary
primary         → NUMBER | STRING | "true" | "false" | "nil" | IDENTIFIER | "(" expression ")"
```

| Precedence | Operators | Associativity | Rule |
| --- | --- | --- | --- |
| 1 (lowest) | `or` | left | `or` |
| 2 | `and` | left | `and` |
| 3 | `==` `!=` | left | `equality` |
| 4 | `<` `<=` `>` `>=` | left | `comparison` |
| 5 | `..` | right | `concat` |
| 6 | `+` `-` | left | `additive` |
| 7 | `*` `/` `%` | left | `multiplicative` |
| 8 (highest) | unary `-` `not` | right | `unary` |

## Statements

A semicolon after a statement is optional, and any number of them may appear between statements. Without semicolons, a statement ends where the next token can't continue it:

```
var x = 1
print x
var y = 2; print y
```

Newlines have no meaning, so a statement can span several lines.

A semicolon separates statements that could otherwise read as one, such as a statement followed by one that starts with `(`.

### If statements

```
if x < 0 then
    print "negative"
elseif x == 0 then
    print "zero"
else
    print "positive"
end
```

- Conditions are tested by [truthiness](#truthiness).
- Conditions are tested in order, and only the block of the first true one runs. Later conditions are not evaluated.
- `elseif` and `else` are optional. Any block may be empty.
- At the start of a statement, `if` begins an `if` statement. Anywhere an expression is expected, it begins a [conditional expression](#conditional-expressions).

### Scope

Each block has its own scope: the body of each `if`, `elseif` and `else` branch, and the whole script.

- A variable declared with `var` is visible from its declaration to the end of the block it's declared in.
- A variable declared in an inner block shadows a variable with the same name in an outer block, until the inner block ends.
- Assignment updates the innermost visible variable with that name. Assigning a name that isn't declared in any enclosing block is a runtime error.
- A declaration's initializer is evaluated before the new variable exists, so `var x = x + 1` in an inner block reads the outer `x`.
- Declaring a name that's already declared in the same block replaces it.

## Script results

A script can end with `return`, giving a value back to whatever ran it, such as the host program:

```
var gain = 0.5
return gain * 2
```

- `return` with no expression gives `nil`, and so does a script that ends without `return`. `return;` is a bare `return`.
- `return` must be the last statement in its block. A statement after it is an error. A `return` inside an `if` ends the whole script.
- Newlines don't end statements, so an expression on the next line is the returned value: `return` followed by `x + 1` on the next line returns `x + 1`.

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
| `nil` | The absence of a value |
| `bool` | `true` or `false` |
| `int` | 64-bit signed integer |
| `double` | 64-bit floating point |
| `string` | Immutable sequence of bytes |
| `buffer` | Mutable, growable sequence of bytes |
| `table` | Maps any key to any value |

There is no separate unsigned integer or byte type. An `int` holds any 64-bit pattern, and a byte is an `int` from 0 to 255 (see [Bitwise operations](#bitwise-operations)).

### Number literals

A number literal's type is decided by its form:

| Literal | Type |
| --- | --- |
| `5` | `int` |
| `5.0`, `5.`, `.5` | `double` |

### Arithmetic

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

### Integer overflow

Integer arithmetic wraps around on overflow (two's complement). For example, adding 1 to the largest `int` gives the smallest `int`. The smallest `int` `% -1` gives `0`.

### Bitwise operations

The bitwise operators are:

| Operator | Operation |
| --- | --- |
| `&` | AND |
| `\|` | OR |
| `^` | XOR |
| `~` | NOT (unary) |
| `<<` | shift left |
| `>>` | shift right |

Bitwise operators work on `int`s and treat them as 64-bit patterns. For 32-bit patterns, mask with `x & 0xFFFFFFFF`.

Where signed and unsigned readings differ, the signed reading is used:

| Operation | Behavior |
| --- | --- |
| `>>` | arithmetic: copies the sign bit, so `-8 >> 1` is `-4` |
| `<` `>` `<=` `>=` | signed; a library function compares as unsigned |
| Printing | signed; hex formatting shows the bits |

Integer literals can be written in hex: `0xFF`.

### Operator precedence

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

### Conditional expressions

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

### Truthiness

Only `nil` and `false` are falsy. Every other value is truthy, including `0`, `0.0` and the empty string.

### Equality

| Operands | `==` is true when |
| --- | --- |
| two numbers | they have the same mathematical value, across `int` and `double`: `1 == 1.0` is true |
| two `nil`s | always |
| two `bool`s | they are the same |
| two `string`s | they contain the same bytes |
| different types | never: `0 == false` and `nil == false` are false |

NaN is not equal to anything, including itself. Comparing an `int` with a `double` is exact: the `int` is not rounded to a `double` first, so `9007199254740993 == 9007199254740992.0` is false.

### Ordering

`<` `>` `<=` `>=` work on two numbers, with the same exact `int`/`double` comparison as `==`, and on two strings, which compare byte by byte. Ordering any other combination, such as `nil < 1` or `true < false`, is a runtime error.

### Strings

A string is a sequence of bytes. It can contain any byte, including `0`.

Strings are **immutable**: once created, a string never changes. Operations such as concatenation create a new string.

#### String literals

A string literal is written in double quotes: `"hi"`. It can't contain a newline; use `\n` instead.

| Escape | Byte |
| --- | --- |
| `\n` | newline |
| `\t` | tab |
| `\\` | backslash |
| `\"` | double quote |

Any other backslash sequence is an error, as is a literal with no closing quote before the end of the line.

`print` writes a string's bytes as they are, without quotes.

#### Concatenation

`..` joins two strings into a new string: `"ab" .. "cd"` is `"abcd"`.

A number on either side is converted to text, written the same way `print` writes it: `"gain = " .. 0.5` is `"gain = 0.5"`, `"n = " .. 3` is `"n = 3"`, and `1 .. 2` is `"12"`. Concatenating `nil` or a `bool` is a runtime error.

`..` binds more loosely than `+` and `-`, so `"n = " .. 1 + 2` is `"n = 3"`. It's right-associative: `a .. b .. c` is `a .. (b .. c)`.

`+` never concatenates: `"a" + "b"` is a runtime error.

### Buffers

A buffer is a **mutable**, growable sequence of bytes, used for building strings and for binary data. Appending writes into spare capacity, and a buffer can be converted to a string.

A buffer can reserve capacity ahead of time, and can be cleared without freeing its memory. Appending within reserved capacity, and clearing, never allocate.

## Memory management

Memory is managed by a **tracing garbage collector**. An object is never freed while it can still be reached. Collection work only happens when something is allocated, so code that doesn't allocate never triggers the collector. The host program controls when collection runs, for example between audio blocks.

## Concurrency

**Status:** planned. Coroutines, threads and promises all depend on functions, which don't exist yet.

### Coroutines

A coroutine is a function that can suspend itself partway through and later continue from the same point.

- Coroutines are **stackful**: a coroutine can suspend from inside any function it calls, not only from its own body.
- *Resuming* a coroutine runs it until it suspends or returns. *Suspending* gives control, and optionally a value, back to whoever resumed it.
- Resuming and suspending never allocate. Creating a coroutine allocates, so realtime code creates its coroutines ahead of time and resumes them as needed.
- A coroutine that has returned can't be resumed again; trying is a runtime error.

```
// Illustrative only: coroutine syntax isn't decided yet
var sequence = <coroutine> (
    play (60); <suspend until 1 beat>
    play (64); <suspend until 1 beat>
    play (67)
)
```

### Threads

Script code runs in parallel by giving each thread its own `lui::State`.

- States share nothing: each has its own globals, heap, garbage collector and string table. A value from one state can't be used directly in another.
- States communicate by sending messages. Sending a value copies it into the receiving state. Tables are copied deeply, and values that can't be copied, such as functions and coroutines, can't be sent.
- Message queues are lock-free, so sending and receiving don't block. A state on a realtime audio thread can exchange messages with a state on another thread.

### Promises and futures

A promise holds a value that arrives later.

- Promises are a library type built on coroutines. Waiting for a promise suspends the current coroutine, which is resumed when the value arrives.
- The host program runs the event loop that resumes waiting coroutines, for example once per audio block.

## C++ API

The same C++ API is used to embed the language in a host program and to write modules. It is a header-based C++ API: templates work out argument and return types, so C++ functions and classes are bound without writing conversion code.

### No global state

The interpreter and the C++ API use no global or static mutable data. All state, including registered modules, bound types and interned strings, belongs to a `lui::State`. Any number of states can exist in one process, each used by one thread at a time, and they share nothing. This allows the language to be embedded in audio plugins, where a host loads several instances of the same plugin into one process.

Module code follows the same rule: a module stores its state in the `lui::State` it is registered with, never in global or static variables.

### Embedding

The host creates an interpreter, runs code, and reads and writes the script's variables and functions directly:

```cpp
lui::State state;
lui::Value result = state.run_file ("patch.lui");   // the script's returned value

state["gain"] = 0.5;
double gain = state["gain"];

double hz = state["midi_to_hz"] (69);   // calls a script function
```

### Modules and user types

A module binds C++ functions and classes as script functions and types:

```cpp
class Oscillator {
public:
    explicit Oscillator (double freq);
    double process();
    double freq;
};

void register_synth (lui::Module& m) {
    m.function ("midi_to_hz", &midi_to_hz);

    m.type<Oscillator> ("Oscillator")
        .constructor<double>()
        .method ("process", &Oscillator::process)
        .property ("freq", &Oscillator::freq);
}
```

The host registers modules with each state, usually before running any script:

```cpp
lui::State state;
state.add_module ("synth", &register_synth);
```

Registration is explicit. Modules don't register themselves through static initializers, which would need global data.

Scripts use a bound type like a built-in one:

```
var osc = synth.Oscillator (440.0)
osc.freq = 220.0
print osc.process()
```

Calling a bound function with the wrong number or types of arguments is a runtime error, reported with the function's name.

### Ownership of user-type objects

A user-type object is owned either by the script or by the host:

| Owner | Created by | Lifetime |
| --- | --- | --- |
| Script | a bound constructor, such as `synth.Oscillator (440.0)` | freed by the garbage collector when unreachable; the C++ destructor runs then |
| Host | C++ code, passed in by pointer: `state["osc"] = &host_osc` | controlled by the host, which must keep the object alive while scripts can reach it |

Both kinds are used the same way in scripts. Because a script-owned object's destructor runs during garbage collection, the host controls when destructors run by controlling when collection runs.

### Call performance

- Each bound function compiles to one wrapper with a fixed signature, called through a single function pointer.
- Arguments are read in place from the interpreter's storage. A call never allocates unless the function itself does, or returns a new object.
- Each name is bound to exactly one C++ function, so there is no overload resolution at call time.
- A script-owned user-type object is stored inside its GC block, directly after the object header. Checking an object's type is one pointer comparison.
- Method and property names are interned strings, so looking one up is a hash table lookup with pointer comparison.

Each call has a fixed cost. Audio modules process a whole block per call, such as `osc.process (buffer)`, rather than one sample per call.

## Execution

A program is parsed into a syntax tree, and then run by one of three execution engines:

| Stage | Engine | Status |
| --- | --- | --- |
| 1 | Tree-walking interpreter: runs the syntax tree directly | in progress |
| 2 | Bytecode virtual machine: the syntax tree is compiled to bytecode, which a register-based VM runs. Instructions name their operands' registers directly, such as `ADD r1, r2, r3` | planned |
| 3 | Native compilation: the syntax tree is compiled to machine code | planned |

All three engines run every program with the same results. Each later engine is another pass over the same syntax tree, so the scanner, parser and syntax tree are shared by all of them.

Coroutines are implemented with the bytecode virtual machine. Its call frames are stored on the heap, so suspending a coroutine only means saving its frames. The tree-walking interpreter runs on the C++ call stack, which can't be suspended in the middle of a script call.

## Implementation notes

These aren't part of the language.

- **Values** are a tag plus 8 bytes: a number, a bool, or a pointer to a heap object. Copying a value never copies a string or table.
- **A string** is one heap block: a header (length, hash) followed directly by its bytes and a terminating `0` byte. That's one allocation per string and no extra pointer to follow.
- **Strings are interned** by a string table: there is only ever one copy of each string, so equality is a pointer comparison and table lookups with string keys are fast. A string's hash is calculated once, when it's created.
- **Each interpreter owns its string table.** Until there is a garbage collector, the table owns every string and frees them all when the interpreter is destroyed.
- **Planned:** with the garbage collector, the header gains GC information, and only short strings are interned. Long strings compare by content, and their hash is calculated the first time it's needed.

## Open questions

- **Comments:** `//` or `--`. The examples use `//`
- **Integer division:** an operator, `//`, rounding down (`-7 // 2` is `-4`), which rules out `//` for comments; or a function, `div (a, b)`, truncating toward zero to match `%`
- **Shifting by 64 or more, or by a negative amount:** mask the amount to its low 6 bits (`n & 63`), or give `0`
- **String literals:** more escape sequences, such as `\0`, `\r` and `\x41`; and whether single quotes are also allowed
- **Short string length:** the cut-off for interning
- **Coroutine syntax:** library functions (`coroutine.create`, `coroutine.resume`, `coroutine.yield`) or keywords built into the language (such as `yield`); and whether promises get an `await` keyword
- **Native compilation:** ahead of time, before the program runs, or just in time, while it runs; and the code generator, such as LLVM