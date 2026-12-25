// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <algorithm>
#include <cctype>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "checker.hpp"

namespace lui {

namespace checker {
namespace {

[[noreturn]] void fail (const SourceLocation& where, const std::string& message) {
    std::ostringstream text;
    text << "error:" << where << " " << message;
    throw std::runtime_error (text.str());
}

// A name as the code that declares it writes it. A module's top-level names
// have the module's name in front (see resolver.hpp), which is left out.
std::string shown (const std::string& name) {
    return name.substr (name.rfind ('.') + 1);
}

// A type as it reads in a sentence: "an int", "a string", "nil"
std::string a (TypeRef type) {
    switch (type->kind) {
        case Type::none:
            return "no value";
        case Type::nil:
            return "nil";
        case Type::boolean:
            return "a bool";
        case Type::integer:
            return "an int";
        case Type::real:
            return "a double";
        case Type::string:
            return "a string";
        case Type::builtin:
            return "a built-in function";
        case Type::opaque:
            if (type->c_function())
                return "a C function " + TypeTable::describe (type);
            return (std::string_view ("AEIOUaeiou").find (type->name[0]) == std::string_view::npos ? "a " : "an ") + TypeTable::describe (type);
        case Type::function:
            return "a function " + TypeTable::describe (type);
        case Type::object:
        case Type::interface_:
            return (std::string_view ("AEIOUaeiou").find (shown (type->name)[0]) == std::string_view::npos ? "a " : "an ") + TypeTable::describe (type);
        case Type::record:
            if (! type->name.empty())
                return (std::string_view ("AEIOUaeiou").find (shown (type->name)[0]) == std::string_view::npos ? "a " : "an ") + TypeTable::describe (type);
            return "a value of type " + TypeTable::describe (type);
        case Type::optional: {
            // "an int?", "a string?": the article of the name it starts with
            const std::string name = TypeTable::describe (type);
            if (std::isalpha (static_cast<unsigned char> (name[0])))
                return (std::string_view ("AEIOUaeiou").find (name[0]) == std::string_view::npos ? "a " : "an ") + name;
            return "a value of type " + name;
        }
        default:
            return "a value of type " + TypeTable::describe (type);
    }
}

std::string op_text (Token::Type op) {
    switch (op) {
        case Token::add:
            return "+";
        case Token::subtract:
            return "-";
        case Token::multiply:
            return "*";
        case Token::divide:
            return "/";
        case Token::modulo:
            return "%";
        case Token::concat:
            return "..";
        case Token::bit_and:
            return "&";
        case Token::bit_or:
            return "|";
        case Token::bit_xor:
            return "^";
        case Token::bit_not:
            return "~";
        case Token::shift_left:
            return "<<";
        case Token::shift_right:
            return ">>";
        case Token::equal:
            return "==";
        case Token::not_equal:
            return "!=";
        case Token::less:
            return "<";
        case Token::less_equal:
            return "<=";
        case Token::greater:
            return ">";
        case Token::greater_equal:
            return ">=";
        case Token::kw_and:
            return "and";
        case Token::kw_or:
            return "or";
        case Token::kw_not:
            return "not";
        default:
            return "?";
    }
}

// T for T?, and the type itself for any other
TypeRef base (TypeRef type) {
    return type->kind == Type::optional ? type->items[0] : type;
}

// Whether an object of a class, or a value of an interface, has every
// method of an interface, each with the same name and exactly the same
// type. Two interfaces with the same methods can each be used as the other.
bool satisfies (TypeRef from, TypeRef interface) {
    if (from->kind == Type::interface_ && from->methods != interface->methods)
        return false;
    for (std::size_t i = 0; i < interface->methods.size(); ++i) {
        const auto it = std::ranges::find (from->methods, interface->methods[i]);
        if (it == from->methods.end() || from->method_types[static_cast<std::size_t> (it - from->methods.begin())] != interface->method_types[i])
            return false;
    }
    return true;
}

// Whether a value of type `from` can be stored where a `to` is expected
bool assignable (TypeRef from, TypeRef to) {
    if (from == to)
        return true;
    // An object of a class is an object of each class it extends
    if (from->kind == Type::object && to->kind == Type::object) {
        for (TypeRef above = from->extends; above != nullptr; above = above->extends) {
            if (above == to)
                return true;
        }
        return false;
    }
    if (to->kind == Type::interface_ && (from->kind == Type::object || from->kind == Type::interface_))
        return satisfies (from, to);
    if (to->kind == Type::optional) {
        if (from->kind == Type::nil)
            return true;
        return assignable (base (from), to->items[0]);
    }
    return from->kind == Type::integer && to->kind == Type::real;
}

// Whether storing a `from` where a `to` is expected turns an int into a double
bool to_double (TypeRef from, TypeRef to) {
    return base (from)->kind == Type::integer && base (to)->kind == Type::real;
}

// Whether code uses `self`: reads it, calls a method on it, or makes a
// function that keeps it
bool uses_self (const Block& block);
bool uses_self (const ExprPtr& expr);

bool uses_self (const Expr& expr) {
    return std::visit (
        [] (const auto& node) -> bool {
            using Node = std::decay_t<decltype (node)>;
            if constexpr (std::is_same_v<Node, Variable>)
                return node.name == "self";
            else if constexpr (std::is_same_v<Node, Unary>)
                return uses_self (node.operand);
            else if constexpr (std::is_same_v<Node, Binary> || std::is_same_v<Node, Logical>)
                return uses_self (node.lhs) || uses_self (node.rhs);
            else if constexpr (std::is_same_v<Node, Conditional>)
                return uses_self (node.condition) || uses_self (node.then) || uses_self (node.otherwise);
            else if constexpr (std::is_same_v<Node, Function>)
                return uses_self (node.body);
            else if constexpr (std::is_same_v<Node, TableConstructor>)
                return std::ranges::any_of (node.entries, [] (const TableConstructor::Entry& entry) { return uses_self (entry.key) || uses_self (entry.value); });
            else if constexpr (std::is_same_v<Node, Call>)
                return uses_self (node.callee) || std::ranges::any_of (node.args, [] (const ExprPtr& arg) { return uses_self (arg); });
            else if constexpr (std::is_same_v<Node, Index>)
                return uses_self (node.object) || uses_self (node.key);
            else if constexpr (std::is_same_v<Node, Conversion>)
                return uses_self (node.value);
            else {
                static_assert (std::is_same_v<Node, Literal>);
                return false;
            }
        },
        expr.node);
}

bool uses_self (const ExprPtr& expr) { return expr != nullptr && uses_self (*expr); }

bool uses_self (const Block& block) {
    return std::ranges::any_of (block, [] (const StmtPtr& stmt) {
        return std::visit (
            [] (const auto& node) -> bool {
                using Node = std::decay_t<decltype (node)>;
                if constexpr (std::is_same_v<Node, VarAssign>)
                    return uses_self (node.init);
                else if constexpr (std::is_same_v<Node, Assign>)
                    return uses_self (node.expr);
                else if constexpr (std::is_same_v<Node, ExprStmt>)
                    return uses_self (node.expr);
                else if constexpr (std::is_same_v<Node, IndexAssign> || std::is_same_v<Node, IndexUpdate>)
                    return uses_self (node.object) || uses_self (node.key) || uses_self (node.value);
                else if constexpr (std::is_same_v<Node, Return>)
                    return uses_self (node.value);
                else if constexpr (std::is_same_v<Node, While>)
                    return uses_self (node.condition) || uses_self (node.body);
                else if constexpr (std::is_same_v<Node, If>)
                    return uses_self (node.otherwise) || std::ranges::any_of (node.branches, [] (const If::Branch& branch) { return uses_self (branch.condition) || uses_self (branch.body); });
                else {
                    // Declarations are only at the top level, and the rest have no expressions
                    static_assert (std::is_same_v<Node, For> || std::is_same_v<Node, Break> || std::is_same_v<Node, Continue> || std::is_same_v<Node, TypeDecl> || std::is_same_v<Node, Import> || std::is_same_v<Node, Extern> || std::is_same_v<Node, ClassDecl> || std::is_same_v<Node, InterfaceDecl>);
                    return false;
                }
            },
            stmt->node);
    });
}

// Whether a block has a `break` that leaves the loop the block belongs to,
// as opposed to a loop inside it
bool breaks (const Block& block) {
    for (const auto& stmt : block) {
        if (std::holds_alternative<Break> (stmt->node))
            return true;
        if (const auto* node = std::get_if<If> (&stmt->node)) {
            for (const auto& branch : node->branches) {
                if (breaks (branch.body))
                    return true;
            }
            if (breaks (node->otherwise))
                return true;
        }
    }
    return false;
}

// Whether a loop runs forever unless its body leaves it: its condition is
// the literal `true`, and its body has no `break`
bool endless (const While& loop) {
    const auto* literal = std::get_if<Literal> (&loop.condition->node);
    return literal && literal->value == Value (true) && ! breaks (loop.body);
}

// Whether a block always ends by leaving it: a return, break or continue,
// an if whose every branch, `else` included, does, or an endless loop
bool always_leaves (const Block& block, bool count_loop_exits) {
    if (block.empty())
        return false;
    const Stmt& last = *block.back();
    if (std::holds_alternative<Return> (last.node))
        return true;
    if (count_loop_exits && (std::holds_alternative<Break> (last.node) || std::holds_alternative<Continue> (last.node)))
        return true;
    if (const auto* node = std::get_if<While> (&last.node))
        return endless (*node);
    if (const auto* node = std::get_if<If> (&last.node)) {
        if (node->otherwise.empty())
            return false;
        for (const auto& branch : node->branches) {
            if (! always_leaves (branch.body, count_loop_exits))
                return false;
        }
        return always_leaves (node->otherwise, count_loop_exits);
    }
    return false;
}

// Whether any statement in these blocks assigns to a variable with this name
bool assigns (const Stmt& stmt, const std::string& name);

bool assigns (const Block& block, const std::string& name) {
    return std::ranges::any_of (block, [&] (const StmtPtr& stmt) { return assigns (*stmt, name); });
}

bool assigns (const Stmt& stmt, const std::string& name) {
    if (const auto* node = std::get_if<Assign> (&stmt.node))
        return node->name == name;
    if (const auto* node = std::get_if<If> (&stmt.node)) {
        for (const auto& branch : node->branches) {
            if (assigns (branch.body, name))
                return true;
        }
        return assigns (node->otherwise, name);
    }
    if (const auto* node = std::get_if<While> (&stmt.node))
        return assigns (node->body, name);
    return false;
}

class Checker {
public:
    Checker (TypeTable& types, const Globals& globals)
        : _types (types), _globals (globals) {}

    // The globals and type names the code checked so far declares
    Globals added;

    void program (const Program& program) {
        _program = &program;
        // Types are declared before anything else, so they can name each
        // other in any order. Function statements at the top level and C
        // functions are declared next, before anything is checked, so
        // functions can call ones declared after them.
        declare_types (program);
        for (const auto& stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node); node && node->is_function)
                declare_global (node->name, function_type (std::get<Function> (node->init->node)), stmt->where);
            else if (const auto* node = std::get_if<Extern> (&stmt->node)) {
                for (const auto& function : node->functions)
                    declare_extern (function);
            }
        }

        _fixed_bytes = 0;
        block_statements (program);
        program.fixed_bytes = _fixed_bytes;
    }

    TypeRef expression (const Expr& expr) {
        return check (expr);
    }

    TypeRef type (const TypeExpr& written) {
        return resolve (written);
    }

private:
    TypeTable& _types;
    const Globals& _globals;
    const Program* _program { nullptr }; // null while checking an expression on its own

    // What's known about a variable that's optional: while it's known not to
    // be nil, its type without the ?. A global, or a local in a cell, can be
    // changed by any function, so what's known about one only holds until
    // the next call, and only in the function where it was found out.
    struct Narrowed {
        TypeRef type { nullptr };
        std::size_t calls { 0 };    // for one a function can change: _calls when it was found out
        std::size_t function { 0 }; // and how many functions deep the checker was
    };

    // A local variable, or parameter
    struct Variable {
        std::string name;
        TypeRef type;
        bool in_cell; // a function can change it, so it's only narrowed until the next call
        Narrowed narrowed {};
    };

    // What's known about globals that are optional, by name
    std::unordered_map<std::string, Narrowed> _narrowed_globals;

    // How many calls to script functions the checker has passed, in the
    // order they're written. A call can change any global, and any local in
    // a cell, so narrowing one only holds while this stays the same.
    std::size_t _calls { 0 };

    // Loops with a call in them: on the next pass, the call has run before
    // anything in the loop, so nothing narrowed before the loop holds in it
    std::unordered_set<const While*> _loops_with_calls;

    // Each scope's variables, innermost last. A function's parameters are a
    // scope of their own, with its body. The top level of a program isn't a
    // scope: a declaration there makes a global.
    std::vector<std::vector<std::unique_ptr<Variable>>> _scopes;

    // The functions being checked, innermost last: what each returns, and its name
    struct FunctionContext {
        TypeRef result;
        std::string name;
    };
    std::vector<FunctionContext> _functions;

    // The bytes the local fixed-size arrays of the function being checked,
    // or of the program's blocks, take so far
    std::size_t _fixed_bytes { 0 };

    // The name of the function statement whose function is being checked next
    std::string _naming;

    // The call of super.init (...) that starts the init being checked, the
    // only place one is allowed
    const Call* _first_super_init { nullptr };

    // Statements

    void statement (const Stmt& stmt) {
        std::visit ([&] (const auto& node) { (*this) (node, stmt); }, stmt.node);
    }

    // A block's statements, without a scope of their own. After an `if`
    // that leaves the block when a variable is nil, the rest of the block
    // knows it isn't.
    void block_statements (const Block& block) {
        Narrowing narrowed { *this };
        for (std::size_t i = 0; i < block.size(); ++i) {
            statement (*block[i]);
            const auto* node = std::get_if<If> (&block[i]->node);
            if (node == nullptr || node->branches.size() != 1 || ! node->otherwise.empty()
                || ! always_leaves (node->branches[0].body, ! _loops.empty() && _loops.back() == _functions.size()))
                continue;
            for (const Target& target : non_nil (*node->branches[0].condition, false)) {
                const bool changes = std::any_of (block.begin() + static_cast<std::ptrdiff_t> (i) + 1, block.end(), [&] (const StmtPtr& s) { return assigns (*s, target.name); });
                if (! changes)
                    narrowed.narrow (target);
            }
        }
    }

    void block (const Block& block) {
        _scopes.emplace_back();
        block_statements (block);
        _scopes.pop_back();
    }

    // How many functions deep each loop being checked is, innermost last, so
    // a `break` only counts as leaving a block inside the same function
    std::vector<std::size_t> _loops;

    void operator() (const If& node, const Stmt&) {
        // Each branch knows every earlier condition was false
        Narrowing earlier { *this };
        for (const auto& branch : node.branches) {
            condition (*branch.condition);
            {
                const Narrowing inside { *this, non_nil (*branch.condition, true), branch.body };
                block (branch.body);
            }
            for (const Target& target : non_nil (*branch.condition, false)) {
                if (! assigns_after (node, &branch, target.name))
                    earlier.narrow (target);
            }
        }
        block (node.otherwise);
    }

    void operator() (const While& node, const Stmt&) {
        // A loop is checked as if its calls had run before it, but whether
        // it has any is only known once it's been checked. So a loop found
        // to have one is checked again, which can only find more errors.
        const std::size_t before = _calls;
        loop (node);
        if (_calls != before && _loops_with_calls.insert (&node).second)
            loop (node);
    }

    void loop (const While& node) {
        if (_loops_with_calls.contains (&node))
            ++_calls;
        condition (*node.condition);
        _loops.push_back (_functions.size());
        {
            const Narrowing inside { *this, non_nil (*node.condition, true), node.body };
            block (node.body);
        }
        _loops.pop_back();
    }

    void operator() (const For&, const Stmt& stmt) { fail (stmt.where, "'for' loops aren't supported yet"); }
    void operator() (const Break&, const Stmt&) {}
    void operator() (const Continue&, const Stmt&) {}

    void operator() (const ExprStmt& node, const Stmt&) {
        check (*node.expr);
    }

    void operator() (const Return& node, const Stmt& stmt) {
        // At the top level of a program, return gives the program's result
        if (_functions.empty()) {
            if (node.value)
                value (*node.value);
            return;
        }

        // A copy: checking the value can check a function inside it, which
        // pushes onto _functions and may move its contents
        const auto function = _functions.back();
        if (! node.value) {
            if (function.result->kind != Type::none)
                fail (stmt.where, "return needs a value: " + function.name + " returns " + a (function.result));
            return;
        }
        if (function.result->kind == Type::none)
            fail (node.value->where, function.name + " has no result type, so its return can't give a value");
        const TypeRef type = value (*node.value, function.result);
        if (! assignable (type, function.result))
            fail (node.value->where, function.name + " returns " + a (function.result) + ", not " + a (type) + hint (type, function.result));
        node.to_double = to_double (type, function.result);
    }

    void operator() (const VarAssign& node, const Stmt& stmt) {
        if (node.is_function) {
            const auto& function = std::get<Function> (node.init->node);
            const TypeRef type   = function_type (function);
            // Declared before its body is checked, so it can call itself
            if (_scopes.empty())
                declare_global (node.name, type, stmt.where);
            else
                declare_local (node.name, type, node.binding);
            node.var_type = type;
            _naming       = node.name;
            check (*node.init);
            return;
        }

        const TypeRef declared = node.type ? resolve (*node.type) : nullptr;
        if (declared != nullptr && declared->in_place()) {
            if (node.init)
                fail (node.init->where, "'" + shown (node.name) + "' is " + in_place_kind (declared) + ", which starts with every " + (declared->kind == Type::fixed ? "element zero, so it isn't given a value: set its elements one by one" : "field zero, so it isn't given a value: set its fields one by one"));
            node.var_type = declared;
            if (_scopes.empty()) {
                declare_global (node.name, declared, stmt.where);
            } else {
                // Its place among its function's fixed-size arrays and
                // structs, each starting on a 16-byte boundary
                node.fixed_offset = _fixed_bytes;
                _fixed_bytes += (declared->bytes() + 15) / 16 * 16;
                declare_local (node.name, declared, node.binding);
            }
            return;
        }
        if (! node.init)
            fail (stmt.where, "'" + shown (node.name) + "' needs a value: only a fixed-size array, such as [float, 256], or a struct is declared without one");
        TypeRef type = value (*node.init, declared);
        if (declared) {
            if (! assignable (type, declared))
                fail (node.init->where, "'" + shown (node.name) + "' is " + a (declared) + ", so it can't hold " + a (type) + hint (type, declared));
            node.to_double = to_double (type, declared);
            type           = declared;
        } else if (type->kind == Type::nil) {
            fail (node.init->where, "the type of '" + shown (node.name) + "' can't be worked out from nil: write it, as in var " + shown (node.name) + ": string? = nil");
        }
        node.var_type = type;

        if (_scopes.empty())
            declare_global (node.name, type, stmt.where);
        else
            declare_local (node.name, type, node.binding);
    }

    void operator() (const Assign& node, const Stmt& stmt) {
        TypeRef target = nullptr;
        if (const Variable* var = find_local (node.name))
            target = var->type;
        else
            target = find_global (node.name);
        if (target == nullptr)
            fail (stmt.where, "cannot assign undefined variable '" + shown (node.name) + "'");
        if (find_local (node.name) == nullptr && find_extern (node.name) != nullptr)
            fail (stmt.where, "'" + shown (node.name) + "' is a C function, so it can't be changed");
        if (target->in_place())
            fail (stmt.where, "'" + shown (node.name) + "' is " + in_place_kind (target) + ", so it can't be assigned as a whole: set " + (target->kind == Type::fixed ? "its elements" : "its fields") + " one by one");

        const TypeRef type = value (*node.expr, target);
        if (! assignable (type, target))
            fail (node.expr->where, "'" + shown (node.name) + "' is " + a (target) + ", so it can't hold " + a (type) + hint (type, target));
        node.to_double = to_double (type, target);
    }

    void operator() (const IndexAssign& node, const Stmt&) {
        const TypeRef target = element (*node.object, *node.key, node.array, node.field, true);
        const TypeRef type   = value (*node.value, target);
        if (! assignable (type, target))
            fail (node.value->where, "this element is " + a (target) + ", so it can't hold " + a (type) + hint (type, target));
        node.to_double = to_double (type, target);
    }

    // `t[k] op= v`: the element is read, the operator applied, and the
    // result stored back
    void operator() (const IndexUpdate& node, const Stmt& stmt) {
        const TypeRef target = element (*node.object, *node.key, node.array, node.field, true);
        const TypeRef type   = value (*node.value);
        node.result          = binary (node.op, target, type, stmt.where);
        if (! assignable (node.result, target))
            fail (stmt.where, "this element is " + a (target) + ", so it can't hold the " + TypeTable::describe (node.result) + " that '" + op_text (node.op) + "' gives");
    }

    void operator() (const Import&, const Stmt&) {} // the resolver has renamed what it brings in
    void operator() (const Extern&, const Stmt&) {} // declared before the program is checked

    // A type C can give or take: a number, a bool, a string, or a pointer
    // of an opaque type. A string or a pointer can be optional, with nil
    // for C's NULL.
    static bool c_type (TypeRef type) {
        switch (type->kind) {
            case Type::integer:
            case Type::real:
            case Type::boolean:
            case Type::string:
            case Type::opaque:
                return true;
            case Type::optional:
                return type->items[0]->kind == Type::string || type->items[0]->kind == Type::opaque;
            default:
                return false;
        }
    }
    static constexpr const char* c_types = "an int, a double, a bool, a string, a type declared in an extern block, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer";

    // The C type a name is, for the ones Lui code sees as an int or a
    // double; CType::same for any other name
    static CType c_number (std::string_view name) {
        for (const auto type : { CType::int8, CType::uint8, CType::int16, CType::uint16, CType::int32, CType::uint32, CType::float32 }) {
            if (name == lui::c_name (type))
                return type;
        }
        return CType::same;
    }

    // C's types, which only an extern declaration can use on their own,
    // though any Lui code can make an array of one, as in [float]
    static bool c_only (const std::string& name) {
        return c_number (name) != CType::same || name == "pointer";
    }

    // `pointer` is any pointer from C: a C function that takes one takes a
    // value of any opaque type
    TypeRef any_pointer() { return _types.opaque ("pointer"); }

    // A parameter's or result's type, written in an extern declaration: its
    // Lui type, and how it's converted for C
    std::pair<TypeRef, CType> extern_type (const TypeExpr& written) {
        if (written.kind == TypeExpr::named) {
            if (const CType c = c_number (written.name); c != CType::same)
                return { c_is_int (c) ? _types.integer() : _types.real(), c };
            if (written.name == "pointer")
                return { any_pointer(), CType::same };
        }
        if (written.kind == TypeExpr::optional && written.items[0].kind == TypeExpr::named && written.items[0].name == "pointer")
            return { _types.optional (any_pointer()), CType::same };
        // A function type is a C function's address
        if (written.kind == TypeExpr::function)
            return { c_function (written), CType::same };
        if (written.kind == TypeExpr::optional && written.items[0].kind == TypeExpr::function)
            return { _types.optional (c_function (written.items[0])), CType::same };
        return { resolve (written), CType::same };
    }

    // The interpreter gives a C function its ints, bools, strings and
    // pointers in one set of registers, and its doubles in another, and
    // fills this many of each
    static constexpr std::size_t max_c_arguments = 8;

    // A C function's parameters and result, as an extern declaration or a
    // C function's type writes them: each one's Lui type and how it's
    // converted for C. `name` is what an error calls the function.
    // A parameter of a function type, in a declared C function, is a Lui
    // function C calls back: `callbacks` has how C calls it, as a C
    // function's type, and null for any other parameter.
    struct CSignature {
        std::vector<TypeRef> params;
        std::vector<CType> c_params;
        std::vector<TypeRef> callbacks;
        TypeRef result;
        CType c_result { CType::same };
    };

    CSignature c_signature (std::span<const TypeExpr> param_types, const TypeExpr* written_result, const SourceLocation& where, const std::string& name, bool takes_callbacks) {
        CSignature signature;
        std::size_t ints = 0, doubles = 0;
        for (const auto& written : param_types) {
            const bool optional   = written.kind == TypeExpr::optional;
            const TypeExpr& inner = optional ? written.items[0] : written;
            if (inner.kind == TypeExpr::function) {
                if (! takes_callbacks)
                    fail (written.where, "a C function's address can't take a function yet");
                // C gets two arguments for it: the address of a function
                // that runs it, and the user data that function is given
                const TypeRef c_type = c_function (inner, true);
                const TypeRef type   = _types.function (c_type->items, c_type->result);
                ints += 2;
                signature.params.push_back (optional ? _types.optional (type) : type);
                signature.c_params.push_back (CType::same);
                signature.callbacks.push_back (c_type);
                continue;
            }
            const auto [type, c] = extern_type (written);
            // An array of one of C's types is given as the address of its
            // first element
            const bool c_array = (type->kind == Type::array && type->storage != CType::same) || type->kind == Type::fixed;
            if (type->kind == Type::c_struct)
                fail (written.where, "a C function can't take a struct itself yet, only a pointer to one: write " + TypeTable::describe (type) + "*");
            if (! c_type (type) && ! c_array)
                fail (written.where, std::string ("a C function's parameter can only be ") + c_types + ", or an array of one of C's number types, such as [float], not " + a (type));
            ++(type->kind == Type::real ? doubles : ints);
            signature.params.push_back (type);
            signature.c_params.push_back (c);
            signature.callbacks.push_back (nullptr);
        }
        if (ints > max_c_arguments || doubles > max_c_arguments)
            fail (where, name + " has too many parameters for a C function: it can have up to " + std::to_string (max_c_arguments) + " doubles, and " + std::to_string (max_c_arguments) + " of everything else");
        signature.result = _types.none();
        if (written_result != nullptr)
            std::tie (signature.result, signature.c_result) = extern_type (*written_result);
        if (signature.result->kind != Type::none && ! c_type (signature.result))
            fail (written_result->where, std::string ("a C function can only return ") + c_types + ", not " + a (signature.result));
        return signature;
    }

    // A function type written in an extern block: a C function's address,
    // or, for a callback, how C calls a Lui function, with its user data
    // first
    TypeRef c_function (const TypeExpr& written, bool callback = false) {
        const std::size_t count = written.items.size() - (written.has_result ? 1 : 0);
        auto signature          = c_signature ({ written.items.data(), count }, written.has_result ? &written.items.back() : nullptr, written.where, "this function", false);
        if (callback) {
            std::size_t ints = 1; // the user data
            for (const TypeRef param : signature.params) {
                if (! c_type (param))
                    fail (written.where, std::string ("a function C calls can only take ") + c_types + ", not " + a (param));
                ints += param->kind == Type::real ? 0 : 1;
            }
            if (ints > max_c_arguments)
                fail (written.where, "a function C calls can take up to " + std::to_string (max_c_arguments - 1) + " values that aren't doubles, after the user data C gives first");
        }
        return _types.c_function (std::move (signature.params), std::move (signature.c_params), signature.result, signature.c_result);
    }

    // Whether a value can be given where a C function takes `to`: as
    // anywhere else, and a pointer of any opaque type where it takes a
    // pointer
    bool c_assignable (TypeRef from, TypeRef to) {
        if (assignable (from, to))
            return true;
        // A fixed-size array where C takes an array of the same C type, of
        // the same pointers, or of the same struct
        if (to->kind == Type::array && from->kind == Type::fixed && (to->storage != CType::same || to->items[0]->kind == Type::c_struct))
            return from->storage == to->storage && from->items[0] == to->items[0];
        // A struct where C takes a pointer to one, and a fixed-size array of
        // structs, by the address of the first
        if (from->kind == Type::c_struct)
            return base (to)->kind == Type::opaque && base (to)->c_struct_type() == from;
        if (from->kind == Type::fixed && from->items[0]->kind == Type::c_struct)
            return base (to)->kind == Type::opaque && base (to)->c_struct_type() == from->items[0];
        if (base (to) == any_pointer() && base (from)->kind == Type::opaque)
            return to->kind == Type::optional || from->kind != Type::optional;
        return false;
    }

    // Whether a C function frees a pointer: it has one parameter, and it
    // takes a string or a pointer of an opaque type
    static bool frees_pointers (const ExternFunction& function) {
        if (function.type->items.size() != 1)
            return false;
        const auto kind = base (function.type->items[0])->kind;
        return kind == Type::string || kind == Type::opaque;
    }

    // A top-level declaration that makes a type: `type Name = ...`, `type
    // Name` or `struct Name` in an extern block, or `class Name`
    struct TypeDeclaration {
        std::string name;
        SourceLocation where;
        const TypeDecl* alias { nullptr };       // `type Name = ...`
        const Extern::Type* from_c { nullptr };  // in an extern block
        const ClassDecl* from_class { nullptr }; // `class Name`
        // Whether its type is one that can name itself: a record, a struct or a class
        bool named() const {
            if (from_class != nullptr)
                return true;
            return from_c != nullptr ? from_c->is_struct : alias->type.kind == TypeExpr::record;
        }
    };

    // Where one declaration's type names another's. It's guarded when an
    // array, a map, an optional, a function or a pointer holds it, so a
    // value can be made without one.
    struct TypeUse {
        std::size_t to;
        SourceLocation where;
        bool guarded;
    };

    // Declares every type the program declares at its top level. Types can
    // name each other in any order, so each is declared after the ones it
    // names. A record or a struct can name itself, directly or through
    // others, where it's guarded: such a record matches only itself.
    void declare_types (const Program& program) {
        // Interfaces are declared by name first. Their methods' types only
        // name other types inside function types, which never need those
        // types' fields, so no other declaration waits for an interface's.
        for (const auto& stmt : program) {
            if (const auto* node = std::get_if<InterfaceDecl> (&stmt->node))
                declare_interface (*node, stmt->where);
        }
        // The first name after a class's ':' is the class it extends, unless
        // it's an interface
        for (const auto& stmt : program) {
            const auto* node = std::get_if<ClassDecl> (&stmt->node);
            if (node == nullptr || node->base == nullptr)
                continue;
            if (const TypeRef named = find_name (node->base->name); named != nullptr && named->kind == Type::interface_) {
                node->interfaces.insert (node->interfaces.begin(), std::move (*node->base));
                node->base = nullptr;
            }
        }

        std::vector<TypeDeclaration> declared;
        std::vector<TypeDeclaration> again; // a name declared a second time, checked once the first is declared
        std::unordered_map<std::string, std::size_t> index;
        const auto add = [&] (TypeDeclaration declaration) {
            if (index.try_emplace (declaration.name, declared.size()).second)
                declared.push_back (std::move (declaration));
            else
                again.push_back (std::move (declaration));
        };
        for (const auto& stmt : program) {
            if (const auto* node = std::get_if<TypeDecl> (&stmt->node))
                add ({ node->name, stmt->where, node, nullptr });
            else if (const auto* node = std::get_if<Extern> (&stmt->node)) {
                for (const auto& type : node->types)
                    add ({ type.name, type.where, nullptr, &type });
            } else if (const auto* node = std::get_if<ClassDecl> (&stmt->node)) {
                add ({ node->name, stmt->where, nullptr, nullptr, node });
            }
        }
        doesnt_extend_itself (declared, index);

        std::vector<std::vector<TypeUse>> uses (declared.size());
        for (std::size_t i = 0; i < declared.size(); ++i) {
            if (declared[i].alias != nullptr)
                type_uses (declared[i].alias->type, false, index, uses[i]);
            else if (declared[i].from_class != nullptr) {
                // A class's base comes before it, since its fields come first in the class's
                const ClassDecl& node = *declared[i].from_class;
                if (node.base != nullptr)
                    type_uses (*node.base, false, index, uses[i]);
                for (const auto& field : node.fields)
                    type_uses (field.type, false, index, uses[i]);
            } else {
                for (const auto& field : declared[i].from_c->field_types)
                    type_uses (field, false, index, uses[i]);
            }
        }

        for (const auto& group : groups (uses))
            declare_group (declared, uses, group);
        for (const auto& declaration : again)
            declare_type (declaration);

        for (const auto& stmt : program) {
            if (const auto* node = std::get_if<InterfaceDecl> (&stmt->node))
                define_interface (*node);
        }

        // Methods are declared once every type is, so they can take and
        // give any of them, and each class's after the class it extends
        std::unordered_map<std::string, const ClassDecl*> classes;
        for (const auto& declaration : declared) {
            if (declaration.from_class != nullptr)
                classes.emplace (declaration.name, declaration.from_class);
        }
        for (const auto& declaration : declared) {
            if (declaration.from_class != nullptr)
                declare_methods (*declaration.from_class, classes);
        }
    }

    // A class's methods: their types, with self first, and its method
    // table. A method's name can't be a field's too, and one with the name
    // of a method it inherits replaces it, so it's marked override.
    void declare_methods (const ClassDecl& node, const std::unordered_map<std::string, const ClassDecl*>& classes) {
        if (added.classes.contains (node.name))
            return;
        const Globals::Class* base = nullptr;
        if (node.base != nullptr) {
            if (find_class (node.base->name) == nullptr)
                declare_methods (*classes.at (node.base->name), classes);
            base = find_class (node.base->name);
        }
        const TypeRef object = find_name (node.name);
        Globals::Class declared { &node, {}, base != nullptr ? base->table : std::vector<Globals::Class::Slot> {} };
        for (std::size_t i = 0; i < node.methods.size(); ++i) {
            const auto& method = node.methods[i];
            for (std::size_t j = 0; j < i; ++j) {
                if (node.methods[j].name == method.name)
                    fail (method.where, "the method '" + method.name + "' is written twice");
            }
            for (const auto& field : object->fields) {
                if (field == method.name)
                    fail (method.where, "'" + method.name + "' is a field of " + TypeTable::describe (object) + " already, so it can't be a method's name too");
            }
            const auto& function = std::get<Function> (method.function->node);
            const TypeRef type   = function_type (function);
            declared.methods.push_back (type);
            if (method.name == "init") {
                if (type->result->kind != Type::none)
                    fail (function.result->where, "init returns no value: it sets up the object that calling the class's name gives");
                if (method.overrides)
                    fail (method.where, "init is never marked override: each class has its own, which calls super.init (...) first when the class it extends has one");
                continue;
            }
            const auto inherited = std::ranges::find_if (declared.table, [&] (const Globals::Class::Slot& slot) { return slot.owner->methods[slot.method].name == method.name; });
            if (inherited == declared.table.end()) {
                if (method.overrides && base == nullptr)
                    fail (method.where, "'" + method.name + "' is marked override, but " + shown (node.name) + " doesn't extend a class, so there's no method for it to replace");
                if (method.overrides)
                    fail (method.where, "'" + method.name + "' is marked override, but " + shown (base->node->name) + " has no method '" + method.name + "' for it to replace");
                declared.table.push_back ({ &node, i, type });
                continue;
            }
            const std::string owner = shown (inherited->owner->name);
            if (! method.overrides)
                fail (method.where, "'" + method.name + "' is a method of " + owner + " already: mark it override to replace it, as in override function " + method.name);
            if (! same_signature (inherited->type, type))
                fail (method.where, "'" + method.name + "' overrides " + owner + "'s, so it takes and gives the same types, " + without_self (inherited->type) + ", not " + without_self (type));
            *inherited = { &node, i, type };
        }
        for (const auto& field : node.fields) {
            if (base != nullptr && find_slot (*base, field.name))
                fail (field.where, "'" + field.name + "' is a method of " + shown (base->node->name) + " already, so it can't be a field's name too");
        }

        node.extends = base != nullptr ? base->node : nullptr;
        for (const ClassDecl* above = node.extends; above != nullptr; above = above->extends)
            above->extended = true;
        node.table.clear();
        node.table_names.clear();
        for (const auto& slot : declared.table) {
            node.table.push_back (&std::get<Function> (slot.owner->methods[slot.method].function->node));
            node.table_names.push_back (slot.owner->methods[slot.method].name);
        }
        std::vector<std::pair<std::string, TypeRef>> methods;
        for (const auto& slot : declared.table)
            methods.emplace_back (slot.owner->methods[slot.method].name, _types.function ({ slot.type->items.begin() + 1, slot.type->items.end() }, slot.type->result));
        _types.define_methods (object, std::move (methods));
        for (const auto& written : node.interfaces)
            names_interface (node, object, written);
        added.classes[node.name] = std::move (declared);
        const auto init          = find_init (added.classes.at (node.name));
        node.init                = init ? &std::get<Function> (init->owner->methods[init->method].function->node) : nullptr;
    }

    // An interface a class names after ':', which it has to satisfy: each
    // of the interface's methods is one of the class's, with the same type
    void names_interface (const ClassDecl& node, TypeRef object, const TypeExpr& written) {
        const TypeRef interface = resolve (written);
        if (interface->kind == Type::object)
            fail (written.where, "only the first name after ':' can be a class, the one " + shown (node.name) + " extends; " + shown (interface->name) + " comes first, or isn't named");
        if (interface->kind != Type::interface_)
            fail (written.where, "a class names the class it extends and interfaces after ':', not " + a (interface));
        for (std::size_t i = 0; i < interface->methods.size(); ++i) {
            const std::string& name = interface->methods[i];
            const TypeRef wanted    = interface->method_types[i];
            const auto it           = std::ranges::find (object->methods, name);
            if (it == object->methods.end())
                fail (written.where, shown (node.name) + " names " + shown (interface->name) + ", so it has to have its method " + name + ", which is " + TypeTable::describe (wanted));
            const TypeRef has = object->method_types[static_cast<std::size_t> (it - object->methods.begin())];
            if (has != wanted)
                fail (written.where, shown (node.name) + " names " + shown (interface->name) + ", so its method " + name + " has to be " + TypeTable::describe (wanted) + ", not " + TypeTable::describe (has));
        }
    }

    void declare_interface (const InterfaceDecl& node, const SourceLocation& where) {
        const TypeDeclaration declaration { node.name, where };
        built_in_name (declaration);
        if (const TypeRef existing = find_name (node.name); existing != nullptr && existing->kind == Type::interface_)
            fail (where, "the interface '" + shown (node.name) + "' is declared already, and an interface can only be declared once");
        if (const TypeRef existing = find_name (node.name); existing != nullptr && existing->kind == Type::object)
            fail (where, "'" + shown (node.name) + "' is a class already, so it can't be declared again as an interface");
        if (const TypeRef existing = find_name (node.name))
            fail (where, "the type '" + shown (node.name) + "' is already " + TypeTable::describe (existing) + ", so it can't be declared again as an interface");
        if (const TypeRef variable = find_global (node.name))
            fail (where, "'" + shown (node.name) + "' is already " + a (variable) + ", so it can't be declared again as an interface");
        added.names[node.name] = _types.declare_interface (node.name);
    }

    void define_interface (const InterfaceDecl& node) {
        std::vector<std::pair<std::string, TypeRef>> methods;
        for (const auto& method : node.methods) {
            if (method.name == "init")
                fail (method.where, "an interface doesn't list init: an object is made by calling its class, and only then used as the interface");
            if (std::ranges::any_of (methods, [&] (const auto& listed) { return listed.first == method.name; }))
                fail (method.where, "the method '" + method.name + "' is listed twice");
            methods.emplace_back (method.name, resolve (method.type));
        }
        node.type = find_name (node.name);
        _types.define_interface (node.type, std::move (methods));
    }

    // Whether two methods take and give the same types, after self
    static bool same_signature (TypeRef a, TypeRef b) {
        return a->result == b->result && a->items.size() == b->items.size() && std::equal (a->items.begin() + 1, a->items.end(), b->items.begin() + 1);
    }

    // A method's type as code that calls it sees it: without self
    std::string without_self (TypeRef method) {
        return TypeTable::describe (_types.function ({ method->items.begin() + 1, method->items.end() }, method->result));
    }

    // Where a method an object of the class has is in its method table, if
    // it has one with this name. init isn't there.
    static std::optional<std::size_t> find_slot (const Globals::Class& declared, std::string_view name) {
        const auto it = std::ranges::find_if (declared.table, [&] (const Globals::Class::Slot& slot) { return slot.owner->methods[slot.method].name == name; });
        if (it == declared.table.end())
            return std::nullopt;
        return static_cast<std::size_t> (it - declared.table.begin());
    }

    // The init that making an object of the class runs: its own, or the
    // one the class it extends runs, if any
    std::optional<Globals::Class::Slot> find_init (const Globals::Class& declared) const {
        for (const Globals::Class* at = &declared; at != nullptr;) {
            if (const auto init = method_named (*at, "init"))
                return Globals::Class::Slot { at->node, *init, at->methods[*init] };
            at = at->node->base != nullptr ? find_class (at->node->base->name) : nullptr;
        }
        return std::nullopt;
    }

    const Globals::Class* find_class (const std::string& name) const {
        if (const auto it = added.classes.find (name); it != added.classes.end())
            return &it->second;
        if (const auto it = _globals.classes.find (name); it != _globals.classes.end())
            return &it->second;
        return nullptr;
    }

    // Which of a class's methods has this name, if one does
    static std::optional<std::size_t> method_named (const Globals::Class& declared, std::string_view name) {
        const auto& methods = declared.node->methods;
        const auto it       = std::ranges::find_if (methods, [&] (const ClassDecl::Method& method) { return method.name == name; });
        if (it == methods.end())
            return std::nullopt;
        return static_cast<std::size_t> (it - methods.begin());
    }

    // Each name `written` uses that's one of the declarations in `index`
    static void type_uses (const TypeExpr& written, bool guarded, const std::unordered_map<std::string, std::size_t>& index, std::vector<TypeUse>& uses) {
        if (written.kind == TypeExpr::named) {
            if (const auto it = index.find (written.name); it != index.end())
                uses.push_back ({ it->second, written.where, guarded });
            return;
        }
        const bool holds = written.kind == TypeExpr::optional || written.kind == TypeExpr::array || written.kind == TypeExpr::map
                           || written.kind == TypeExpr::function || written.kind == TypeExpr::pointer;
        for (const auto& item : written.items)
            type_uses (item, guarded || holds, index, uses);
    }

    // The declarations in groups that name each other, each group after
    // every group it names, and the declarations in each in the order
    // they're written. These are the strongly connected components of the
    // graph `uses` makes, found with Tarjan's algorithm, walked with a stack
    // of its own so a long chain of types can't overflow the C++ stack.
    static std::vector<std::vector<std::size_t>> groups (const std::vector<std::vector<TypeUse>>& uses) {
        constexpr std::size_t unvisited = SIZE_MAX;
        const std::size_t count         = uses.size();
        std::vector<std::size_t> order (count, unvisited), low (count, 0);
        std::vector<bool> on_stack (count, false);
        std::vector<std::size_t> stack;
        std::vector<std::pair<std::size_t, std::size_t>> walk; // each declaration being visited, and its next use
        std::vector<std::vector<std::size_t>> found;
        std::size_t next = 0;

        const auto visit = [&] (std::size_t node) {
            order[node] = low[node] = next++;
            stack.push_back (node);
            on_stack[node] = true;
            walk.emplace_back (node, 0);
        };
        for (std::size_t root = 0; root < count; ++root) {
            if (order[root] != unvisited)
                continue;
            visit (root);
            while (! walk.empty()) {
                const auto [node, i] = walk.back();
                if (i < uses[node].size()) {
                    ++walk.back().second;
                    const std::size_t to = uses[node][i].to;
                    if (order[to] == unvisited)
                        visit (to);
                    else if (on_stack[to])
                        low[node] = std::min (low[node], order[to]);
                    continue;
                }
                walk.pop_back();
                if (! walk.empty())
                    low[walk.back().first] = std::min (low[walk.back().first], low[node]);
                if (low[node] != order[node])
                    continue;
                std::vector<std::size_t> group;
                std::size_t member;
                do {
                    member = stack.back();
                    stack.pop_back();
                    on_stack[member] = false;
                    group.push_back (member);
                } while (member != node);
                std::sort (group.begin(), group.end());
                found.push_back (std::move (group));
            }
        }
        return found;
    }

    // Declares a group of declarations that name each other: either one
    // that names no other in its group, or records and structs that name
    // themselves, with the type names that lead from one to another.
    void declare_group (const std::vector<TypeDeclaration>& declared, const std::vector<std::vector<TypeUse>>& uses, const std::vector<std::size_t>& group) {
        const bool names_itself = group.size() > 1 || std::ranges::any_of (uses[group[0]], [&] (const TypeUse& use) { return use.to == group[0]; });
        if (! names_itself) {
            declare_type (declared[group[0]]);
            return;
        }

        cant_hold_itself (declared, uses, group);

        // Each record, struct and class is declared first, so each type in
        // the group can name it
        for (const std::size_t i : group) {
            const TypeDeclaration& declaration = declared[i];
            if (! declaration.named())
                continue;
            if (declaration.from_class != nullptr) {
                class_name (declaration);
                added.names[declaration.name] = _types.declare_class (declaration.name);
                continue;
            }
            if (declaration.from_c != nullptr) {
                struct_name (declaration);
                added.names[declaration.name] = _types.declare_c_struct (declaration.name);
                continue;
            }
            built_in_name (declaration);
            const TypeRef existing = find_name (declaration.name);
            if (existing != nullptr && (existing->kind != Type::record || existing->name != declaration.name))
                fail (declaration.where, "the type '" + shown (declaration.name) + "' is already " + TypeTable::describe (existing) + ", so it can't be declared again as a record that names itself");
            if (existing == nullptr)
                added.names[declaration.name] = _types.declare_record (declaration.name);
        }

        // Then each other name in the group, once the names it uses are
        // declared. One that leads back to itself without a record or a
        // struct, such as `type List = [List]`, never is.
        std::vector<std::size_t> waiting;
        for (const std::size_t i : group) {
            if (! declared[i].named())
                waiting.push_back (i);
        }
        while (! waiting.empty()) {
            const auto ready = std::ranges::find_if (waiting, [&] (std::size_t i) {
                return std::ranges::none_of (uses[i], [&] (const TypeUse& use) { return std::ranges::find (waiting, use.to) != waiting.end(); });
            });
            if (ready == waiting.end()) {
                const TypeDeclaration& declaration = declared[waiting.front()];
                fail (declaration.where, "'" + shown (declaration.name) + "' names itself, which only a record type, a struct or a class can do, as in type " + shown (declaration.name) + " = { items: [" + shown (declaration.name) + "] }");
            }
            declare_type (declared[*ready]);
            waiting.erase (ready);
        }

        // Then the fields of each class, each after the class it extends, if
        // that's in the group: its fields come first
        std::vector<std::size_t> classes;
        for (const std::size_t i : group) {
            if (declared[i].from_class != nullptr)
                classes.push_back (i);
        }
        while (! classes.empty()) {
            const auto ready = std::ranges::find_if (classes, [&] (std::size_t i) {
                const ClassDecl& node = *declared[i].from_class;
                return node.base == nullptr || std::ranges::none_of (classes, [&] (std::size_t j) { return declared[j].name == node.base->name; });
            });
            define_class (*declared[*ready].from_class);
            classes.erase (ready);
        }

        // And of each record and struct
        for (const std::size_t i : group) {
            const TypeDeclaration& declaration = declared[i];
            if (! declaration.named() || declaration.from_class != nullptr)
                continue;
            if (declaration.from_c != nullptr) {
                _types.define_c_struct (find_name (declaration.name), lay_out (*declaration.from_c));
                continue;
            }
            auto fields = record_fields (declaration.alias->type);
            std::ranges::sort (fields);
            const TypeRef record = find_name (declaration.name);
            // Declared by a program before this one: its fields stay as they are
            if (_globals.names.contains (declaration.name)) {
                if (fields != fields_of (record))
                    fail (declaration.where, "the type '" + shown (declaration.name) + "' is already declared with other fields, so it can't be declared again with these");
                continue;
            }
            _types.define_record (record, std::move (fields));
        }
    }

    // A record's or a struct's fields, as a list of names and types
    static std::vector<std::pair<std::string, TypeRef>> fields_of (TypeRef type) {
        std::vector<std::pair<std::string, TypeRef>> fields;
        for (std::size_t i = 0; i < type->fields.size(); ++i)
            fields.emplace_back (type->fields[i], type->items[i]);
        return fields;
    }

    // Fails if a type in the group holds itself without anything guarding
    // it, so no value of it could be made: a record holding a record of its
    // own type, or a struct holding itself in place. A cycle of uses that
    // aren't guarded is found with a walk that marks the declarations on its
    // path.
    static void cant_hold_itself (const std::vector<TypeDeclaration>& declared, const std::vector<std::vector<TypeUse>>& uses, const std::vector<std::size_t>& group) {
        enum Mark : uint8_t { unvisited,
                              on_path,
                              done };
        std::unordered_map<std::size_t, Mark> marks;
        for (const std::size_t i : group)
            marks[i] = unvisited;
        for (const std::size_t root : group) {
            if (marks[root] != unvisited)
                continue;
            std::vector<std::pair<std::size_t, std::size_t>> walk { { root, 0 } };
            marks[root] = on_path;
            while (! walk.empty()) {
                const auto [node, i] = walk.back();
                if (i == uses[node].size()) {
                    marks[node] = done;
                    walk.pop_back();
                    continue;
                }
                ++walk.back().second;
                const TypeUse& use = uses[node][i];
                const auto mark    = marks.find (use.to);
                if (use.guarded || mark == marks.end())
                    continue;
                if (mark->second == on_path) {
                    const TypeDeclaration& held = declared[use.to];
                    const std::string name      = shown (held.name);
                    if (held.from_c != nullptr)
                        fail (use.where, "the struct '" + name + "' can't hold itself, only a pointer to itself, such as " + name + "*");
                    fail (use.where, "'" + name + "' can't hold itself directly, or no value of it could be made: hold it in an array, a map or an optional, such as [" + name + "] or " + name + "?");
                }
                if (mark->second == unvisited) {
                    mark->second = on_path;
                    walk.emplace_back (use.to, 0);
                }
            }
        }
    }

    // Declares a type that names no type declared with it
    void declare_type (const TypeDeclaration& declaration) {
        if (declaration.from_class != nullptr)
            declare_class (declaration);
        else if (declaration.alias != nullptr)
            declare_alias (declaration);
        else if (declaration.from_c->is_struct)
            declare_struct (*declaration.from_c);
        else
            declare_opaque (*declaration.from_c);
    }

    void built_in_name (const TypeDeclaration& declaration) {
        if (basic_type (declaration.name) != nullptr || c_only (shown (declaration.name)))
            fail (declaration.where, "'" + declaration.name + "' is a built-in type, and can't be declared again");
    }

    // `type Name = ...`, where the type doesn't name itself: another name
    // for the type it's given, matched by its shape
    void declare_alias (const TypeDeclaration& declaration) {
        built_in_name (declaration);
        const TypeRef type = resolve (declaration.alias->type);
        if (const TypeRef existing = find_name (declaration.name); existing != nullptr && existing != type)
            fail (declaration.where, "the type '" + shown (declaration.name) + "' is already " + TypeTable::describe (existing) + ", so it can't be declared again as " + TypeTable::describe (type));
        added.names[declaration.name] = type;
    }

    // Fails if a class can't have this name. Its name is the class's, from
    // the first program that declares it on: a later program can't declare
    // it again, since its methods could be different
    void class_name (const TypeDeclaration& declaration) {
        built_in_name (declaration);
        const TypeRef existing = find_name (declaration.name);
        if (existing != nullptr && existing->kind == Type::object && existing->name == declaration.name)
            fail (declaration.where, "the class '" + shown (declaration.name) + "' is declared already, and a class can only be declared once");
        if (existing != nullptr && existing->kind == Type::interface_)
            fail (declaration.where, "'" + shown (declaration.name) + "' is an interface already, so it can't be declared again as a class");
        if (existing != nullptr)
            fail (declaration.where, "the type '" + shown (declaration.name) + "' is already " + TypeTable::describe (existing) + ", so it can't be declared again as a class");
        if (const TypeRef variable = find_global (declaration.name))
            fail (declaration.where, "'" + shown (declaration.name) + "' is already " + a (variable) + ", so it can't be declared again as a class");
    }

    void declare_class (const TypeDeclaration& declaration) {
        class_name (declaration);
        added.names[declaration.name] = _types.declare_class (declaration.name);
        define_class (*declaration.from_class);
    }

    // Fills in a declared class's fields: those of the class it extends,
    // then its own
    void define_class (const ClassDecl& node) {
        const TypeRef extends = class_base (node);
        _types.define_class (find_name (node.name), class_fields (node, extends), extends);
    }

    // The class a class extends, or null
    TypeRef class_base (const ClassDecl& node) {
        if (node.base == nullptr)
            return nullptr;
        const TypeRef type = resolve (*node.base);
        if (type->kind != Type::object)
            fail (node.base->where, "a class can only extend another class, not " + a (type));
        return type;
    }

    // Fails if a class the program declares extends itself, through the
    // classes it extends
    void doesnt_extend_itself (const std::vector<TypeDeclaration>& declared, const std::unordered_map<std::string, std::size_t>& index) const {
        for (const TypeDeclaration& declaration : declared) {
            if (declaration.from_class == nullptr)
                continue;
            std::vector<std::string> path;
            for (const ClassDecl* at = declaration.from_class; at->base != nullptr;) {
                const auto it = index.find (at->base->name);
                if (it == index.end() || declared[it->second].from_class == nullptr)
                    break;
                at = declared[it->second].from_class;
                if (at == declaration.from_class) {
                    std::string through;
                    for (const auto& name : path)
                        through += (through.empty() ? ", through " : ", ") + shown (name);
                    fail (declaration.where, "'" + shown (declaration.name) + "' extends itself" + through + ": a class can't be its own base");
                }
                if (std::ranges::find (path, at->name) != path.end())
                    break; // a loop that another class is on
                path.push_back (at->name);
            }
        }
    }

    // A class's fields and their types, in the order they're written
    std::vector<std::pair<std::string, TypeRef>> class_fields (const ClassDecl& node, TypeRef extends) {
        std::vector<std::pair<std::string, TypeRef>> fields;
        if (extends != nullptr)
            fields = fields_of (extends);
        const std::size_t inherited = fields.size();
        for (const auto& field : node.fields) {
            for (std::size_t i = 0; i < fields.size(); ++i) {
                if (fields[i].first != field.name)
                    continue;
                if (i < inherited)
                    fail (field.where, "'" + field.name + "' is a field of " + TypeTable::describe (extends) + " already, so " + shown (node.name) + " can't declare it again: set it in init instead");
                fail (field.where, "the field '" + field.name + "' is written twice");
            }
            fields.emplace_back (field.name, part (field.type));
        }
        return fields;
    }

    // Fails if a struct can't have this name
    void struct_name (const TypeDeclaration& declaration) {
        if (c_only (shown (declaration.name)))
            fail (declaration.where, "'" + shown (declaration.name) + "' is one of C's types already, so it can't be declared again");
        if (const TypeRef existing = find_name (declaration.name))
            fail (declaration.where, "the type '" + shown (declaration.name) + "' is already " + TypeTable::describe (existing) + ", so it can't be declared again as a struct");
    }

    void declare_struct (const Extern::Type& declared) {
        struct_name ({ declared.name, declared.where, nullptr, &declared });
        const TypeRef type         = _types.declare_c_struct (declared.name);
        added.names[declared.name] = type;
        _types.define_c_struct (type, lay_out (declared));
    }

    // A struct's fields, and where each one is, as C lays them out. Each
    // field starts at a multiple of its own alignment, and the struct is
    // padded to a multiple of its largest.
    Type lay_out (const Extern::Type& declared) {
        Type type { Type::c_struct };
        std::size_t offset = 0, align = 1;
        for (std::size_t i = 0; i < declared.fields.size(); ++i) {
            for (std::size_t j = 0; j < i; ++j) {
                if (declared.fields[j] == declared.fields[i])
                    fail (declared.field_types[i].where, "the field '" + declared.fields[i] + "' is written twice");
            }
            const auto [field, c]          = extern_type (declared.field_types[i]);
            const auto [size, field_align] = c_layout (field, c, declared.field_types[i].where);
            offset                         = (offset + field_align - 1) / field_align * field_align;
            type.fields.push_back (declared.fields[i]);
            type.items.push_back (field);
            type.c_fields.push_back (c);
            type.offsets.push_back (offset);
            offset += size;
            align = std::max (align, field_align);
        }
        type.length = (offset + align - 1) / align * align;
        type.align  = align;
        return type;
    }

    // How many bytes a struct's field takes, and the boundary it starts on
    std::pair<std::size_t, std::size_t> c_layout (TypeRef type, CType c, const SourceLocation& where) {
        if (c != CType::same)
            return { c_size (c), c_size (c) };
        // Only a pointer can be optional, with NULL for nil
        const bool pointer = base (type)->kind == Type::string || base (type)->kind == Type::opaque;
        switch (type->kind == Type::optional && ! pointer ? Type::optional : base (type)->kind) {
            case Type::integer:
            case Type::real:
            case Type::string:
            case Type::opaque:
                return { 8, 8 };
            case Type::boolean:
                return { 1, 1 };
            case Type::c_struct:
                return { type->bytes(), type->align };
            case Type::fixed:
                return { type->bytes(), c_size (type->storage) };
            default:
                break;
        }
        fail (where, std::string ("a struct's field can only be an int, a double, a bool, a string, a type declared in an extern block, a pointer to a struct, another struct, a fixed-size array, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer, not ") + a (type));
    }

    void declare_opaque (const Extern::Type& declared) {
        if (c_only (shown (declared.name)))
            fail (declared.where, "'" + shown (declared.name) + "' is one of C's types already, so it can't be declared again");
        const TypeRef type = _types.opaque (declared.name);
        if (const TypeRef existing = find_name (declared.name); existing != nullptr && existing != type)
            fail (declared.where, "the type '" + shown (declared.name) + "' is already " + TypeTable::describe (existing) + ", so it can't be declared again as a type from C");
        added.names[declared.name] = type;
    }

    void declare_extern (const ExternFunction& function) {
        auto signature     = c_signature (function.param_types, function.result.get(), function.where, "'" + shown (function.name) + "'", true);
        function.c_params  = std::move (signature.c_params);
        function.callbacks = std::move (signature.callbacks);
        function.c_result  = signature.c_result;
        const TypeRef type = _types.function (std::move (signature.params), signature.result);
        if (const TypeRef existing = find_global (function.name)) {
            const ExternFunction* declared = find_extern (function.name);
            if (declared == nullptr)
                fail (function.where, "'" + shown (function.name) + "' is already a variable, so it can't be declared as a C function");
            if (declared->symbol != function.symbol || declared->library != function.library)
                fail (function.where, "'" + shown (function.name) + "' is already declared as a different C function, " + c_name (*declared));
            if (existing != type)
                fail (function.where, "'" + shown (function.name) + "' is already a C function " + TypeTable::describe (existing) + ", so it can't be declared again as " + TypeTable::describe (type));
        }
        added.variables[function.name] = type;
        added.externs[function.name]   = &function;
        function.type                  = type;
    }

    // A C function's symbol, and its library if it has one, as an error shows them
    static std::string c_name (const ExternFunction& function) {
        return "'" + function.symbol + "'" + (function.library.empty() ? std::string() : " in \"" + function.library + "\"");
    }

    const ExternFunction* find_extern (const std::string& name) const {
        if (const auto it = added.externs.find (name); it != added.externs.end())
            return it->second;
        if (const auto it = _globals.externs.find (name); it != _globals.externs.end())
            return it->second;
        return nullptr;
    }

    // A call to a C function: its arguments are checked as for any function
    TypeRef call_extern (const ExternFunction& function, const Call& node, const Expr& expr) {
        c_arguments (function.type->items, "'" + shown (function.name) + "'", node, expr);
        node.external = &function;
        // Not counted as a call for narrowing: C code can't change Lui's variables
        return function.type->result;
    }

    // The arguments of a call to a C function, which take `params`
    void c_arguments (const std::vector<TypeRef>& params, const std::string& name, const Call& node, const Expr& expr) {
        if (node.args.size() != params.size())
            fail (expr.where, name + " takes " + std::to_string (params.size()) + (params.size() == 1 ? " argument" : " arguments") + ", not " + std::to_string (node.args.size()));
        node.to_double.assign (params.size(), false);
        for (std::size_t i = 0; i < params.size(); ++i) {
            const TypeRef type = argument (*node.args[i], params[i]);
            if (! c_assignable (type, params[i]))
                fail (node.args[i]->where, "argument " + std::to_string (i + 1) + " of " + name + " must be " + a (params[i]) + ", not " + a (type) + hint (type, params[i]));
            node.to_double[i] = to_double (type, params[i]);
        }
    }

    // A call through a C function's address: checked as a call to a
    // declared C function is
    TypeRef call_c_function (TypeRef callee, const std::string& name, const Call& node, const Expr& expr) {
        c_arguments (callee->items, name, node, expr);
        node.c_function = callee;
        return callee->result;
    }

    // A class's starting values. They're worked out each time an object is
    // made, which is later and wherever that is, so they're checked as a
    // function's body is: nothing known about globals here holds in them.
    void operator() (const InterfaceDecl&, const Stmt&) {}

    void operator() (const ClassDecl& node, const Stmt&) {
        const bool has_init = std::ranges::any_of (node.methods, [] (const ClassDecl::Method& method) { return method.name == "init"; });
        for (const auto& field : node.fields) {
            if (field.value == nullptr && ! has_init)
                fail (field.where, "the field '" + field.name + "' has no starting value, so " + shown (node.name) + " needs an init that sets it first, as in self." + field.name + " = " + field.name);
        }
        const TypeRef type = find_name (node.name);
        node.type          = type;
        _functions.push_back ({ _types.none(), "the starting value" });
        const std::size_t calls = _calls;
        const std::size_t first = type->items.size() - node.fields.size(); // after the fields it inherits
        for (std::size_t i = 0; i < node.fields.size(); ++i) {
            const auto& field    = node.fields[i];
            const TypeRef wanted = type->items[first + i];
            if (field.value == nullptr)
                continue;
            const TypeRef given = value (*field.value, wanted);
            if (! assignable (given, wanted))
                fail (field.value->where, "the field '" + field.name + "' is " + a (wanted) + ", so it can't hold " + a (given) + hint (given, wanted));
            field.to_double = to_double (given, wanted);
        }
        _calls = calls;
        _functions.pop_back();

        for (const auto& method : node.methods) {
            _naming           = method.name;
            _first_super_init = method.name == "init" ? super_init_first (node, method) : nullptr;
            if (method.name == "init")
                sets_fields_first (node, method);
            check (*method.function);
            _first_super_init = nullptr;
        }
    }

    // A field without a starting value is set at the top of its class's own
    // init, after super.init (...) if there is one, by `self.name = value`
    // with a value that doesn't use self. Until each is set, the object
    // isn't complete, so the first statement of any other kind ends them,
    // and from there on the object is complete, as it is everywhere else.
    void sets_fields_first (const ClassDecl& node, const ClassDecl::Method& init) const {
        std::vector<std::string_view> unset;
        for (const auto& field : node.fields) {
            if (field.value == nullptr)
                unset.push_back (field.name);
        }
        if (unset.empty())
            return;
        const Block& body = std::get<Function> (init.function->node).body;
        std::size_t i     = _first_super_init != nullptr ? 1 : 0;
        for (; i < body.size() && ! unset.empty(); ++i) {
            const auto* set = std::get_if<IndexAssign> (&body[i]->node);
            if (set == nullptr)
                break;
            const auto* object = std::get_if<lui::Variable> (&set->object->node);
            const auto* key    = std::get_if<Literal> (&set->key->node);
            if (object == nullptr || object->name != "self" || key == nullptr || ! key->value.is_string() || uses_self (*set->value))
                break;
            std::erase (unset, key->value.as_string()->view());
        }
        if (! unset.empty()) {
            const std::string name (unset.front());
            fail (i < body.size() ? body[i]->where : init.where,
                  shown (node.name) + "'s init has to set the field '" + name + "' before it uses self any other way, since it has no starting value: start init with self." + name + " = ...");
        }
    }

    // The call of super.init (...) that starts a class's init. It has to
    // when the class it extends makes its objects with an init, so that
    // class's fields are set up before this init uses them.
    const Call* super_init_first (const ClassDecl& node, const ClassDecl::Method& init) const {
        const auto& body  = std::get<Function> (init.function->node).body;
        const Call* first = nullptr;
        if (! body.empty()) {
            if (const auto* stmt = std::get_if<ExprStmt> (&body.front()->node)) {
                const auto* call = std::get_if<Call> (&stmt->expr->node);
                if (call != nullptr && call->super_call && std::get<Literal> (std::get<Index> (call->callee->node).key->node).value.as_string()->view() == "init")
                    first = call;
            }
        }
        if (first == nullptr && node.base != nullptr) {
            const Globals::Class& base = *find_class (node.base->name);
            if (find_init (base))
                fail (init.where, shown (node.name) + "'s init has to call super.init (...) first, so " + shown (base.node->name) + "'s fields are set up before it uses them");
        }
        return first;
    }

    void operator() (const TypeDecl&, const Stmt& stmt) {
        if (! _scopes.empty())
            fail (stmt.where, "a type can only be declared at the top level of a program");
        // declared before the program is checked
    }

    // Expressions

    // `expected` is the type the value is going to be stored as, if that's
    // known. A table constructor uses it, since `{}` has no type of its own,
    // and `{ 1, 2 }` stored as a [double] makes doubles. So does a
    // conditional, whose branches only have to fit it.
    TypeRef check (const Expr& expr, TypeRef expected = nullptr) {
        if (const auto* table = std::get_if<TableConstructor> (&expr.node))
            expr.type = table_constructor (*table, expr, expected != nullptr ? base (expected) : nullptr);
        else if (const auto* node = std::get_if<Conditional> (&expr.node))
            expr.type = conditional (*node, expr, expected);
        else
            expr.type = std::visit ([&] (const auto& node) { return (*this) (node, expr); }, expr.node);
        return expr.type;
    }

    // An expression that has to give a value: anything but a call to a
    // function that returns none
    TypeRef value (const Expr& expr, TypeRef expected = nullptr) {
        const TypeRef type = place (expr, expected);
        if (type->kind == Type::fixed)
            fail (expr.where, "this " + TypeTable::describe (type) + " is a fixed-size array, stored in its variable, so it can only be indexed, given to len, or passed to a function");
        if (type->kind == Type::c_struct)
            fail (expr.where, "this " + TypeTable::describe (type) + " is a struct, stored in its variable, so only its fields can be used, or it can be passed to a function");
        return type;
    }

    // Like value(), but it can also be a fixed-size array: the array of an
    // index, the argument of len, or an argument to a function, which all
    // use it where it's stored
    TypeRef place (const Expr& expr, TypeRef expected = nullptr) {
        const TypeRef type = check (expr, expected);
        if (type->kind == Type::none)
            fail (expr.where, "this call doesn't give a value");
        return type;
    }

    // An argument for a parameter: a fixed-size array is passed where it's
    // stored
    TypeRef argument (const Expr& expr, TypeRef param) {
        const bool where_stored = param->in_place() || (param->kind == Type::array && param->storage != CType::same) || base (param)->c_struct_type() != nullptr;
        return where_stored ? place (expr, param) : value (expr, param);
    }

    // The type of a fixed-size array, or of something holding one, which is
    // only ever a variable's or a parameter's
    void not_fixed (TypeRef type, const SourceLocation& where) {
        if (type->in_place())
            fail (where, TypeTable::describe (type) + " is " + in_place_kind (type) + ", stored in its variable, so it can only be a variable's or a parameter's type, not part of another type");
    }

    static std::string in_place_kind (TypeRef type) {
        return type->kind == Type::fixed ? "a fixed-size array" : "a struct";
    }

    void condition (const Expr& expr) {
        const TypeRef type = value (expr);
        if (type->kind == Type::boolean)
            return;
        std::string message = "a condition must be a bool, not " + a (type);
        if (type->kind == Type::optional)
            message += ": compare it with nil, as in x != nil";
        fail (expr.where, message);
    }

    TypeRef operator() (const Literal& node, const Expr&) {
        const Value& v = node.value;
        if (v.is_int())
            return _types.integer();
        if (v.is_double())
            return _types.real();
        if (v.is_bool())
            return _types.boolean();
        if (v.is_string())
            return _types.string();
        return _types.nil();
    }

    TypeRef operator() (const lui::Variable& node, const Expr& expr) {
        if (const Variable* var = find_local (node.name)) {
            if (var->type->in_place() && (node.binding.kind == Binding::capture || node.binding.kind == Binding::capture_cell))
                fail (expr.where, "'" + shown (node.name) + "' is " + in_place_kind (var->type) + ", which is gone when its function returns, so a function inside it can't use it: pass it as an argument");
            const TypeRef narrowed = known (var->narrowed, var->in_cell);
            return narrowed != nullptr ? narrowed : var->type;
        }
        if (const TypeRef type = find_global (node.name)) {
            if (type->kind == Type::builtin && _globals.functions.contains (node.name))
                fail (expr.where, "'" + shown (node.name) + "' is a built-in module's function, so it can only be called, as in " + shown (node.name) + " (x)");
            if (find_extern (node.name) != nullptr)
                fail (expr.where, "'" + shown (node.name) + "' is a C function, so it can only be called, as in " + shown (node.name) + " (x)");
            if (type->kind == Type::builtin && type->name == "gc")
                fail (expr.where, "'gc' can only be called, as in gc (value, free)");
            if (type->kind == Type::builtin)
                fail (expr.where, "'" + shown (node.name) + "' is a built-in function, so it can only be called");
            if (const auto it = _globals.constants.find (node.name); it != _globals.constants.end())
                node.constant = it->second;
            const auto it          = _narrowed_globals.find (node.name);
            const TypeRef narrowed = it != _narrowed_globals.end() ? known (it->second, true) : nullptr;
            return narrowed != nullptr ? narrowed : type;
        }
        if (find_class (node.name) != nullptr)
            fail (expr.where, "'" + shown (node.name) + "' is a class: call it to make an object, as in " + shown (node.name) + "()");
        fail (expr.where, "undefined variable '" + shown (node.name) + "'");
    }

    TypeRef operator() (const Unary& node, const Expr& expr) {
        const TypeRef type = value (*node.operand);
        switch (node.op) {
            case Token::kw_not:
                if (type->kind != Type::boolean)
                    fail (expr.where, "'not' needs a bool, not " + a (type));
                return type;
            case Token::bit_not:
                if (type->kind != Type::integer)
                    fail (expr.where, "'~' needs an int, not " + a (type));
                return type;
            default:
                if (! type->is_number())
                    fail (expr.where, "'-' needs a number, not " + a (type));
                return type;
        }
    }

    TypeRef operator() (const Binary& node, const Expr& expr) {
        const TypeRef l = value (*node.lhs);
        const TypeRef r = value (*node.rhs);
        return binary (node.op, l, r, expr.where);
    }

    // What `l op r` gives
    TypeRef binary (Token::Type op, TypeRef l, TypeRef r, const SourceLocation& where) {
        const auto which = "'" + op_text (op) + "'";

        switch (op) {
            case Token::add:
            case Token::subtract:
            case Token::multiply:
            case Token::modulo:
                if (! l->is_number() || ! r->is_number())
                    fail (where, which + " needs two numbers, not " + a (l) + " and " + a (r));
                return l->kind == Type::integer && r->kind == Type::integer ? _types.integer() : _types.real();

            case Token::divide:
                if (! l->is_number() || ! r->is_number())
                    fail (where, which + " needs two numbers, not " + a (l) + " and " + a (r));
                return _types.real();

            case Token::bit_and:
            case Token::bit_or:
            case Token::bit_xor:
            case Token::shift_left:
            case Token::shift_right:
                if (l->kind != Type::integer || r->kind != Type::integer)
                    fail (where, which + " needs two ints, not " + a (l) + " and " + a (r));
                return _types.integer();

            case Token::concat:
                for (const TypeRef side : { l, r }) {
                    if (side->kind != Type::string && ! side->is_number())
                        fail (where, which + " joins strings and numbers, not " + a (side));
                }
                return _types.string();

            case Token::less:
            case Token::less_equal:
            case Token::greater:
            case Token::greater_equal:
                if (! (l->is_number() && r->is_number()) && ! (l->kind == Type::string && r->kind == Type::string))
                    fail (where, which + " compares two numbers or two strings, not " + a (l) + " and " + a (r));
                return _types.boolean();

            default: // == and !=
                if (! comparable (l, r)) {
                    if (l->kind == Type::nil || r->kind == Type::nil)
                        fail (where, (l->kind == Type::nil ? a (r) : a (l)) + " is never nil");
                    fail (where, which + " compares values of the same type, not " + a (l) + " and " + a (r));
                }
                return _types.boolean();
        }
    }

    // `a and b` and `a or b`. The right side knows what the left side being
    // true (for and) or false (for or) says about its variables.
    TypeRef operator() (const Logical& node, const Expr& expr) {
        const auto which = "'" + op_text (node.op) + "'";
        const TypeRef l  = value (*node.lhs);
        TypeRef r;
        {
            const Narrowing right { *this, non_nil (*node.lhs, node.op == Token::kw_and) };
            r = value (*node.rhs);
        }
        if (l->kind != Type::boolean || r->kind != Type::boolean)
            fail (expr.where, which + " needs two bools, not " + a (l) + " and " + a (r));
        return _types.boolean();
    }

    TypeRef operator() (const Conditional& node, const Expr& expr) { return conditional (node, expr, nullptr); }

    // `if c then a else b`. Each branch knows what the condition being true,
    // or false, says about its variables. The branches give the same type,
    // or both fit the type the value is stored as: `if c then 0 else 0.5`
    // stored as a double, or `if c then name else nil` as a string?.
    TypeRef conditional (const Conditional& node, const Expr& expr, TypeRef expected) {
        condition (*node.condition);
        TypeRef then;
        {
            const Narrowing narrowed { *this, non_nil (*node.condition, true) };
            then = value (*node.then, expected);
        }
        TypeRef otherwise;
        {
            const Narrowing narrowed { *this, non_nil (*node.condition, false) };
            otherwise = value (*node.otherwise, expected);
        }
        node.then_to_double      = false;
        node.otherwise_to_double = false;
        if (then == otherwise)
            return then;
        if (expected != nullptr && assignable (then, expected) && assignable (otherwise, expected)) {
            node.then_to_double      = to_double (then, expected);
            node.otherwise_to_double = to_double (otherwise, expected);
            return expected;
        }
        fail (expr.where, "both branches have to give the same type, not " + a (then) + " and " + a (otherwise));
    }

    TypeRef operator() (const Function& node, const Expr&) {
        const TypeRef type = function_type (node);
        const auto name    = _naming.empty() ? std::string ("this function") : "'" + shown (std::exchange (_naming, {})) + "'";

        node.double_params.clear();
        for (std::size_t i = 0; i < type->items.size(); ++i) {
            if (base (type->items[i])->kind == Type::real)
                node.double_params.push_back (static_cast<uint32_t> (i));
        }

        // The parameters are the function's first scope, and its body shares it
        _scopes.emplace_back();
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const bool in_cell = std::ranges::find (node.cell_params, static_cast<uint32_t> (i)) != node.cell_params.end();
            _scopes.back().push_back (std::make_unique<Variable> (Variable { node.args[i], type->items[i], in_cell }));
        }
        _functions.push_back ({ type->result, name });
        const auto loops = std::exchange (_loops, {});
        const auto fixed = std::exchange (_fixed_bytes, 0);
        // Making a function doesn't run it: calls in its body happen later
        const std::size_t calls = _calls;
        block_statements (node.body);
        node.fixed_bytes = std::exchange (_fixed_bytes, fixed);
        _calls           = calls;
        _loops           = loops;
        _functions.pop_back();
        _scopes.pop_back();

        if (type->result->kind != Type::none && ! always_leaves (node.body, false))
            fail (node.result->where, name + " returns " + a (type->result) + ", but can reach its end without a return");
        return type;
    }

    TypeRef operator() (const Call& node, const Expr& expr) {
        const auto* named = std::get_if<lui::Variable> (&node.callee->node);
        // Built-in and C functions aren't values, so their names are only looked up
        if (named != nullptr && find_local (named->name) == nullptr) {
            if (const TypeRef type = find_global (named->name); type != nullptr && type->kind == Type::builtin) {
                node.callee->type = type;
                return builtin (type->name, node, expr);
            }
            if (const ExternFunction* function = find_extern (named->name)) {
                node.callee->type = function->type;
                return call_extern (*function, node, expr);
            }
            if (const Globals::Class* declared = find_class (named->name))
                return construct (*declared, node, expr);
        }
        if (const auto* index = std::get_if<Index> (&node.callee->node)) {
            const TypeRef object = place (*index->object);
            const auto* key      = std::get_if<Literal> (&index->key->node);
            if (object->kind == Type::object && key != nullptr && key->value.is_string()) {
                const Globals::Class& declared = *find_class (object->name);
                const std::string_view name    = key->value.as_string()->view();
                if (node.super_call)
                    return call_super (declared, name, node, expr);
                if (name == "init" && find_init (declared))
                    fail (expr.where, "init only runs when an object is made, by calling " + shown (declared.node->name) + " (...)");
                if (const auto slot = find_slot (declared, name))
                    return call_method (declared.table[*slot], static_cast<int32_t> (*slot), node, expr, declared.node);
            }
            if (object->kind == Type::interface_ && key != nullptr && key->value.is_string()) {
                const auto it = std::ranges::find (object->methods, key->value.as_string()->view());
                if (it == object->methods.end())
                    fail (index->key->where, TypeTable::describe (object) + " has no method '" + std::string (key->value.as_string()->view()) + "'");
                return call_interface (object, static_cast<std::size_t> (it - object->methods.begin()), node, expr);
            }
        }
        const TypeRef callee = value (*node.callee);
        const auto name      = named != nullptr ? "'" + shown (named->name) + "'" : std::string ("this function");

        if (callee->c_function())
            return call_c_function (callee, name, node, expr);
        if (callee->kind != Type::function)
            fail (expr.where, a (callee) + " can't be called");

        arguments ({ callee->items.data(), callee->items.size() }, name, node, expr);
        ++_calls; // after its arguments, which are evaluated before it runs
        return callee->result;
    }

    // Checks a call's arguments against the parameters it's given
    void arguments (std::span<const TypeRef> params, const std::string& name, const Call& node, const Expr& expr) {
        if (node.args.size() != params.size()) {
            fail (expr.where, name + " takes " + std::to_string (params.size()) + (params.size() == 1 ? " argument" : " arguments") + ", not " + std::to_string (node.args.size()));
        }
        for (std::size_t i = 0; i < params.size(); ++i) {
            const TypeRef type = argument (*node.args[i], params[i]);
            if (! assignable (type, params[i])) {
                fail (node.args[i]->where, "argument " + std::to_string (i + 1) + " of " + name + " must be " + a (params[i]) + ", not " + a (type) + hint (type, params[i]));
            }
        }
    }

    // `Name (...)`: makes an object of the class, giving each field its
    // starting value, then calls init with the arguments, if the class has
    // one. A class without init is made with no arguments.
    TypeRef construct (const Globals::Class& declared, const Call& node, const Expr& expr) {
        const TypeRef type = find_name (declared.node->name);
        node.callee->type  = type;
        node.constructs    = declared.node;
        node.method        = nullptr;
        if (const auto init = find_init (declared)) {
            arguments ({ init->type->items.data() + 1, init->type->items.size() - 1 }, "'" + shown (declared.node->name) + "'", node, expr);
            node.method = &std::get<Function> (init->owner->methods[init->method].function->node);
        } else if (! node.args.empty()) {
            fail (expr.where, "'" + shown (declared.node->name) + "' has no init, so it's made with no arguments, as in " + shown (declared.node->name) + "()");
        }
        ++_calls; // its starting values and init run
        return type;
    }

    // `object.name (...)`: calls the method with the object as self: the
    // one in the method table of the object's class, at `slot`, which can
    // be an override of the method the checker sees, or exactly that
    // method for -1. `object_class` is the class the checker sees the
    // object as, for a call with a slot
    TypeRef call_method (const Globals::Class::Slot& method, int32_t slot, const Call& node, const Expr& expr, const ClassDecl* object_class = nullptr) {
        const TypeRef type = method.type;
        node.callee->type  = type;
        arguments ({ type->items.data() + 1, type->items.size() - 1 }, "'" + method.owner->methods[method.method].name + "'", node, expr);
        node.method       = &std::get<Function> (method.owner->methods[method.method].function->node);
        node.slot         = slot;
        node.object_class = object_class;
        ++_calls;
        return type->result;
    }

    // `super.name (...)`: the version of the method that the class extends
    // has, never an override. super.init (...) is only the first statement
    // of init, so the base's fields are set up before anything uses them.
    // `value.name (...)` on an interface's value: the method the object's
    // class has with that name, found while the program runs
    TypeRef call_interface (TypeRef interface, std::size_t method, const Call& node, const Expr& expr) {
        const TypeRef type = interface->method_types[method];
        node.callee->type  = type;
        arguments (type->items, "'" + interface->methods[method] + "'", node, expr);
        node.interface_method = static_cast<int32_t> (method);
        ++_calls;
        return type->result;
    }

    TypeRef call_super (const Globals::Class& declared, std::string_view name, const Call& node, const Expr& expr) {
        if (declared.node->base == nullptr)
            fail (expr.where, shown (declared.node->name) + " doesn't extend a class, so there's no super to call: the names after its ':' are interfaces");
        const Globals::Class& base = *find_class (declared.node->base->name);
        if (name == "init") {
            if (&node != _first_super_init)
                fail (expr.where, "super.init (...) is only the first statement of init");
            const auto init = find_init (base);
            if (! init)
                fail (expr.where, shown (base.node->name) + " has no init for super.init to call");
            return call_method (*init, -1, node, expr);
        }
        const auto slot = find_slot (base, name);
        if (! slot)
            fail (expr.where, shown (base.node->name) + " has no method '" + std::string (name) + "' for super to call");
        return call_method (base.table[*slot], -1, node, expr);
    }

    TypeRef operator() (const TableConstructor& node, const Expr& expr) { return table_constructor (node, expr, nullptr); }

    // `value as Class`: a Class?, which is nil when the object isn't a Class
    // or a subclass of one. Only a conversion that could go either way is
    // allowed: to a subclass of the object's class, never to the class
    // itself, a base or an unrelated class. An interface's value can be
    // converted to any class, since any class, or a subclass of it, can
    // have the interface's methods.
    TypeRef operator() (const Conversion& node, const Expr& expr) {
        const TypeRef given = value (*node.value);
        const TypeRef from  = given->kind == Type::optional ? given->items[0] : given;
        if (from->kind != Type::object && from->kind != Type::interface_)
            fail (expr.where, "'as' converts an object, or an interface's value, to a class, not " + a (given));
        const TypeRef to = resolve (*node.type);
        if (to->kind != Type::object)
            fail (node.type->where, "'as' converts to a class, not " + a (to));
        if (from->kind == Type::interface_) {
            node.to = find_class (to->name)->node;
            return _types.optional (to);
        }
        if (from == to)
            fail (expr.where, a (from) + " is always " + a (to) + ", so 'as' isn't needed");
        if (assignable (from, to))
            fail (expr.where, a (from) + " is always " + a (to) + ", so 'as' isn't needed: " + a (from) + " can be used wherever " + a (to) + " is expected");
        if (! assignable (to, from))
            fail (expr.where, a (from) + " is never " + a (to) + ", since " + shown (to->name) + " doesn't extend " + shown (from->name) + ", so 'as' would always give nil");
        node.to = find_class (to->name)->node;
        return _types.optional (to);
    }

    // Reading an array's element gives the element type, and reading a map
    // gives an optional, since the key may be missing
    TypeRef operator() (const Index& node, const Expr&) {
        return element (*node.object, *node.key, node.array, node.field, false);
    }

    // The type of `object[key]`, for reading or for storing into. Sets
    // `array` when the object is an array, and `field` to the field's
    // index for a struct.
    TypeRef element (const Expr& object, const Expr& key, bool& array, uint32_t& field, bool storing) {
        const TypeRef table = place (object);
        if (const TypeRef c_struct = table->c_struct_type()) {
            const auto* name = std::get_if<Literal> (&key.node);
            if (name == nullptr || ! name->value.is_string())
                fail (key.where, "a struct's fields are written by name, as in feature.data");
            check (key);
            const std::string wanted (name->value.as_string()->view());
            for (std::size_t i = 0; i < c_struct->fields.size(); ++i) {
                if (c_struct->fields[i] == wanted) {
                    field = static_cast<uint32_t> (i);
                    return c_struct->items[i];
                }
            }
            fail (key.where, "the struct " + TypeTable::describe (c_struct) + " has no field '" + wanted + "'");
        }
        switch (table->kind) {
            case Type::fixed: {
                const TypeRef index = value (key);
                if (index->kind != Type::integer)
                    fail (key.where, "an array's index must be an int, not " + a (index));
                return table->items[0];
            }
            case Type::array: {
                const TypeRef index = value (key);
                if (index->kind != Type::integer)
                    fail (key.where, "an array's index must be an int, not " + a (index));
                array = true;
                return table->items[0];
            }
            case Type::map: {
                const TypeRef type = value (key);
                if (! assignable (type, table->items[0]))
                    fail (key.where, "this map's keys are " + plural (table->items[0]) + ", not " + plural (type));
                return storing ? table->items[1] : _types.optional (table->items[1]);
            }
            case Type::object: {
                const auto* name = std::get_if<Literal> (&key.node);
                if (name == nullptr || ! name->value.is_string())
                    fail (key.where, "an object's fields are written by name, as in voice.freq");
                check (key);
                const std::string wanted (name->value.as_string()->view());
                for (std::size_t i = 0; i < table->fields.size(); ++i) {
                    if (table->fields[i] == wanted) {
                        field = static_cast<uint32_t> (i);
                        return table->items[i];
                    }
                }
                if (const Globals::Class& declared = *find_class (table->name); find_slot (declared, wanted) || (wanted == "init" && find_init (declared)))
                    fail (key.where, "'" + wanted + "' is a method of " + TypeTable::describe (table) + ": it can only be called, not used as a value");
                fail (key.where, TypeTable::describe (table) + " has no field or method '" + wanted + "'");
            }
            case Type::interface_: {
                const auto* name = std::get_if<Literal> (&key.node);
                if (name == nullptr || ! name->value.is_string())
                    fail (key.where, "an interface's methods are called by name, as in clock.now()");
                const std::string wanted (name->value.as_string()->view());
                if (std::ranges::find (table->methods, wanted) != table->methods.end())
                    fail (key.where, "'" + wanted + "' is a method of " + TypeTable::describe (table) + ": it can only be called, not used as a value");
                fail (key.where, TypeTable::describe (table) + " has no method '" + wanted + "': an interface has methods, and no fields");
            }
            case Type::record: {
                const auto* name = std::get_if<Literal> (&key.node);
                if (name == nullptr || ! name->value.is_string())
                    fail (key.where, "a record's fields are written by name, as in voice.freq");
                check (key);
                const std::string field (name->value.as_string()->view());
                for (std::size_t i = 0; i < table->fields.size(); ++i) {
                    if (table->fields[i] == field)
                        return table->items[i];
                }
                fail (key.where, TypeTable::describe (table) + " has no field '" + field + "'");
            }
            default:
                fail (object.where, a (table) + " can't be indexed" + (table->kind == Type::optional ? ": it might be nil, so check that it isn't first" : ""));
        }
    }

    // `{ ... }`: an array, a map or a record, depending on its entries.
    // `expected` is the type it's going to be stored as, if that's known.
    TypeRef table_constructor (const TableConstructor& node, const Expr& expr, TypeRef expected) {
        if (expected != nullptr && expected->kind != Type::array && expected->kind != Type::map && expected->kind != Type::record)
            expected = nullptr;

        if (expected != nullptr && expected->kind == Type::record && ! expected->name.empty() && (node.entries.empty() || node.entries[0].named))
            return named_record (node, expr, expected);

        if (node.entries.empty()) {
            if (expected == nullptr || expected->kind == Type::record)
                fail (expr.where, "the type of {} can't be worked out here: write it, as in var notes: [int] = {}");
            node.array = expected->kind == Type::array;
            if (node.array)
                node.storage = expected->storage;
            return expected;
        }

        const auto kind_of = [] (const TableConstructor::Entry& entry) {
            return ! entry.key ? Type::array : entry.named ? Type::record
                                                           : Type::map;
        };
        const Type::Kind kind = kind_of (node.entries[0]);
        for (const auto& entry : node.entries) {
            if (kind_of (entry) != kind)
                fail ((entry.key ? entry.key : entry.value)->where,
                      "a table's entries must all be one kind: values on their own make an array, [key] = value a map, and name = value a record");
        }
        if (expected != nullptr && expected->kind != kind)
            expected = nullptr; // the constructor's own type is then reported where it's stored

        switch (kind) {
            case Type::array: {
                node.array            = true;
                const TypeRef element = expected != nullptr ? expected->items[0] : nullptr;
                const TypeRef type    = entries_type (node, element, "an array's elements", [] (const auto& entry) -> const Expr& { return *entry.value; });
                for (const auto& entry : node.entries)
                    entry.to_double = to_double (entry.value->type, type);
                // Stored as C stores it when its type says so: [float], or
                // an array of pointers, whose type its elements decide
                const TypeRef array = expected != nullptr && expected->storage != CType::same ? expected : _types.array (type);
                node.storage        = array->storage;
                return array;
            }
            case Type::map: {
                const TypeRef key   = entries_type (node, expected != nullptr ? expected->items[0] : nullptr, "a map's keys", [] (const auto& entry) -> const Expr& { return *entry.key; });
                const TypeRef value = entries_type (node, expected != nullptr ? expected->items[1] : nullptr, "a map's values", [] (const auto& entry) -> const Expr& { return *entry.value; });
                if (key->kind != Type::integer && key->kind != Type::string && key->kind != Type::boolean)
                    fail (node.entries[0].key->where, "a map's keys must be ints, strings or bools, not " + plural (key));
                for (const auto& entry : node.entries)
                    entry.to_double = to_double (entry.value->type, value);
                return _types.map (key, value);
            }
            default: { // a record
                std::vector<std::pair<std::string, TypeRef>> fields;
                for (const auto& entry : node.entries) {
                    const std::string name (std::get<Literal> (entry.key->node).value.as_string()->view());
                    check (*entry.key);
                    for (const auto& [other, type] : fields) {
                        if (other == name)
                            fail (entry.key->where, "the field '" + name + "' is written twice");
                    }
                    // The field's type, if the record is going to be stored as one
                    TypeRef declared = nullptr;
                    if (expected != nullptr) {
                        for (std::size_t i = 0; i < expected->fields.size(); ++i) {
                            if (expected->fields[i] == name)
                                declared = expected->items[i];
                        }
                    }
                    TypeRef type = value (*entry.value, declared);
                    if (type->kind == Type::nil && declared == nullptr)
                        fail (entry.value->where, "the type of the field '" + name + "' can't be worked out from nil");
                    if (declared != nullptr && assignable (type, declared)) {
                        entry.to_double = to_double (type, declared);
                        type            = declared;
                    }
                    fields.emplace_back (name, type);
                }
                return _types.record (std::move (fields));
            }
        }
    }

    // `{ ... }` stored where a record type that names itself is expected:
    // it's made as one, so it has to give each of its fields
    TypeRef named_record (const TableConstructor& node, const Expr& expr, TypeRef record) {
        std::vector<bool> given (record->fields.size(), false);
        for (const auto& entry : node.entries) {
            if (! entry.named)
                fail ((entry.key ? entry.key : entry.value)->where, "a table's entries must all be one kind: values on their own make an array, [key] = value a map, and name = value a record");
            const std::string name (std::get<Literal> (entry.key->node).value.as_string()->view());
            check (*entry.key);
            const auto field = std::ranges::find (record->fields, name);
            if (field == record->fields.end())
                fail (entry.key->where, TypeTable::describe (record) + " has no field '" + name + "'");
            const std::size_t i = static_cast<std::size_t> (field - record->fields.begin());
            if (given[i])
                fail (entry.key->where, "the field '" + name + "' is written twice");
            given[i]               = true;
            const TypeRef declared = record->items[i];
            const TypeRef type     = value (*entry.value, declared);
            if (! assignable (type, declared))
                fail (entry.value->where, "the field '" + name + "' is " + a (declared) + ", so it can't hold " + a (type) + hint (type, declared));
            entry.to_double = to_double (type, declared);
        }
        for (std::size_t i = 0; i < given.size(); ++i) {
            if (! given[i])
                fail (expr.where, a (record) + " has the field '" + record->fields[i] + "', so this record has to give it too");
        }
        return record;
    }

    // The one type that every entry's key or value, as `part` picks it, can
    // be stored as: `declared` if it's given, or else the type they share,
    // where ints with doubles make doubles and nil with values makes an
    // optional
    template <class Part>
    TypeRef entries_type (const TableConstructor& node, TypeRef declared, const std::string& what, Part part) {
        TypeRef type = declared;
        for (const auto& entry : node.entries) {
            const Expr& expr   = part (entry);
            const TypeRef have = value (expr, declared);
            if (declared != nullptr) {
                if (! assignable (have, declared))
                    fail (expr.where, what + " are " + plural (declared) + ", not " + plural (have) + hint (have, declared));
            } else if (type == nullptr || assignable (have, type)) {
                type = type == nullptr ? have : type;
            } else if (assignable (type, have)) {
                type = have;
            } else if (type->kind == Type::nil) {
                type = _types.optional (have);
            } else if (have->kind == Type::nil) {
                type = _types.optional (type);
            } else if (type->is_number() && have->is_number()) {
                type = _types.real();
            } else {
                fail (expr.where, what + " must all have one type, not " + plural (type) + " and " + plural (have));
            }
        }
        if (type->kind == Type::nil)
            fail (part (node.entries[0]).where, "the type of " + what + " can't be worked out from nil alone");
        return type;
    }

    // A type in a sentence about several values: "ints", "[int]s"
    static std::string plural (TypeRef type) {
        return TypeTable::describe (type) + "s";
    }

    // A built-in function that takes arguments no function type can describe
    TypeRef builtin (const std::string& name, const Call& node, const Expr& expr) {
        if (name == "print") {
            for (const auto& arg : node.args)
                value (*arg);
            return _types.none();
        }
        if (name == "gc")
            return gc (node, expr);
        if (name == "len") { // the length of a string, or of an array
            if (node.args.size() != 1)
                fail (expr.where, "'len' takes 1 argument, not " + std::to_string (node.args.size()));
            const TypeRef type = place (*node.args[0]);
            if (type->kind == Type::fixed)
                node.fixed_length = static_cast<int64_t> (type->length);
            else if (type->kind != Type::string && type->kind != Type::array)
                fail (node.args[0]->where, "'len' takes a string or an array, not " + a (type) + (type->kind == Type::optional ? ": it might be nil, so check that it isn't first" : ""));
            return _types.integer();
        }
        if (const auto params = string_function (name); ! params.empty()) {
            arguments (params, "'" + name + "'", node, expr);
            return name == "substr" || name == "char" ? _types.string() : _types.integer();
        }
        const auto it = _globals.functions.find (name);
        if (it == _globals.functions.end())
            fail (expr.where, "the built-in function '" + name + "' has no type");
        return module_builtin (name, it->second, node, expr);
    }

    // The parameters of a built-in string function, or none for another name
    std::vector<TypeRef> string_function (const std::string& name) const {
        const TypeRef s = _types.string(), i = _types.integer();
        if (name == "substr")
            return { s, i, i };
        if (name == "find")
            return { s, s, i };
        if (name == "byte" || name == "next_char" || name == "prev_char")
            return { s, i };
        if (name == "char")
            return { i };
        return {};
    }

    // gc (value, free) gives a pointer from C to the collector, which calls
    // the C function free with it once nothing refers to it. gc (value, nil)
    // takes it back. Either way it gives the value.
    TypeRef gc (const Call& node, const Expr& expr) {
        if (node.args.size() != 2)
            fail (expr.where, "'gc' takes 2 arguments, a pointer from C and the C function that frees it, not " + std::to_string (node.args.size()));
        const TypeRef type = value (*node.args[0]);
        if (base (type)->kind != Type::opaque)
            fail (node.args[0]->where, "'gc' frees pointers from C, of a type declared in an extern block, not " + a (type));

        const Expr& free = *node.args[1];
        if (const auto* literal = std::get_if<Literal> (&free.node); literal != nullptr && literal->value.is_nil()) {
            free.type = _types.nil();
        } else {
            const auto* named               = std::get_if<lui::Variable> (&free.node);
            const ExternFunction* finalizer = named != nullptr && find_local (named->name) == nullptr ? find_extern (named->name) : nullptr;
            if (finalizer == nullptr)
                fail (free.where, "the second argument of 'gc' is the C function that frees the value, or nil to take it back");
            if (! frees_pointers (*finalizer) || ! c_assignable (base (type), finalizer->type->items[0]))
                fail (free.where, "'" + shown (named->name) + "' can't free " + a (base (type)) + ": it has to take one, and only that");
            free.type      = finalizer->type;
            node.finalizer = finalizer;
        }
        node.gc = true;
        if (_program != nullptr)
            _program->calls_gc = true;
        return type;
    }

    // A call to a built-in module's function: picks the overload the
    // arguments fit, preferring one they fit exactly
    TypeRef module_builtin (const std::string& name, const std::vector<Globals::Overload>& overloads, const Call& node, const Expr& expr) {
        const Globals::Overload* chosen = nullptr;
        if (overloads.size() == 1) {
            // Only one: its parameters are the types the arguments are
            // expected to have, as for any function
            chosen             = &overloads.front();
            const auto& params = chosen->type->items;
            if (node.args.size() != params.size())
                fail (expr.where, "'" + shown (name) + "' takes " + std::to_string (params.size()) + (params.size() == 1 ? " argument" : " arguments") + ", not " + std::to_string (node.args.size()));
            for (std::size_t i = 0; i < params.size(); ++i) {
                const TypeRef type = value (*node.args[i], params[i]);
                if (! assignable (type, params[i]))
                    fail (node.args[i]->where, "argument " + std::to_string (i + 1) + " of '" + shown (name) + "' must be " + a (params[i]) + ", not " + a (type) + hint (type, params[i]));
            }
        } else {
            std::vector<TypeRef> args;
            for (const auto& arg : node.args)
                args.push_back (value (*arg));
            const auto fits = [&] (const Globals::Overload& overload, bool exactly) {
                const auto& params = overload.type->items;
                if (params.size() != args.size())
                    return false;
                for (std::size_t i = 0; i < args.size(); ++i) {
                    if (exactly ? args[i] != params[i] : ! assignable (args[i], params[i]))
                        return false;
                }
                return true;
            };
            for (const bool exactly : { true, false }) {
                for (const auto& overload : overloads) {
                    if (! fits (overload, exactly))
                        continue;
                    if (chosen != nullptr)
                        fail (expr.where, "'" + shown (name) + "' could be called as " + TypeTable::describe (chosen->type) + " or as " + TypeTable::describe (overload.type) + " with " + described (args) + ", so convert an argument to say which");
                    chosen = &overload;
                }
                if (chosen != nullptr)
                    break;
            }
            if (chosen == nullptr) {
                std::string forms;
                for (const auto& overload : overloads)
                    forms += "\n    " + TypeTable::describe (overload.type);
                fail (expr.where, "'" + shown (name) + "' can't be called with " + described (args) + ". It can be called as:" + forms);
            }
        }
        node.builtin      = chosen->function;
        node.builtin_type = chosen->type;
        node.to_double.assign (node.args.size(), false);
        for (std::size_t i = 0; i < node.args.size(); ++i)
            node.to_double[i] = to_double (node.args[i]->type, chosen->type->items[i]);
        return chosen->type->result;
    }

    // Argument types in a sentence: "(int, string)", or "no arguments"
    static std::string described (const std::vector<TypeRef>& args) {
        if (args.empty())
            return "no arguments";
        std::string text = "(";
        for (std::size_t i = 0; i < args.size(); ++i)
            text += (i > 0 ? ", " : "") + TypeTable::describe (args[i]);
        return text + ")";
    }

    // Variables

    Variable* find_local (const std::string& name) {
        for (auto scope = _scopes.rbegin(); scope != _scopes.rend(); ++scope) {
            for (auto var = scope->rbegin(); var != scope->rend(); ++var) {
                if ((*var)->name == name)
                    return var->get();
            }
        }
        return nullptr;
    }

    TypeRef find_global (const std::string& name) const {
        if (const auto it = added.variables.find (name); it != added.variables.end())
            return it->second;
        if (const auto it = _globals.variables.find (name); it != _globals.variables.end())
            return it->second;
        return nullptr;
    }

    void declare_local (const std::string& name, TypeRef type, const Binding& binding) {
        _scopes.back().push_back (std::make_unique<Variable> (Variable { name, type, binding.kind != Binding::local }));
    }

    // A global keeps its type: declaring it again has to give the same one
    void declare_global (const std::string& name, TypeRef type, const SourceLocation& where) {
        if (find_class (name) != nullptr)
            fail (where, "'" + shown (name) + "' is a class, so it can't be declared again as a variable");
        if (find_extern (name) != nullptr)
            fail (where, "'" + shown (name) + "' is a C function, so it can't be declared again");
        if (const TypeRef existing = find_global (name); existing != nullptr && existing != type)
            fail (where, "'" + shown (name) + "' is already " + a (existing) + ", so it can't be declared again as " + a (type));
        added.variables[name] = type;
    }

    // Narrowing: inside an `if x != nil` and the like, x's type is known to
    // be without its ?, as long as x can't change while that's assumed. Code
    // that assigns x doesn't narrow it. A global, or a local in a cell, is
    // narrowed only until the next call, since a function could change it.

    // An optional variable a condition can narrow
    struct Target {
        std::string name;
        TypeRef type;
        Narrowed* narrowed;
    };

    // What's known about a variable: its type without the ?, or nullptr.
    // For one a function can change, only until the next call.
    TypeRef known (const Narrowed& narrowed, bool changeable) const {
        if (changeable && (narrowed.calls != _calls || narrowed.function != _functions.size()))
            return nullptr;
        return narrowed.type;
    }

    // The optional variables that a condition being `when` shows aren't nil
    std::vector<Target> non_nil (const Expr& condition, bool when) {
        std::vector<Target> found;
        if (const auto* binary = std::get_if<Binary> (&condition.node)) {
            // `x != nil` shows it when it's true, and `x == nil` when it's false
            const bool shows = (binary->op == Token::not_equal && when) || (binary->op == Token::equal && ! when);
            if (! shows)
                return found;
            const auto is_nil = [] (const Expr& e) {
                const auto* literal = std::get_if<Literal> (&e.node);
                return literal != nullptr && literal->value.is_nil();
            };
            const Expr* side = is_nil (*binary->rhs) ? binary->lhs.get() : is_nil (*binary->lhs) ? binary->rhs.get()
                                                                                                 : nullptr;
            if (side == nullptr)
                return found;
            if (const auto* var = std::get_if<lui::Variable> (&side->node)) {
                if (Variable* local = find_local (var->name)) {
                    if (local->type->kind == Type::optional)
                        found.push_back ({ local->name, local->type, &local->narrowed });
                } else if (const TypeRef type = find_global (var->name); type != nullptr && type->kind == Type::optional) {
                    found.push_back ({ var->name, type, &_narrowed_globals[var->name] });
                }
            }
        } else if (const auto* logical = std::get_if<Logical> (&condition.node)) {
            // `a and b` true means both are; `a or b` false means both are
            if ((logical->op == Token::kw_and) == when) {
                found = non_nil (*logical->lhs, when);
                for (Target& target : non_nil (*logical->rhs, when))
                    found.push_back (std::move (target));
            }
        } else if (const auto* unary = std::get_if<Unary> (&condition.node); unary && unary->op == Token::kw_not) {
            found = non_nil (*unary->operand, ! when);
        }
        return found;
    }

    // Narrows variables for as long as it exists, and puts back what was
    // known before after. Given the code it narrows them in, it leaves out
    // any assigned there.
    struct Narrowing {
        Checker& checker;
        std::vector<std::pair<Narrowed*, Narrowed>> saved;

        explicit Narrowing (Checker& c) : checker (c) {}
        Narrowing (Checker& c, const std::vector<Target>& targets, const Block& code) : checker (c) {
            for (const Target& target : targets) {
                if (! assigns (code, target.name))
                    narrow (target);
            }
        }
        Narrowing (Checker& c, const std::vector<Target>& targets) : checker (c) {
            for (const Target& target : targets)
                narrow (target);
        }
        ~Narrowing() {
            for (auto it = saved.rbegin(); it != saved.rend(); ++it)
                *it->first = it->second;
        }
        Narrowing (const Narrowing&)            = delete;
        Narrowing& operator= (const Narrowing&) = delete;

        void narrow (const Target& target) {
            saved.emplace_back (target.narrowed, *target.narrowed);
            *target.narrowed = { base (target.type), checker._calls, checker._functions.size() };
        }
    };

    // Whether the branches after `branch`, and the `else`, assign to a name
    static bool assigns_after (const If& node, const If::Branch* branch, const std::string& name) {
        bool after = false;
        for (const auto& b : node.branches) {
            if (after && assigns (b.body, name))
                return true;
            after = after || &b == branch;
        }
        return assigns (node.otherwise, name);
    }

    // Types

    static bool comparable (TypeRef l, TypeRef r) {
        if (l->kind == Type::nil || r->kind == Type::nil) {
            const TypeRef other = l->kind == Type::nil ? r : l;
            return other->kind == Type::nil || other->kind == Type::optional;
        }
        const TypeRef x = base (l);
        const TypeRef y = base (r);
        // Objects of two classes, when one extends the other: a Shape can be the Circle it's compared with
        if (x->kind == Type::object && y->kind == Type::object)
            return assignable (x, y) || assignable (y, x);
        // An interface's value and an object that can be used as it, or two
        // interfaces with the same methods: they're the same when they hold
        // the same object
        if (x->kind == Type::interface_ || y->kind == Type::interface_)
            return assignable (x, y) || assignable (y, x);
        return (x->is_number() && y->is_number()) || x == y;
    }

    // A hint for storing a value where another type is expected: an
    // optional where its value is, or a record where a record type that
    // names itself is, which a record only is when it's made as one
    // Why an object can't be used as an interface: the first of the
    // interface's methods its class doesn't have, or has with another type
    static std::string missing_method (TypeRef object, TypeRef interface) {
        for (std::size_t i = 0; i < interface->methods.size(); ++i) {
            const std::string& name = interface->methods[i];
            const auto it           = std::ranges::find (object->methods, name);
            if (it == object->methods.end())
                return ": " + TypeTable::describe (object) + " has no method " + name + ", which " + TypeTable::describe (interface) + " has";
            const TypeRef has = object->method_types[static_cast<std::size_t> (it - object->methods.begin())];
            if (has != interface->method_types[i])
                return ": " + TypeTable::describe (object) + "'s method " + name + " is " + TypeTable::describe (has) + ", and " + TypeTable::describe (interface) + "'s is " + TypeTable::describe (interface->method_types[i]);
        }
        return {};
    }

    static std::string hint (TypeRef from, TypeRef to) {
        if (from->kind == Type::optional && assignable (from->items[0], to))
            return ": it might be nil, so check that it isn't first";
        const TypeRef record = base (to);
        if (from->kind == Type::record && record->kind == Type::object)
            return ": " + a (record) + " is made by calling " + TypeTable::describe (record) + " (...), not written as a record";
        if (record->kind == Type::interface_ && from->kind == Type::object)
            return missing_method (from, record);
        if (record->kind == Type::interface_ && from->kind == Type::record)
            return ": only an object of a class can be used as an interface";
        if (record->kind == Type::interface_ && from->kind == Type::interface_)
            return ": an interface can only be used as another with exactly the same methods";
        if (from->kind == Type::record && from->name.empty() && record->kind == Type::record && ! record->name.empty()) {
            const std::string name = TypeTable::describe (record);
            return ": a record is " + a (record) + " only if it's made where " + a (record) + " is expected, as in var x: " + name + " = { ... }";
        }
        return {};
    }

    TypeRef function_type (const Function& node) {
        std::vector<TypeRef> params;
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            if (! node.arg_types[i])
                fail (node_where (node), "parameter '" + node.args[i] + "' needs a type, as in " + node.args[i] + ": int");
            params.push_back (resolve (*node.arg_types[i]));
        }
        const TypeRef result = node.result ? part (*node.result) : _types.none();
        return _types.function (std::move (params), result);
    }

    // Where a function is written: its first parameter's type, or its result's
    static SourceLocation node_where (const Function& node) {
        for (const auto& type : node.arg_types) {
            if (type)
                return type->where;
        }
        return node.result ? node.result->where : SourceLocation {};
    }

    TypeRef basic_type (const std::string& name) const {
        if (name == "int")
            return _types.integer();
        if (name == "double")
            return _types.real();
        if (name == "bool")
            return _types.boolean();
        if (name == "string")
            return _types.string();
        return nullptr;
    }

    TypeRef find_name (const std::string& name) const {
        if (const auto it = added.names.find (name); it != added.names.end())
            return it->second;
        if (const auto it = _globals.names.find (name); it != _globals.names.end())
            return it->second;
        return nullptr;
    }

    // A written type that's part of another, which can't be a fixed-size array
    TypeRef part (const TypeExpr& written) {
        const TypeRef type = resolve (written);
        not_fixed (type, written.where);
        return type;
    }

    // The fields of a written record type, with their types
    std::vector<std::pair<std::string, TypeRef>> record_fields (const TypeExpr& written) {
        std::vector<std::pair<std::string, TypeRef>> fields;
        for (std::size_t i = 0; i < written.fields.size(); ++i) {
            for (const auto& [name, type] : fields) {
                if (name == written.fields[i])
                    fail (written.items[i].where, "the field '" + name + "' is written twice");
            }
            fields.emplace_back (written.fields[i], part (written.items[i]));
        }
        return fields;
    }

    // The type a written type means
    TypeRef resolve (const TypeExpr& written) {
        switch (written.kind) {
            case TypeExpr::named:
                if (const TypeRef type = basic_type (written.name))
                    return type;
                if (const TypeRef type = find_name (written.name))
                    return type;
                if (c_only (written.name))
                    fail (written.where, "'" + written.name + "' is one of C's types, so it's only written in an extern declaration");
                fail (written.where, "unknown type '" + shown (written.name) + "'");
            case TypeExpr::optional:
                return _types.optional (part (written.items[0]));
            case TypeExpr::pointer: {
                const TypeRef type = resolve (written.items[0]);
                if (type->kind != Type::c_struct)
                    fail (written.where, "only a struct has a pointer type, written with *, not " + a (type));
                return _types.pointer_to (type);
            }
            case TypeExpr::fixed: {
                const TypeExpr& element = written.items[0];
                if (element.kind == TypeExpr::named) {
                    if (const CType c = c_number (element.name); c != CType::same)
                        return _types.fixed (nullptr, c, written.length);
                }
                const TypeRef type = resolve (element);
                if (type->kind != Type::integer && type->kind != Type::real && type->kind != Type::c_struct && ! TypeTable::c_pointer (type))
                    fail (element.where, "a fixed-size array's elements are numbers, pointers or structs: ints, doubles, one of C's number types such as float, a type declared in an extern block, a pointer to a struct, or a struct, not " + plural (type));
                return _types.fixed (type, CType::same, written.length);
            }
            case TypeExpr::array: {
                if (written.items[0].kind == TypeExpr::named) {
                    if (const CType c = c_number (written.items[0].name); c != CType::same)
                        return _types.array (c);
                }
                // A growable array moves its elements when it grows, so a
                // struct, which is used where it's stored, can't be one
                const TypeRef element = resolve (written.items[0]);
                if (element->kind == Type::c_struct)
                    fail (written.items[0].where, "an array of structs has a fixed size, such as [" + TypeTable::describe (element) + ", 4], since a growing array moves its elements");
                not_fixed (element, written.items[0].where);
                return _types.array (element);
            }
            case TypeExpr::map: {
                const TypeRef key = part (written.items[0]);
                if (key->kind != Type::integer && key->kind != Type::string && key->kind != Type::boolean)
                    fail (written.items[0].where, "a map's keys must be ints, strings or bools, not " + TypeTable::describe (key));
                return _types.map (key, part (written.items[1]));
            }
            case TypeExpr::record:
                return _types.record (record_fields (written));
            case TypeExpr::function: {
                const std::size_t count = written.items.size() - (written.has_result ? 1 : 0);
                std::vector<TypeRef> params;
                for (std::size_t i = 0; i < count; ++i)
                    params.push_back (resolve (written.items[i]));
                const TypeRef result = written.has_result ? part (written.items.back()) : _types.none();
                return _types.function (std::move (params), result);
            }
            case TypeExpr::nothing:
                fail (written.where, "() means no value, and is only written as the result of a function type, as in (int) -> ()");
        }
        fail (written.where, "unknown kind of type");
    }
};

} // namespace

void check (const Program& program, TypeTable& types, Globals& globals) {
    Checker checker { types, globals };
    checker.program (program);
    for (auto& [name, type] : checker.added.variables)
        globals.variables[name] = type;
    for (auto& [name, type] : checker.added.names)
        globals.names[name] = type;
    for (auto& [name, function] : checker.added.externs)
        globals.externs[name] = function;
    for (auto& [name, declared] : checker.added.classes)
        globals.classes[name] = std::move (declared);
}

TypeRef check (const Expr& expr, TypeTable& types, const Globals& globals) {
    Checker checker { types, globals };
    return checker.expression (expr);
}

TypeRef resolve_type (const TypeExpr& written, TypeTable& types, const Globals& globals) {
    Checker checker { types, globals };
    return checker.type (written);
}

} // namespace checker

} // namespace lui
