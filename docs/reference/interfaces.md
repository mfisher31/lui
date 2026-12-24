# Interfaces

An **interface** is a list of methods, each with its name and its parameter and result types, but no body. Any object whose class has those methods can be used where the interface is expected. An interface says what an object can do, and leaves out what the object is.

## Why Interfaces Are Useful

Code often needs something it shouldn't have to know the details of. A metronome needs to know the time, but whether the time comes from the system's clock or from a test that sets it by hand doesn't matter to the metronome. If the metronome took a `SystemClock`, its tests would have to wait for real time to pass.

An interface lets the metronome say only what it needs: something with a method `now` that gives a `double`. The program passes a real clock, and the tests pass a fake one. Because the metronome takes the interface, its code doesn't change, and can be tested without the real clock. A place where one object can be swapped for another like this, without editing the code that uses it, is called a **seam**.

## Declaring an Interface

An interface starts with `interface` and its name, lists its methods and ends with `end`:

```
interface Clock
    function now(): double
end
```

Each method is written like a function's first line: its name, its parameters, each with its type, and its result type if it gives one. There's no body: each class that can be used as the interface writes its own. An interface lists only methods. It has no fields, and doesn't list `init`, since an object is always made by calling its class.

Like classes, interfaces are declared at the top level of a file, and can be used above the place they're declared.

## Satisfying an Interface

A class **satisfies** an interface when it has each of the interface's methods, with the same name and exactly the same parameter and result types. The class doesn't have to mention the interface. Both of these classes satisfy `Clock`:

```
class SystemClock
    function now(): double
        return 12.5    # would read the system's time
    end
end

class FakeClock
    t: double = 0

    function now(): double
        return self.t
    end
end
```

So an object of either class can be used as a `Clock`:

```
function report (clock: Clock)
    print ("the time is", clock.now())
end

report (SystemClock())    # the time is	12.5
var fake = FakeClock()
fake.t = 3
report (fake)             # the time is	3.0
```

Inside `report`, `clock.now()` runs the `now` of the object's own class. A class can have more methods than the interface lists, and a method it inherits counts the same as one it writes. A subclass of a class that satisfies an interface satisfies it too.

Matching by methods is what lets an interface be added later. To put a seam in front of a class, a program declares an interface listing the methods it uses, and nothing in the class changes, even if the class is in a module the program can't edit.

A record can't be used as an interface, even one with functions in its fields: only an object of a class can.

## Naming the Interfaces a Class Satisfies

A class can still name the interfaces it means to satisfy, after a `:`. When the class extends another, the class it extends comes first:

```
class Ticker : Clock
    function now(): double
        return 0
    end
end

class Precise : FakeClock, Clock
end
```

Naming an interface doesn't change what satisfies it, but it changes where a mistake is found. If `Ticker`'s `now` gave an `int`, the checker would report it at `Ticker`, instead of at the first place a `Ticker` is passed as a `Clock`.

## Using an Interface

An interface's name is a type, so it can be a variable's, a parameter's, a field's or an array's element type. A value of an interface type holds an object. It's never `nil`, unless the type is optional, as `Clock?` is.

A field whose type is an interface usually has no starting value, since an interface has no value of its own to start with. The class's `init` sets it, as explained in [](classes.md):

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

var test = FakeClock()
var m = Metronome (test)
print (m.due (1))    # false
test.t = 2
print (m.due (1))    # true
```

The test moves time forward by setting the fake clock's `t`, without waiting.

Through an interface, only its methods can be called. `clock.t` is an error even when the object is a `FakeClock`, because the interface doesn't promise a `t`. To reach the object as its class, convert it with `as`:

```
var c: Clock = FakeClock()
var fake = c as FakeClock
if fake != nil then
    fake.t = 10
end
```

`c as FakeClock` gives a `FakeClock?`: the object if its class is `FakeClock` or extends it, otherwise `nil`. Any class can be named, since a class that doesn't satisfy the interface might have a subclass that does.

`==` compares a value of an interface with another, or with an object of a class that can be used as it: they're equal when they hold the same object.

Two interfaces with exactly the same methods can each be used as the other. An interface with more methods can't be used as one with fewer: a value is used only as the interface it has.

## Interfaces in Modules

A module exports an interface with `export interface`. Its name is only a type, never a value, since nothing makes an interface's objects. A module's code can take values of its interface, and a file that imports the module can pass objects of its own classes:

```
import timing

class Fake
    function now(): double
        return 0.5
    end
end

print (timing.twice (Fake()))
```

## How Interface Calls Work

A value of an interface is just the object, so using an object as an interface costs nothing, and an interface's value takes no more room than an object's.

In a compiled program, each method that any interface lists, by name and type, has one fixed place for the whole program, at the start of every method table. Each class that can be used as an interface has a method table, with its own method at each place it has one. A call such as `clock.now()` reads the object's table, then the method at `now`'s place, and calls it: the same work as calling a method that a subclass overrides. When only one method can run, because every class that satisfies the interface has the same `now`, the call is direct, the same as calling a function.

The interpreter finds the method by its name. Each call through an interface remembers the last class it saw and that class's method, so calls on objects of the same class find it only once.

Calling through an interface never allocates, so audio code can use interfaces while it processes sound.
