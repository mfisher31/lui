#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <iostream>
#include <limits>
#include <algorithm>
#include <optional>
#include <span>
#include <ostream>
#include <stdexcept>
#include <string>
#include <memory>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "stringtable.hpp"
#include "syntaxtree.hpp"
#include "table.hpp"
#include "value.hpp"

class Interpreter;

namespace {
// print (a, b, ...): writes each argument as `print` shows it, separated
// by tabs, then a newline. Returns nil.
Value native_print (Interpreter& i, std::span<const Value> args);
Value native_len (Interpreter&, std::span<const Value>);
} // namespace

constexpr std::array<NativeFunction, 2> s_funcs {{
    {"print", &native_print},
    {"len", &native_len},
}};

class Interpreter {
public:
    explicit Interpreter (std::ostream& out = std::cout)
        : _out (out) {
        for (const auto& f : s_funcs)
            _globals[f.name] = &f;
    }

    std::ostream& out() noexcept { return _out; }

    /** The table string values are interned in. Parse with it, so the
        program's string literals live as long as this interpreter. */
    StringTable& strings() noexcept { return _strings; }

    /** Runs a program and returns its result: the value of its `return`, or
        nil if it doesn't return one. A returned string lives as long as this
        interpreter. Top-level variables stay defined after it returns. The
        program must have been resolved, as Parser::parse does. */
    Value run (const Program& program) {
        // The program's own frame, for locals in its blocks. Its size isn't
        // recorded, so it grows as declarations need it.
        FrameScope frame { *this, 0 };
        for (const auto& stmt : program) {
            if (auto returned = execute (*stmt))
                return *returned;
        }
        return Value();
    }

    /** What running a statement leads to: nothing, so the next statement runs,
        or a returned value, which stops every enclosing block. */
    using Outcome = std::optional<Value>;

    Outcome execute (const Stmt& stmt) {
        return std::visit (*this, stmt.node);
    }

    Value evaluate (const Expr& expr) {
        return std::visit (*this, expr.node);
    }

    // Statements

    Outcome operator() (const ExprStmt& s) {
        evaluate (*s.expr);
        return std::nullopt;
    }

    Outcome operator() (const If& node) {
        for (const auto& branch : node.branches) {
            if (static_cast<bool> (evaluate (*branch.condition)))
                return execute_block (branch.body);
        }
        return execute_block (node.otherwise);
    }

    Outcome operator() (const While& node) {
        while (static_cast<bool> (evaluate(*node.condition))) {
            if (auto ret = execute_block (node.body))
                return ret;
        }
        return std::nullopt;
    }

    Outcome operator() (const For&) { throw std::runtime_error ("for: not implemented"); }

    Outcome operator() (const Return& r) {
        return r.value ? evaluate (*r.value) : Value();
    }

    // A local declaration stores into its slot; a top-level one defines a
    // global, replacing any global with the same name
    Outcome operator() (const VarAssign& va) {
        Value value = evaluate (*va.init);
        if (va.binding.kind == Binding::local) {
            const std::size_t at = _base + va.binding.slot;
            if (at >= _stack.size()) // only the program's frame grows like this
                _stack.resize (at + 1);
            _stack[at] = value;
        } else {
            _globals[va.name] = value;
        }
        return std::nullopt;
    }

    // Assigning a global that was never declared is an error
    Outcome operator() (const Assign& a) {
        Value value = evaluate (*a.expr);
        if (a.binding.kind == Binding::local) {
            _stack[_base + a.binding.slot] = value;
            return std::nullopt;
        }
        auto it = _globals.find (a.name);
        if (it == _globals.end())
            throw std::runtime_error ("cannot assign undefined variable '" + a.name + "'");
        it->second = value;
        return std::nullopt;
    }

    // Evaluates the table, then the key, then the value
    Outcome operator() (const IndexAssign& a) {
        Value object = evaluate (*a.object);
        if (! object.is_table())
            throw std::runtime_error (std::format ("attempt to index a {} value", object.type_name()));
        Value key   = evaluate (*a.key);
        Value value = evaluate (*a.value);
        object.as_table()->set (key, value);
        return std::nullopt;
    }

    // Expressions
    Value operator() (const Variable& var) {
        if (var.binding.kind == Binding::local)
            return _stack[_base + var.binding.slot];
        auto it = _globals.find (var.name);
        if (it == _globals.end())
            throw std::runtime_error ("undefined variable '" + var.name + "'");
        return it->second;
    }

    Value operator() (const Literal& l) {
        return l.value;
    }

    Value operator() (const Unary& u) {
        Value v = evaluate (*u.operand);

        // `not` works on any type: the opposite of its truthiness
        if (u.op == Token::kw_not)
            return ! static_cast<bool> (v);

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

        switch (b.op) {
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
                return compare (b.op, l, r);
            default:
                return arithmetic (b.op, l, r);
        }
    }

    // Makes a function value. The body doesn't run until the value is called.
    Value operator() (const Function& f) {
        return Value (&f);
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

        std::vector<Value> args;
        args.reserve (c.args.size());
        for (const auto& arg : c.args) {
            args.push_back (evaluate (*arg));
        }

        if (f.is_native_function())
            return f.as_native_function()->fn (*this, args);
        return call_script (*f.as_script_function(), args);
    }

private:
    std::ostream& _out;
    StringTable _strings;                        // declared before the values below, so it's destroyed after the values that point into it
    std::vector<std::unique_ptr<Table>> _tables; // every table made, freed with the interpreter until there's a GC; also before the values
    std::unordered_map<std::string, Value> _globals;

    // Every frame's slots, one frame after another: the innermost call's frame
    // is at the end. Slots are addressed by index, never by pointer, because
    // the vector moves when it grows.
    std::vector<Value> _stack;
    std::size_t _base { 0 }; // where the running frame starts in _stack

    // Pushes a frame of `size` slots, all nil, and makes it the running one.
    // Pops it, and makes the caller's frame the running one again, when it
    // goes out of scope, even if the code throws.
    struct FrameScope {
        Interpreter& interp;
        std::size_t saved_base;
        std::size_t base;

        FrameScope (Interpreter& in, std::size_t size)
            : interp (in), saved_base (in._base), base (in._stack.size()) {
            interp._stack.resize (base + size);
            interp._base = base;
        }
        ~FrameScope() {
            interp._stack.resize (base);
            interp._base = saved_base;
        }
        FrameScope (const FrameScope&)            = delete;
        FrameScope& operator= (const FrameScope&) = delete;
    };

    // Runs the statements of a block. Its locals already have their slots in
    // the running frame, so there's nothing to set up or tear down.
    Outcome execute_block (const Block& block) {
        for (const auto& stmt : block) {
            if (auto returned = execute (*stmt))
                return returned;
        }
        return std::nullopt;
    }

    // Runs a script function in a new frame: parameters in slots 0 .. n-1,
    // then its locals. A missing argument is nil, and extra arguments are
    // ignored. The body can't see the caller's locals: they're in another frame.
    Value call_script (const Function& f, std::span<const Value> args) {
        FrameScope frame { *this, f.frame_size };
        const std::size_t count = std::min (f.args.size(), args.size());
        for (std::size_t i = 0; i < count; ++i)
            _stack[frame.base + i] = args[i];

        for (const auto& stmt : f.body) {
            if (auto returned = execute (*stmt))
                return *returned;
        }
        return Value();
    }

    // A new, empty table, owned by this interpreter
    Table* new_table() {
        return _tables.emplace_back (std::make_unique<Table>()).get();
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
