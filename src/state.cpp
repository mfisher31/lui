// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <lui/state.hpp>

#include "ffi.hpp"
#include "interpreter.hpp"
#include "parser.hpp"
#include "stateimpl.hpp"

namespace lui {
namespace {
// print (a, b, ...): writes each argument as `print` shows it, separated
// by tabs, then a newline. Returns nil.
Value native_print (State::Impl& state, std::span<const Value> args) {
    auto& out = state.out();
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0)
            out << '\t';
        out << args[i];
    }
    out << std::endl;
    return Value();
}

// len (v): the length of a string in bytes, or of a table's array part
Value native_len (State::Impl&, std::span<const Value> args) {
    if (args.empty())
        throw std::runtime_error ("len expects 1 argument");
    const Value& v = args.front();
    if (v.is_table())
        return static_cast<int64_t> (v.as_table()->array_size());
    if (v.is_string())
        return static_cast<int64_t> (v.as_string()->length());
    throw std::runtime_error (std::format ("attempt to get length of a {} value", v.type_name()));
}

// The string functions. The type checker has checked their arguments' types,
// so these check only the values. src/runtime/runtime.cpp has the same
// functions for compiled programs, with the same rules and messages.

std::string_view text_of (const Value& v) { return v.as_string()->view(); }

// substr (s, from, to): the bytes from `from` up to `to`, not including it
Value native_substr (State::Impl& state, std::span<const Value> args) {
    const auto s    = text_of (args[0]);
    const auto from = args[1].as_int();
    const auto to   = args[2].as_int();
    if (from < 0 || from > to || to > static_cast<int64_t> (s.size()))
        throw std::runtime_error (std::format ("substr from {} to {} is out of range for a string of length {}", from, to, s.size()));
    return state.strings().intern (s.substr (static_cast<size_t> (from), static_cast<size_t> (to - from)));
}

// find (s, part, from): where part first starts at or after from, or -1
Value native_find (State::Impl&, std::span<const Value> args) {
    const auto s    = text_of (args[0]);
    const auto part = text_of (args[1]);
    const auto from = args[2].as_int();
    if (from < 0 || from > static_cast<int64_t> (s.size()))
        throw std::runtime_error (std::format ("find from {} is out of range for a string of length {}", from, s.size()));
    const auto at = s.find (part, static_cast<size_t> (from));
    return at == std::string_view::npos ? int64_t { -1 } : static_cast<int64_t> (at);
}

// byte (s, i): the byte at i, from 0 to 255
Value native_byte (State::Impl&, std::span<const Value> args) {
    const auto s = text_of (args[0]);
    const auto i = args[1].as_int();
    if (i < 0 || i >= static_cast<int64_t> (s.size()))
        throw std::runtime_error (std::format ("index {} is out of range for a string of length {}", i, s.size()));
    return static_cast<int64_t> (static_cast<unsigned char> (s[static_cast<size_t> (i)]));
}

// char (code): the character with that code, as UTF-8
Value native_char (State::Impl& state, std::span<const Value> args) {
    const auto code = args[0].as_int();
    if (code < 0 || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
        throw std::runtime_error (std::format ("{} isn't a character's code", code));
    char bytes[4];
    size_t size = 0;
    if (code < 0x80) {
        bytes[size++] = static_cast<char> (code);
    } else if (code < 0x800) {
        bytes[size++] = static_cast<char> (0xC0 | (code >> 6));
        bytes[size++] = static_cast<char> (0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        bytes[size++] = static_cast<char> (0xE0 | (code >> 12));
        bytes[size++] = static_cast<char> (0x80 | ((code >> 6) & 0x3F));
        bytes[size++] = static_cast<char> (0x80 | (code & 0x3F));
    } else {
        bytes[size++] = static_cast<char> (0xF0 | (code >> 18));
        bytes[size++] = static_cast<char> (0x80 | ((code >> 12) & 0x3F));
        bytes[size++] = static_cast<char> (0x80 | ((code >> 6) & 0x3F));
        bytes[size++] = static_cast<char> (0x80 | (code & 0x3F));
    }
    return state.strings().intern (std::string_view (bytes, size));
}

// Whether a byte continues a UTF-8 character, rather than starting one
bool continues (char byte) { return (static_cast<unsigned char> (byte) & 0xC0) == 0x80; }

// next_char (s, i): where the character after the one at i starts, or the
// string's length after the last
Value native_next_char (State::Impl&, std::span<const Value> args) {
    const auto s = text_of (args[0]);
    auto i       = args[1].as_int();
    if (i < 0 || i >= static_cast<int64_t> (s.size()))
        throw std::runtime_error (std::format ("next_char from {} is out of range for a string of length {}", i, s.size()));
    ++i;
    while (i < static_cast<int64_t> (s.size()) && continues (s[static_cast<size_t> (i)]))
        ++i;
    return i;
}

// prev_char (s, i): where the character before i starts
Value native_prev_char (State::Impl&, std::span<const Value> args) {
    const auto s = text_of (args[0]);
    auto i       = args[1].as_int();
    if (i <= 0 || i > static_cast<int64_t> (s.size()))
        throw std::runtime_error (std::format ("prev_char from {} is out of range for a string of length {}", i, s.size()));
    --i;
    while (i > 0 && continues (s[static_cast<size_t> (i)]))
        --i;
    return i;
}

// gc is only ever called, never a value, and the engines run its calls
// themselves, since its second argument is a C function
Value native_gc (State::Impl&, std::span<const Value>) {
    throw std::runtime_error ("'gc' can only be called");
}

constexpr std::array<NativeFunction, 9> native_builtins { {
    { "print", &native_print },
    { "len", &native_len },
    { "gc", &native_gc },
    { "substr", &native_substr },
    { "find", &native_find },
    { "byte", &native_byte },
    { "char", &native_char },
    { "next_char", &native_next_char },
    { "prev_char", &native_prev_char },
} };

// The source of a module from a file: filters.biquad is filters/biquad.lui
// in `directory`
std::optional<std::string> read_module (const std::filesystem::path& directory, const std::string& name) {
    std::string relative = name;
    std::ranges::replace (relative, '.', '/');
    const auto path = directory / (relative + ".lui");
    std::ifstream input { path };
    if (! std::filesystem::is_regular_file (path) || ! input)
        return std::nullopt;
    std::ostringstream code;
    code << input.rdbuf();
    return code.str();
}
} // namespace

// ---------------------------------------------------------------------------
// State::Impl

State::Impl::Impl (Allocator& allocator)
    : heap (allocator),
      find_module ([this] (const std::string& name) {
          if (auto source = read_module (module_directory, name))
              return source;
          for (const auto& directory : module_paths) {
              if (auto source = read_module (directory, name))
                  return source;
          }
          return std::optional<std::string> {};
      }),
      output (std::cout) {
    for (const auto& f : native_builtins) {
        global_values[define_global (f.name)] = &f;
        builtins.insert (f.name);
    }
    // Built-in functions can only be called, so they compile to direct calls,
    // and the type checker checks each call itself. That lets print take any
    // number of values of any type, and len a string or an array, which no
    // function type describes.
    for (const auto& f : native_builtins)
        type_globals.variables[f.name] = types.builtin (f.name);

    for (auto& module : standard_library())
        add_builtin_module (std::move (module));
}

// Frees every pointer gc gave the collector, before the libraries their
// functions are in are closed
State::Impl::~Impl() {
    for (const auto& [address, finalizer] : finalizers) {
        int64_t ints[ffi::max_ints] { static_cast<int64_t> (reinterpret_cast<std::intptr_t> (address)) };
        double doubles[ffi::max_doubles] {};
        ffi::call_int (finalizer.function, ints, doubles);
    }
}

// What C calls: runs the function, unless a collection has freed it or
// an earlier call failed
struct State::Impl::Callback final : ffi::Callback {
    Callback (Impl& s, const Value& f, const Type* t) noexcept
        : state (s), function (f), c_type (t) {}

    void run (const int64_t* ints, const double* doubles, int64_t& int_result, double& double_result) noexcept override {
        if (function.is_nil() || state.callback_error)
            return;
        try {
            Interpreter { state }.call_back (function, *c_type, ints, doubles, int_result, double_result);
        } catch (...) {
            state.callback_error = std::current_exception();
        }
    }

    Impl& state;
    Value function;
    const Type* c_type;
};

ffi::Callback* State::Impl::callback (const Value& function, const Type* c_type) {
    const void* key        = function.is_script_function() ? static_cast<const void*> (function.as_script_function()) : static_cast<const void*> (function.as_native_function());
    const auto [it, added] = callbacks.try_emplace (CallbackKey { key, c_type }, nullptr);
    if (added)
        it->second = callback_handles.emplace_back (std::make_unique<Callback> (*this, function, c_type)).get();
    return it->second;
}

// Clears the handles of the functions this collection frees. Done after
// marking and before sweeping, so the handles hold no freed function.
void State::Impl::clear_callbacks() {
    for (auto it = callbacks.begin(); it != callbacks.end();) {
        const Value& function = it->second->function;
        if (function.is_script_function() && ! function.as_script_function()->marked && ! function.as_script_function()->fixed) {
            it->second->function = Value();
            it                   = callbacks.erase (it);
        } else {
            ++it;
        }
    }
}

void State::Impl::set_finalizer (void* address, void* free) {
    if (free == nullptr)
        finalizers.erase (address);
    else
        finalizers[address] = { free };
}

void State::Impl::add_builtin_module (BuiltinModule given) {
    const auto error = [name = given.name] (const std::string& message) {
        return std::logic_error ("built-in module " + name + ": " + message);
    };
    if (modules.contains (given.name))
        throw error ("a module with this name is already loaded");

    const BuiltinModule& module = *builtin_modules.emplace_back (std::make_unique<BuiltinModule> (std::move (given)));
    resolver::Module names { module.name, {}, {} };
    const auto add_name = [&] (const std::string& name) {
        const auto global = module.name + "." + name;
        if (! names.values.try_emplace (name, global).second)
            throw error ("'" + name + "' is a function and a constant");
        return global;
    };

    for (const auto& constant : module.constants) {
        const auto global = add_name (constant.name);
        const Value& v    = constant.value;
        if (! v.is_bool() && ! v.is_int() && ! v.is_double())
            throw error ("the constant '" + constant.name + "' has to be a bool, an int or a double");
        type_globals.variables[global]        = v.is_bool() ? types.boolean() : v.is_int() ? types.integer()
                                                                                           : types.real();
        type_globals.constants[global]        = &v;
        global_values[define_global (global)] = v;
    }

    for (const auto& function : module.functions) {
        const auto global = module.name + "." + function.name;
        if (names.values.contains (function.name) && ! type_globals.functions.contains (global))
            throw error ("'" + function.name + "' is a function and a constant");
        names.values[function.name] = global;

        TypeRef type = nullptr;
        try {
            type = checker::resolve_type (Parser::type_syntax (function.type, strings()), types, type_globals);
        } catch (const std::runtime_error& e) {
            throw error ("the type of '" + function.name + "', " + function.type + ": " + e.what());
        }
        if (type->kind != Type::function)
            throw error ("the type of '" + function.name + "' has to be a function type, not " + function.type);
        auto& overloads = type_globals.functions[global];
        for (const auto& overload : overloads) {
            if (overload.type == type)
                throw error ("'" + function.name + "' is listed twice as " + function.type);
        }
        overloads.push_back ({ &function, type });
        type_globals.variables[global] = types.builtin (global);
    }

    modules.emplace (module.name, std::move (names));
}

Value State::Impl::run (std::string_view code) {
    // Kept before it runs: a function it defines can outlive an error
    const Program& program = load (code);
    run_modules();
    return run_unchecked (program);
}

const Program& State::Impl::load (std::string_view code) {
    auto program = std::make_unique<Program> (Parser::syntax (code, strings()));
    find_externs (*program);
    load_imports (*program);
    // Imports are kept only if the code checks
    auto imports = script_imports;
    resolver::resolve (*program, imports, context());
    checker::check (*program, types, type_globals);
    script_imports = std::move (imports);
    return *programs.emplace_back (std::move (program));
}

void State::Impl::run_modules() {
    // Counted before each runs, so one that fails isn't run again
    while (modules_run < module_programs.size())
        run_unchecked (*module_programs[modules_run++]);
}

void State::Impl::load_imports (const Program& program) {
    for (const auto& stmt : program) {
        if (const auto* node = std::get_if<Import> (&stmt->node))
            load_module (node->module, stmt->where);
    }
}

// Finds the address of every C function the program declares, opening
// the libraries it names, so a missing library or function is an error
// before anything runs, and a call never looks one up
void State::Impl::find_externs (const Program& program) {
    const auto error = [] (const SourceLocation& where, const std::string& message) {
        std::ostringstream text;
        text << "error:" << where << " " << message;
        return std::runtime_error (text.str());
    };
    for (const auto& stmt : program) {
        const auto* node = std::get_if<Extern> (&stmt->node);
        if (node == nullptr)
            continue;
        for (const auto& function : node->functions) {
            if (function.library.empty()) {
                function.address = ffi::find (function.symbol.c_str());
                if (function.address == nullptr)
                    throw error (function.where, "there's no C function named '" + function.symbol + "' in this program");
                continue;
            }

            auto library = libraries.find (function.library);
            if (library == libraries.end()) {
                try {
                    library = libraries.emplace (function.library, ffi::Library (function.library)).first;
                } catch (const std::runtime_error& e) {
                    throw error (stmt->where, "can't load the library \"" + function.library + "\": " + e.what());
                }
            }
            function.address = library->second.find (function.symbol.c_str());
            if (function.address == nullptr)
                throw error (function.where, "there's no C function named '" + function.symbol + "' in the library \"" + function.library + "\"");
        }
    }
}

// Loads, resolves and checks a module, after the modules it imports
void State::Impl::load_module (const std::string& name, const SourceLocation& where) {
    if (modules.contains (name))
        return;
    const auto error = [&] (const std::string& message) {
        std::ostringstream text;
        text << "error:" << where << " " << message;
        return std::runtime_error (text.str());
    };
    if (const auto it = std::ranges::find (loading, name); it != loading.end()) {
        std::string cycle;
        for (auto module = it; module != loading.end(); ++module)
            cycle += *module + " imports ";
        throw error ("modules can't import each other in a circle: " + cycle + name);
    }
    const auto source = find_module (name);
    if (! source)
        throw error ("no module named " + name);

    loading.push_back (name);
    try {
        auto program = std::make_unique<Program> (Parser::syntax (*source, strings()));
        find_externs (*program);
        load_imports (*program);
        auto module = resolver::resolve_module (*program, name, context());
        checker::check (*program, types, type_globals);
        modules.emplace (name, std::move (module));
        module_programs.push_back (programs.emplace_back (std::move (program)).get());
    } catch (const std::runtime_error& e) {
        loading.pop_back();
        throw error (std::string ("in module ") + name + ": " + e.what());
    }
    loading.pop_back();
}

Value State::Impl::run_unchecked (const Program& program) {
    stack.limit = StackLimit(); // the thread may not be the one that made the state
    result      = Value();
    result      = Interpreter { *this }.run (program);
    return result;
}

Value State::Impl::run_unchecked (std::string_view code) {
    auto program = std::make_unique<Program> (Parser::parse (code, strings()));
    return run_unchecked (*programs.emplace_back (std::move (program)));
}

std::optional<Value> State::Impl::evaluate (std::string_view expression) {
    return evaluate (Parser::expression_syntax (expression, strings()));
}

std::optional<Value> State::Impl::evaluate (ExprPtr expression) {
    resolver::resolve (*expression, script_imports);
    const TypeRef type = checker::check (*expression, types, type_globals);
    const Expr& kept   = *expressions.emplace_back (std::move (expression));
    stack.limit        = StackLimit();
    result             = Value();
    result             = Interpreter { *this }.evaluate (kept);
    if (type->kind == Type::none)
        return std::nullopt;
    return result;
}

void State::Impl::collect() {
    for (const Value* v = stack.bottom; v < stack.top; ++v)
        mark (*v);
    for (const Value& v : global_values)
        mark (v);
    mark (result);

    while (! gray.empty()) {
        const GcObject* object = gray.back();
        gray.pop_back();
        trace (*object);
    }
    finalize();
    clear_callbacks();

    heap.sweep();
    string_table.sweep();
    heap.reset_threshold();
}

// Marks a value's string or object as reachable. An object is traced later,
// from `gray`, so deep structures don't recurse on the C++ stack.
void State::Impl::mark (const Value& v) {
    const GcObject* object;
    if (v.is_pointer()) {
        if (! finalizers.empty()) {
            if (const auto it = finalizers.find (v.as_pointer()); it != finalizers.end())
                it->second.reached = true;
        }
        return;
    } else if (v.is_string()) {
        v.as_string()->mark();
        return;
    } else if (v.is_table()) {
        object = v.as_table();
    } else if (v.is_script_function()) {
        object = v.as_script_function();
    } else if (v.is_cell()) {
        object = v.as_cell();
    } else {
        return;
    }
    if (! object->marked && ! object->fixed) {
        object->marked = true;
        gray.push_back (object);
    }
}

// Frees the pointers gc gave the collector that no value refers to. Each
// is taken out of the table before it's freed, so a free function that
// fails can't leave it there to be freed again.
void State::Impl::finalize() {
    for (auto it = finalizers.begin(); it != finalizers.end();) {
        if (it->second.reached) {
            it->second.reached = false;
            ++it;
            continue;
        }
        void* const address  = it->first;
        void* const function = it->second.function;
        it                   = finalizers.erase (it);
        int64_t ints[ffi::max_ints] { static_cast<int64_t> (reinterpret_cast<std::intptr_t> (address)) };
        double doubles[ffi::max_doubles] {};
        ffi::call_int (function, ints, doubles);
    }
}

// Marks everything an object holds
void State::Impl::trace (const GcObject& object) {
    switch (object.kind) {
        case GcObject::table:
            static_cast<const Table&> (object).for_each_value ([this] (const Value& v) { mark (v); });
            break;
        case GcObject::closure: {
            const auto& closure = static_cast<const Closure&> (object);
            for (uint32_t i = 0; i < closure.count; ++i)
                mark (closure.captures()[i]);
            break;
        }
        case GcObject::cell:
            mark (static_cast<const Cell&> (object).value);
            break;
    }
}

// ---------------------------------------------------------------------------
// State

State::State()
    : State (default_allocator()) {}

State::State (Allocator& allocator)
    : _impl (std::make_unique<Impl> (allocator)) {}

State::~State()                            = default;
State::State (State&&) noexcept            = default;
State& State::operator= (State&&) noexcept = default;

void State::set_output (std::ostream& out) { _impl->output = out; }

void State::run (std::string_view code) { _impl->run (code); }

void State::run_file (const std::filesystem::path& path) {
    std::ifstream input { path };
    if (! std::filesystem::is_regular_file (path) || ! input)
        throw std::runtime_error ("cannot open " + path.string());
    std::ostringstream code;
    code << input.rdbuf();
    _impl->module_directory = path.parent_path();
    _impl->run (code.str());
}

void State::collect() { _impl->collect(); }

void State::set_automatic_collection (bool on) { _impl->set_automatic_collection (on); }

std::size_t State::memory_in_use() const { return _impl->memory_in_use(); }

} // namespace lui
