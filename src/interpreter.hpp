// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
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

#include "callstack.hpp"
#include "closure.hpp"
#include "ffi.hpp"
#include "heap.hpp"
#include "stateimpl.hpp"
#include "stringtable.hpp"
#include "syntaxtree.hpp"
#include "table.hpp"
#include "threadstack.hpp"
#include "value.hpp"

namespace lui {

/** The tree-walking engine: runs a syntax tree directly, on a state's call
    stack. It holds nothing of its own, so one can be made for each run. */
class Interpreter {
public:
    explicit Interpreter (State::Impl& state) noexcept
        : _state (state), _stack (state.stack), _top (_stack.top), _limit_slot (_stack.limit_slot) {}

    ~Interpreter() { _stack.top = _top; }

    Interpreter (const Interpreter&)            = delete;
    Interpreter& operator= (const Interpreter&) = delete;

    /** Runs a program and returns its result: the value of its `return`, or
        nil if it doesn't return one. Top-level variables stay defined after
        it returns. The program must have been resolved, as Parser::parse
        does, with the state's strings(). */
    Value run (const Program& program) {
        // The program's own frame, for locals in its blocks
        Scope scope { *this };
        enter (scope.base, 0, program.frame_size, nullptr);
        FixedArea fixed { *this, program.fixed_bytes };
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
        while (true) {
            safe_point();
            if (! static_cast<bool> (evaluate (*node.condition)))
                break;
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
        if (! r.value)
            return { Outcome::returned };
        Value value = evaluate (*r.value);
        return { Outcome::returned, r.to_double ? as_double (value) : value };
    }

    Outcome operator() (const TypeDecl&) { return {}; }
    Outcome operator() (const ClassDecl&) { return {}; }
    Outcome operator() (const InterfaceDecl&) { return {}; }
    Outcome operator() (const Import&) { return {}; } // the module has run already
    Outcome operator() (const Extern&) { return {}; } // its functions were found when it was loaded

    Outcome operator() (const Break&) { return { Outcome::broke }; }
    Outcome operator() (const Continue&) { return { Outcome::continued }; }

    // A local declaration stores into its slot; a top-level one defines a
    // global, replacing any global with the same name. A variable that needs a
    // cell gets a new one each time its declaration runs, so every call, and
    // every pass of a loop, has its own.
    Outcome operator() (const VarAssign& va) {
        if (! va.init) // a fixed-size array, whose value is where it's stored
            return declare_fixed (va);
        switch (va.binding.kind) {
            case Binding::local:
                _frame[va.binding.slot] = initial (va);
                break;
            case Binding::local_cell:
                if (va.is_function) {
                    // The function can capture its own name, so the cell comes first
                    Cell* cell              = _state.new_cell (Value());
                    _frame[va.binding.slot] = cell;
                    cell->value             = evaluate (*va.init);
                } else {
                    _frame[va.binding.slot] = _state.new_cell (initial (va));
                }
                break;
            default: {
                // Evaluated first: if it throws, the global isn't defined
                Value value = initial (va);
                if (va.binding.slot == Binding::unbound)
                    va.binding.slot = _state.define_global (va.name);
                _state.global_values[va.binding.slot] = value;
                break;
            }
        }
        return {};
    }

    // Assigning a global that was never declared is an error
    Outcome operator() (const Assign& a) {
        Value value = evaluate (*a.expr);
        if (a.to_double)
            value = as_double (value);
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
                    a.binding.slot = _state.find_global (a.name, "cannot assign undefined variable '");
                _state.global_values[a.binding.slot] = value;
                break;
        }
        return {};
    }

    // Evaluates the table, then the key, then the value
    // The table and the key stay on the stack while later parts are evaluated
    Outcome operator() (const IndexAssign& a) {
        Value object = evaluate (*a.object);
        if (object.is_pointer()) { // a fixed-size array, or a struct
            std::byte* const at = stored_address (a.object->type, object, *a.key, a.field);
            store (a.object->type, a.field, at, evaluate (*a.value));
            return {};
        }
        if (! object.is_table())
            throw std::runtime_error (std::format ("attempt to index a {} value", object.type_name()));
        Value* const top = _top;
        root (object);
        Value key = evaluate (*a.key);
        root (key);
        Value value = evaluate (*a.value);
        _top        = top;
        if (a.to_double)
            value = as_double (value);
        if (a.array)
            object.as_table()->set_element (array_index (*object.as_table(), key, true), value);
        else
            object.as_table()->set (key, value);
        return {};
    }

    // Like IndexAssign of `t[k] op value`, but the table and the key are
    // evaluated only once
    Outcome operator() (const IndexUpdate& u) {
        Value object = evaluate (*u.object);
        if (object.is_pointer()) { // a fixed-size array, or a struct
            std::byte* const at = stored_address (u.object->type, object, *u.key, u.field);
            Value* const top    = _top;
            const Value old     = load (u.object->type, u.field, at);
            root (old); // a string read from a field
            const Value value = evaluate (*u.value);
            _top              = top;
            store (u.object->type, u.field, at, binary (u.op, old, value));
            return {};
        }
        if (! object.is_table())
            throw std::runtime_error (std::format ("attempt to index a {} value", object.type_name()));
        Value* const top = _top;
        root (object);
        Value key = evaluate (*u.key);
        root (key);
        // The old value is rooted too: evaluating the right side can replace
        // it in the table
        Table& table = *object.as_table();
        Value old    = u.array ? table.element (array_index (table, key, false)) : table.get (key);
        root (old);
        Value value = evaluate (*u.value);
        _top        = top;
        if (u.array)
            table.set_element (array_index (table, key, false), binary (u.op, old, value));
        else
            table.set (key, binary (u.op, old, value));
        return {};
    }

    // An array's index, checked against its length. Storing can also add an
    // element at the end, at the length itself.
    static std::size_t array_index (const Table& array, const Value& key, bool storing) {
        const int64_t index = key.as_int();
        const auto length   = static_cast<int64_t> (array.array_size());
        if (index < 0 || index > length || (index == length && ! storing))
            throw std::runtime_error (std::format ("index {} is out of range for an array of length {}", index, length));
        return static_cast<std::size_t> (index);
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
            var.binding.slot = _state.find_global (var.name, "undefined variable '");
        return _state.global_values[var.binding.slot];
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

    // Only the chosen branch is evaluated
    Value operator() (const Conditional& node) {
        if (static_cast<bool> (evaluate (*node.condition)))
            return node.then_to_double ? as_double (evaluate (*node.then)) : evaluate (*node.then);
        return node.otherwise_to_double ? as_double (evaluate (*node.otherwise)) : evaluate (*node.otherwise);
    }

    // The left side stays on the stack while the right is evaluated. Rooting
    // every value, objects or not, is faster than checking which it is.
    Value operator() (const Binary& b) {
        Value l          = evaluate (*b.lhs);
        Value* const top = _top;
        root (l);
        Value r = evaluate (*b.rhs);
        _top    = top;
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

        Closure* closure = Closure::create (_state.heap, &f, f.captures.size());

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
    // The table stays on the stack while its entries are evaluated, and so
    // does each key while its value is.
    Value operator() (const TableConstructor& node) {
        Table* table     = _state.new_table();
        Value* const top = _top;
        root (table);
        table->store_as (node.storage);
        table->reserve (node.positional, node.entries.size() - node.positional);

        int64_t next = 0;
        for (const auto& entry : node.entries) {
            if (entry.key) {
                const Value key = evaluate (*entry.key);
                root (key);
                const Value value = evaluate (*entry.value);
                --_top;
                table->set (key, entry.to_double ? as_double (value) : value);
            } else {
                const Value value = evaluate (*entry.value);
                table->set_positional (next++, entry.to_double ? as_double (value) : value);
            }
        }
        _top = top;
        if (! node.array) // an array keeps its nil elements
            table->trim();
        return Value (table);
    }

    // A missing key, including nil, gives nil
    // The table stays on the stack while the key is evaluated
    // `value as Class`: the object if its class is Class or extends it,
    // otherwise nil. Every object records its class, and each class the
    // one it extends, so this walks up from the object's class
    Value operator() (const Conversion& node) {
        const Value object = evaluate (*node.value);
        if (object.is_nil())
            return object;
        for (const auto* type = static_cast<const ClassDecl*> (object.as_table()->get (_state.class_key).as_pointer()); type != nullptr; type = type->extends) {
            if (type == node.to)
                return object;
        }
        return Value();
    }

    Value operator() (const Index& node) {
        Value object = evaluate (*node.object);
        if (object.is_pointer()) // a fixed-size array, or a struct
            return load (node.object->type, node.field, stored_address (node.object->type, object, *node.key, node.field));
        if (! object.is_table())
            throw std::runtime_error (std::format ("attempt to index a {} value", object.type_name()));
        Value* const top = _top;
        root (object);
        Value key = evaluate (*node.key);
        _top      = top;
        if (node.array)
            return object.as_table()->element (array_index (*object.as_table(), key, false));
        return object.as_table()->get (key);
    }

    Value operator() (const Call& c) {
        if (c.builtin != nullptr)
            return call_builtin (c);
        if (c.external != nullptr)
            return call_external (c);
        if (c.c_function != nullptr)
            return call_c_function (c);
        if (c.gc)
            return call_gc (c);
        if (c.fixed_length != 0)
            return c.fixed_length;
        if (c.interface_method >= 0)
            return call_interface (c);
        if (c.constructs != nullptr)
            return construct (c);
        if (c.method != nullptr)
            return call_method (c);
        const Value f = evaluate (*c.callee);
        if (! f.is_function()) {
            throw std::runtime_error (
                std::format ("attempt to call a {} value", f.type_name()));
        }

        // The function goes on the stack first, so a running closure is never
        // collected. The arguments are evaluated straight onto the stack after
        // it: for a script function they're already in place as the first
        // slots of its frame.
        Scope scope { *this };
        push (f);
        Value* const args = _top;
        for (const auto& arg : c.args)
            push (evaluate (*arg));

        if (f.is_native_function()) {
            _stack.top = _top; // a native function can collect
            return f.as_native_function()->fn (_state, { args, c.args.size() });
        }
        return call_script (*f.as_script_function(), args, c.args.size());
    }

private:
    // `Name (...)`: a new object, a table keyed by its fields' names, each
    // set to its starting value in the order they're written, then given to
    // init with the arguments. The object stays on the stack throughout, as
    // init's first argument.
    Value construct (const Call& c) {
        const ClassDecl& node = *c.constructs;
        Scope scope { *this };
        if (c.method != nullptr)
            push (Value (&c.method->shared));
        Value* const args = _top;
        Table* object     = _state.new_table();
        push (Value (object));

        // Its class, which a method's call finds the method in, then each
        // field's starting value: the top class's first
        std::vector<const ClassDecl*> classes;
        std::size_t fields = 1;
        for (const ClassDecl* at = &node; at != nullptr; at = at->extends) {
            classes.push_back (at);
            fields += at->fields.size();
        }
        object->reserve (0, fields);
        object->set (_state.class_key, Value (Pointer { const_cast<ClassDecl*> (&node) }));
        for (auto it = classes.rbegin(); it != classes.rend(); ++it) {
            for (const auto& field : (*it)->fields) {
                if (field.value == nullptr)
                    continue; // init sets it before anything reads it
                const Value value = evaluate (*field.value);
                object->set (field.key, field.to_double ? as_double (value) : value);
            }
        }
        if (c.method != nullptr) {
            for (const auto& arg : c.args)
                push (evaluate (*arg));
            call_script (c.method->shared, args, c.args.size() + 1);
        }
        return Value (object);
    }

    // `object.name (...)`: the method, with the object as its first
    // argument, self. A call a subclass's override can answer runs the
    // method at its place in the method table of the object's class. A
    // method is written at the top level, so it captures nothing, and its
    // closure is the fixed one it shares.
    Value call_method (const Call& c) {
        const auto& index = std::get<Index> (c.callee->node);
        Scope scope { *this };
        Value* const closure = _top;
        push (Value());
        const Value object     = evaluate (*index.object);
        const Function* method = c.method;
        if (c.slot >= 0 && c.object_class->extended) {
            const auto* type = static_cast<const ClassDecl*> (object.as_table()->get (_state.class_key).as_pointer());
            method           = type->table[static_cast<std::size_t> (c.slot)];
        }
        *closure = Value (&method->shared);
        push (object);
        for (const auto& arg : c.args)
            push (evaluate (*arg));
        return call_script (method->shared, closure + 1, c.args.size() + 1);
    }

    // `value.name (...)` on an interface's value, which is the object: the
    // method its class has with that name. The call keeps the last class
    // it saw and that class's method, so calls on objects of one class find
    // the method by name only once.
    Value call_interface (const Call& c) {
        const auto& index = std::get<Index> (c.callee->node);
        Scope scope { *this };
        Value* const closure = _top;
        push (Value());
        const Value object = evaluate (*index.object);
        const auto* type   = static_cast<const ClassDecl*> (object.as_table()->get (_state.class_key).as_pointer());
        if (type != c.seen_class) {
            const std::string& name = index.object->type->methods[static_cast<std::size_t> (c.interface_method)];
            const auto at           = std::ranges::find (type->table_names, name) - type->table_names.begin();
            c.seen_method           = type->table[static_cast<std::size_t> (at)];
            c.seen_class            = type;
        }
        const Function* method = c.seen_method;
        *closure               = Value (&method->shared);
        push (object);
        for (const auto& arg : c.args)
            push (evaluate (*arg));
        return call_script (method->shared, closure + 1, c.args.size() + 1);
    }

    State::Impl& _state;
    CallStack& _stack;

    // The call stack's top, the running frame and function, kept here while
    // running, where they're one step away instead of two. The call stack's
    // own top is brought up to date wherever the collector can run: at a
    // safe point, a native call, and when the engine is done.
    Value* _top;                         // one past the last slot in use
    Value* _frame { _stack.bottom };     // the running frame's slots
    std::byte* _fixed { nullptr };       // the running function's fixed-size arrays' bytes
    const Closure* _closure { nullptr }; // the running function; null in a program itself
    Value* const _limit_slot;

    // Remembers the top and the running frame, and puts them back when it
    // goes out of scope, even if the code throws
    struct Scope {
        Interpreter& in;
        Value* const base; // the top on entry: where the new values start
        Value* const frame;
        const Closure* const closure;

        explicit Scope (Interpreter& i) noexcept
            : in (i), base (i._top), frame (i._frame), closure (i._closure) {}
        ~Scope() {
            in._top     = base;
            in._frame   = frame;
            in._closure = closure;
        }
        Scope (const Scope&)            = delete;
        Scope& operator= (const Scope&) = delete;
    };

    // Takes the bytes a function's fixed-size arrays need from the call
    // stack's fixed area, and gives them back when it goes out of scope,
    // even if the code throws
    struct FixedArea {
        Interpreter& in;
        std::byte* const fixed;
        const std::size_t used;

        FixedArea (Interpreter& i, std::size_t bytes)
            : in (i), fixed (i._fixed), used (i._stack.fixed_used) {
            if (bytes == 0)
                return;
            if (bytes > CallStack::fixed_size - used)
                throw std::runtime_error ("stack overflow: the fixed-size arrays of the calls in progress need more than 1 MB");
            in._fixed            = in._stack.fixed_memory.get() + used;
            in._stack.fixed_used = used + bytes;
        }
        ~FixedArea() {
            in._fixed            = fixed;
            in._stack.fixed_used = used;
        }
        FixedArea (const FixedArea&)            = delete;
        FixedArea& operator= (const FixedArea&) = delete;
    };

    // A fixed-size array's declaration: a local's place in its function's
    // fixed area, set to zero each time the declaration runs, or a new
    // global's bytes. The variable holds the address.
    Outcome declare_fixed (const VarAssign& va) {
        const std::size_t bytes = va.var_type->bytes();
        if (va.binding.kind == Binding::local) {
            std::byte* const at = _fixed + va.fixed_offset;
            std::memset (at, 0, bytes);
            _frame[va.binding.slot] = Pointer { at };
        } else {
            if (va.binding.slot == Binding::unbound)
                va.binding.slot = _state.define_global (va.name);
            _state.global_values[va.binding.slot] = Pointer { _state.new_fixed_global (bytes) };
        }
        return {};
    }

    // Where a fixed-size array's element is, with the index checked
    static std::byte* fixed_element (TypeRef type, const Value& array, const Value& key) {
        const int64_t index = key.as_int();
        if (index < 0 || static_cast<uint64_t> (index) >= type->length)
            throw std::runtime_error (std::format ("index {} is out of range for an array of length {}", index, type->length));
        return static_cast<std::byte*> (array.as_pointer()) + static_cast<std::size_t> (index) * type->element_bytes();
    }

    // Where an element of a fixed-size array is, or a field of a struct
    std::byte* stored_address (TypeRef type, const Value& object, const Expr& key, uint32_t field) {
        if (type->kind == Type::fixed)
            return fixed_element (type, object, evaluate (key));
        return static_cast<std::byte*> (object.as_pointer()) + type->c_struct_type()->offsets[field];
    }

    // The element of a fixed-size array, or the field of a struct, stored at
    // `at`. A field that's a struct or a fixed-size array itself is its
    // address. A pointer or a string that's NULL is nil, and a string is
    // copied.
    Value load (TypeRef type, uint32_t field, const std::byte* at) {
        if (type->kind == Type::fixed) {
            const TypeRef element = type->items[0];
            if (element->is_number())
                return load_number (element, type->storage, at);
            if (element->in_place()) // a struct
                return Pointer { const_cast<std::byte*> (at) };
            return load_pointer (element, at, [&] { return "an element of " + TypeTable::describe (type) + " holds NULL"; });
        }
        const Type& c_struct = *type->c_struct_type();
        const TypeRef value  = c_struct.items[field];
        if (value->in_place())
            return Pointer { const_cast<std::byte*> (at) };
        if (value->is_number())
            return load_number (value, c_struct.c_fields[field], at);
        if (value->kind == Type::boolean)
            return *at != std::byte { 0 };
        return load_pointer (value, at, [&] { return "the field '" + c_struct.fields[field] + "' of " + TypeTable::describe (&c_struct) + " holds NULL"; });
    }

    // A pointer, or a string, stored at `at`. NULL is nil, which is an
    // error, that `what` describes, unless the type is optional. A string
    // is copied.
    template <class What>
    Value load_pointer (TypeRef value, const std::byte* at, What&& what) {
        void* address;
        std::memcpy (&address, at, sizeof address);
        if (address == nullptr) {
            if (value->kind != Type::optional)
                throw std::runtime_error (what() + ", but it isn't optional: declare it as " + TypeTable::describe_optional (value) + " if it can");
            return Value();
        }
        if (base_kind (value) == Type::opaque)
            return Pointer { address };
        const std::string_view text { static_cast<const char*> (address) };
        if (text.size() > std::numeric_limits<uint32_t>::max())
            throw std::runtime_error ("string too long");
        return _state.strings().intern (text);
    }

    // Stores an element of a fixed-size array, or a field of a struct. A
    // string is stored as the address of its bytes, and nil as NULL.
    static void store (TypeRef type, uint32_t field, std::byte* at, const Value& value) {
        const Type* c_struct = type->kind == Type::fixed ? nullptr : type->c_struct_type();
        const TypeRef stored = c_struct != nullptr ? c_struct->items[field] : type->items[0];
        if (c_struct == nullptr && stored->is_number())
            return store_number (stored, type->storage, at, value);
        if (stored->is_number())
            return store_number (stored, c_struct->c_fields[field], at, value);
        if (stored->kind == Type::boolean) {
            *at = std::byte { value.as_bool() ? uint8_t { 1 } : uint8_t { 0 } };
            return;
        }
        const void* address = value.is_string() ? value.as_string()->data() : value.is_pointer() ? value.as_pointer()
                                                                                                 : nullptr;
        std::memcpy (at, &address, sizeof address);
    }

    // A number, an int or a double as Lui code sees it, stored as `c`
    static Value load_number (TypeRef type, CType c, const std::byte* at) {
        switch (c) {
            case CType::same:
                if (type->kind == Type::integer) {
                    int64_t n;
                    std::memcpy (&n, at, sizeof n);
                    return n;
                } else {
                    double d;
                    std::memcpy (&d, at, sizeof d);
                    return d;
                }
            case CType::float32: {
                float f;
                std::memcpy (&f, at, sizeof f);
                return static_cast<double> (f);
            }
            default:
                return c_load_int (c, at);
        }
    }

    static void store_number (TypeRef type, CType c, std::byte* at, const Value& value) {
        if (type->kind == Type::real) {
            const double d = value.is_int() ? static_cast<double> (value.as_int()) : value.as_double();
            if (c == CType::float32) {
                const auto f = static_cast<float> (d);
                std::memcpy (at, &f, sizeof f);
            } else {
                std::memcpy (at, &d, sizeof d);
            }
        } else if (c == CType::same) {
            const int64_t n = value.as_int();
            std::memcpy (at, &n, sizeof n);
        } else {
            c_store_int (c, at, value.as_int());
        }
    }

    void push (const Value& value) {
        if (_top >= _limit_slot)
            throw std::runtime_error ("stack overflow");
        std::construct_at (_top++, value);
    }

    // Puts a value on the stack so the collector can reach it while more code
    // is evaluated. Doesn't check for room: CallStack::root_headroom
    // guarantees it.
    void root (const Value& value) noexcept {
        std::construct_at (_top++, value);
    }

    // Makes the `count` slots at `base` the running frame. The first `filled`
    // already hold values, and the rest become nil.
    void enter (Value* base, std::size_t filled, std::size_t count, const Closure* running) {
        if (base > _limit_slot || count > static_cast<std::size_t> (_limit_slot - base))
            throw std::runtime_error ("stack overflow");
        for (std::size_t i = filled; i < count; ++i)
            std::construct_at (base + i);
        _top     = base + count;
        _frame   = base;
        _closure = running;
    }

    // See State::Impl::safe_point
    void safe_point() {
        _stack.top = _top;
        _state.safe_point();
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
    // A built-in module's function, which the type checker has picked
    Value call_builtin (const Call& c) {
        Scope scope { *this };
        Value* const args = _top;
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            const Value value = evaluate (*c.args[i]);
            push (c.to_double[i] ? as_double (value) : value);
        }
        _stack.top = _top; // a built-in function can collect
        return c.builtin->call (_state, { args, c.args.size() });
    }

    // A float in a double's slot: its bits in the low half, which is the
    // part of the register C reads for a float
    static double float_slot (double value) {
        return std::bit_cast<double> (static_cast<uint64_t> (std::bit_cast<uint32_t> (static_cast<float> (value))));
    }

    // The float C gave, from the low half of a double's register
    static double from_float_slot (double slot) {
        return static_cast<double> (std::bit_cast<float> (static_cast<uint32_t> (std::bit_cast<uint64_t> (slot))));
    }

    // A C function. Its doubles and floats go in one array, and everything
    // else in another: ints, bools, and strings and pointers as addresses,
    // with nil as NULL. The call fills a register from each slot. An int
    // for a smaller C type is cut to its bits and widened back, as C widens
    // it, and an array of one of C's types is the address of its first
    // element.
    Value call_external (const Call& c) {
        const ExternFunction& function = *c.external;
        return call_c (function.address, function.c_params, function.type->result, function.c_result, c, &function.callbacks, [&] { return "the C function '" + function.symbol + "'"; });
    }

    // A call through a C function's address, read from where C left it
    Value call_c_function (const Call& c) {
        const Value callee = evaluate (*c.callee);
        if (! callee.is_pointer())
            throw std::runtime_error (std::format ("attempt to call a {} value", callee.type_name()));
        const Type& type = *c.c_function;
        return call_c (callee.as_pointer(), type.c_fields, type.result, type.storage, c, nullptr, [] { return std::string ("this C function"); });
    }

    // Calls the C function at `function`, which takes c_params and gives
    // `result`, with the arguments of `c`. `callbacks` says which
    // parameters take a Lui function for C to call, if any do. `what`
    // names the function for an error.
    //
    // C can call Lui functions while it runs, which can collect, so the
    // values given to C stay on the stack until it returns. An error in one
    // of them is kept until then, and thrown here, since it can't pass
    // through C.
    template <class What>
    Value call_c (void* function, const std::vector<CType>& c_params, TypeRef result, CType c_result, const Call& c, const std::vector<const Type*>* callbacks, What&& what) {
        int64_t ints[ffi::max_ints] {};
        double doubles[ffi::max_doubles] {};
        std::size_t int_count = 0, double_count = 0;
        Scope scope { *this };
        for (std::size_t i = 0; i < c.args.size(); ++i) {
            const Value value = evaluate (*c.args[i]);
            if (callbacks != nullptr && (*callbacks)[i] != nullptr) {
                // The address of the C function that runs it, then the
                // handle that function is given, or two NULLs for nil
                if (! value.is_nil()) {
                    const Type& c_type = *(*callbacks)[i];
                    root (value);
                    ints[int_count++] = address_of (is_double_result (c_type) ? ffi::callback_double() : ffi::callback_int());
                    ints[int_count++] = address_of (_state.callback (value, &c_type));
                } else {
                    int_count += 2;
                }
                continue;
            }
            if (c.to_double[i] || value.is_double())
                doubles[double_count++] = to_c_double (c.to_double[i] ? static_cast<double> (value.as_int()) : value.as_double(), c_params[i]);
            else {
                // A string's bytes end with a '\0', as C expects. It, or a
                // table, is kept from the collector until the call returns.
                if (value.is_string() || value.is_table())
                    root (value);
                ints[int_count++] = to_c_int (value, c_params[i]);
            }
        }

        if constexpr (! ffi::supported)
            throw std::runtime_error ("calling C functions isn't supported on this platform yet");
        _stack.top                = _top;
        const bool returns_double = result->kind == Type::real;
        int64_t int_result        = 0;
        double double_result      = 0;
        if (returns_double)
            double_result = ffi::call_double (function, ints, doubles);
        else
            int_result = ffi::call_int (function, ints, doubles);
        if (_state.callback_error)
            std::rethrow_exception (std::exchange (_state.callback_error, nullptr));
        return from_c (result, c_result, int_result, double_result, [&] { return what() + " gave NULL, but its result isn't optional: declare it as " + TypeTable::describe_optional (result) + " if it can"; });
    }

    static int64_t address_of (const void* address) noexcept {
        return static_cast<int64_t> (reinterpret_cast<std::intptr_t> (address));
    }

    // Whether C takes a function's result from a double's register
    static bool is_double_result (const Type& c_type) noexcept { return c_type.result->kind == Type::real; }

    // A value C takes in an int's register: an int, cut to the bits of `c`,
    // a bool, a string's bytes, a pointer, an array's first element, or
    // NULL for nil
    static int64_t to_c_int (const Value& value, CType c) {
        if (value.is_int())
            return c_cut (c, value.as_int());
        if (value.is_bool())
            return value.as_bool() ? 1 : 0;
        if (value.is_string())
            return address_of (value.as_string()->data());
        if (value.is_pointer())
            return address_of (value.as_pointer());
        if (value.is_table())
            return address_of (value.as_table()->c_data());
        return 0;
    }

    static double to_c_double (double d, CType c) noexcept { return c == CType::float32 ? float_slot (d) : d; }

    // A value of `type` C gave, from an int's register or a double's,
    // converted as `c` says. A NULL is nil for an optional, and otherwise
    // an error, with the message `null`.
    template <class Null>
    Value from_c (TypeRef type, CType c, int64_t i, double d, Null&& null) {
        switch (type->kind) {
            case Type::real:
                return c == CType::float32 ? from_float_slot (d) : d;
            case Type::integer: // only the low bits of a smaller C type are C's
                return c_cut (c, i);
            case Type::boolean: // only its lowest byte is set
                return (i & 0xff) != 0;
            case Type::none:
                return Value();
            default: { // a string or a pointer, which may be NULL
                void* const address = reinterpret_cast<void*> (static_cast<std::intptr_t> (i));
                if (address == nullptr) {
                    if (type->kind != Type::optional)
                        throw std::runtime_error (null());
                    return Value();
                }
                if (base_kind (type) == Type::opaque)
                    return Pointer { address };
                // A copy: the C string still belongs to C
                const std::string_view text { static_cast<const char*> (address) };
                if (text.size() > std::numeric_limits<uint32_t>::max())
                    throw std::runtime_error ("string too long");
                return _state.strings().intern (text);
            }
        }
    }

public:
    /** Runs `function` for C, which called it as `c_type` says, with the
        registers C filled: its user data in ints[0], and then the
        function's arguments. Sets the result C gets in `int_result` or
        `double_result`. */
    void call_back (const Value& function, const Type& c_type, const int64_t* ints, const double* doubles, int64_t& int_result, double& double_result) {
        Scope scope { *this };
        push (function);
        Value* const args     = _top;
        std::size_t int_count = 1, double_count = 0;
        for (std::size_t i = 0; i < c_type.items.size(); ++i) {
            const TypeRef type = c_type.items[i];
            const bool real    = type->kind == Type::real;
            const int64_t n    = real ? 0 : ints[int_count++];
            const double d     = real ? doubles[double_count++] : 0;
            push (from_c (type, c_type.c_fields[i], n, d, [&] { return "C gave NULL as argument " + std::to_string (i + 1) + " of a function it calls, but it isn't optional: declare it as " + TypeTable::describe_optional (type) + " if it can"; }));
        }
        Value result;
        if (function.is_native_function()) {
            _stack.top = _top;
            result     = function.as_native_function()->fn (_state, { args, c_type.items.size() });
        } else {
            result = call_script (*function.as_script_function(), args, c_type.items.size());
        }
        if (is_double_result (c_type))
            double_result = to_c_double (result.is_int() ? static_cast<double> (result.as_int()) : result.as_double(), c_type.storage);
        else if (c_type.result->kind != Type::none)
            int_result = to_c_int (result, c_type.storage);
    }

private:
    // gc (value, free), or gc (value, nil): gives the collector the pointer
    // to free, or takes it back. nil is left alone.
    Value call_gc (const Call& c) {
        const Value value = evaluate (*c.args[0]);
        if (value.is_pointer())
            _state.set_finalizer (value.as_pointer(), c.finalizer != nullptr ? c.finalizer->address : nullptr);
        return value;
    }

    static Type::Kind base_kind (TypeRef type) {
        return (type->kind == Type::optional ? type->items[0] : type)->kind;
    }

    Value call_script (const Closure& closure, Value* args, std::size_t count) {
        if (_stack.limit.reached())
            throw std::runtime_error ("stack overflow");

        const Function& f = *closure.function;
        enter (args, std::min (count, f.args.size()), f.frame_size, &closure);
        FixedArea fixed { *this, f.fixed_bytes };
        for (const uint32_t slot : f.double_params)
            _frame[slot] = as_double (_frame[slot]);
        for (const uint32_t slot : f.cell_params)
            _frame[slot] = _state.new_cell (_frame[slot]);
        safe_point();

        for (const auto& stmt : f.body) {
            if (auto outcome = execute (*stmt))
                return outcome.value;
        }
        return Value();
    }

    // A declaration's starting value, converted if the type checker said to
    Value initial (const VarAssign& va) {
        Value value = evaluate (*va.init);
        return va.to_double ? as_double (value) : value;
    }

    // An int as a double, where the type checker found an int stored where a
    // double is expected. Anything else, such as nil for a double?, is kept.
    static Value as_double (const Value& v) {
        return v.is_int() ? Value (static_cast<double> (v.as_int())) : v;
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

        return _state.strings().intern (a, b);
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

} // namespace lui
