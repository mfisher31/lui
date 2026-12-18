# Embedding and Modules

The same C++ API is used to embed the language in a host program and to write modules. It is a header-based C++ API: templates work out argument and return types, so C++ functions and classes are bound without writing conversion code.

## No Global State

Lui and its C++ API use no global or static mutable data. All state, including registered modules, bound types and interned strings, belongs to a `lui::State`. Any number of states can exist in one process, each used by one thread at a time, and they share nothing. This allows the language to be embedded in audio plugins, where a host loads several instances of the same plugin into one process.

Module code follows the same rule: a module stores its state in the `lui::State` it is registered with, never in global or static variables.

## Embedding

The host program includes `<lui/state.hpp>`, creates a state, and runs code in it:

```cpp
#include <lui/state.hpp>

lui::State state;
state.run_file ("patch.lui");
state.run ("print (gain)");   // the script's globals stay defined between runs
```

`print` writes to `std::cout` until the host gives the state another stream with `set_output`.

**Planned:** reading and writing the script's variables, and calling its functions, from C++:

```cpp
state["gain"] = 0.5;
double gain = state["gain"];

double hz = state["midi_to_hz"] (69);   // calls a script function
```

## Modules and User Types

A module binds C++ functions and classes as script functions and types:

```cpp
class Oscillator {
public:
    explicit Oscillator (double freq);
    double process();
    double freq;
};

void register_synth (lui::Module& m) {
    m.function ("midi_to_hz", &midi_to_hz);

    m.type<Oscillator> ("Oscillator")
        .constructor<double>()
        .method ("process", &Oscillator::process)
        .property ("freq", &Oscillator::freq);
}
```

The host registers modules with each state, usually before running any script:

```cpp
lui::State state;
state.add_module ("synth", &register_synth);
```

Registration is explicit. Modules don't register themselves through static initializers, which would need global data.

Scripts use a bound type like a built-in one:

```
var osc = synth.Oscillator (440.0)
osc.freq = 220.0
print osc.process()
```

Calling a bound function with the wrong number or types of arguments is a runtime error, reported with the function's name.

## Ownership of User-Type Objects

A user-type object is owned either by the script or by the host:

| Owner | Created by | Lifetime |
| --- | --- | --- |
| Script | a bound constructor, such as `synth.Oscillator (440.0)` | freed by the garbage collector when unreachable; the C++ destructor runs then |
| Host | C++ code, passed in by pointer: `state["osc"] = &host_osc` | controlled by the host, which must keep the object alive while scripts can reach it |

Both kinds are used the same way in scripts. Because a script-owned object's destructor runs during garbage collection, the host controls when destructors run by controlling when collection runs.

## Call Performance

- Each bound function compiles to one wrapper with a fixed signature, called through a single function pointer.
- Arguments are read in place from the interpreter's storage. A call never allocates unless the function itself does, or returns a new object.
- Each name is bound to exactly one C++ function, so there is no overload resolution at call time.
- A script-owned user-type object is stored inside its GC block, directly after the object header. Checking an object's type is one pointer comparison.
- Method and property names are interned strings, so looking one up is a hash table lookup with pointer comparison.

Each call has a fixed cost. Audio modules process a whole block per call, such as `osc.process (buffer)`, rather than one sample per call.
