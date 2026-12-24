# Classes

A **class** describes a kind of object: the data each object holds, called its **fields**, and the functions that work on that data, called its **methods**. An **object** is one value made from a class. A synth might have a `Voice` class, and each note playing is a `Voice` object with its own pitch and volume.

A record can hold the same data. A class adds methods that belong to it, a way to set up each new object, the guarantee that a `Voice` was made as a `Voice`, and a way to build new classes from it.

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

A field can leave out its starting value when `init`, described below, sets it instead. Either way, code never sees an object with a field that has no value.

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

## Fields Set by Init

Some fields have no sensible starting value: the value only exists once it's passed to the class. Such a field is written without `=` and a value, and `init` sets it:

```
class Track
    name: string
    gain: double = 1

    function init (name: string)
        self.name = name
    end
end

var t = Track ("drums")
print (t.name, t.gain)    # drums	1.0
```

Until `init` sets `name`, the object isn't complete, so the checker holds `init` to a rule: it starts by setting each field without a starting value, with `self.name = value`, before it does anything else with `self`. Only `super.init (...)` can come before those, in a class that extends another. The value can use `init`'s parameters, globals and functions, but not `self`, since `self` is the object that's still incomplete.

These are errors:

- a class with a field without a starting value, but no `init` of its own;
- an `init` that reads a field, calls a method, passes `self` somewhere or makes a function that keeps `self`, before it has set every field without a starting value;
- setting such a field only inside an `if`, since then it might not be set.

A field whose type is an interface usually needs this: an interface has no value to start with, as [](interfaces.md) explains.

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

## Extending a Class

A class can **extend** another class, named after a `:`. The class it extends is its **base class**, and the new class is a **subclass**. A subclass has every field and method of its base, and adds its own:

```
class Shape
    x: double = 0
    y: double = 0

    function area(): double
        return 0
    end

    function describe(): string
        return "a shape with area " .. self.area()
    end
end

class Circle : Shape
    radius: double = 1

    override function area(): double
        return 3.0 * self.radius * self.radius
    end
end
```

A `Circle` has three fields, `x`, `y` and `radius`, and the methods `area` and `describe`:

```
var c = Circle()
c.x = 5
print (c.x, c.radius, c.area())    # 5.0	1.0	3.0
```

A subclass can be extended in turn: a `class Ring : Circle` has `Shape`'s fields, then `Circle`'s, then its own. A class extends at most one other class.

A subclass can't declare a field with a name its base already uses, since an object can't have two fields called `x`. To start an inherited field at a different value, a subclass sets it in its `init`, described below.

## Overriding a Method

A subclass can replace one of its base's methods with its own version. That's called **overriding** the method, and the new version is marked `override`, as `Circle`'s `area` is above.

When a method is called, the object's own class decides which version runs, even where the code only knows the object is a `Shape`. `describe` is written in `Shape`, and calls `self.area()`. Called on a `Circle`, `self` is the circle, so `Circle`'s `area` runs:

```
print (Shape().describe())     # a shape with area 0.0
print (Circle().describe())    # a shape with area 3.0
```

This is what makes subclasses useful: `Shape`'s code works for every kind of shape, including ones written after it.

The checker holds an override to these rules:

- An override takes and gives exactly the same types as the method it replaces. Code written for a `Shape` calls `area()` expecting a `double`, so every version has to give one.
- A method with the same name as one of its base's methods has to be marked `override`. Without that rule, adding a method to a base class could quietly change what a subclass's method with the same name means.
- A method marked `override` has to replace one. That catches a typo such as `override function aera()`, which would otherwise add a new method that nothing calls.
- `init` is never marked `override`. Each class sets up its own fields, as the next sections show.

## Calling the Base's Version

Inside a subclass's method, `super.name (...)` calls the base class's version of a method, on the same object. An override often adds to what its base does instead of replacing all of it:

```
class Ring : Circle
    inner: double = 0.5

    override function area(): double
        return super.area() - 3.0 * self.inner * self.inner
    end
end

print (Ring().area())    # 2.25
```

`super.area()` runs `Circle`'s `area`, never an override of it, so this can't call itself by mistake. `super` is a keyword, and only means something in the methods of a class that extends another. Like a method, it's only ever called.

## Init in a Subclass

Making a subclass's object works as it does for any class, with the base's fields first:

1. every field of the base class gets its starting value, then every field of the subclass;
2. the subclass's `init` runs, with the arguments given when the object is made.

When the base class has an `init`, the subclass's `init` has to call `super.init (...)` as its first statement. That runs the base's `init`, so the base's fields are set up before the subclass's own code uses them:

```
class Voice
    freq: double = 440

    function init (freq: double)
        self.freq = freq
    end
end

class Lead : Voice
    detune: double = 0

    function init (freq: double, detune: double)
        super.init (freq)
        self.detune = detune
    end
end

var l = Lead (220, 3)
print (l.freq, l.detune)    # 220.0	3.0
```

`super.init (...)` is only allowed there, as the first statement of `init`, so each class's `init` runs exactly once for every object.

A subclass without an `init` uses its base's. It's made with the same arguments as its base:

```
class Pad : Voice
    attack: double = 2
end

var p = Pad (110)
print (p.freq, p.attack)    # 110.0	2.0
```

## A Subclass Is Its Base

An object of a subclass can be used anywhere its base class is expected: passed to a `Shape` parameter, stored in a `Shape` variable, or kept in a `[Shape]`. That's safe because a `Circle` has every field and method a `Shape` has:

```
var shapes: [Shape] = { Shape(), Circle(), Ring() }
var i = 0
while i < len (shapes) do
    print (shapes[i].area())
    i += 1
end
```

This prints `0.0`, `3.0` and `2.25`: each object runs its own class's `area`.

It doesn't work the other way. A `Shape` might not be a `Circle`, so it can't be stored where a `Circle` is expected.

An array of a subclass isn't an array of its base either: a `[Circle]` can't be passed where a `[Shape]` is expected. If it could, the code receiving it could store a plain `Shape` in it, and the array that's meant to hold only circles would then hold something without a `radius`.

`==` can compare objects whose classes are related, such as a `Shape` and a `Circle`. It's still true only when both are the same object.

## Converting to a Subclass

Sometimes code holding a `Shape` needs to know whether it's really a `Circle`, to read its `radius`. The checker can't know that before the program runs, so the program has to check while it runs. `as` does that check:

```
function radius (s: Shape): double
    var c = s as Circle
    if c != nil then
        return c.radius
    end
    return 0
end

print (radius (Circle()), radius (Shape()))    # 1.0	0.0
```

Step by step, `s as Circle`:

1. looks at the class `s` was made from;
2. if that class is `Circle`, or a class that extends `Circle` such as `Ring`, gives back the same object;
3. otherwise gives `nil`.

So the result is a `Circle?`, an optional: it might be `nil`. Checking it against `nil` first, as `if c != nil then` does, lets the code inside use `c` as a `Circle`.

`as` binds tighter than any operator between two values, so `s as Circle != nil` asks whether `s` is a circle, without brackets. The value converted can be an optional too: a `Shape?` that's `nil` gives `nil`.

`as` is only for a conversion that could go either way. These are errors, since the checker already knows the answer:

- converting to the object's own class or one of its bases, such as `c as Shape` for a `Circle` `c`. A `Circle` can already be used wherever a `Shape` is expected;
- converting to a class that isn't a subclass, such as `c as Square`, which could only ever give `nil`.

Converting is fast however many classes there are, and allocates nothing: it reads the object's class, and compares one entry of that class's list of bases with the class named. So it's fine in audio code.

## Classes in Modules

A module exports a class with `export class`. Another file then uses it through the module's name, or imports it:

```
import counters
var a = counters.Counter()

from counters import Counter
var b = Counter()
```

A class can extend a class from a module, as in `class Square : shapes.Shape`. A module's own code then runs the subclass's overrides too, when it's given a `Square`.

See [](modules.md).

## Interfaces

An **interface** lists methods without bodies, and any object whose class has those methods can be used as one. See [](interfaces.md).

## How Objects Are Stored

An object is kept on the heap and freed by the garbage collector, the same as a table. In a compiled program its fields are stored one after another at fixed positions, as a record's are, so reading `self.count` is one load from memory, without looking the name up.

An object of a class that extends another, or that another class extends, also stores one pointer before its fields, to its class's **method table**: a list of the class's methods, each at a fixed position. A subclass's table starts as a copy of its base's, with each override replacing its entry and each new method added at the end. So `area` has the same position in `Shape`'s table as in `Circle`'s, and a call such as `s.area()` reads the method at that position in the table of `s`'s own class.

The method table also lists the class's bases, nearest first, and how deep the class is in its hierarchy. `as` reads those: to check for a `Circle`, it reads the entry at `Circle`'s depth, which is in the same place in every class's table.

A class that can be used as an interface has a method table too, with the interfaces' methods in it. See [](interfaces.md).

A compiled program is built whole, so the compiler sees every class in it. It uses the method table only for a call that could really run more than one version. A method that no subclass overrides, such as `describe` above, is called directly, the same as a function. So is every `super` call. A class that no other class extends, that extends none and that can't be used as an interface has no method table at all, and its objects hold only their fields.

Calling a method never allocates. Making an object allocates, the same as making a table does. So audio code makes its objects ahead of time and only calls their methods while it processes sound.
