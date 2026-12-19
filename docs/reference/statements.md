# Statements and Scripts

## Statements

A semicolon after a statement is optional, and any number of them may appear between statements. Without semicolons, a statement ends where the next token can't continue it:

```
var x = 1
print (x)
var y = 2; print (y)
```

Newlines have no meaning, so a statement can span several lines.

A semicolon separates statements that could otherwise read as one, such as a statement followed by one that starts with `(`.

A statement that's only an expression has to be a call, such as `print (x)`. Any other expression on its own, such as `x + 1`, is an error, since its value would be thrown away.

## Comments

A comment starts with `#` and runs to the end of the line. A `#` inside a string literal doesn't start a comment.

```
# a comment on its own line
var gain = 0.5 # a comment after a statement
```

## Variables

`var` declares a variable. Its type can be written after a colon; without one, it's the type of the starting value:

```
var gain: double = 1     # a double: 1 becomes 1.0
var count = 0            # an int
var name: string? = nil  # an optional string, with no value yet
```

A variable keeps its type: every value assigned to it has to have that type. [](static-types.md) explains how types are written and worked out.

## Type Names

`type` gives a type a name, so a long type is written once:

```
type Filter = (double) -> double
var halve: Filter = function (x: double): double return x / 2 end
```

A `type` declaration has to be at the top level of a file.

## Assignment

`=` assigns to a variable that's already declared, or to a table's key. The value has to have the variable's type. These operators update the current value instead:

| Statement | Same as |
| --- | --- |
| `x += v` | `x = x + v` |
| `x -= v` | `x = x - v` |
| `x *= v` | `x = x * v` |
| `x /= v` | `x = x / v` |
| `x %= v` | `x = x % v` |
| `x ..= v` | `x = x .. v` |
| `x &= v` | `x = x & v` |
| `x \|= v` | `x = x \| v` |
| `x ^= v` | `x = x ^ v` |
| `x <<= v` | `x = x << v` |
| `x >>= v` | `x = x >> v` |
| `x++` | `x = x + 1` |
| `x--` | `x = x - 1` |

- The whole right side is the operand: `x *= 2 + 3` is `x = x * (2 + 3)`.
- They work on table keys too, as in `t.count++`. The table and the key are evaluated once, and the old value is read before the right side is evaluated.
- An assignment is a statement and has no value, so `x = i++` is an error. `++` and `--` are written after the variable only.
- `--` is always this operator. To subtract a negative, put a space between: `a - -b`.

## If Statements

```
if x < 0 then
    print ("negative")
elseif x == 0 then
    print ("zero")
else
    print ("positive")
end
```

- Each condition has to be a `bool`. To test an optional, compare it with `nil`: `if name != nil then`.
- Conditions are tested in order, and only the block of the first true one runs. Later conditions are not evaluated.
- `elseif` and `else` are optional. Any block may be empty.
- At the start of a statement, `if` begins an `if` statement. Anywhere an expression is expected, it begins a [conditional expression](types.md#conditional-expressions).

## While Loops

```
var i = 0
while i < 10 do
    i++
    if i % 2 == 0 then continue end
    if i > 7 then break end
    print (i)
end
```

- The condition has to be a `bool`. It's tested before every pass, including the first, so the body may not run at all.
- `break` leaves the innermost loop. `continue` skips the rest of its body and goes on to the next test of the condition.
- `break` and `continue` outside a loop are errors when the script is parsed. So are they in a function inside a loop: a function can't leave a loop around it.
- A `return` inside a loop leaves the loop and the function together.

## Recursion

A function can call itself, directly or through other functions. Calls nested too deeply are a runtime error, `stack overflow`, and the script stops instead of crashing the program running it. How deep calls can go depends on the stack of the thread running the script. A thread with a smaller stack allows fewer nested calls.

A compiled program doesn't check yet: calls nested too deeply crash it.

## Nesting

Code can nest up to 200 levels deep. Each block, each operator, each call or index, each parenthesized expression and each table constructor inside another one is a level. Deeper code is an error when the script is parsed: `nesting too deep`. A long chain of one operator counts too, so `a + a + ... + a` with more than about 200 terms is an error. Code nested less deeply can still be too deep for a thread with a small stack, with the same error.

## Scope

Each block has its own scope: the body of each `if`, `elseif` and `else` branch, the body of a loop, and the whole script. Each pass of a loop runs its body as a new block, so its variables are new each time.

- A variable declared with `var` is visible from its declaration to the end of the block it's declared in.
- A variable declared in an inner block shadows a variable with the same name in an outer block, until the inner block ends.
- Assignment updates the innermost visible variable with that name. Assigning a name that isn't declared in any enclosing block is an error before the script runs, and so is using one.
- A declaration's initializer is evaluated before the new variable exists, so `var x = x + 1` in an inner block reads the outer `x`.
- Declaring a name that's already declared in the same block replaces it, and the new variable can have a different type. A top-level variable is the exception: it's a global, and keeps its type.

## Script Results

A script can end with `return`, giving a value back to whatever ran it, such as the host program:

```
var gain = 0.5
return gain * 2
```

- `return` with no expression gives `nil`, and so does a script that ends without `return`. `return;` is a bare `return`.
- `return` must be the last statement in its block. A statement after it is an error. A `return` inside an `if` ends the whole script.
- Newlines don't end statements, so an expression on the next line is the returned value: `return` followed by `x + 1` on the next line returns `x + 1`.
