#include <array>
#include <format>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <lui/state.hpp>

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

constexpr std::array<NativeFunction, 2> builtins { {
    { "print", &native_print },
    { "len", &native_len },
} };
} // namespace

// ---------------------------------------------------------------------------
// State::Impl

State::Impl::Impl (Allocator& allocator)
    : heap (allocator), output (std::cout) {
    for (const auto& f : builtins)
        global_values[define_global (f.name)] = &f;
    // print takes any number of values of any type, and len a string or an
    // array, which no function type describes, so the type checker checks
    // their calls itself
    type_globals.variables["print"] = types.builtin ("print");
    type_globals.variables["len"]   = types.builtin ("len");
}

Value State::Impl::run (std::string_view code) {
    // Kept before it runs: a function it defines can outlive an error
    return run_unchecked (load (code));
}

const Program& State::Impl::load (std::string_view code) {
    auto program = std::make_unique<Program> (Parser::parse (code, strings()));
    checker::check (*program, types, type_globals);
    return *programs.emplace_back (std::move (program));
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
    return evaluate (Parser::parse_expression (expression, strings()));
}

std::optional<Value> State::Impl::evaluate (ExprPtr expression) {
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

    heap.sweep();
    string_table.sweep();
    heap.reset_threshold();
}

// Marks a value's string or object as reachable. An object is traced later,
// from `gray`, so deep structures don't recurse on the C++ stack.
void State::Impl::mark (const Value& v) {
    const GcObject* object;
    if (v.is_string()) {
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
    _impl->run (code.str());
}

void State::collect() { _impl->collect(); }

void State::set_automatic_collection (bool on) { _impl->set_automatic_collection (on); }

std::size_t State::memory_in_use() const { return _impl->memory_in_use(); }

} // namespace lui
