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
| `string` | `const char*` (see [Strings](#strings)) |
| a type declared in an `extern` block | a pointer (see [Opaque Types](#opaque-types)) |

C also has types that Lui doesn't, which a declaration can use (see [C's Own Types](#cs-own-types)):

| C's type | Written | Lui code sees |
|---|---|---|
| `int8_t`, or `signed char` | `int8` | `int` |
| `uint8_t`, or `unsigned char` | `uint8` | `int` |
| `int16_t`, or `short` | `int16` | `int` |
| `uint16_t`, or `unsigned short` | `uint16` | `int` |
| `int32_t`, or `int` | `int32` | `int` |
| `uint32_t`, or `unsigned int` | `uint32` | `int` |
| `float` | `float` | `double` |
| `void*`, any pointer | `pointer` | a pointer |

A `string` or an opaque type can be optional, written with `?`, where C can give or take `NULL` (see [NULL Is nil](#null-is-nil)).

A parameter can also be an array of one of C's number types, such as `[float]`, which C takes as a pointer to its first element (see [Arrays](#arrays)).

A declaration has to match the C function. Lui can't see the C code, so it can't check that it does: if a declaration says `double` where the C function takes an `int64_t`, calls to it pass the wrong value. A C function's documentation, or the header file that declares it, gives its types.

A C function can have up to 8 parameters that are `double`s or `float`s, and up to 8 of every other type together.

## C's Own Types

A number in C has a size: how many bits hold it. Lui's `int` is 64 bits, and so is its `double`. C uses smaller numbers too, and a declaration has to say which one a C function uses, because a 32-bit number is passed and returned differently from a 64-bit one.

Take `strcmp`, which compares two strings. C declares it as returning an `int`, which is 32 bits:

```c
int strcmp (const char* a, const char* b);
```

Declared with Lui's `int`, the result would be read as 64 bits, and the half C never set would hold whatever was left there. Declared with `int32`, it's read as 32 bits:

```
extern
    function strcmp (a: string, b: string): int32
end

print (strcmp ("a", "b") < 0)   # true
```

`int8`, `uint8`, `int16`, `uint16`, `int32`, `uint32`, `float` and `pointer` are C's types. On their own, they're written only in `extern` declarations, and each call converts between them and Lui's own types:

- **`int8`, `int16` and `int32`** are 8, 16 and 32-bit ints, and **`uint8`, `uint16` and `uint32`** are the same sizes without a sign. Lui code sees each one as an `int`. A result is widened to 64 bits: a signed one keeps its sign, and an unsigned one is always 0 or more, up to 255, 65535 or 4294967295. An argument is cut to its low bits, as a cast in C does, so an `int` too big for the type wraps around: 300 as a `uint8` is 44, and 255 as an `int8` is -1.
- **`float`** is a 32-bit floating-point number, which Lui code sees as a `double`. An argument is rounded to the nearest `float`, so it can lose precision: `0.1` isn't exactly a `float`. A result is exact as a `double`.
- **`pointer`** is any pointer, which C writes as `void*`. A C function that takes a `pointer` takes a value of any opaque type. One that gives a `pointer` gives a value of the type `pointer`, which can only be given back to C functions that take one. It can be optional, as `pointer?`.

Audio libraries use all of these: `float` for samples and gains, and `uint32_t` for port numbers and sample counts.

## Arrays

C functions often work on many numbers at once: a block of audio samples, or the bytes read from a file. C passes them as a pointer to the first one, with the rest following it in memory, each the size of its type. A C function that fills a buffer of samples looks like this:

```c
void fill_ramp (float* out, int64_t count);
```

An array of one of C's number types keeps its elements the same way, so C can read and write them where they are. It's written with the C type in brackets: `[float]`, `[uint8]`, `[int16]`. Any Lui code can make one; it's only the types on their own that are kept for `extern` declarations.

```
extern "ramps"
    function fill_ramp (out: [float], count: int)
end

var samples: [float] = { 0, 0, 0, 0 }
fill_ramp (samples, len (samples))
print (samples[1])
```

Step by step:

1. `var samples: [float] = { 0, 0, 0, 0 }` makes an array of four floats, stored one after another in 16 bytes, as C stores a `float[4]`.
2. `fill_ramp (samples, len (samples))` gives C the address of `samples[0]`. C writes its numbers there, straight into the array: nothing is copied either way.
3. `samples[1]` reads the second float back. Lui code sees it as a `double`.

Lui code uses one of these arrays like any other array: it indexes it, adds elements to the end, and passes it to `len`. Each element is converted when it's stored, the same way an argument is: an `int` is cut to the type's bits, and a `double` rounded to a `float`.

```
var bytes: [uint8] = { 300, -1 }
print (bytes[0], bytes[1])      # 44   255
```

An array of a C type is a type of its own. A `[float]` can't be stored where a `[double]` is expected, or the other way around, because their elements are stored differently.

Two rules keep a C function's use of an array safe:

- **C writes only inside it.** C knows only the address of the first element, not how many there are, so pass the length too, and make the array long enough first. Writing past the end overwrites other memory.
- **C doesn't keep the address after the call returns.** The array moves when it grows, and the collector frees it once Lui code can't reach it.

An array can only be given to C, not taken from it: a C function can't return one, because a pointer doesn't say how many elements follow it.

### Fixed-Size Arrays and C

A [fixed-size array](static-types.md#fixed-size-arrays) can be given to C the same way. Where a C function takes `[uint8]`, it takes a `[uint8, 1024]` too: C gets the address of its first element, which is where the array is stored. Since a fixed-size array never moves, nothing is allocated before, during or after the call, which suits code that reads data as it arrives, such as from a file, a socket or a serial port:

```
extern
    function read (fd: int32, into: [uint8], size: int): int
end

var buffer: [uint8, 1024]
var got = read (fd, buffer, len (buffer))
```

Each call reads into the same 1024 bytes. A parameter can also be written with its length, as `[double, 64]`, to take only fixed-size arrays of that type and length. That's also how a C function takes `int`s or `double`s in place, since only fixed-size arrays store those as C does.

## Structs

A **struct** in C is a group of values, called fields, stored one after another in one block of memory. Many C libraries share structs with the code that calls them: they fill one in for the caller to read, or read one the caller filled in. C declares a struct like this:

```c
struct Point {
    int32_t x;
    double y;
    const char* name;
};
```

An `extern` block declares the same struct with `struct`, a field on each line, and `end`:

```
extern "shapes"
    struct Point
        x: int32
        y: double
        name: string?
    end
    function point_print (p: Point*)
end
```

The fields have to be in the same order as in C, with the same types, because that order decides where each one is stored. Lui works out where each field goes using C's rules: each field starts at a multiple of its own size, so there can be unused bytes before it, and the struct ends at a multiple of its largest field's size. For `Point`, `x` takes bytes 0 to 3, bytes 4 to 7 are left unused so that `y` starts at 8, and `name` takes bytes 16 to 23, for 24 bytes in all, exactly as C lays it out.

A field can be:
- an `int`, a `double`, a `bool`, or one of C's number types, such as `int32` or `float`;
- a `string`, which C holds as a `const char*`;
- a pointer: `pointer`, a type declared with `type`, or a pointer to a struct (see below). A string or a pointer can be optional, with `NULL` for `nil`;
- another struct, or a [fixed-size array](static-types.md#fixed-size-arrays), stored inside the struct itself.

### A Struct Variable

A variable of a struct type is stored in place, the same way as a fixed-size array: in its function's frame, or in the program's memory at the top level. It's declared without a value, and every field starts at zero. Its fields are read and written with `.`:

```
var p: Point
p.x = 3
p.y = 0.5
point_print (p)
```

Step by step:

1. `var p: Point` makes 24 zeroed bytes for `p`, laid out as above. Nothing is allocated on the heap.
2. `p.x = 3` writes 3 as an `int32` into bytes 0 to 3. Each field is converted when it's written, the same way a C function's argument is.
3. `point_print (p)` gives C the address of `p`'s first byte. C reads the fields where Lui wrote them, and anything C writes is there in `p` after the call.

A struct follows the same rules as a fixed-size array, because it's gone when its function returns: its fields can be read and written, and it can be passed to a function, but it can't be copied, assigned as a whole, returned, stored in a table, or used by a function written inside its own.

A field that's a struct or a fixed-size array is used in place too: `box.corner.x = 1` and `box.size[2] = 0.5` write straight into `box`.

### Pointers to Structs

C often keeps a struct itself and hands out its address. The type of that address is the struct's name followed by `*`: a `Point*` is a pointer to a `Point`. Its fields are read and written the same way, through the pointer, into C's own struct:

```
extern "shapes"
    function shapes_origin(): Point*
end

var origin = shapes_origin()
print (origin.x)
origin.x += 1
```

A pointer to a struct works like any other pointer from C: it can be optional, as `Point*?`, with `nil` for `NULL`, compared, handed back to C, and freed with `gc` (see [Freeing](#freeing)).

A C function that takes a pointer to a struct is declared with `Point*`. It takes a `Point*`, or a `Point` variable, whose address it's given. A C function can't take or return a struct itself, only a pointer to one.

### Structs That Point to Themselves

C builds lists and trees from structs that point to more of the same struct. Each item of a list points to the next one, and the last points to `NULL`:

```c
struct Item {
    int64_t value;
    struct Item* next;
};
```

The Lui declaration has the same shape. `next` is optional, as `Item*?`, because the last item's is `NULL`, which Lui sees as `nil`:

```
extern "lists"
    struct Item
        value: int
        next: Item*?
    end
    function lists_first(): Item*?
end

function total (item: Item*?): int
    if item != nil then
        return item.value + total (item.next)
    end
    return 0
end

print (total (lists_first()))
```

`total` adds an item's value to the total of the items after it, and stops at `nil`, the end of the list.

A field holding a C function's address can take a pointer to its own struct the same way, such as `run: (Plugin*) -> ()` in a `Plugin`. Structs are declared in any order, so two structs can point to each other.

A struct can't hold itself, only a pointer to itself. A struct is stored in place, so one that held itself would hold another inside it, and that one another, without end:

```
extern
    struct Item
        value: int
        next: Item    # error: the struct 'Item' can't hold itself, only a pointer to itself, such as Item*
    end
end
```

### Arrays of Structs

C stores an array of structs as one struct after another, each starting where the one before it ends. A C function that moves many points at once takes the address of the first one, and the count:

```c
void points_shift (struct Point* points, int64_t count, int32_t dx);
```

In Lui, an array of structs is a fixed-size array, such as `[Point, 3]`. It's stored in place, the same way as any fixed-size array, and its elements are laid out as C lays out a `Point[3]`. A C function declared to take `Point*` takes it, and gets the address of its first element:

```
extern "shapes"
    function points_shift (points: Point*, count: int, dx: int32)
end

var points: [Point, 3]
points[1].x = 5
points_shift (points, len (points), 10)
print (points[0].x, points[1].x)     # 10   15
```

Step by step:

1. `var points: [Point, 3]` makes three zeroed `Point`s in a row: 72 bytes, since each `Point` takes 24.
2. `points[1].x = 5` writes into the second `Point`, where it's stored. `points[1]` is that struct itself, not a copy.
3. `points_shift (points, len (points), 10)` gives C the address of `points[0]`. C reaches the others by counting forward from it, and its changes are there in `points` after the call.

An array of structs always has a fixed size. A growing array moves its elements to a bigger block when it runs out of room, and a struct is used in place, so it would move out from under any code using it. `[Point]` on its own is an error.

### Arrays of Pointers

C also passes lists of pointers: an array whose elements are addresses, often with a `NULL` after the last one to mark where the list ends, instead of a count. A C function that takes such a list is declared like this:

```c
int64_t points_total (const struct Point* const* list);
```

An array of pointers to structs, or of an opaque type, stores those addresses one after another as C does, so it can be given to C the same way as an array of numbers. When the list ends with `NULL`, its element type is optional, so that `nil` can be stored as the last element:

```
extern "shapes"
    function points_total (list: [Point*?]): int
end

var origin = shapes_origin()
var list: [Point*?] = { origin, origin, nil }
print (points_total (list))
```

`list` holds three addresses: the origin's twice, then `NULL`. `points_total` adds up the `x` of each point until it reaches the `NULL`.

`nil` is stored as `NULL`, and reading a `NULL` element back gives `nil`. If the element type isn't optional, reading a `NULL` is an error, the same as for a struct's field.

An array of pointers can grow, since its elements are addresses, not the structs themselves: moving the addresses doesn't move what they point to. It can also have a fixed size, such as `[Point*?, 8]`, which starts with every element `NULL`.

The array only holds addresses. The structs they point to have to stay alive for as long as C uses the list, the same as for [fields that hold pointers](#fields-that-hold-pointers).

### Fields That Hold Pointers

A field that holds a pointer only holds an address, and the collector doesn't look inside structs to see it:

- **Reading a `string` field** copies C's text into a new Lui string. If the field holds `NULL`, it's `nil` for a `string?`, and an error for a `string`.
- **Writing a `string` field** stores the address of the Lui string's bytes. The struct doesn't keep the string, so something else, such as a variable, has to keep referring to it for as long as C uses the struct.
- **A pointer given to `gc`** can be freed by the collector even while a struct field still holds it, once nothing else refers to it.

## C Functions' Addresses

Some C functions have no name a program can look up. C reaches them through their **address**: where the function's code starts in memory, stored like any other pointer. A library often hands out a struct of these addresses, one for each thing it can do, so the caller can reach a plugin's or a driver's functions without knowing their names. C declares such a field with the function's parameters and result:

```c
struct Ops {
    const char* name;
    int64_t (*add) (int64_t, int64_t);
    void (*reset) (void);
};
```

In an `extern` block, a field like this is written with a function type: the parameter types in brackets, `->`, then the result type, or `()` for none. The types are the ones a C function declared in the block can take and return:

```
extern "ops"
    struct Ops
        name: string
        add: (int, int) -> int
        reset: () -> ()
    end
    function ops_get(): Ops*
end

var ops = ops_get()
print (ops.add (2, 3))      # 5
ops.reset()
```

Step by step:

1. `ops_get()` gives a pointer to C's `Ops` struct.
2. `ops.add` reads the address stored in the field `add`.
3. `ops.add (2, 3)` calls the C function at that address. Its arguments are checked and converted exactly as for a C function declared in the block, and the call is made the same way, so nothing is allocated.

A C function can also return an address, written the same way as its result type: `function ops_adder(): (int, int) -> int`.

An address can be stored in a variable, compared, written into another struct's field, and called from there. It's a value of its own type, a **C function**, not a Lui function: it can't be stored where a Lui function is expected, and a Lui function can't be stored in its place, because C calls the two in different ways. An error shows the difference:

```
'g' is a function (int) -> int, so it can't hold a C function (int) -> int
```

A field that C may leave `NULL` is optional. The function type goes in brackets, `add: ((int, int) -> int)?`, since `(int, int) -> int?` is a function that returns an `int?`. As with any optional, check that it isn't `nil` before calling it. Reading a `NULL` from a field that isn't optional is an error.

## Callbacks

A **callback** is a function a program gives a C library for the library to call later: a GUI calls one when a button is clicked, and a sort calls one to compare two items. C passes a callback as the function's address, and usually a second pointer with it, called **user data**, that it hands back on every call so the function can tell which of its uses it's being called for:

```c
void button_on_click (Button* b, void (*handler) (void* data, int32_t x, int32_t y), void* data);
```

A Lui function can be a callback. In an `extern` block, a C function's parameter of a function type takes one:

```
extern "buttons"
    type Button
    function button_on_click (b: Button, handler: (int32, int32) -> ())
end

var clicks = 0
button_on_click (ok, function (x: int, y: int)
    clicks += 1
end)
```

Step by step:

1. `handler: (int32, int32) -> ()` declares the parameter as a Lui function that C calls with two `int32`s and that gives back nothing. Its types are the ones a C function declared in the block can take and return, except arrays, since C can't say how long one is.
2. The call gives C two arguments in the parameter's place: the address of a C function that runs the Lui function, then the user data that C function needs. That's why the parameter is written once in Lui but takes two in C, `handler` and `data`.
3. When C calls `handler (data, x, y)`, the Lui function runs with `x` and `y`, converted as a C function's result is. Here it counts the click in `clicks`, which it captured.

C has to give the user data **first**, before the function's own arguments, as `button_on_click` does. A C library that puts it last, or takes no user data, needs a small C function in between.

A parameter whose type is optional, `handler: ((int32, int32) -> ())?`, also takes `nil`, which gives C two `NULL`s.

### Keeping a Callback Alive

C refers to a callback **weakly**: giving a Lui function to C doesn't keep it from being collected. Lui code has to keep the function reachable, in a variable or a table, for as long as C may call it. Once nothing in Lui refers to it, a collection can free it, and a call from C after that does nothing and gives back zero.

That's on purpose. A function often refers to the C object it's given to, such as a click handler that changes its own button. If C kept the function alive, the function would keep the button alive, and neither could ever be freed.

In the example above, the function is passed straight to C and kept nowhere else, so a collection can free it before any click. To keep it, store it first:

```
var on_click = function (x: int, y: int) clicks += 1 end
button_on_click (ok, on_click)
```

Each Lui function given to C takes a few bytes that stay until the program ends, because C may still hold them.

### When C Calls

C can only call a callback on the thread that runs Lui, while Lui is calling into C, such as during a call that runs a GUI's event loop. A callback can call C functions itself, which can call callbacks in turn.

A runtime error in a callback can't pass through C's code. It ends the callback, C's calls to callbacks do nothing until the C function Lui called returns, and the error is raised there. In a compiled program, a runtime error ends the program, as it does anywhere else.

A string a callback gives back to C is only good until Lui code runs again: C has to copy it to keep it.

## Calling a C Function

A C function is called like a Lui function, and the type checker checks its arguments the same way. An `int` argument is turned into a `double` where the function takes a `double`, so `pow (2, 10)` is the same as `pow (2.0, 10.0)`.

A C function can only be called. It isn't a value, so it can't be stored in a variable or passed to another function, and its name can't be assigned or declared again. To pass one, wrap it in a Lui function:

```
var round_down = function (x: double): double return floor (x) end
```

## Where C Functions Are Found

A plain `extern` block declares functions that are in the running program already. That includes the C library and the math library, and functions that a program embedding Lui makes available.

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

## Strings

C has no string type of its own. A C function takes text as a `const char*`: the address of the text's first byte. C reads bytes from there until it reaches a byte that is zero, written `'\0'`, which marks the end.

A `string` parameter passes a Lui string that way. Every Lui string is stored with a `'\0'` after its bytes, so C reads exactly the string:

```
extern
    function strlen (text: string): int
end

print (strlen ("hello"))   # 5
```

Two things to know:

- **A string with a `'\0'` inside it looks shorter to C.** C stops at the first one, so it never sees the rest.
- **C can't keep the address.** It's only good while the call runs. After that, the garbage collector can free the string, so a C function mustn't store the address to use later.

A `string` result works the other way. When a C function gives back a `const char*`, Lui copies the bytes, up to the `'\0'`, into a new Lui string. The C string still belongs to the C code, and Lui never frees it.

## Opaque Types

Many C libraries make things and hand back a pointer to them: an open file, a plugin, a connection. The library knows what's inside. The code calling it only keeps the pointer and passes it back to the library's other functions.

An **opaque type** is a type for one of these pointers. It's declared in an `extern` block with `type` and a name:

```
extern
    type File
    function fopen (path: string, mode: string): File?
    function fputs (text: string, file: File): int
    function fclose (file: File): int
end

var file = fopen ("notes.txt", "w")
if file != nil then
    fputs ("written by Lui\n", file)
    fclose (file)
end
```

Step by step:

1. `type File` declares the type. It has no `=` and no fields: Lui never looks inside a `File`, so it doesn't need to know what one is.
2. `fopen` gives a `File?`, a `File` or `nil`. The `?` is there because `fopen` gives `NULL` when it can't open the file (see [NULL Is nil](#null-is-nil)).
3. `if file != nil` checks for that. Inside the `if`, `file` is a `File`, so it can be passed to `fputs` and `fclose`, which take a plain `File`.

Each opaque type is a different type, even though all of them are pointers. Passing a `World` where a C function takes a `Plugin` is an error before the program runs, the same as passing a `string` where it takes an `int`.

What Lui code can do with an opaque value:

- **Pass it** to C functions, store it in variables, tables and records, and give it to Lui functions.
- **Compare it** with `==` and `!=`. Two values are equal when they're the same pointer.
- **Print it.** `print` shows `pointer:` and its address, such as `pointer: 0x600001234560`.

A module can export an opaque type, with `export type`, and files that import the module write it with the module's name, as `files.File`.

### NULL Is nil

C uses `NULL`, a pointer with the address zero, to mean "nothing": `fopen` gives it when the file can't be opened, and `getenv` when there's no such variable. In Lui, `NULL` is `nil`.

- **A result written with `?`**, such as `File?` or `string?`, is `nil` when C gives `NULL`.
- **A result written without `?` mustn't be `NULL`.** If C gives `NULL` anyway, it's an error when the call returns, which says to add the `?`.
- **A parameter written with `?`** can be given `nil`, which C gets as `NULL`.

```
extern
    function getenv (name: string): string?
end

var home = getenv ("HOME")
if home != nil then
    print (home)
end
```

A function's documentation says whether it can give `NULL`, and whether it takes `NULL`. When it isn't sure, declare the result optional: checking for `nil` is safe, and a `NULL` that isn't declared stops the program.

## Freeing

Lui's garbage collector frees Lui's own values, such as strings and tables, once nothing refers to them. It doesn't free what C makes. Many C functions give back memory, or something else such as an open file, that the caller has to give back when it's done: by calling `free`, or a function the library has for it, such as `fclose` for a file. Forgetting is a **leak**: the memory stays in use until the program ends. Giving it back twice is a crash.

Lui code can free what C gives in two ways: by hand, whenever it chooses, or by asking the collector to do it once nothing refers to the value any more.

### By Hand

Without asking for anything else, freeing is up to the code, the same as in C. It calls the free function itself, at the point it's done:

```
extern "notes"
    type Note
    function note_load (path: string): Note?
    function note_length (note: Note): int
    function note_free (note: Note)
end

var note = note_load ("a.txt")
if note != nil then
    print (note_length (note))
    note_free (note)   # freed here
end
```

This suits something that has to be given back at a known point, such as a file that should be closed before the program goes on.

### By the Collector

`gc` hands a value to the collector, with the C function that frees it:

```
var note = gc (note_load ("b.txt"), note_free)
```

The collector calls `note_free` with the value once nothing refers to it: no variable, table or function holds it. `gc` gives back the value it's handed, so it can wrap the call that makes it. Whatever is still waiting to be freed when the program ends is freed then.

The free function is a C function declared in an `extern` block. It takes one value, of the value's type, and anything it gives back is ignored, so `fclose`, which gives an `int`, works too.

The collector runs when it chooses, so a value handed to it is freed at some point after the last reference goes, not straight away. Each value is decided on its own: a library can give one `Note` that the caller frees and another that the library keeps, and only the first is handed to `gc`.

### Taking It Back

`gc` with `nil` in place of the free function takes a value back from the collector, and gives it back, so it can be freed by hand straight away:

```
var note = gc (note_load ("c.txt"), note_free)
# ...
note_free (gc (note, nil))   # the collector won't free it now
```

Freeing a value by hand that's still handed to the collector frees it twice when the collector frees it too, so take it back first.

`gc` leaves `nil` alone, so a value from a function that can give `NULL` can be handed to it without checking first.

### C's free

C's `free` takes a `void*`, a pointer of any type. Declared as taking a `pointer`, it frees values of every opaque type, so it's declared once:

```
extern
    type Buffer
    type Text
    function make_buffer (size: int): Buffer? = "malloc"
    function strdup (text: string): Text?
    function free (p: pointer?)
end

var buffer = gc (make_buffer (1024), free)
var text = strdup ("hello")
free (text)
```

### Strings From C

A `string` result is a copy of the C string, and C's own copy is never freed by Lui. If the C function's documentation says the caller frees the string, declare the result as an opaque type instead, so the pointer is kept and can be freed.

## Libraries

Most C functions aren't in the running program: they're in a **shared library**, a file of compiled functions that a program loads while it runs. Say you've written some C functions for audio and built them into a library called `filters`. To use it, write the library's name after `extern`, in quotes:

```
extern "filters"
    function filters_gain (db: double): double
end

print (filters_gain (-6.0))
```

The name becomes a file name, in the way each system names its libraries:

| System | `"filters"` is loaded from |
|---|---|
| macOS | `libfilters.dylib` |
| Linux and other Unix systems | `libfilters.so` |

The system looks for the file in its own folders for libraries, such as `/usr/lib`. A name with a `/` in it is a path to the file, and is used as it is: `extern "./build/libfilters.dylib"`.

The library is opened when the file loads, and each function in the block is looked up in it, before any of the file's code runs. A library that can't be opened is an error, with the reason the system gives:

```text
error:1:1 can't load the library "filters": dlopen(libfilters.dylib, 0x0002): tried: ...
```

A library is opened once, however many blocks name it, and stays open while the program runs.

## Renaming

C has no modules, so a library's functions usually start with its name, to keep them apart from other libraries' functions: `filters_gain`, or lilv's `lilv_world_new`. Lui code can call a function by a shorter name. Write the C function's name after the declaration, with `=`:

```
extern "filters"
    function gain (db: double): double = "filters_gain"
end

print (gain (-6.0))
```

Lui code calls it `gain`, and the program calls the C function `filters_gain`. Without `=`, the two names are the same.

A name can be declared more than once, as long as each declaration is the same C function, with the same types. Declaring one name as two different C functions is an error:

```
extern
    function round (x: double): double = "floor"
    function round (x: double): double = "ceil"
end
```

```text
error:3:5 'round' is already declared as a different C function, 'floor'
```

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

`build/lui --compile` links the libraries a program names into the binary. A library can be installed in a different folder on each computer, so the compiler asks **pkg-config**, a tool that knows where installed libraries are, how to link each one: `pkg-config --libs lilv-0`. A library pkg-config doesn't know is linked by its name alone, with `-l`, which finds it in the system's own folders. A library given as a path is linked from that file, and the binary looks for it in the same folder when it runs.

`build/lui --compile` turns each call into a direct call to the C function. The math library's functions are often turned into a single machine instruction: `floor (x)` is one instruction on arm64, and a loop that calls it on many values can work on several at once.
