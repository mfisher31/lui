# Getting Started

## Building

Lui builds with CMake and a C++20 compiler:

```sh
cmake -S . -B build
cmake --build build
```

This builds the interpreter, `build/lui`, and the unit tests, which run with `ctest --test-dir build`.

## Running Scripts

Run a script by passing its file to the interpreter. Scripts use the `.lui` extension:

```sh
build/lui hello.lui
```

Run the interpreter with no arguments to start the console. It runs each line as you type it, and prints the value of a line that is an expression:

```
> var x = 20
> x * 2 + 2
42
> print ("hi")
hi
```

`print` writes its arguments and gives back no value, so the console has nothing more to print after it. Variables stay defined from one line to the next. Type `quit()` or press Ctrl-D to leave.

## A First Script

```
# describe an oscillator
var name = "osc"
var voices = 8
print (name .. ": " .. voices .. " voices")

if voices > 4 then
    print ("polyphonic")
else
    print ("few voices")
end
```

`var` declares a variable. `..` joins strings, converting numbers to text. A comment starts with `#`.

Every variable has a **type**, the kind of value it holds. `name` is a `string` and `voices` is an `int`, because those are the values they start with, and they keep those types: `voices = "many"` would be an error. Lui checks types before a script runs, so a script with a type error reports it and doesn't run at all.

## Functions

```
function add (a: int, b: int): int
    return a + b
end

print (add (2, 3))
```

This prints `5`.

A function's parameters and its result have their types written after a colon. `add` takes two `int`s and returns an `int`. Lui checks each call against them: `add (2)` and `add ("2", 3)` are errors.

A function that doesn't return a value leaves out the result type:

```
function greet (name: string)
    print ("hi " .. name)
end
```

A function is a value. `function add ...` declares a variable named `add` holding one; written without a name, `function (x: int): int ... end` makes a function wherever a value can go. A function's type is written with its parameter types and an arrow to its result type:

```
var square = function (x: int): int return x * x end

function twice (f: (int) -> int, x: int): int
    return f (f (x))
end

print (twice (square, 3))
```

This prints `81`. `twice` takes any function from an `int` to an `int`, and `square` is one.

A function sees its own parameters and local variables, the variables declared at the top level of the script before it, and every function declared at the top level, wherever it is in the script. It doesn't see the local variables of the code that calls it.

## Compiling Scripts

A script can also be compiled into a program of its own, which runs much faster than the interpreter. This needs `clang++`:

```sh
build/lui --compile fib.lui -o fib
./fib
```

`--emit-llvm` prints the LLVM IR the program is built from instead, which shows what the script turned into. For now, only scripts that use numbers, bools, strings, functions and closures can be compiled, and a compiled program doesn't free the strings and closures it creates until it ends.
