# Getting started

## Building

lui builds with CMake and a C++20 compiler:

```sh
cmake -S . -B build
cmake --build build
```

This builds the interpreter, `build/lui`, and the unit tests, which run with `ctest --test-dir build`.

## Running scripts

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
nil
```

Variables stay defined from one line to the next. Type `quit()` or press Ctrl-D to leave.

## A first script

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

`var` declares a variable. Values have types, variables don't: a variable can hold a number, a string, a bool, `nil` or a function, and can hold a value of a different type later. `..` joins strings, converting numbers to text. A comment starts with `#`.

## Functions

```
function add (a, b)
    return a + b
end

print (add (2, 3))
```

This prints `5`.

A function is a value. `function add (a, b) ... end` declares a variable named `add` holding one; written without a name, `function (a, b) ... end` makes a function wherever a value can go:

```
var square = function (x) return x * x end

function twice (f, x)
    return f (f (x))
end

print (twice (square, 3))
```

This prints `81`.

A function sees its own parameters and local variables, and the variables declared at the top level of the script. It doesn't see the local variables of the code that calls it. A missing argument is `nil`, and extra arguments are ignored.
