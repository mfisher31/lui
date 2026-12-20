# Modules

A **module** is a Lui file that other files use. Putting code in modules splits a large script into parts that each do one job, and lets many scripts share the same code, such as a set of filters, without copying it into each one.

A file uses a module by **importing** it. The module decides which of its names other files can use by **exporting** them. Everything else in the module stays private to it.

## A First Module

Here is a module with one exported function. It's saved as `filters/biquad.lui`:

```
# filters/biquad.lui
export function lowpass (x: double, previous: double): double
    return previous + (x - previous) * 0.1
end
```

A script next to the `filters` folder imports it:

```
# main.lui
import filters.biquad

print (biquad.lowpass (1.0, 0.0))    # prints 0.1
```

Running `build/lui main.lui` does three things, in this order:

1. It reads `main.lui` and finds `import filters.biquad`.
2. It loads `filters/biquad.lui`, checks its types, and runs its top-level code. That defines `lowpass`.
3. It checks and runs `main.lui`, which calls `biquad.lowpass`.

The module's name, `filters.biquad`, is its path with dots in place of slashes and without `.lui`. Its exports are used through the last part of the name, `biquad`.

The folder `examples/modules` in the repository has a complete version of this example, with comments, to run and change: `build/lui examples/modules/main.lui`.

## Exporting

`export` in front of a top-level `var`, `function` or `type` lets other files use that name:

```
# filters/biquad.lui
export type Coeffs = { b0: double, a1: double }

var made = 0                         # private: only this file sees it

export function make (cutoff: double): Coeffs
    made++
    return { b0 = cutoff, a1 = 1.0 - cutoff }
end

export function count(): int
    return made
end
```

A file that imports this module can use `Coeffs`, `make` and `count`, but not `made`. Keeping a name private means the module can change it later without breaking the files that use the module.

`export` is only allowed at the top level of a file, not inside a function or a block, because only top-level names live as long as the module.

## Importing

`import` makes a module's exports available through a name:

```
import filters.biquad

var c: biquad.Coeffs = biquad.make (0.25)
print (c.b0, biquad.count())
```

Types are used the same way as functions and variables: `biquad.Coeffs` is the type the module exports.

`as` picks a different name, which is useful for a long name or to avoid a clash:

```
import filters.biquad as bq

var c = bq.make (0.25)
```

## Bringing Names In With `from`

`from` brings chosen names into the file, so they're used without the module's name in front:

```
from filters.biquad import make, Coeffs

var c: Coeffs = make (0.25)
```

`as` renames each one:

```
from filters.biquad import make as make_filter
```

## Where Modules Are Found

A module's name is turned into a path: `filters.biquad` is `filters/biquad.lui`. Lui looks for that path in a list of folders, in order, and imports the first file it finds:

1. **The script's own folder**, the folder of the script being run. In the console, started with `lui` alone, it's the current folder.
2. **Each folder in `LUI_PATH`**, an environment variable that lists folders separated by `:` (`;` on Windows). It's how a script uses modules kept somewhere else, such as a project's shared modules:

   ```sh
   LUI_PATH=~/lui-modules:/opt/synth/modules lui main.lui
   ```

3. **The modules that come with Lui**, installed in `share/lui/modules` next to the folder `lui` is in.

Because the script's own folder comes first, a file there can take the place of a module from further down the list: a `math.lui` next to the script is imported instead of the one that comes with Lui.

These folders are where the `lui` program looks. A program that embeds Lui decides its own: by default it only looks in the folder of the script it runs.

## When a Module Runs

A module's top-level code runs once, before the code of the first file that imports it. Every file that imports it afterwards shares that same module: it doesn't run again, and its variables keep their values.

So in this script, `count` sees both calls, even though one is made by another module that also imports `filters.biquad`:

```
import filters.biquad
import gain                   # gain imports filters.biquad too, and calls make
print (biquad.count())
```

## Built-in Modules

A **built-in module** is written in C++ and comes with Lui, instead of being a `.lui` file. Code imports it the same way, with `import` or `from`, and it follows the same rules. Its name is taken: no file can be a module with that name, since the built-in module is always the one imported. Lui comes with no built-in modules yet.

A built-in module's function can be **overloaded**: the same name can have more than one form, each taking different types. A call uses the form its arguments fit:

1. If the arguments have exactly a form's parameter types, that form is used.
2. Otherwise, a form is used if the arguments fit once an `int` is turned into a `double`.
3. If two forms fit equally well, the call is an error, since it isn't clear which is meant. Converting an argument, such as writing `2.0` instead of `2`, says which.

A built-in module's function can only be called. It isn't a value, so it can't be stored in a variable or passed to another function. To pass it, wrap it in a function: `function (x: double): double return floor (x) end`.

A built-in module can also have **constants**: values, such as a `double` or an `int`, that never change.

## Rules

- **Imports are only at the top level of a file**, and each applies to the whole file. A function written above an import can still use what it brings in.
- **A module sees only its own names**, the names it imports, and the built-in functions such as `print`. It can't see the variables of the script that imports it, so a module works the same whichever script uses it.
- **Only a module's own code assigns its variables.** `biquad.name = "x"` is an error in any other file. A module can export a function that changes a variable, if other files need to change it. A table a module exports can still have its elements changed, since that changes the table, not the variable.
- **A module's name isn't a value.** `biquad` alone, without `.` and a name after it, is an error. A local variable with the same name hides the module inside its scope.
- **A name can only be imported once.** Two imports can't bring in the same name, and a file can't declare a top-level variable or type with the name of an import.
- **Modules can't import each other in a circle.** If `a` imports `b`, then `b` can't import `a`, directly or through other modules, because one of them would have to run first. Code they both need goes in a third module that both import.

## Compiled Programs

`build/lui --compile main.lui -o main` builds the modules a script imports into the same binary. Their top-level code runs first, in the same order as when the script is run directly. A built-in module's constants can be used in a compiled program, but its functions can't be called yet.
