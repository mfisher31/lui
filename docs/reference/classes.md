# Classes

A **class** describes a kind of object: the data each object holds, called its **fields**, and the functions that work on that data, called its **methods**. An **object** is one value made from a class. A synth might have a `Voice` class, and each note playing is a `Voice` object with its own pitch and volume.

A record can hold the same data. A class adds methods that belong to it, a way to set up each new object, and the guarantee that a `Voice` was made as a `Voice`.

## Declaring a Class

A class starts with `class` and its name, lists its fields and methods, and ends with `end`:

```
class Counter
    count: int = 0
    step: int = 1

    function bump()
        self.count += self.step
    end

    function value(): int
        return self.count
    end
end
```

Each field is a name, a type and a **starting value**: `count: int = 0`. Each method is written like a function. Fields and methods can come in any order.

Classes are declared at the top level of a file. As with types, a class can be used above the place it's declared.

## Making an Object

Calling the class's name makes a new object:

```
var c = Counter()
```

Step by step, `Counter()`:

1. makes an object with room for every field;
2. works out each field's starting value, in the order the fields are written, and stores it;
3. gives back the object.

Every object gets its own starting values. They're worked out again for each object, so a field `notes: [int] = {}` starts as a new, empty array in every object, and changing one object's array leaves the others alone.

Every field needs a starting value. That way an object never has a field without a value, not even for a moment.

## Calling Methods

A method is called on an object with a `.`:

```
var c = Counter()
c.bump()
c.bump()
print (c.value())    # 2
```

Inside a method, `self` is the object the method was called on. In `c.bump()`, `self` is `c`, so `self.count += self.step` adds to `c`'s count. Another counter's count doesn't change:

```
var a = Counter()
var b = Counter()
a.bump()
print (a.value(), b.value())    # 1	0
```

A method reaches its object's fields and other methods only through `self`: `self.count`, `self.bump()`. A name written on its own, such as `count`, is always a local variable, a parameter or a global, so reading a method shows which names are the object's.

`self` is a keyword, and only means something inside a method. A function written inside a method can use `self` too: it keeps the object, as it would keep any local variable:

```
class Counter
    count: int = 0

    function adder(): (int) -> ()
        return function (n: int) self.count += n end
    end
end

var c = Counter()
var add = c.adder()
add (5)
print (c.count)    # 5
```

A method is only ever called. Writing `c.bump` without the brackets is an error. A method isn't a value you can store, so calling one never makes a closure, and a method call costs the same as calling a function.

Code outside the class can read and write fields too: `c.count = 10`.

## Init

Sometimes the starting values aren't enough, and an object needs values given when it's made. A method named `init` does that. Calling the class's name passes its arguments to `init`:

```
class Voice
    freq: double = 440
    gain: double = 0.5

    function init (freq: double)
        self.freq = freq
    end
end

var v = Voice (220)
print (v.freq, v.gain)    # 220.0	0.5
```

`init` runs after every field has its starting value, so inside `init`, `self.gain` is already `0.5`.

The rules for `init`:

- A class without `init` is made with no arguments, as in `Counter()`.
- `init` returns no value. Calling the class's name always gives the new object.
- `init` only runs when an object is made. Calling `v.init (110)` is an error, so every object is set up exactly once.

## A Class Is a Type

A class's name is also a type, so it can be a variable's, a parameter's or a field's type:

```
function reset (c: Counter)
    c.count = 0
end
```

A class is matched by its name, not by its fields. A record with the fields `count` and `step` isn't a `Counter`, and neither is an object of another class with the same fields. The only way to get a `Counter` is to call `Counter`.

A class can name itself, and classes can name each other. A tree of nodes, where each node keeps its children and its parent:

```
class Node
    value: int = 0
    children: [Node] = {}
    parent: Node? = nil

    function add (child: Node)
        child.parent = self
        self.children[len (self.children)] = child
    end

    function sum(): int
        var total = self.value
        var i = 0
        while i < len (self.children) do
            total += self.children[i].sum()
            i += 1
        end
        return total
    end
end
```

The same rule applies as for a record type that names itself (see [](static-types.md)). A class can only name itself inside an array, a map, an optional or a function type. A field `next: Node = Node()` is an error, since making a `Node` would need a `Node` first. `next: Node? = nil` is fine.

Two objects are equal with `==` only when they're the same object.

## Classes in Modules

A module exports a class with `export class`. Another file then uses it through the module's name, or imports it:

```
import counters
var a = counters.Counter()

from counters import Counter
var b = Counter()
```

See [](modules.md).

## How Objects Are Stored

An object is kept on the heap and freed by the garbage collector, the same as a table. In a compiled program its fields are stored one after another at fixed positions, as a record's are, so reading `self.count` is one load from memory, without looking the name up.

Calling a method never allocates. Making an object allocates, the same as making a table does. So audio code makes its objects ahead of time and only calls their methods while it processes sound.
