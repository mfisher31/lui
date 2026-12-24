// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <concepts>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "closure.hpp"
#include "ctype.hpp"
#include "source.hpp"
#include "token.hpp"
#include "value.hpp"

namespace lui {

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;

struct Type; // a type as the type checker sees it: see types.hpp

// Declared up here because a Function expression holds a Block. Stmt is
// defined further down; unique_ptr and vector only need it complete by then.
struct Stmt;
using StmtPtr = std::unique_ptr<Stmt>;

// A sequence of statements with its own scope
using Block = std::vector<StmtPtr>;

struct BuiltinFunction;
struct ClassDecl;

struct TypeExpr;
using TypeExprPtr = std::unique_ptr<TypeExpr>;

// A type as it's written: `int`, `string?`, `[double]`, `[string: int]`,
// `{ freq: double }` or `(double, int) -> bool`. The type checker works out
// which type it means.
struct TypeExpr {
    enum Kind : uint8_t {
        named,    // a type's name: a built-in type such as `int`, or one declared with `type`
        optional, // T?: items[0] is T
        array,    // [T]: items[0] is T
        fixed,    // [T, N]: items[0] is T, and length is N
        pointer,  // S*: a pointer to the struct S, which is items[0]
        map,      // [K: V]: items[0] is K and items[1] is V
        record,   // { a: A, b: B }: one item per field, named in `fields`
        function, // (A, B) -> R: the parameters, then the result if has_result
        nothing   // (): no value, written as the result of a function that doesn't return one
    };

    Kind kind { named };
    std::string name;                // for named: the name
    std::vector<TypeExpr> items {};  // the types it's made of
    std::vector<std::string> fields; // for record: each item's field name
    bool has_result { false };       // for function: whether it returns a value
    std::size_t length { 0 };        // for fixed: how many elements
    SourceLocation where {};         // where it's written
};

// A literal value: a number (int or double, decided by its form), true, false or nil
struct Literal {
    Value value;
};

struct Unary {
    Token::Type op; // Token::subtract, Token::bit_not or Token::kw_not
    ExprPtr operand;
};

struct Binary {
    ExprPtr lhs;
    Token::Type op; // the operator's token, such as Token::add or Token::less_equal
    ExprPtr rhs;
};

// Where a variable lives, worked out by the resolver after parsing
struct Binding {
    enum Kind : uint8_t {
        global,      // a top-level variable: a slot in the interpreter's globals
        local,       // a slot in the frame of the function (or program) running
        local_cell,  // the same, but the slot holds the variable's Cell
        capture,     // a value the running closure captured
        capture_cell // the same, but it's the variable's Cell
    };
    static constexpr uint32_t unbound = UINT32_MAX; // a global's slot before the interpreter has found it

    Kind kind { global };

    // Its index: in the frame for a local, in the closure for a capture, and in
    // the interpreter's globals for a global. The resolver can't number globals,
    // since a later program can define more, so a global's slot is `unbound`
    // until the interpreter first runs the node and fills it in.
    uint32_t slot { unbound };
};

// Where a new closure gets one of its captures from
struct Capture {
    enum From : uint8_t {
        local,   // a slot in the frame of the code making the closure
        capture, // a capture of the closure making this one
        itself   // the new closure: a local function that calls itself
    };
    From from { local };
    uint32_t slot { 0 }; // for local and capture: its index there
};

// A binding is mutable so the interpreter can fill in a global's slot
struct Variable {
    std::string name;
    mutable Binding binding {};
    mutable const Value* constant { nullptr }; // a built-in module's constant, such as math.pi (set by the type checker)
};

// `and` / `or`. Separate from Binary because the right side is only evaluated
// when it's needed (short-circuit), so it can't be evaluated up front.
struct Logical {
    ExprPtr lhs;
    Token::Type op; // Token::kw_and or Token::kw_or
    ExprPtr rhs;
};

// `if c then a else b`: gives a when the condition is true and b when it's
// false, working out only that one. `elseif` is a Conditional in `otherwise`.
struct Conditional {
    ExprPtr condition;
    ExprPtr then;
    ExprPtr otherwise;
    // An int branch is converted to double (set by the type checker)
    mutable bool then_to_double { false };
    mutable bool otherwise_to_double { false };
};

// `function (a: A, b: B): R ... end`: makes a function value
struct Function {
    std::vector<std::string> args;      // the parameter names, in order
    std::vector<TypeExprPtr> arg_types; // each parameter's written type: null if it has none
    TypeExprPtr result;                 // the written result type: null if it returns no value
    Block body;

    // The rest is set by the resolver
    uint32_t frame_size { 0 };            // slots a call needs: parameters first, then locals
    std::vector<uint32_t> cell_params {}; // the parameters that live in a Cell
    std::vector<Capture> captures {};     // what it captures from the code around it
    Closure shared { nullptr, 0, true };  // the function's value when it captures nothing: fixed, never collected

    // Set by the type checker: the parameters declared double, whose int
    // arguments are converted to double when the function is called
    mutable std::vector<uint32_t> double_params {};
    // and the bytes its local fixed-size arrays take, together
    mutable std::size_t fixed_bytes { 0 };
};

// `{ a, b, name = c, [key] = d }`: makes a new table. Entries are stored
// left to right. A positional entry (no key) gets the next key from 0.
struct TableConstructor {
    struct Entry {
        ExprPtr key; // null for a positional entry
        ExprPtr value;
        bool named { false };             // written `name = value`, as opposed to `[key] = value`
        mutable bool to_double { false }; // an int value is converted to double (set by the type checker)
    };
    std::vector<Entry> entries;
    std::size_t positional { 0 };          // how many entries are positional
    mutable bool array { false };          // it makes an array, which keeps nil elements (set by the type checker)
    mutable CType storage { CType::same }; // and for an array of one of C's types, how it stores its elements
};

// `object[key]`, or `object.name`, which is `object["name"]`
struct Index {
    ExprPtr object;
    ExprPtr key;
    mutable bool array { false }; // the object is an array, so the key is checked against its length (set by the type checker)
    mutable uint32_t field { 0 }; // for a C struct or an object: which of its fields the key names (set by the type checker)
};

// A function written in C, declared in an `extern` block
struct ExternFunction {
    std::string name;    // what Lui code calls it (renamed by the resolver in a module)
    std::string symbol;  // the C function's name: the same as name unless it's given after `=`
    std::string library; // the library it's in, from `extern "library"`; empty for one already in the program
    std::vector<std::string> params;
    std::vector<TypeExpr> param_types;
    TypeExprPtr result;      // null if it returns no value
    bool exported { false }; // `export function`: other files can import it
    SourceLocation where {};

    mutable const Type* type { nullptr };   // its function type (set by the type checker)
    mutable std::vector<CType> c_params {}; // and how each parameter, and the result, is converted
    mutable CType c_result { CType::same };
    mutable std::vector<const Type*> callbacks {}; // for each parameter that's a Lui function C calls, how C calls it; else null
    mutable void* address { nullptr };             // where the function is (set when its file is loaded)
};

struct Call {
    ExprPtr callee;
    std::vector<ExprPtr> args;

    // A call to a built-in module's function (set by the type checker): the
    // overload it calls, its type, and which arguments are ints that it
    // takes as doubles
    mutable const BuiltinFunction* builtin { nullptr };
    mutable const Type* builtin_type { nullptr };
    mutable std::vector<bool> to_double {}; // also for a C function's arguments

    // A call to a C function (set by the type checker)
    mutable const ExternFunction* external { nullptr };

    // A call through a C function's address, whose type this is (set by
    // the type checker)
    mutable const Type* c_function { nullptr };

    // A call to the built-in gc (set by the type checker), and the C
    // function it gives the value to free it, or null for gc (value, nil)
    mutable bool gc { false };
    mutable const ExternFunction* finalizer { nullptr };

    // `len` of a fixed-size array, which is its length (set by the type checker)
    mutable int64_t fixed_length { 0 };

    // Calling a class's name, which makes an object of it (set by the type
    // checker): the class, and its init, which `method` is then, or null
    mutable const ClassDecl* constructs { nullptr };

    // A method's call, `object.name (...)`, whose callee is that Index (set
    // by the type checker): the method, which is given the object as self
    mutable const Function* method { nullptr };

    // `super.name (...)`: its callee is `self.name`, and it calls the base
    // class's version of the method, never an override's
    bool super_call { false };

    // For a method's call that can run a subclass's override: where the
    // method is in the method table of the object's class (set by the type
    // checker), or -1 for a call of exactly `method`; and the class the
    // checker sees the object as
    mutable int32_t slot { -1 };
    mutable const ClassDecl* object_class { nullptr };

    // For a call through an interface's value: which of the interface's
    // methods, in its methods sorted by name (set by the type checker), or -1
    mutable int32_t interface_method { -1 };

    // For a call through an interface's value in the interpreter: the class
    // of the last object it was called on, and that class's method, which
    // is called again for the next object of the same class
    mutable const ClassDecl* seen_class { nullptr };
    mutable const Function* seen_method { nullptr };
};

// `value as Class`: the object if it's of the class or a subclass of it,
// otherwise nil
struct Conversion {
    ExprPtr value;
    TypeExprPtr type;
    mutable const ClassDecl* to { nullptr }; // the class converted to (set by the type checker)
};

using ExprNode = std::variant<Literal, Unary, Binary, Logical, Conditional, Function, TableConstructor, Call, Index, Variable, Conversion>;

struct Expr {
    ExprNode node;
    uint32_t height { 1 };                // the most nodes on a path down from this one, itself included (set by the parser)
    SourceLocation where {};              // where it's written: an operator's position, or its first token's (set by the parser)
    mutable const Type* type { nullptr }; // the type of the value it gives (set by the type checker)
};

template <class Nd, typename... Args>
ExprPtr make_expr (Args&&... args) {
    return std::make_unique<Expr> (Expr {
        Nd { std::forward<Args> (args)... } });
}

// if c then ... elseif c then ... else ... end
struct If {
    struct Branch {
        ExprPtr condition;
        Block body;
    };
    std::vector<Branch> branches; // the `if` branch, then each `elseif`, in order
    Block otherwise;              // the `else` block; empty if there is none
};

struct For {};
// `return [expression]`: must be the last statement in its block
struct Return {
    ExprPtr value;                    // null for a bare `return`, which gives nil
    mutable bool to_double { false }; // an int value is converted to double (set by the type checker)
};

struct ExprStmt {
    ExprPtr expr;
};

struct VarAssign {
    std::string name;
    ExprPtr init;                        // null for a fixed-size array, which starts with every element zero
    bool is_function { false };          // `function name() ... end`: the name is visible inside the function
    TypeExprPtr type {};                 // `var name: T = ...`: the written type, null if it's inferred
    mutable Binding binding {};          // what the declaration creates (set by the resolver)
    mutable bool to_double { false };    // an int value is converted to double (set by the type checker)
    mutable const Type* var_type {};     // the variable's type (set by the type checker)
    mutable std::size_t fixed_offset {}; // for a local fixed-size array: where its bytes start in its function's (set by the type checker)
    bool exported { false };             // `export var` or `export function`: other files can import it
};

// `type Name = T`: gives a type a name. It has no effect while running.
struct TypeDecl {
    std::string name;
    TypeExpr type;
    bool exported { false }; // `export type`: other files can import it
};

// `import a.b`, `import a.b as c`, or `from a.b import x, y as z`. Only at
// the top level of a file, and it applies to the whole file. It has no
// effect while running: the module runs before the file that imports it.
struct Import {
    struct Name {
        std::string name;  // as the module exports it
        std::string alias; // what the importing file calls it
        SourceLocation where {};
    };
    std::string module;      // the module's dotted name, such as filters.biquad
    std::string alias;       // for `import`: the name its exports are used through, as in biquad.lowpass. Empty for `from`.
    std::vector<Name> names; // for `from`: the names brought in
};

// `extern ... end`, or `extern "library" ... end`: declares functions
// written in C, with their types but no bodies. Only at the top level of a
// file. It has no effect while running: each function is found when the
// file is loaded.
struct Extern {
    // `type Name`: an opaque type, a pointer C gives and takes that Lui
    // code never looks inside. Or `struct Name ... end`: a struct, whose
    // fields are laid out as C lays them out.
    struct Type {
        std::string name;        // renamed by the resolver in a module
        bool exported { false }; // `export type` or `export struct`: other files can import it
        SourceLocation where {};
        bool is_struct { false };
        std::vector<std::string> fields {}; // a struct's fields, in order
        std::vector<TypeExpr> field_types {};
    };
    std::vector<Type> types;
    std::vector<ExternFunction> functions;
};

struct Assign {
    std::string name;
    ExprPtr expr;
    mutable Binding binding {};
    mutable bool to_double { false }; // an int value is converted to double (set by the type checker)
};

// `object[key] = value`, or `object.name = value`
struct IndexAssign {
    ExprPtr object;
    ExprPtr key;
    ExprPtr value;
    mutable bool array { false };     // the object is an array (set by the type checker)
    mutable uint32_t field { 0 };     // for a C struct: which of its fields the key names (set by the type checker)
    mutable bool to_double { false }; // an int value is converted to double (set by the type checker)
};

// `object[key] op= value`. The object and the key are evaluated once. There's no
// node for updating a variable: `x += 1` is parsed as `x = x + 1`.
struct IndexUpdate {
    ExprPtr object;
    ExprPtr key;
    Token::Type op; // the operator applied, such as Token::add for `+=`
    ExprPtr value;
    mutable bool array { false };           // the object is an array (set by the type checker)
    mutable uint32_t field { 0 };           // for a C struct: which of its fields the key names (set by the type checker)
    mutable const Type* result { nullptr }; // the type the operator gives (set by the type checker)
};

struct While {
    ExprPtr condition;
    Block body;
};

// Leaves the innermost loop
struct Break {};

// Skips the rest of the innermost loop's body, to its next test
struct Continue {};

// `class Name`, then its fields and methods, then `end`. Each field has a
// type and a starting value, `count: int = 0`, and each method is a
// function, `function bump() ... end`, whose first parameter is `self`, the
// object it's called on, added by the parser. Calling the class's name makes
// an object.
struct ClassDecl {
    struct Field {
        std::string name;
        TypeExpr type;
        ExprPtr value; // its starting value, worked out for each object made, or null when init sets it
        SourceLocation where {};
        Value key {};                     // its name, as the string that keys it in an object
        mutable bool to_double { false }; // an int value is converted to double (set by the type checker)
    };
    struct Method {
        std::string name;
        ExprPtr function; // a Function, with `self` as its first parameter
        SourceLocation where {};
        bool overrides { false }; // marked `override`: it replaces a base class's method
    };
    std::string name;
    // The class it extends and the interfaces it means to satisfy, named
    // after a ':'. The parser keeps the first name as the base, and the
    // type checker moves it to the interfaces if it names one.
    mutable TypeExprPtr base {};
    mutable std::vector<TypeExpr> interfaces;
    std::vector<Field> fields;
    std::vector<Method> methods;
    bool exported { false };              // `export class`: other files can use it
    mutable const Type* type { nullptr }; // the class's type (set by the type checker)

    // Set by the type checker: the class it extends, its init or the one it
    // inherits, if it has either, and its method table: the method each
    // position runs for an object of this class
    mutable const ClassDecl* extends { nullptr };
    mutable const Function* init { nullptr };
    mutable std::vector<const Function*> table {};
    mutable std::vector<std::string> table_names {}; // each method's name, at its place in the table

    // Set by the type checker once any class extends this one, in this
    // program or a later one; until then, every object seen as this class
    // is exactly this class
    mutable bool extended { false };
};

// `interface Name ... end`: the methods an object needs to be used as one.
// Any class with methods of the same names and types satisfies it.
struct InterfaceDecl {
    struct Method {
        std::string name;
        TypeExpr type; // a function type, without self
        SourceLocation where {};
    };
    std::string name;
    std::vector<Method> methods;
    bool exported { false };              // `export interface`: other files can use it
    mutable const Type* type { nullptr }; // the interface's type (set by the type checker)
};

using StmtNode = std::variant<If, For, Return, VarAssign, Assign, IndexAssign, IndexUpdate, While, Break, Continue, ExprStmt, TypeDecl, Import, Extern, ClassDecl, InterfaceDecl>;

struct Stmt {
    StmtNode node;
    uint32_t height { 1 };   // as for Expr, through the expressions and blocks it holds
    SourceLocation where {}; // where it starts (set by the parser)
};

namespace node {
template <typename Node, typename Wrapper>
    requires std::same_as<Wrapper, Expr> || std::same_as<Wrapper, Stmt>
constexpr bool holds (const Wrapper& obj) noexcept {
    return std::holds_alternative<Node> (obj.node);
}
} // namespace node

template <class Nd, typename... Args>
StmtPtr make_stmt (Args&&... args) {
    Nd node { std::forward<Args> (args)... };
    return std::make_unique<Stmt> (Stmt {
        std::move (node) });
}

// A whole script: the top-level block
struct Program : Block {
    uint32_t frame_size { 0 };          // slots for the locals in its blocks (set by the resolver)
    mutable bool calls_gc { false };    // it calls gc, so the collector has to follow C pointers (set by the type checker)
    mutable std::size_t fixed_bytes {}; // the bytes the fixed-size arrays local to its blocks take (set by the type checker)
};

} // namespace lui
