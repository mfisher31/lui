# Embedding

A **host** is a C++ program that runs Lui scripts, such as an audio plugin. It uses Lui through one class, `lui::State`. This page shows what a host can do today, and the parts of the API that are planned, which are marked.

## No Global State

Lui and its C++ API use no global or static mutable data. Everything, including global variables, loaded modules and interned strings, belongs to a `lui::State`. Any number of states can exist in one process, each used by one thread at a time, and they share nothing. This allows the language to be embedded in audio plugins, where a host loads several instances of the same plugin into one process.

C++ modules, once they exist, follow the same rule: a module will store its state in the `lui::State` it's registered with, never in global or static variables.

## Adding Lui to a Build

A host links Lui's library, and includes its headers. There are three ways to get them:

**As part of the host's own build.** CMake builds Lui along with the host, from Lui's source in a folder of the host's project:

```cmake
add_subdirectory(lui)
target_link_libraries(my_plugin PRIVATE lui::lui)
```

Lui's tests and install rules are left out when it's built this way, and every target it adds has a name starting with `lui`, so none clashes with the host's.

**Installed, with CMake.** After Lui is installed (see the README), `find_package` finds it:

```cmake
find_package(lui 0.1 REQUIRED)
target_link_libraries(my_plugin PRIVATE lui::lui)
```

**Installed, with pkg-config**, for builds that don't use CMake:

```sh
c++ -std=c++17 host.cpp $(pkg-config --cflags --libs lui)
```

The headers need C++17 or later.

## Embedding

The host program includes `<lui/state.hpp>`, creates a state, and runs code in it:

```cpp
#include <lui/state.hpp>

lui::State state;
state.run_file ("patch.lui");
state.run ("print (gain)");   // the script's globals stay defined between runs
```

`print` writes to `std::cout` until the host gives the state another stream with `set_output`.

A script can import [modules](../reference/modules.md). `run_file` reads them from the script's directory, and `run` from the directory of the last file `run_file` ran, or the current directory before that.

**Planned:** reading and writing the script's variables, and calling its functions, from C++:

```cpp
state["gain"] = 0.5;
double gain = state["gain"];

double hz = state["midi_to_hz"] (69);   // calls a script function
```

## C++ Modules and User Types

**Planned:** nothing in the rest of this page is built yet.

A C++ module binds C++ functions and classes as script functions and types. The API is header-based: templates work out argument and return types, so functions and classes are bound without writing conversion code.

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

Scripts import a C++ module the same way as a script module, and use a bound type like a built-in one:

```
import synth

var osc = synth.Oscillator (440.0)
osc.freq = 220.0
print (osc.process())
```

A bound function's type comes from its C++ signature, so calls to it are type checked before the script runs, like calls to script functions.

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
