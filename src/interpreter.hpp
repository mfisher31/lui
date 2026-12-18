#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "closure.hpp"
#include "stringtable.hpp"
#include "syntaxtree.hpp"
#include "table.hpp"
#include "threadstack.hpp"
#include "value.hpp"

class Interpreter;

namespace {
// print (a, b, ...): writes each argument as `print` shows it, separated
// by tabs, then a newline. Returns nil.
Value native_print (Interpreter& i, std::span<const Value> args);
Value native_len (Interpreter&, std::span<const Value>);
} // namespace

constexpr std::array<NativeFunction, 2> s_funcs { {
    { "print", &native_print },
    { "len", &native_len },
} };

class Interpreter {
public:
    explicit Interpreter (std::ostream& out = std::cout)
        : _out (out) {
        for (const auto& f : s_funcs)
            _global_values[define_global (f.name)] = &f;
    }

    ~Interpreter() {
        while (_closures != nullptr)
            Closure::destroy (std::exchange (_closures, _closures->next));
        while (_cells != nullptr)
            delete std::exchange (_cells, _cells->next);
    }

    Interpreter (const Interpreter&)            = delete;
    Interpreter& operator= (const Interpreter&) = delete;

    std::ostream& out() noexcept { return _out; }

    /** The table string values are interned in. Parse with it, so the
        program's string literals live as long as this interpreter. */
    StringTable& strings() noexcept { return _strings; }

    /** Runs a program and returns its result: the value of its `return`, or
        nil if it doesn't return one. A returned string lives as long as this
        interpreter. Top-level variables stay defined after it returns. The
        program must have been resolved, as Parser::parse does. */
    Value run (const Program& program) {
        _stack_limit = StackLimit(); // the thread may not be the one that made the interpreter

        // The program's own frame, for locals in its blocks
        StackScope scope { *this };
        enter (scope.base, 0, program.frame_size, nullptr);
        for (const auto& stmt : program) {
            if (auto outcome = execute (*stmt))
                return outcome.value;
        }
        return Value();
    }

    /** What running a statement leads to: carrying on with the next one, or
        jumping out of the blocks around it. A `return` stops every block up to
        the function or program, and gives its value. A `break` or `continue`
        stops the blocks up to the innermost loop, which the parser checked is
        inside the same function. */
    struct Outcome {
        enum Kind : uint8_t { next,
                              returned,
                              broke,
                              continued };
        Kind kind { next };
        Value value {}; // what a `return` gives

        /** True unless it's `next`: the block running the statement stops. */
        explicit operator bool() const noexcept { return kind != next; }
    };

    Outcome execute (const Stmt& stmt) {
        return std::visit (*this, stmt.node);
    }

    Value evaluate (const Expr& expr) {
        return std::visit (*this, expr.node);
    }

    // Statements

    Outcome operator() (const ExprStmt& s) {
        evaluate (*s.expr);
        return {};
    }

    Outcome operator() (const If& node) {
        for (const auto& branch : node.branches) {
            if (static_cast<bool> (evaluate (*branch.condition)))
                return execute_block (branch.body);
        }
        return execute_block (node.otherwise);
    }

    Outcome operator() (const While& node) {
        while (static_cast<bool> (evaluate (*node.condition))) {
            Outcome outcome = execute_block (node.body);
            if (outcome.kind == Outcome::broke)
                break;
            if (outcome.kind == Outcome::returned)
                return outcome;
        }
        return {};
    }

    Outcome operator() (const For&) { throw std::runtime_error ("for: not implemented"); }

    Outcome operator() (const Return& r) {
        return { Outcome::returned, r.value ? evaluate (*r.value) : Value() };
    }

    Outcome operator() (const Break&) { return { Outcome::broke }; }
    Outcome operator() (const Continue&) { return { Outcome::continued }; }

    // A local declaration stores into its slot; a top-level one defines a
    // global, replacing any global with the same name. A variable that needs a
    // cell gets a new one each time its declaration runs, so every call, and
    // every pass of a loop, has its own.
    Outcome operator() (const VarAssign& va) {
        switch (va.binding.kind) {
            case Binding::local:
                _frame[va.binding.slot] = evaluate (*va.init);
                break;
            case Binding::local_cell:
                if (va.is_function) {
                    // The function can capture its own name, so the cell comes first
                    Cell* cell              = new_cell (Value());
                    _frame[va.binding.slot] = cell;
                    cell->value             = evaluate (*va.init);
                } else {
                    _frame[va.binding.slot] = new_cell (evaluate (*va.init));
                }
                break;
            default: {
                // Evaluated first: if it throws, the global isn't defined
                Value value = evaluate (*va.init);
                if (va.binding.slot == Binding::unbound)
                    va.binding.slot = define_global (va.name);
                _global_values[va.binding.slot] = value;
                break;
            }
        }
        return {};
    }

    // Assigning a global that was never declared is an error
    Outcome operator() (const Assign& a) {
        Value value = evaluate (*a.expr);
        switch (a.binding.kind) {
            case Binding::local:
                _frame[a.binding.slot] = value;
                break;
            case Binding::local_cell:
                _frame[a.binding.slot].as_cell()->value = value;
                break;
            case Binding::capture_cell:
                _closure->captures()[a.binding.slot].as_cell()->value = value;
                break;
            default: // never a plain capture: assigning a captured variable gives it a cell
                if (a.binding.slot == Binding::unbound)
                    a.binding.slot = find_global (a.name, "cannot assign undefined variable '");
                _global_values[a.binding.slot] = value;
                break;
        }
        return {};
    }

    // Evaluates the table, then the key, then the value
    Outcome operator() (const IndexAssign& a) {
        Value object = evaluate (*a.object);
        if (! object.is_table())
            throw std::runtime_error (std::format ("attempt to index a {} value", object.type_name()));
        Value key   = evaluate (*a.key);
        Value value = evaluate (*a.value);
        object.as_table()->set (key, value);
        return {};
    }

    // Like IndexAssign of `t[k] op value`, but the table and the key are
    // evaluated only once
    Outcome operator() (const IndexUpdate& u) {
        Value object = evaluate (*u.object);
        if (! object.is_table())
            throw std::runtime_error (std::format ("attempt to index a {} value", object.type_name()));
        Value key = evaluate (*u.key);
        Value old = object.as_table()->get (key);
        object.as_table()->set (key, binary (u.op, old, evaluate (*u.value)));
        return {};
    }

    // Expressions
    Value operator() (const Variable& var) {
        switch (var.binding.kind) {
            case Binding::local:
                return _frame[var.binding.slot];
            case Binding::local_cell:
                return _frame[var.binding.slot].as_cell()->value;
            case Binding::capture:
                return _closure->captures()[var.binding.slot];
            case Binding::capture_cell:
                return _closure->captures()[var.binding.slot].as_cell()->value;
            case Binding::global:
                break;
        }
        if (var.binding.slot == Binding::unbound)
            var.binding.slot = find_global (var.name, "undefined variable '");
        return _global_values[var.binding.slot];
    }

    Value operator() (const Literal& l) {
        return l.value;
    }

    Value operator() (const Unary& u) {
        Value v = evaluate (*u.operand);

        // `not` works on any type: the opposite of its truthiness
        if (u.op == Token::kw_not)
            return ! static_cast<bool> (v);

        if (u.op == Token::bit_not)
            return ~bits_of (v);

        if (v.is_int()) // wraps: negating the smallest int gives the smallest int
            return static_cast<int64_t> (0 - static_cast<uint64_t> (v.as_int()));
        if (v.is_double())
            return -v.as_double();
        throw std::runtime_error (std::string ("attempt to perform arithmetic on a ") + v.type_name() + " value");
    }

    // Always a bool. The right side is evaluated only if it decides the result:
    // `a and b` skips b when a is falsy, `a or b` skips b when a is truthy.
    Value operator() (const Logical& l) {
        const bool left = static_cast<bool> (evaluate (*l.lhs));
        if (l.op == Token::kw_and ? ! left : left)
            return left;
        return static_cast<bool> (evaluate (*l.rhs));
    }

    Value operator() (const Binary& b) {
        Value l = evaluate (*b.lhs);
        Value r = evaluate (*b.rhs);
        return binary (b.op, l, r);
    }

    // Applies a binary operator to two values
    Value binary (Token::Type op, const Value& l, const Value& r) {
        switch (op) {
            case Token::concat:
                return concatenate (l, r);
            case Token::equal:
                return l == r;
            case Token::not_equal:
                return l != r;
            case Token::less:
            case Token::less_equal:
            case Token::greater:
            case Token::greater_equal:
                return compare (op, l, r);
            case Token::bit_and:
                return bits_of (l) & bits_of (r);
            case Token::bit_or:
                return bits_of (l) | bits_of (r);
            case Token::bit_xor:
                return bits_of (l) ^ bits_of (r);
            case Token::shift_left:
            case Token::shift_right:
                return shift (op, bits_of (l), bits_of (r));
            default:
                return arithmetic (op, l, r);
        }
    }

    // Makes a function value. The body doesn't run until the value is called.
    // A function that captures nothing is the same value every time, which
    // costs nothing to make. Otherwise each evaluation makes a new closure.
    Value operator() (const Function& f) {
        if (f.captures.empty())
            return Value (&f.shared);

        Closure* closure = Closure::create (&f, f.captures.size());
        closure->next    = std::exchange (_closures, closure);

        // A captured cell is copied like any other value: it's the slot's content
        Value* to = closure->captures();
        for (const Capture& capture : f.captures) {
            switch (capture.from) {
                case Capture::local:
                    *to++ = _frame[capture.slot];
                    break;
                case Capture::capture:
                    *to++ = _closure->captures()[capture.slot];
                    break;
                case Capture::itself:
                    *to++ = Value (static_cast<const Closure*> (closure));
                    break;
            }
        }
        return Value (static_cast<const Closure*> (closure));
    }

    // Makes a new table each time it's evaluated, storing the entries left to
    // right. The table is sized for its entries up front.
    Value operator() (const TableConstructor& node) {
        Table* table = new_table();
        table->reserve (node.positional, node.entries.size() - node.positional);

        int64_t next = 0;
        for (const auto& entry : node.entries) {
            if (entry.key) {
                const Value key = evaluate (*entry.key);
                table->set (key, evaluate (*entry.value));
            } else {
                table->set_positional (next++, evaluate (*entry.value));
            }
        }
        table->trim();
        return Value (table);
    }

    // A missing key, including nil, gives nil
    Value operator() (const Index& node) {
        Value object = evaluate (*node.object);
        if (! object.is_table())
            throw std::runtime_error (std::format ("attempt to index a {} value", object.type_name()));
        return object.as_table()->get (evaluate (*node.key));
    }

    Value operator() (const Call& c) {
        auto f = evaluate (*c.callee);
        if (! f.is_function()) {
            throw std::runtime_error (
                std::format ("attempt to call a {} value", f.type_name()));
        }

        // The arguments are evaluated straight onto the stack. For a script
        // function they're already in place as the first slots of its frame.
        StackScope scope { *this };
        for (const auto& arg : c.args)
            push (evaluate (*arg));

        if (f.is_native_function())
            return f.as_native_function()->fn (*this, { scope.base, c.args.size() });
        return call_script (*f.as_script_function(), scope.base, c.args.size());
    }

private:
    std::ostream& _out;
    StringTable _strings;                        // declared before the values below, so it's destroyed after the values that point into it
    std::vector<std::unique_ptr<Table>> _tables; // every table made, freed with the interpreter until there's a GC; also before the values

    // Globals are numbered in the order they're defined. A node that uses one
    // finds its number by name the first time it runs, and keeps it in its
    // binding, so after that it's read like a local, by index. Numbers are
    // never reused, since nothing undefines a global. This is why a program
    // must only be run by the interpreter it was parsed for.
    std::unordered_map<std::string, uint32_t> _global_slots;
    std::vector<Value> _global_values;

    // The global's slot, a new one holding nil if it isn't defined yet
    uint32_t define_global (const std::string& name) {
        const auto [it, added] = _global_slots.try_emplace (name, static_cast<uint32_t> (_global_values.size()));
        if (added)
            _global_values.emplace_back();
        return it->second;
    }

    // The slot of a global that has to be defined already. `error` begins the
    // message for one that isn't, and the name and a closing quote follow.
    uint32_t find_global (const std::string& name, std::string_view error) const {
        const auto it = _global_slots.find (name);
        if (it == _global_slots.end())
            throw std::runtime_error (std::string (error) + name + "'");
        return it->second;
    }

    // Every closure and cell made, as linked lists, freed with the interpreter
    // until there's a GC
    Closure* _closures { nullptr };
    Cell* _cells { nullptr };

    // Every frame's slots, one frame after another, with the arguments of the
    // calls being prepared in between. The size is fixed, so calls never
    // allocate and pointers into it stay good. It's left uninitialized: only
    // the slots below _top hold values, and the memory above it isn't touched.
    static constexpr std::size_t stack_size = std::size_t { 1 } << 18; // in values: 4 MB
    std::unique_ptr<std::byte[]> _stack_memory { std::make_unique_for_overwrite<std::byte[]> (stack_size * sizeof (Value)) };
    Value* const _stack { reinterpret_cast<Value*> (_stack_memory.get()) };
    Value* _top { _stack };              // one past the last slot in use
    Value* _frame { _stack };            // the running frame's slots
    const Closure* _closure { nullptr }; // the running function; null in the program itself

    // Script calls nest on the C++ stack: a call past this limit throws
    // instead of crashing. Set for the thread that runs the script.
    StackLimit _stack_limit;

    // Remembers the stack's top and the running frame, and puts them back when
    // it goes out of scope, even if the code throws
    struct StackScope {
        Interpreter& interp;
        Value* const base; // the top on entry: where the new values start
        Value* const frame;
        const Closure* const closure;

        explicit StackScope (Interpreter& in) noexcept
            : interp (in), base (in._top), frame (in._frame), closure (in._closure) {}
        ~StackScope() {
            interp._top     = base;
            interp._frame   = frame;
            interp._closure = closure;
        }
        StackScope (const StackScope&)            = delete;
        StackScope& operator= (const StackScope&) = delete;
    };

    void push (const Value& value) {
        if (_top == _stack + stack_size)
            throw std::runtime_error ("stack overflow");
        std::construct_at (_top++, value);
    }

    // Makes the `size` slots at `base` the running frame. The first `filled`
    // already hold values, and the rest become nil.
    void enter (Value* base, std::size_t filled, std::size_t size, const Closure* closure) {
        if (size > static_cast<std::size_t> (_stack + stack_size - base))
            throw std::runtime_error ("stack overflow");
        for (std::size_t i = filled; i < size; ++i)
            std::construct_at (base + i);
        _top     = base + size;
        _frame   = base;
        _closure = closure;
    }

    // Runs the statements of a block. Its locals already have their slots in
    // the running frame, so there's nothing to set up or tear down.
    Outcome execute_block (const Block& block) {
        for (const auto& stmt : block) {
            if (auto outcome = execute (*stmt))
                return outcome;
        }
        return {};
    }

    // Runs a script function. Its `count` arguments are on the stack at `args`,
    // which becomes its frame: parameters in slots 0 .. n-1, then its locals.
    // A missing argument is nil, and extra arguments are ignored. The caller
    // restores the stack.
    Value call_script (const Closure& closure, Value* args, std::size_t count) {
        if (_stack_limit.reached())
            throw std::runtime_error ("stack overflow");

        const Function& f = *closure.function;
        enter (args, std::min (count, f.args.size()), f.frame_size, &closure);
        for (const uint32_t slot : f.cell_params)
            _frame[slot] = new_cell (_frame[slot]);

        for (const auto& stmt : f.body) {
            if (auto outcome = execute (*stmt))
                return outcome.value;
        }
        return Value();
    }

    Cell* new_cell (const Value& value) {
        return _cells = new Cell { value, _cells };
    }

    // A new, empty table, owned by this interpreter
    Table* new_table() {
        return _tables.emplace_back (std::make_unique<Table>()).get();
    }

    // The operand of a bitwise operator, which has to be an int
    static int64_t bits_of (const Value& v) {
        if (! v.is_int())
            throw std::runtime_error (std::format ("attempt to perform bitwise operation on a {} value", v.type_name()));
        return v.as_int();
    }

    // << and >>. Shifting by 64 or more is undefined behavior in C++, so it's
    // handled here: every bit is shifted out. `>>` copies the sign bit, which
    // leaves 0, or -1 for a negative number.
    static Value shift (Token::Type op, int64_t bits, int64_t amount) {
        if (amount < 0)
            throw std::runtime_error ("negative shift amount");
        if (op == Token::shift_left)
            return amount > 63 ? int64_t { 0 } : bits << amount; // keeps the low 64 bits (C++20)
        return bits >> std::min<int64_t> (amount, 63);
    }

    // + - * / %
    static Value arithmetic (Token::Type op, const Value& l, const Value& r) {
        if (! l.is_number())
            throw std::runtime_error (std::string ("attempt to perform arithmetic on a ") + l.type_name() + " value");
        if (! r.is_number())
            throw std::runtime_error (std::string ("attempt to perform arithmetic on a ") + r.type_name() + " value");

        // `/` always gives a double
        if (op == Token::divide)
            return l.to_double() / r.to_double();

        if (l.is_int() && r.is_int())
            return int_arithmetic (op, l.as_int(), r.as_int());

        // At least one double: the int is converted first
        const double x = l.to_double();
        const double y = r.to_double();
        switch (op) {
            case Token::add:
                return x + y;
            case Token::subtract:
                return x - y;
            case Token::multiply:
                return x * y;
            case Token::modulo:
                return std::fmod (x, y);
            default:
                throw std::runtime_error ("unknown operator");
        }
    }

    // < <= > >=: two numbers (compared exactly across int and double) or two
    // strings (compared byte by byte). Anything else is an error. NaN compares
    // false with everything.
    static Value compare (Token::Type op, const Value& l, const Value& r) {
        const bool numbers = l.is_number() && r.is_number();
        const bool strings = l.is_string() && r.is_string();
        if (! numbers && ! strings)
            throw std::runtime_error (std::string ("attempt to compare ") + l.type_name() + " with " + r.type_name());

        const auto order = l <=> r;
        switch (op) {
            case Token::less:
                return order < 0;
            case Token::less_equal:
                return order <= 0;
            case Token::greater:
                return order > 0;
            case Token::greater_equal:
                return order >= 0;
            default:
                throw std::runtime_error ("unknown operator");
        }
    }

    // a .. b: strings and numbers, numbers written as `print` shows them
    Value concatenate (const Value& l, const Value& r) {
        for (const Value* v : { &l, &r }) {
            if (! v->is_string() && ! v->is_number())
                throw std::runtime_error (std::string ("attempt to concatenate a ") + v->type_name() + " value");
        }

        Value::NumberBuffer lbuf, rbuf;
        const auto a = l.is_string() ? l.as_string()->view() : l.number_text (lbuf);
        const auto b = r.is_string() ? r.as_string()->view() : r.number_text (rbuf);

        if (a.size() + b.size() > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error ("string too long");

        std::string joined;
        joined.reserve (a.size() + b.size());
        joined.append (a);
        joined.append (b);
        return _strings.intern (joined);
    }

    // int op int, wrapping on overflow. Done on uint64_t because unsigned
    // overflow wraps, while signed overflow is undefined behavior in C++.
    // Converting the result back to int64_t keeps the bits (C++20).
    static Value int_arithmetic (Token::Type op, int64_t a, int64_t b) {
        const auto x = static_cast<uint64_t> (a);
        const auto y = static_cast<uint64_t> (b);
        switch (op) {
            case Token::add:
                return static_cast<int64_t> (x + y);
            case Token::subtract:
                return static_cast<int64_t> (x - y);
            case Token::multiply:
                return static_cast<int64_t> (x * y);
            case Token::modulo:
                return int_remainder (a, b);
            default:
                throw std::runtime_error ("unknown operator");
        }
    }

    // int % int: the result has the sign of the left operand (-7 % 3 is -1)
    static Value int_remainder (int64_t a, int64_t b) {
        if (b == 0)
            throw std::runtime_error ("integer remainder by zero");
        // INT64_MIN % -1 is undefined behavior in C++ (the matching division
        // overflows); the answer is 0, as it is for any a % -1
        if (b == -1)
            return int64_t { 0 };
        return a % b;
    }
};

namespace {
// print (a, b, ...): writes each argument as `print` shows it, separated
// by tabs, then a newline. Returns nil.
Value native_print (Interpreter& i, std::span<const Value> args) {
    auto& out = i.out();
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0)
            out << '\t';
        out << args[i];
    }
    out << std::endl;
    return Value();
}

Value native_len (Interpreter&, std::span<const Value> args) {
    if (args.empty())
        throw std::runtime_error ("len expects 1 argument");
    const Value& v = args.front();
    if (v.is_table())
        return static_cast<int64_t> (v.as_table()->array_size());
    if (v.is_string())
        return static_cast<int64_t> (v.as_string()->length());
    throw std::runtime_error (std::format ("attempt to get length of a {} value", v.type_name()));
}

} // namespace
