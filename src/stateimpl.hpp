// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <lui/state.hpp>

#include "builtins.hpp"
#include "callstack.hpp"
#include "checker.hpp"
#include "closure.hpp"
#include "ffi.hpp"
#include "heap.hpp"
#include "resolver.hpp"
#include "stringtable.hpp"
#include "syntaxtree.hpp"
#include "table.hpp"
#include "types.hpp"
#include "value.hpp"

namespace lui {

/** A state's contents. The engines that run code, such as Interpreter, work
    on it directly, and so do the console and the tests. Hosts use State. */
struct State::Impl {
    explicit Impl (Allocator& allocator);
    ~Impl();

    Impl (const Impl&)            = delete;
    Impl& operator= (const Impl&) = delete;

    /** Parses, type checks and runs code, and returns its result: the value
        of its `return`, or nil. The program is kept as long as the state,
        since functions it defines point into it. Modules it imports that
        haven't run yet run first. */
    Value run (std::string_view code);

    /** Parses and type checks code, and loads the modules it imports, without
        running anything, for a compiler. The program is kept as long as the
        state. */
    const Program& load (std::string_view code);

    /** Runs the modules loaded but not run yet, in order. */
    void run_modules();

    /** Runs a program without type checking it, for tests of the engine
        itself. The caller keeps the program, which must outlive every
        function value it makes. It must have been parsed with strings(). */
    Value run_unchecked (const Program& program);

    /** Parses and runs code without type checking it, for tests of parts of
        the language the type checker doesn't cover yet, such as tables. The
        program is kept as long as the state. */
    Value run_unchecked (std::string_view code);

    /** Parses, type checks and evaluates one expression, which is kept as
        long as the state. Gives nothing if it's a call to a function that
        returns no value. */
    std::optional<Value> evaluate (std::string_view expression);

    /** Resolves, type checks and evaluates an expression parsed with
        Parser::expression_syntax(), and keeps it as long as the state. It
        sees what earlier code has imported. */
    std::optional<Value> evaluate (ExprPtr expression);

    /** Frees every object and string that can't be reached any more. The
        roots it starts from are the call stack, which holds every frame and
        every value an expression is still using, the globals, and the last
        result. */
    void collect();

    void set_automatic_collection (bool on) noexcept { automatic = on; }
    std::size_t memory_in_use() const noexcept { return heap.in_use(); }

    /** The table string values are interned in. Parse with it. */
    StringTable& strings() noexcept { return string_table; }

    /** Where `print` writes. */
    std::ostream& out() const noexcept { return output.get(); }

    // A place where the garbage collector may run: entering a script
    // function, and each pass of a loop. Everything still in use is reachable
    // from the roots there: a value held in a C++ variable while more code is
    // evaluated is pushed on the stack first. Collects only once enough
    // memory is in use, so code that doesn't allocate never collects.
    // Kept small so it can sit inside the hottest loops: the collection itself
    // is a call out of line, taken rarely.
    void safe_point() {
#ifdef LUI_GC_STRESS
        if (automatic) // collect at every safe point, to find values that aren't reachable from a root
            collect();
#else
        if (automatic && heap.collection_due()) [[unlikely]]
            collect();
#endif
    }

    Cell* new_cell (const Value& value) { return heap.make<Cell> (value); }
    Table* new_table() { return heap.make<Table> (heap); }

    // The global's slot, a new one holding nil if it isn't defined yet
    uint32_t define_global (std::string_view name) {
        const String* key      = string_table.intern_fixed (name);
        const auto [it, added] = global_slots.try_emplace (key, static_cast<uint32_t> (global_values.size()));
        if (added)
            global_values.emplace_back();
        return it->second;
    }

    // The slot of a global that has to be defined already. `error` begins the
    // message for one that isn't, and the name and a closing quote follow.
    uint32_t find_global (const std::string& name, std::string_view error) const {
        const String* key = string_table.find (name);
        const auto it     = key == nullptr ? global_slots.end() : global_slots.find (key);
        if (it == global_slots.end())
            throw std::runtime_error (std::string (error) + name + "'");
        return it->second;
    }

    // The types of the globals, and the types declared with `type`. Code is
    // checked against them before it runs, and adds to them.
    TypeTable types;
    checker::Globals type_globals;

    // Every object, string and container below is allocated from the heap, so
    // it's declared first and destroyed last
    Heap heap;
    StringTable string_table { heap };

    // What the interpreter keys an object's class with: "class", a keyword,
    // so never the name of one of its fields
    const Value class_key { string_table.intern_fixed ("class") };

    // Globals are numbered in the order they're defined. A node that uses one
    // finds its number by name the first time it runs, and keeps it in its
    // binding, so after that it's read like a local, by index. Numbers are
    // never reused, since nothing undefines a global. This is why a program
    // must only be run by the state it was parsed for.
    // Names are fixed strings, so they're never collected.
    using GlobalSlots = std::unordered_map<const String*, uint32_t, std::hash<const String*>, std::equal_to<>,
                                           HeapAllocator<std::pair<const String* const, uint32_t>>>;
    GlobalSlots global_slots { 0, std::hash<const String*> {}, std::equal_to<> {}, GlobalSlots::allocator_type (heap) };
    std::vector<Value, HeapAllocator<Value>> global_values { HeapAllocator<Value> (heap) };

    CallStack stack;

    // The bytes of each top-level fixed-size array, which stays as long as
    // the state does, since a global is never undefined
    std::vector<std::unique_ptr<std::byte[]>> fixed_globals;

    /** Zeroed bytes for a top-level fixed-size array. */
    std::byte* new_fixed_global (std::size_t bytes) {
        return fixed_globals.emplace_back (std::make_unique<std::byte[]> (bytes)).get();
    }

    // The libraries `extern "library"` blocks name, by name, each opened
    // once. They're declared before the programs, so they're closed after
    // them.
    std::unordered_map<std::string, ffi::Library> libraries;

    // Pointers from C that gc gave the collector, by address, with the C
    // function that frees each one. A collection frees the ones no value
    // refers to; the rest are freed when the state is destroyed.
    struct Finalizer {
        void* function;
        bool reached { false }; // a value refers to it, found while marking
    };
    std::unordered_map<void*, Finalizer> finalizers;

    /** gc (value, free): frees the pointer with `free` once nothing refers
        to it, or with a null `free`, takes it back. */
    void set_finalizer (void* address, void* free);

    // Lui functions given to C to call, each with the handle C was given as
    // its user data, by the function and the way C calls it. A handle
    // refers to its function weakly: a collection that frees the function
    // clears it, and a call from C after that does nothing. Since C can
    // still hold a handle, each lasts as long as the state.
    struct Callback;
    struct CallbackKey {
        const void* function;
        const Type* c_type;
        bool operator== (const CallbackKey&) const = default;
    };
    struct CallbackHash {
        std::size_t operator() (const CallbackKey& key) const noexcept {
            return std::hash<const void*> {}(key.function) ^ (std::hash<const void*> {}(key.c_type) << 1);
        }
    };
    std::vector<std::unique_ptr<Callback>> callback_handles;
    std::unordered_map<CallbackKey, Callback*, CallbackHash> callbacks;

    /** The handle C is given to call `function`, a script or native
        function, as `c_type` says: the same one each time. */
    ffi::Callback* callback (const Value& function, const Type* c_type);

    // An error in a Lui function C called, kept until the C function that
    // called it returns, since it can't pass through C
    std::exception_ptr callback_error;

    // Every program and expression run from code, kept because function
    // values point into their syntax trees. Each is allocated on its own, so
    // its address never changes.
    std::vector<std::unique_ptr<Program>> programs;
    std::vector<ExprPtr> expressions;

    // Modules. Each is loaded, checked and run once, the first time code
    // imports it, and every file that imports it after shares it.
    //
    // Gives a module's source code from its name, or nothing if there's no
    // such module. The default reads a file: filters.biquad is
    // filters/biquad.lui in module_directory, or else in the first of
    // module_paths that has it.
    std::function<std::optional<std::string> (const std::string& name)> find_module;
    std::filesystem::path module_directory;
    std::vector<std::filesystem::path> module_paths;
    std::unordered_map<std::string, resolver::Module> modules; // loaded and checked, by name
    std::vector<const Program*> module_programs;               // in the order they run: each after the ones it imports
    std::size_t modules_run { 0 };                             // how many of them have run
    std::vector<std::string> loading;                          // the modules being loaded, each imported by the one before
    std::unordered_set<std::string> builtins;                  // the names every file sees, such as print
    resolver::Imports script_imports;                          // what the code run directly has imported, kept between runs

    /** Adds a module written in C++, which code can then import. It's
        loaded straight away, so no file can have its name. Throws
        std::logic_error if the module is malformed: a type that doesn't
        parse or isn't a function type, a constant that isn't a bool, int or
        double, or a name that's taken. */
    void add_builtin_module (BuiltinModule module);
    std::vector<std::unique_ptr<BuiltinModule>> builtin_modules; // each allocated on its own, since calls point into it

    // The last result of a run, kept from the collector until the next one
    Value result;

    // Objects marked but not yet traced while collecting. It keeps its
    // capacity between collections, so it rarely allocates.
    std::vector<const GcObject*> gray;

    bool automatic { true }; // whether safe points collect on their own

    std::reference_wrapper<std::ostream> output;

private:
    void load_imports (const Program& program);
    void find_externs (const Program& program);
    void load_module (const std::string& name, const SourceLocation& where);
    resolver::Context context() const { return { modules, builtins }; }

    void mark (const Value& v);
    void trace (const GcObject& object);
    void finalize();
    void clear_callbacks();
};

/** The contents of a state. */
inline State::Impl& impl (State& state) noexcept { return *state._impl; }

} // namespace lui
