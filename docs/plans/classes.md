# Classes and Interfaces

## What It's For

Lui has records, which hold named values, and functions, which can be stored in them. A script can already build something that acts like an object out of those: a record of functions that share variables they capture. The widgets module works that way. It has two costs:

- **Every object carries its own functions.** Making a hundred widgets makes a hundred copies of each handler's closure.
- **Nothing ties the functions to the data.** A handler reaches its widget's state only through the variables it happened to capture, so the state is hard to see from outside the function.

This plan adds **classes**, which declare a kind of object's data and its functions together, and **interfaces**, which name a set of functions that different kinds of objects can provide. It answers the "Methods and `self`" question in [](../reference/open-questions.md).

## Terms

- A **class** is a type that declares **fields**, the values each of its objects holds, and **methods**, the functions that work on those objects.
- An **object**, or **instance**, is one value of a class. Every object of a class has the same fields, each with its own value, and shares the class's methods.
- Inside a method, **`self`** is the object the method was called on.
- A class can **extend** another class, its **base class**. The new class is a **subclass**. It has all of its base's fields and methods, and adds its own.
- A subclass **overrides** a method when it writes its own version of a method its base has.
- An **interface** is a list of methods, with their parameter and result types. An object **satisfies** an interface when its class has every method on the list.

## A Class

A class lists its fields, each with a type and a starting value, and its methods:

```
class Counter
    count: int = 0
    step: int = 1

    function bump()
        self.count = self.count + self.step
    end

    function value(): int
        return self.count
    end
end
```

Calling the class's name makes an object. Then a method is called on the object with a `.`, and `self` inside the method is that object:

```
var c = Counter()
c.bump()
c.bump()
print (c.value())    # 2
```

The rules for fields and methods:

- **Every field has a starting value,** written in the class. Each object gets its own: a field `children: [Node] = {}` starts as a new, empty array in every object. So an object is complete before `init` runs.
- **Fields and methods are reached through `self`:** `self.count`, `self.bump()`. A bare name inside a method is always a local, a parameter or a global.
- **A method is only called.** `c.bump()` calls it; `c.bump` without the call is an error. So a method call never makes a closure.
- **`self` is a keyword,** and only means something inside a method, including a function written inside one.

A class is a type, so it can be a parameter's or a variable's type: `function reset (c: Counter)`. A class is matched by its name, not by its fields, as a record type that names itself is (see [](../reference/static-types.md)). A record with fields `count` and `step` isn't a `Counter`. A class can always name itself, as in a field `children: [Node]` or a method `function add (child: Node)`: the checker knows what `Node` is before it reads the fields.

### Making an Object

When the starting values aren't enough, a class has an `init` method. Calling the class's name passes its arguments to `init`, after every field has its starting value:

```
class Voice
    freq: double = 440
    gain: double = 1

    function init (freq: double)
        self.freq = freq
    end
end

var v = Voice (220)
```

A class without `init` is made with no arguments. `init` returns no value, and runs only when an object is made: calling `v.init (110)` is an error, so an object is set up exactly once.

### How It's Stored

An object is made on the heap, and the garbage collector frees it, the same as a table. Its fields are at positions fixed when the program is checked, so reading `self.count` is one load: no lookup by name. The methods are stored once per class, in its **method table**, and every object points to its class's table.

So calling a method never allocates. Audio code can call methods on objects it was given, as long as it doesn't make new ones while it processes sound.

## Class Hierarchies

### Extending a Class

A class extends at most one other class, named after a `:`:

```
class Shape
    x: double = 0
    y: double = 0

    function area(): double
        return 0
    end
end

class Circle : Shape
    radius: double = 1

    override function area(): double
        return 3.14159 * self.radius * self.radius
    end
end
```

A `Circle` has `x`, `y` and `radius`. Its base's fields come first, at the same positions they have in a `Shape`, and its own fields follow. That's why code written for a `Shape` can read a `Circle`'s `x`: it's in the same place.

A subclass can't declare a field with a base field's name, so it can't give an inherited field a different starting value. It sets a different value in its `init` instead.

Only single inheritance: a class with two bases would have two sets of fields that both want to come first, and two versions of any method both bases have. Interfaces, below, cover what a second base would be used for.

### Overriding

A subclass's method table starts as a copy of its base's. Each method the subclass overrides replaces one entry, and each new method adds one. A call such as `s.area()` looks up `area` at a position fixed when the program is checked, in the table of the object's own class. So for a `Circle` stored in a `Shape` variable, `s.area()` runs `Circle`'s version.

An overriding method is marked `override`, and the checker holds it to two rules:

- Its parameter and result types are the same as the base's method.
- A method marked `override` that has no method of the same name in a base is an error, and so is a method with a base's name that isn't marked `override`.

The second rule catches two mistakes: a typo, such as `aera`, that would quietly add a new method instead of replacing one, and adding a method to a base class that some subclass already has by accident.

### Calling the Base's Version

`super.area()` calls the base class's version of a method directly, without the method table. An override often does its own work and then the base's:

```
override function paint (g: graphics.Graphics)
    super.paint (g)
    graphics.draw_text (g, "on top", 0, 0, 100, 20, graphics.left)
end
```

### Making a Subclass's Object

Making a subclass's object sets every field to its starting value, base fields first, then runs `init`. When the base has an `init`, the subclass's `init` calls `super.init (...)` as its first statement, so the base's fields are set up before the subclass's code uses them. If the subclass has no `init`, it takes its base's parameters and passes them on.

### Subclasses as Their Base

A `Circle` can be used anywhere a `Shape` is expected: passed to a parameter, stored in a variable, kept in a `[Shape]`. Going the other way needs a check while the program runs, since a `Shape` might not be a `Circle`. `s as Circle` gives a `Circle?`: the object, if it's a `Circle` or a subclass of one, or `nil` if it isn't:

```
var c = s as Circle
if c != nil then
    print (c.radius)
end
```

## Interfaces

### Why Interfaces

Two ways of organizing code depend on something like interfaces:

- **Dependency inversion.** Code that holds a program's rules shouldn't depend on the details around it, such as files, audio devices or windows. So the inner code declares what it needs as an interface, and the outer code provides an object that satisfies it. The inner code can then be built, read and tested without the details.
- **Seams.** Testing code that wasn't written to be tested means replacing something it calls, such as a real audio device, with a stand-in that records what happened. A **seam** is a place where that replacement can be made without editing the code under test. The common ways to make one are to extract an interface from the class being replaced and have the code take that interface, and to pass the dependency to `init` instead of making it inside.

Lui already has a small seam: a parameter with a function type. A function that takes `read: () -> double` can be handed a real sensor's function or a fake one. Interfaces extend that to a group of methods, and let an object be passed as itself instead of as separate functions that capture it.

### Satisfying by Shape

An interface lists methods:

```
interface Clock
    function now(): double
end
```

A class satisfies an interface when it has methods with the same names and types. It doesn't have to name the interface. This class satisfies `Clock` without saying so:

```
class SystemClock
    function now(): double
        return time()
    end
end

class FakeClock
    t: double = 0

    function now(): double
        return self.t
    end
end
```

Code that needs the time takes a `Clock`, and its tests pass a `FakeClock`:

```
class Metronome
    clock: Clock
    last: double = 0

    function init (clock: Clock)
        self.clock = clock
    end

    function due (interval: double): bool
        return self.clock.now() - self.last >= interval
    end
end
```

Matching by shape is what makes interfaces useful for code that's already written. To put a seam in front of a class, a script declares an interface listing the methods it uses, and nothing in the class changes. That works for a class in another module, and for a class over a C++ type that the script can't edit at all. The inner code owns the interface, as dependency inversion asks, and the outer class never imports it.

A class can still name the interfaces it means to satisfy, after its base: `class SystemClock : Clock`, or `class Circle : Shape, Drawable`. Then a missing or mistyped method is reported at the class, instead of where an object is first passed as the interface. Naming interfaces doesn't change what satisfies them.

Interfaces match by shape, like record types, while classes match by name. A class's name says what an object is. An interface says only what it can do, so any object that can do it fits.

### Calling Through an Interface

A value of an interface type is the object itself, so using an object as an interface costs nothing, and calling a method through it allocates nothing. Each method an interface lists, by name and type, has one place for the whole program at the start of every method table, which holds the class's own method, override included, or null. So interfaces with the same methods share places, and either can stand in for the other.

An interface value is never `nil` unless its type is optional, `Clock?`.

## Classes Over C++ Types

The toolkit's core is C++: `lui::widgets::Widget`, the tree, events and drawing. A script's widget class should extend `Widget` the same way it extends a Lui class, and the `widgets` module can do that without anything special in the compiler.

1. **The module's `Widget` is a Lui class.** It holds the C handle, `handle: Handle?`, and its methods call the C functions. It has no `init`, so a script's class never has to call `super.init`.
2. **The C++ object is made the first time it's needed.** `native()` makes it by calling `make_native()`, which `Entry` overrides to make the C++ entry, the one built-in widget still written in C++. `Widget`'s own makes a `ScriptWidget`.
3. **It hands C its methods.** `attach_native` sets each handler, such as `paint`, to a function that calls `self.paint (g)`. That call goes through the method table, so it runs whichever version the object's class has. The object keeps those functions, and C refers to them weakly.
4. **Its own methods call the C++ defaults.** `Widget`'s `obstructed` calls `lui_widget_base_obstructed`, which runs `lui::widgets::Widget::obstructed`, so a subclass that doesn't override it gets the toolkit's behavior, and one that does can still call `super.obstructed (x, y)`. The other handlers' C++ defaults do nothing, so `Widget`'s versions are empty.
5. **Built-in widgets are Lui classes.** `Button`, `TextButton`, `Ranged`, `Slider` and `Dial` extend `Widget` in the module, handle the mouse in its methods, and draw with a `Style`, found on the widget, its parents or the global one. They report through methods: a button calls `clicked`, and a slider or dial `value_changed`, which a subclass overrides.

```
import graphics
import widgets

class Pad : widgets.Widget
    clicks: int = 0

    override function paint (g: graphics.Graphics)
        graphics.set_color (g, graphics.rgb (32, 40, 48))
        graphics.fill_rect (g, 0, 0, self.width(), self.height())
    end

    override function obstructed (x: int, y: int): bool
        return true
    end

    override function pressed (event: widgets.Event*)
        self.clicks = self.clicks + 1
        self.repaint()
    end
end
```

The module sets every handler, whichever methods a class overrides (see Widgets under Performance).

The C side has one function that runs the toolkit's own version of a handler, `lui_widget_base_obstructed`, for the one handler whose C++ default does something.

## Performance

Speed comes first in this design: a feature that makes every program slower to make some programs easier to write is left out. Each rule below is decided, and each one is checked with a benchmark when its step is built.

### Objects

An object is laid out the way a record is in compiled code (see How Values Are Stored in [](../reference/static-types.md)): its fields one after another at fixed positions, an `int` or a `double` stored as the number itself, and a `bool` as one byte. When the class extends another or another extends it, one pointer to the class's method table comes before the fields. So:

- **Reading a field is one load,** at a position the checker worked out. Nothing is looked up by name, and nothing checks the field's type.
- **Making an object is one allocation,** however many methods its class has.
- **The method tables aren't the collector's work.** A compiled program keeps them in read-only memory, and the collector traces only an object's fields.

### Direct Calls

A call through a method table is **indirect**: the program loads the method's address, then jumps to it. That costs little by itself, but it hides the method from the C++ compiler, which can't **inline** it, copying the method's body into the caller so the call costs nothing and the two can be optimized together. In an audio loop that runs for every sample, inlining is often most of the speed.

So a call is **direct** whenever the method it runs is known before the program runs. A compiled program is built whole: every module it imports is in the same binary, so the compiler sees every class there is. It calls a method directly when:

- no class extends the object's class, or none of those that do overrides the method;
- the call is `super.paint (g)`, which always names one method;
- the object's exact class is known where the call is, such as just after it's made.

That needs no keyword: a class nobody extends gets direct calls without saying so. Only a call that could really run more than one method goes through the table.

The interpreter can't see the whole program, since a host or the console can run another program later that adds a subclass. It calls through the table whenever some class extends the object's class, even one that doesn't override the method. Each class is marked when it's first extended, and a later program is checked before it runs, so a call is direct until the mark is set and goes through the table from then on.

### Interface Calls

A call through an interface reads the object's method table, then the code at the method's place, the same two loads as a call that can run an override. An interface value is one pointer, the object, so arrays, maps, optionals and the collector treat it as an object. A class that can be used as some interface in the program gets a method table for it, even outside any hierarchy, at the cost of one pointer in each of its objects and one entry in its table for each method interfaces list.

The compiler makes these direct too. When every class in the program that can be used as a given interface runs the same code for a method, every call of it through that interface runs that code, so it's called directly and can be inlined. That's the usual case for a seam: the shipped program uses the real class, and only the tests' program has a second, fake one. So a seam costs nothing in the program that ships.

### Converting to a Subclass

`s as Circle` has to find out whether `s` is a `Circle` or a subclass of one. Each class keeps an array of its bases, its base's base and so on up to the top, with its own depth in the hierarchy. The check reads the object's depth, and if it's at least `Circle`'s, the entry in the object's class's array at `Circle`'s depth, and compares it with `Circle`. Counting the load of the object's method table, that's three loads and two comparisons however deep the hierarchy is. The interpreter walks up from the object's class instead, which for a shallow hierarchy is as quick.

### Widgets

A call from C++ into Lui costs more than a call within Lui, and the toolkit sends a widget an event for every mouse movement. The `widgets` module sets every handler on the C++ object, so each event crosses into Lui, even when the widget's class leaves that method empty. That keeps the language free of a way to ask which methods a class overrides. If those calls show up in a profile, setting only the overridden handlers is the fix, and needs that way to ask.

### Realtime Code

Calling a method, through a class or an interface, never allocates, and neither does `super` or `as`. Making an object does allocate, the same as making a table. So audio code makes its objects ahead of time and only calls their methods while it processes sound.

## Still Open

- **Records as interface values.** Whether a record whose fields are functions can satisfy an interface. A test could then fake a `Clock` with `{ now = function(): double return 0.5 end }`, without a class. The record's functions have no `self`, so a call through the interface would need a second way to dispatch.
- **Methods without a body.** A base class that leaves some methods for subclasses to write, which can't be made on its own. Interfaces cover most of the same uses.
- **Private fields and methods.** Whether a class can hide fields from code outside it, and whether that's per class or per module, as `export` is now.
- **Fields added later.** A class's fields are fixed by its declaration. Whether an object can be given new fields while the program runs, as a table can.
- **Objects that don't allocate.** An object that never outlives the function that makes it could be stored in that function's frame, the way a fixed-size array is, so audio code could make one while it processes sound. That needs the compiler to prove the object isn't kept anywhere, or a rule like the fixed-size array's.
- **Records and `self`.** Whether a function stored in a record ever gets a `self`, or records stay data with plain functions, and methods are only for classes.

## Steps

Each step is built in the interpreter and in compiled programs, with tests, docs and benchmarks, before the next starts. The benchmarks compare against a plain function call: a direct method call costs the same as one, and a call through a table costs no more than calling a closure does now. Each new keyword (`class`, `self`, `override`, `super`, `interface`, `as`) goes into the Pygments lexer in `docs/conf.py` and the VSCode grammar along with the code.

1. **Classes** (built): fields with starting values, methods, `self`, calling the class's name, `init`, and a class naming itself. See [](../reference/classes.md).
2. **Extending a class** (built): fields stacked after the base's, method tables, `override` and its checks, `super`, `init` calling `super.init`, and direct calls in compiled programs. Only an object of a class in a hierarchy holds a method-table pointer, so a class that extends none and that none extends costs what it did in step 1. Direct calls come from the first two rules in Direct Calls; calling directly where the object's exact class is known is left for later.
3. **`as`** (built): a checked conversion from a class to its subclass, with each class's array of bases. The bases and the depth are stored in the method table, just before the methods, so an object needs nothing more than the pointer it has. A class's own class, a base or an unrelated class is an error with `as`, and the value converted can be optional.
4. **Interfaces** (built): matching by shape, interface values, direct calls when only one method can run, classes naming the interfaces they mean to satisfy, and `as` from an interface to a class. An interface's value is the object, with the interfaces' methods in each method table, instead of two pointers. A field can leave out its starting value when `init` sets it first, so a class can hold an interface. An interface doesn't include another's methods yet. See [](../reference/interfaces.md).
5. **Widgets as classes** (built): the `widgets` module's `Widget` and built-ins are classes, their C++ objects are made when first needed, every handler is set, built-in widgets report through methods such as `clicked`, and `lui-widgets-c` has `lui_widget_base_obstructed`. Buttons, sliders, dials and their styles were then moved from C++ to Lui. See [](../widgets/scripts.md).
