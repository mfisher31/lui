# C Functions

Lui code can call functions written in C. The C library and the math library that every program has hold many useful ones: `floor`, `pow` and `sin`, for example. To call one, a file declares it in an `extern` block, giving its name and its types.

## A First Example

```
extern
    function floor (x: double): double
    function pow (x: double, y: double): double
end

print (floor (2.75))     # 2.0
print (pow (2.0, 10.0))  # 1024.0
```

Step by step:

1. `extern` starts a block of declarations, and `end` finishes it.
2. Each `function` line declares one C function. It's written like a Lui function, with a name, parameters and a result type, but with no body and no `end` of its own: the body is the C code.
3. After the block, the file calls the functions like any others.

## Declaring a C Function

The name is the C function's name, exactly as C spells it. A C function has a fixed set of parameters, each with a type, and so does its declaration:

- **Every parameter has a type.** The type says how the value is handed to C, so it can't be left out.
- **The result type** comes after `:`. A C function that returns nothing, which C writes as `void`, has no result type.

The types a C function can take and return are:

| Lui type | C type |
|---|---|
| `int` | `int64_t`, or `long long` |
| `double` | `double` |
| `bool` | `bool` |

A declaration has to match the C function. Lui can't see the C code, so it can't check that it does: if a declaration says `double` where the C function takes an `int64_t`, calls to it pass the wrong value. A C function's documentation, or the header file that declares it, gives its types.

A C function can have up to 8 parameters that are `int`s or `bool`s, and up to 8 that are `double`s.

## Calling a C Function

A C function is called like a Lui function, and the type checker checks its arguments the same way. An `int` argument is turned into a `double` where the function takes a `double`, so `pow (2, 10)` is the same as `pow (2.0, 10.0)`.

A C function can only be called. It isn't a value, so it can't be stored in a variable or passed to another function, and its name can't be assigned or declared again. To pass one, wrap it in a Lui function:

```
var round_down = function (x: double): double return floor (x) end
```

## Where C Functions Are Found

The functions an `extern` block declares have to be in the running program already. That includes the C library and the math library, and functions that a program embedding Lui makes available.

Each function is looked up when its file is loaded, before any of the file's code runs. A name that isn't found is an error, with the line it's declared on:

```
extern
    function no_such_function (x: int): int
end
```

```text
error:2:5 there's no C function named 'no_such_function' in this program
```

Because each function is found once, when the file loads, calling it doesn't have to look for it again.

## Rules

- **An `extern` block is only at the top level of a file.** Its functions are declared for the whole file, so a function written above the block can call them.
- **A name is only one thing.** A C function's name can't also be a variable or a Lui function in the same file.
- **A module can export a C function**, by writing `export` before its `function`:

```
# cmath.lui
extern
    export function floor (x: double): double
    function pow (x: double, y: double): double   # only cmath's own code can call it
end
```

## Compiled Programs

`build/lui --compile` turns each call into a direct call to the C function. The math library's functions are often turned into a single machine instruction: `floor (x)` is one instruction on arm64, and a loop that calls it on many values can work on several at once.
