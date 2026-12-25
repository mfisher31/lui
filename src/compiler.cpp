// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "builtins.hpp"
#include "compiler.hpp"
#include "ffi.hpp"
#include "runtime_source.hpp" // runtime_source: src/runtime/runtime.cpp, built along with each binary
#include "types.hpp"

namespace lui::compiler {

namespace {

// What the generated code calls in the runtime library
constexpr const char* runtime_declarations = R"(declare void @lui_print_int(i64)
declare ptr @lui_callback(ptr)
declare void @lui_print_double(double)
declare void @lui_print_bool(i1)
declare void @lui_print_nil()
declare void @lui_print_tab()
declare void @lui_print_newline()
declare i64 @lui_remainder(i64, i64)
declare i64 @lui_shift_left(i64, i64)
declare i64 @lui_shift_right(i64, i64)
declare i32 @lui_compare_int_double(i64, double)
declare ptr @lui_alloc(i64, ptr)
declare void @lui_gc_start(ptr, i64, ptr, i64)
declare void @lui_gc_finalize(ptr, ptr)
declare void @lui_gc_collect()
declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)
@lui_gc_frames = external global ptr
@lui_gc_wanted = external global i8
declare void @lui_print_string(ptr)
declare ptr @lui_concat(ptr, ptr)
declare void @lui_int_string(ptr, i64)
declare void @lui_double_string(ptr, double)
declare i32 @lui_string_compare(ptr, ptr)
declare ptr @lui_substr(ptr, i64, i64)
declare i64 @lui_find(ptr, ptr, i64)
declare i64 @lui_byte(ptr, i64)
declare ptr @lui_char(i64)
declare i64 @lui_next_char(ptr, i64)
declare i64 @lui_prev_char(ptr, i64)
declare void @lui_error_string(ptr)
declare void @lui_print_table(ptr)
declare void @lui_print_pointer(ptr)
declare ptr @lui_c_string(ptr)
declare ptr @lui_array_new(i64, i64, ptr)
declare void @lui_index_error(i64, i64)
declare ptr @lui_array_store(ptr, i64, i64)
declare ptr @lui_map_new(ptr)
declare ptr @lui_map_find(ptr, i64)
declare ptr @lui_map_store(ptr, i64)

@lui.string.empty.object = private constant { { ptr, ptr, i64, i64 }, { i64, [1 x i8] } } { { ptr, ptr, i64, i64 } { ptr null, ptr null, i64 2, i64 0 }, { i64, [1 x i8] } zeroinitializer }, align 8
@lui.string.empty = private alias { i64, [1 x i8] }, getelementptr inbounds ({ { ptr, ptr, i64, i64 }, { i64, [1 x i8] } }, ptr @lui.string.empty.object, i32 0, i32 1)
@lui.layout.cell = private constant [4 x i64] [i64 0, i64 1, i64 0, i64 0]
@lui.layout.c_cell = private constant [4 x i64] [i64 0, i64 0, i64 1, i64 0]
)";

// The header in front of a constant object, such as a string literal: one
// the garbage collector leaves alone
constexpr const char* permanent_header = "{ ptr, ptr, i64, i64 } { ptr null, ptr null, i64 2, i64 0 }";

[[noreturn]] void unsupported (const SourceLocation& where, const std::string& what) {
    throw std::runtime_error (std::format ("error:{}:{} the compiler can't compile {} yet", where.line, where.col, what));
}

// Whether code makes objects itself: strings, tables, closures or cells.
// Storing into a table doesn't: an array's elements, and a map's entries,
// are in memory of the table's own. Only code that makes objects needs a
// safe point. Code that makes none adds nothing
// for the collector to find, and a function it calls that makes some has a
// safe point of its own. That keeps safe points out of loops that only work
// on numbers, such as one that processes samples.
bool makes_objects (const Expr& expr);
bool makes_objects (const Block& block);

bool makes_objects (const ExprPtr& expr) { return expr != nullptr && makes_objects (*expr); }

bool makes_objects (const Expr& expr) {
    return std::visit (
        [] (const auto& node) -> bool {
            using Node = std::decay_t<decltype (node)>;
            if constexpr (std::is_same_v<Node, Binary>)
                return node.op == Token::concat || makes_objects (node.lhs) || makes_objects (node.rhs);
            else if constexpr (std::is_same_v<Node, Logical>)
                return makes_objects (node.lhs) || makes_objects (node.rhs);
            else if constexpr (std::is_same_v<Node, Conditional>)
                return makes_objects (node.condition) || makes_objects (node.then) || makes_objects (node.otherwise);
            else if constexpr (std::is_same_v<Node, Unary>)
                return makes_objects (node.operand);
            else if constexpr (std::is_same_v<Node, Function>)
                return ! node.captures.empty(); // a function that captures nothing is a constant
            else if constexpr (std::is_same_v<Node, TableConstructor>)
                return true;
            else if constexpr (std::is_same_v<Node, Call>)
                return makes_objects (node.callee) || std::ranges::any_of (node.args, [] (const ExprPtr& arg) { return makes_objects (arg); });
            else if constexpr (std::is_same_v<Node, Index>)
                return makes_objects (node.object) || makes_objects (node.key);
            else if constexpr (std::is_same_v<Node, Conversion>)
                return makes_objects (node.value);
            else {
                static_assert (std::is_same_v<Node, Literal> || std::is_same_v<Node, Variable>);
                return false;
            }
        },
        expr.node);
}

bool makes_objects (const Block& block) {
    return std::ranges::any_of (block, [] (const StmtPtr& stmt) {
        return std::visit (
            [] (const auto& node) -> bool {
                using Node = std::decay_t<decltype (node)>;
                if constexpr (std::is_same_v<Node, VarAssign>)
                    return node.binding.kind == Binding::local_cell || makes_objects (node.init);
                else if constexpr (std::is_same_v<Node, Assign> || std::is_same_v<Node, ExprStmt>)
                    return makes_objects (node.expr);
                else if constexpr (std::is_same_v<Node, IndexAssign>)
                    return makes_objects (node.object) || makes_objects (node.key) || makes_objects (node.value);
                else if constexpr (std::is_same_v<Node, IndexUpdate>)
                    return node.op == Token::concat || makes_objects (node.object) || makes_objects (node.key) || makes_objects (node.value);
                else if constexpr (std::is_same_v<Node, Return>)
                    return makes_objects (node.value);
                else if constexpr (std::is_same_v<Node, While>)
                    return makes_objects (node.condition) || makes_objects (node.body);
                else if constexpr (std::is_same_v<Node, If>)
                    return makes_objects (node.otherwise) || std::ranges::any_of (node.branches, [] (const If::Branch& branch) { return makes_objects (branch.condition) || makes_objects (branch.body); });
                else
                    return false;
            },
            stmt->node);
    });
}

// Whether working out an expression calls a script function. A call is
// where a collection can happen, since a function can start with a safe
// point, so a pointer held while an expression like this is worked out has
// to be in the frame. The built-in functions never collect.
bool calls (const ExprPtr& expr);

bool calls (const Expr& expr) {
    return std::visit (
        [] (const auto& node) -> bool {
            using Node = std::decay_t<decltype (node)>;
            if constexpr (std::is_same_v<Node, Call>)
                // Built-in functions can't call Lui functions, and C
                // functions can, through a callback
                return node.callee->type->kind != Type::builtin || std::ranges::any_of (node.args, [] (const ExprPtr& arg) { return calls (arg); });
            else if constexpr (std::is_same_v<Node, Binary> || std::is_same_v<Node, Logical>)
                return calls (node.lhs) || calls (node.rhs);
            else if constexpr (std::is_same_v<Node, Conditional>)
                return calls (node.condition) || calls (node.then) || calls (node.otherwise);
            else if constexpr (std::is_same_v<Node, Unary>)
                return calls (node.operand);
            else if constexpr (std::is_same_v<Node, Index>)
                return calls (node.object) || calls (node.key);
            else if constexpr (std::is_same_v<Node, Conversion>)
                return calls (node.value);
            else if constexpr (std::is_same_v<Node, TableConstructor>)
                return std::ranges::any_of (node.entries, [] (const TableConstructor::Entry& entry) { return calls (entry.key) || calls (entry.value); });
            else {
                // A function's body doesn't run until it's called
                static_assert (std::is_same_v<Node, Literal> || std::is_same_v<Node, Variable> || std::is_same_v<Node, Function>);
                return false;
            }
        },
        expr.node);
}

bool calls (const ExprPtr& expr) { return expr != nullptr && calls (*expr); }

bool calls (const Block& block) {
    return std::ranges::any_of (block, [] (const StmtPtr& stmt) {
        return std::visit (
            [] (const auto& node) -> bool {
                using Node = std::decay_t<decltype (node)>;
                if constexpr (std::is_same_v<Node, VarAssign>)
                    return calls (node.init);
                else if constexpr (std::is_same_v<Node, Assign> || std::is_same_v<Node, ExprStmt>)
                    return calls (node.expr);
                else if constexpr (std::is_same_v<Node, IndexAssign> || std::is_same_v<Node, IndexUpdate>)
                    return calls (node.object) || calls (node.key) || calls (node.value);
                else if constexpr (std::is_same_v<Node, Return>)
                    return calls (node.value);
                else if constexpr (std::is_same_v<Node, While>)
                    return calls (node.condition) || calls (node.body);
                else if constexpr (std::is_same_v<Node, If>)
                    return calls (node.otherwise) || std::ranges::any_of (node.branches, [] (const If::Branch& branch) { return calls (branch.condition) || calls (branch.body); });
                else
                    return false;
            },
            stmt->node);
    });
}

// The names of the globals that are assigned anywhere in a program, inside
// functions too
void assigned_globals (const Block& block, std::set<std::string>& names);

void assigned_globals (const ExprPtr& expr, std::set<std::string>& names) {
    if (expr == nullptr)
        return;
    std::visit (
        [&] (const auto& node) {
            using Node = std::decay_t<decltype (node)>;
            if constexpr (std::is_same_v<Node, Function>) {
                assigned_globals (node.body, names);
            } else if constexpr (std::is_same_v<Node, Call>) {
                assigned_globals (node.callee, names);
                for (const auto& arg : node.args)
                    assigned_globals (arg, names);
            } else if constexpr (std::is_same_v<Node, Binary> || std::is_same_v<Node, Logical>) {
                assigned_globals (node.lhs, names);
                assigned_globals (node.rhs, names);
            } else if constexpr (std::is_same_v<Node, Conditional>) {
                assigned_globals (node.condition, names);
                assigned_globals (node.then, names);
                assigned_globals (node.otherwise, names);
            } else if constexpr (std::is_same_v<Node, Unary>) {
                assigned_globals (node.operand, names);
            } else if constexpr (std::is_same_v<Node, Index>) {
                assigned_globals (node.object, names);
                assigned_globals (node.key, names);
            } else if constexpr (std::is_same_v<Node, Conversion>) {
                assigned_globals (node.value, names);
            } else if constexpr (std::is_same_v<Node, TableConstructor>) {
                for (const auto& entry : node.entries) {
                    assigned_globals (entry.key, names);
                    assigned_globals (entry.value, names);
                }
            } else {
                static_assert (std::is_same_v<Node, Literal> || std::is_same_v<Node, Variable>);
            }
        },
        expr->node);
}

void assigned_globals (const Block& block, std::set<std::string>& names) {
    for (const auto& stmt : block) {
        std::visit (
            [&] (const auto& node) {
                using Node = std::decay_t<decltype (node)>;
                if constexpr (std::is_same_v<Node, Assign>) {
                    if (node.binding.kind == Binding::global)
                        names.insert (node.name);
                    assigned_globals (node.expr, names);
                } else if constexpr (std::is_same_v<Node, VarAssign>) {
                    assigned_globals (node.init, names);
                } else if constexpr (std::is_same_v<Node, ExprStmt>) {
                    assigned_globals (node.expr, names);
                } else if constexpr (std::is_same_v<Node, Return>) {
                    assigned_globals (node.value, names);
                } else if constexpr (std::is_same_v<Node, IndexAssign> || std::is_same_v<Node, IndexUpdate>) {
                    assigned_globals (node.object, names);
                    assigned_globals (node.key, names);
                    assigned_globals (node.value, names);
                } else if constexpr (std::is_same_v<Node, While>) {
                    assigned_globals (node.condition, names);
                    assigned_globals (node.body, names);
                } else if constexpr (std::is_same_v<Node, If>) {
                    for (const auto& branch : node.branches) {
                        assigned_globals (branch.condition, names);
                        assigned_globals (branch.body, names);
                    }
                    assigned_globals (node.otherwise, names);
                } else if constexpr (std::is_same_v<Node, ClassDecl>) {
                    for (const auto& field : node.fields)
                        assigned_globals (field.value, names);
                    for (const auto& method : node.methods)
                        assigned_globals (method.function, names);
                }
            },
            stmt->node);
    }
}

// A value in the generated code: an instruction's result such as %t3, or a
// constant such as 42, with its type
struct Operand {
    std::string text;
    TypeRef type;
};

class Compiler {
public:
    std::string program (std::span<const Program* const> programs) {
        // The top-level code of every program, as one: each module's before
        // the code that imports it
        std::vector<const Stmt*> program;
        for (const Program* part : programs) {
            for (const auto& stmt : *part)
                program.push_back (stmt.get());
            _follows_c_pointers = _follows_c_pointers || part->calls_gc;
        }

        // Every global's type is known before anything is compiled, since a
        // function can use globals declared after it
        std::map<std::string, int> declarations;
        for (const Stmt* stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node)) {
                ++declarations[node->name];
                _globals.emplace (node->name, node->var_type);
            }
        }

        // A top-level function's global starts out holding it, so a function
        // can call one declared after it. A global that's never assigned is
        // a constant to LLVM, which then calls the function directly.
        //
        // One declared once and never assigned is a constant: reading it
        // gives its closure itself, so calling it calls the function
        // directly. Its code's name is chosen before any function is
        // compiled, so a function can call one declared after it that way.
        std::set<std::string> assigned;
        for (const Program* part : programs)
            assigned_globals (*part, assigned);
        std::map<const VarAssign*, std::string> codes;
        for (const Stmt* stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node); node && node->is_function) {
                const auto code = std::format ("lui.f.{}.{}", _next_function++, node->name);
                codes.emplace (node, code);
                if (declarations[node->name] == 1 && ! assigned.contains (node->name))
                    _constant_globals.emplace (node->name, closure_constant (code));
            }
        }
        // Each method's code has a name of its own, chosen before anything
        // is compiled, so any function can call any method directly
        std::vector<const ClassDecl*> classes;
        for (const Stmt* stmt : program) {
            if (const auto* node = std::get_if<InterfaceDecl> (&stmt->node)) {
                for (std::size_t i = 0; i < node->type->methods.size(); ++i) {
                    const std::pair<std::string, TypeRef> selector { node->type->methods[i], node->type->method_types[i] };
                    if (std::ranges::find (_selectors, selector) == _selectors.end())
                        _selectors.push_back (selector);
                }
                _interfaces.push_back (node->type);
            }
            if (const auto* node = std::get_if<ClassDecl> (&stmt->node)) {
                classes.push_back (node);
                for (const auto& method : node->methods)
                    _methods.emplace (&std::get<Function> (method.function->node), Method { std::format ("lui.m.{}.{}", node->name, method.name), method.function->type });
            }
        }
        // An object of a class that extends another, or that another
        // extends, starts with its class's method table, which a call that
        // can run an override finds the method in
        // So does an object of a class that can be used as an interface,
        // whose table has the interfaces' methods
        _classes = classes;
        for (const ClassDecl* node : classes) {
            for (const ClassDecl* at = node->extends; at != nullptr; at = at->extends) {
                _tabled.insert (node->type);
                _tabled.insert (at->type);
            }
            if (std::ranges::any_of (_interfaces, [&] (TypeRef interface) { return satisfies (node->type, interface); }))
                _tabled.insert (node->type);
        }
        for (const ClassDecl* node : classes) {
            for (const auto& method : node->methods)
                function_value (std::get<Function> (method.function->node), *method.function, method.name, _methods.at (&std::get<Function> (method.function->node)).code);
            constructor (*node);
            if (_tabled.contains (node->type))
                method_table (*node);
        }

        std::map<std::string, std::string> initial;
        for (const Stmt* stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node); node && node->is_function) {
                const auto closure = function_value (std::get<Function> (node->init->node), *node->init, node->name, codes.at (node));
                _top_level.emplace (node, closure.text);
                initial.emplace (node->name, closure.text);
            }
        }
        for (const auto& [name, type] : _globals) {
            const auto it = initial.find (name);
            if (type->in_place()) {
                // A fixed-size array's or a struct's bytes are a global of
                // their own, which the variable points to
                _module += std::format ("@{0}.bytes = internal global [{1} x i8] zeroinitializer, align 16\n"
                                        "@{0} = internal global ptr @{0}.bytes\n",
                                        global_name (name),
                                        type->bytes());
                continue;
            }
            _module += std::format ("@{} = internal global {} {}\n", global_name (name), ir_type (type, {}), it != initial.end() ? it->second : zero (type));
        }
        _module += "\n";

        // The top-level code is main. It first tells the garbage collector
        // which globals hold pointers.
        _fn      = {};
        _fn.main = true;
        std::string addresses, c_addresses;
        std::size_t count = 0, c_count = 0;
        for (const auto& [name, type] : _globals) {
            if (is_reference (type) && ! _constant_globals.contains (name)) {
                addresses += std::format ("{}ptr @{}", count > 0 ? ", " : "", global_name (name));
                ++count;
            } else if (is_c_pointer (type)) {
                c_addresses += std::format ("{}ptr @{}", c_count > 0 ? ", " : "", global_name (name));
                ++c_count;
            }
        }
        _module += std::format ("@lui.gc.globals = private constant [{} x ptr] [{}]\n", count, addresses);
        _module += std::format ("@lui.gc.c_globals = private constant [{} x ptr] [{}]\n\n", c_count, c_addresses);
        emit (std::format ("call void @lui_gc_start(ptr @lui.gc.globals, i64 {}, ptr @lui.gc.c_globals, i64 {})", count, c_count));
        safe_point();
        for (const Stmt* stmt : program) {
            const auto* node = std::get_if<VarAssign> (&stmt->node);
            if (node && node->is_function) {
                // Declared more than once: each declaration replaces the one before
                if (declarations[node->name] > 1)
                    emit (std::format ("store ptr {}, ptr @{}{}", _top_level.at (node), global_name (node->name), tbaa ("ptr")));
                continue;
            }
            statement (*stmt);
        }
        end_function ("define i32 @main() {\n");

        return std::string (runtime_declarations) + _extern_declarations + _constants + "\n" + _module + type_metadata;
    }

    // Type-based alias information. Memory that's only ever used as one
    // type is marked with it: global and local variables, and an array's
    // elements. LLVM then knows that storing a double, say, can't change a
    // pointer, so it can keep the pointer in a register instead of loading
    // it again. Without this it couldn't, since a global or local that's a
    // pointer has its address handed to the garbage collector.
    static constexpr const char* type_metadata = R"(
!0 = !{!"lui"}
!1 = !{!"int", !0, i64 0}
!2 = !{!"double", !0, i64 0}
!3 = !{!"bool", !0, i64 0}
!4 = !{!"pointer", !0, i64 0}
!5 = !{!1, !1, i64 0}
!6 = !{!2, !2, i64 0}
!7 = !{!3, !3, i64 0}
!8 = !{!4, !4, i64 0}
)";

    // The type marking for a load or store of IR type `ir`, or nothing for
    // a type made of parts, such as an optional
    static std::string tbaa (const std::string& ir) {
        if (ir == "i64")
            return ", !tbaa !5";
        if (ir == "double")
            return ", !tbaa !6";
        if (ir == "i1")
            return ", !tbaa !7";
        if (ir == "ptr")
            return ", !tbaa !8";
        return {};
    }

private:
    std::string _module;                           // everything made so far
    std::string _constants;                        // the string literals
    std::string _extern_declarations;              // the C functions called
    std::map<const Type*, std::string> _callbacks; // the function C calls for each way of calling a Lui function
    std::set<std::string> _externs_declared;
    std::map<std::string, std::string> _strings;          // each string literal's constant
    std::map<std::string, TypeRef> _globals;              // each global variable's type
    std::map<const VarAssign*, std::string> _top_level;   // each top-level function statement's closure
    std::map<std::string, std::string> _layouts;          // each object layout's constant, by its contents
    std::map<std::string, std::string> _constant_globals; // top-level functions never assigned: each one's closure

    // A method's code, which takes the object after its closure, and its type
    struct Method {
        std::string code;
        TypeRef type;
    };
    std::map<const Function*, Method> _methods;
    std::vector<const ClassDecl*> _classes; // every class the program declares
    std::set<TypeRef> _tabled;              // the classes whose objects start with their method table
    std::vector<TypeRef> _interfaces;       // every interface in the program
    // Every method an interface lists, by name and type, each with its
    // place in every method table: interfaces with the same methods share them
    std::vector<std::pair<std::string, TypeRef>> _selectors;
    std::size_t _next_label { 0 };
    std::size_t _next_function { 0 };

    // Whether the collector follows pointers from C, which it only needs to
    // when the program gives some to it with gc. A program that doesn't
    // keeps them nowhere it would look.
    bool _follows_c_pointers { false };

    struct Local {
        std::string name;
        std::string storage; // an alloca holding its value, or its cell
        TypeRef type;
        uint32_t slot; // its slot in the frame, as the resolver numbered it
        bool in_cell;  // it's shared with closures, in a cell on the heap
    };

    struct Loop {
        std::string next;  // where `continue` goes: the condition
        std::string after; // where `break` goes
    };

    // The function being compiled. A function inside it is compiled with a
    // new one, and this one is put back after.
    struct FunctionState {
        std::string allocas;           // its local variables' storage, which goes at its start
        std::string body;              // its instructions
        std::string block { "entry" }; // the label of the block being added to
        bool ended { false };          // whether that block has ended with a branch or return
        bool main { false };           // whether it's main, which has no closure
        TypeRef result {};             // what it returns
        std::size_t next_tmp { 0 };
        std::vector<std::vector<Local>> scopes; // innermost last
        std::vector<Loop> loops;
        std::vector<TypeRef> captures;   // the type of each variable it captured
        std::vector<bool> capture_cells; // whether each capture holds a cell
        std::size_t roots { 0 };         // slots in its frame, for the pointers it holds
        std::size_t c_roots { 0 };       // and for the pointers from C, which come after them
    };
    FunctionState _fn;

    // Names

    static std::string global_name (const std::string& name) { return "lui.g." + name; }

    std::string tmp() { return "%t" + std::to_string (_fn.next_tmp++); }
    std::string new_label (const char* kind) { return std::string (kind) + "." + std::to_string (_next_label++); }

    // Types

    static std::string ir_type (TypeRef type, const SourceLocation& where) {
        switch (type->kind) {
            case Type::integer:
                return "i64";
            case Type::real:
                return "double";
            case Type::boolean:
                return "i1";
            case Type::none:
                return "void";
            case Type::function:
                return "ptr"; // to its closure
            case Type::string:
                return "ptr"; // to its length and bytes
            case Type::opaque:
                return "ptr"; // as C gave it
            case Type::fixed:
                return "ptr"; // to its first element, where it's stored
            case Type::c_struct:
                return "ptr"; // to its first byte, where it's stored
            case Type::array:
            case Type::map:
            case Type::record:
            case Type::object:
            case Type::interface_:
                return "ptr"; // to the table
            case Type::optional:
                if (! flagged (type))
                    return "ptr"; // null for nil
                return "{ i1, " + ir_type (type->items[0], where) + " }";
            case Type::builtin:
                unsupported (where, "a built-in function used as a value");
            default:
                unsupported (where, "a value of type " + TypeTable::describe (type));
        }
    }

    // Whether a value of this type is a pointer to an object the garbage
    // collector looks after
    static bool is_reference (TypeRef type) {
        switch (type->kind) {
            case Type::function:
            case Type::string:
            case Type::array:
            case Type::map:
            case Type::record:
            case Type::object:
            case Type::interface_:
                return true;
            case Type::optional:
                return ! flagged (type) && is_reference (type->items[0]);
            default:
                return false;
        }
    }

    // T for T?, and the type itself for any other
    static TypeRef base (TypeRef type) {
        return type->kind == Type::optional ? type->items[0] : type;
    }

    // Whether a value of this type is a pointer from C that the collector
    // has to see, to know whether it's still referred to
    bool is_c_pointer (TypeRef type) const {
        return _follows_c_pointers && base (type)->kind == Type::opaque;
    }

    // A fixed layout: the offsets of the pointers to objects, then the
    // offsets of the pointers from C. Null for an object with neither.
    std::string fixed_layout (const std::vector<std::string>& objects, const std::vector<std::string>& c_pointers) {
        if (objects.empty() && c_pointers.empty())
            return "null";
        std::vector<std::string> values { "0", std::to_string (objects.size()) };
        values.insert (values.end(), objects.begin(), objects.end());
        values.push_back (std::to_string (c_pointers.size()));
        values.insert (values.end(), c_pointers.begin(), c_pointers.end());
        return layout (values);
    }

    // What an array's elements or a map's values are, for its layout: 0 for
    // no pointers, 1 for objects and 2 for pointers from C
    std::string pointer_kind (TypeRef type) const {
        return is_reference (type) ? "1" : is_c_pointer (type) ? "2"
                                                               : "0";
    }

    // Whether an optional keeps a flag saying it holds a value, next to the
    // value. An optional of a pointer type uses the null pointer for nil.
    static bool flagged (TypeRef optional) {
        const auto kind = optional->items[0]->kind;
        return kind == Type::integer || kind == Type::real || kind == Type::boolean;
    }

    static std::string zero (TypeRef type) {
        switch (type->kind) {
            case Type::real:
                return "0.0";
            case Type::boolean:
                return "false";
            case Type::function:
                return "null";
            case Type::string:
                return "@lui.string.empty";
            case Type::array:
            case Type::map:
            case Type::record:
            case Type::object:
            case Type::interface_:
                return "null";
            case Type::optional:
                return flagged (type) ? "zeroinitializer" : "null";
            case Type::opaque:
            case Type::fixed:
            case Type::c_struct:
                return "null";
            default:
                return "0";
        }
    }

    // Instructions

    void emit (const std::string& instruction) {
        // Code after a return, break or continue is never reached, but it
        // still needs a block to be in
        if (_fn.ended)
            label (new_label ("dead"));
        _fn.body += "  " + instruction + "\n";
    }

    std::string emit_value (const std::string& instruction) {
        const auto result = tmp();
        emit (result + " = " + instruction);
        return result;
    }

    // Ends the block with a branch or return
    void end_block (const std::string& instruction) {
        emit (instruction);
        _fn.ended = true;
    }

    // Starts a new block, which the one before falls through into if it
    // hasn't ended
    void label (const std::string& name) {
        if (! _fn.ended)
            _fn.body += "  br label %" + name + "\n";
        _fn.body += name + ":\n";
        _fn.block = name;
        _fn.ended = false;
    }

    // Every capture, and every cell, has room for any value: 16 bytes, which
    // an optional int or double needs
    static constexpr int value_size = 16;

    // The address of a closure's capture
    std::string capture_address (const std::string& closure, uint32_t index) {
        return emit_value (std::format ("getelementptr i8, ptr {}, i64 {}", closure, 8 + value_size * index));
    }

    // The closure of a function that captures nothing: a constant
    static std::string closure_constant (const std::string& code) {
        return std::format ("getelementptr inbounds ({{ {{ ptr, ptr, i64, i64 }}, {{ ptr }} }}, ptr @{}.closure, i32 0, i32 1)", code);
    }

    // The garbage collector

    // A new slot in the function's frame, for a pointer the collector has to
    // know about: the address of the slot
    std::string root_slot() {
        const auto slot = std::format ("%gc.slot.{}", _fn.roots);
        _fn.allocas += std::format ("  {} = getelementptr ptr, ptr %gc.slots, i64 {}\n", slot, _fn.roots++);
        return slot;
    }

    // A new slot in the function's frame for a pointer from C, after the
    // slots for objects: the address of the slot
    std::string c_root_slot() {
        const auto slot = std::format ("%gc.c_slot.{}", _fn.c_roots);
        _fn.allocas += std::format ("  {} = getelementptr ptr, ptr %gc.c_slots, i64 {}\n", slot, _fn.c_roots++);
        return slot;
    }

    // Keeps a pointer in the frame, so it's still there after a safe point.
    // Constants never need to be.
    const Operand& root (const Operand& value) {
        if (value.type == nullptr || ! value.text.starts_with ("%"))
            return value;
        if (is_reference (value.type))
            emit (std::format ("store ptr {}, ptr {}{}", value.text, root_slot(), tbaa ("ptr")));
        else if (is_c_pointer (value.type))
            emit (std::format ("store ptr {}, ptr {}{}", value.text, c_root_slot(), tbaa ("ptr")));
        return value;
    }

    // Collects, if enough has been made since the last collection
    void safe_point() {
        const auto collect = new_label ("gc.collect");
        const auto go_on   = new_label ("gc.go");
        const auto wanted  = emit_value ("load i8, ptr @lui_gc_wanted");
        end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne i8 " + wanted + ", 0"), collect, go_on));
        label (collect);
        emit ("call void @lui_gc_collect()");
        label (go_on);
    }

    // An object's layout, for the collector: a constant made once for each
    // different layout. Each value is an i64 constant.
    std::string layout (const std::vector<std::string>& values) {
        std::string text;
        for (const auto& value : values)
            text += (text.empty() ? "i64 " : ", i64 ") + value;
        auto [it, added] = _layouts.try_emplace (text);
        if (added) {
            it->second = "@lui.layout." + std::to_string (_layouts.size() - 1);
            _constants += std::format ("{} = private constant [{} x i64] [{}]\n", it->second, values.size(), text);
        }
        return it->second;
    }

    // The size of an IR type, as a constant
    static std::string size_constant (const std::string& ir) {
        return std::format ("ptrtoint (ptr getelementptr ({}, ptr null, i64 1) to i64)", ir);
    }

    // Returns from the function, first taking its frame off the chain
    void emit_return (const std::string& instruction) {
        _fn.body += "  ;gc.leave\n";
        end_block (instruction);
    }

    // Functions

    void end_function (const std::string& header) {
        if (! _fn.ended) {
            if (_fn.main)
                emit_return ("ret i32 0");
            else if (_fn.result->kind == Type::none)
                emit_return ("ret void");
            else
                emit ("unreachable"); // the type checker has made sure every path returns
        }

        // A function that holds pointers has a frame: the frame before it,
        // how many slots it has for objects and for pointers from C, and the
        // slots, which start out null
        std::string prologue;
        std::string leave;
        if (_fn.roots + _fn.c_roots > 0) {
            prologue = std::format ("  %gc.frame = alloca {{ ptr, i64, i64, [{} x ptr] }}, align 8\n"
                                    "  %gc.slots = getelementptr i8, ptr %gc.frame, i64 24\n"
                                    "  %gc.c_slots = getelementptr i8, ptr %gc.frame, i64 {}\n"
                                    "  %gc.prev = load ptr, ptr @lui_gc_frames\n"
                                    "  store ptr %gc.prev, ptr %gc.frame\n"
                                    "  %gc.count = getelementptr i8, ptr %gc.frame, i64 8\n"
                                    "  store i64 {}, ptr %gc.count\n"
                                    "  %gc.c_count = getelementptr i8, ptr %gc.frame, i64 16\n"
                                    "  store i64 {}, ptr %gc.c_count\n"
                                    "  call void @llvm.memset.p0.i64(ptr %gc.slots, i8 0, i64 {}, i1 false)\n"
                                    "  store ptr %gc.frame, ptr @lui_gc_frames\n",
                                    _fn.roots + _fn.c_roots,
                                    24 + 8 * _fn.roots,
                                    _fn.roots,
                                    _fn.c_roots,
                                    8 * (_fn.roots + _fn.c_roots));
            leave    = "  store ptr %gc.prev, ptr @lui_gc_frames\n";
        }
        std::string body;
        for (std::size_t at = 0, next; at < _fn.body.size(); at = next) {
            next = _fn.body.find ("  ;gc.leave\n", at);
            if (next == std::string::npos) {
                body += _fn.body.substr (at);
                break;
            }
            body += _fn.body.substr (at, next - at) + leave;
            next += std::string_view ("  ;gc.leave\n").size();
        }
        _module += header + "entry:\n" + prologue + _fn.allocas + body + "}\n\n";
    }

    // Compiles a function, and gives its value: a pointer to its closure.
    // A closure holds the function's code, then what it captured, 16 bytes
    // each. The code takes the closure as a first, hidden parameter, which
    // is how it finds its captures.
    Operand function_value (const Function& node, const Expr& expr, const std::string& name, std::string code = {}) {
        const TypeRef type = expr.type;
        if (code.empty())
            code = std::format ("lui.f.{}{}", _next_function++, name.empty() ? "" : "." + name);

        // The type of each captured variable, as it was declared: reading one
        // narrowed from an optional still finds the optional in the closure.
        // And whether it's captured as its cell.
        std::vector<TypeRef> captures;
        std::vector<bool> cells;
        for (const Capture& capture : node.captures) {
            switch (capture.from) {
                case Capture::local:
                    captures.push_back (find_slot (capture.slot)->type);
                    cells.push_back (find_slot (capture.slot)->in_cell);
                    break;
                case Capture::capture:
                    captures.push_back (_fn.captures.at (capture.slot));
                    cells.push_back (_fn.capture_cells.at (capture.slot));
                    break;
                case Capture::itself:
                    captures.push_back (type);
                    cells.push_back (false);
                    break;
            }
        }

        auto outer        = std::exchange (_fn, FunctionState {});
        _fn.result        = type->result;
        _fn.captures      = captures;
        _fn.capture_cells = cells;
        _fn.scopes.emplace_back();
        std::string params = "ptr %closure";
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const auto ir      = ir_type (type->items[i], expr.where);
            const bool in_cell = std::ranges::find (node.cell_params, static_cast<uint32_t> (i)) != node.cell_params.end();
            const Local& param = declare_local (node.args[i], type->items[i], static_cast<uint32_t> (i), in_cell, expr.where);
            params += std::format (", {} %p{}", ir, i);
            write_local (param, { "%p" + std::to_string (i), type->items[i] });
        }
        // The caller may hold this closure nowhere else, so while the body
        // can collect it keeps the closure, and so its captures, itself
        if (! node.captures.empty() && (! node.cell_params.empty() || makes_objects (node.body) || calls (node.body)))
            root ({ "%closure", expr.type });
        if (! node.cell_params.empty() || makes_objects (node.body))
            safe_point();
        block_statements (node.body);
        end_function (std::format ("define internal {} @{}({}) {{\n", ir_type (type->result, expr.where), code, params));
        _fn = std::move (outer);

        // A function that captures nothing is one fixed value
        if (node.captures.empty()) {
            // Written as the address inside the constant, not an alias of
            // it, so LLVM sees through it and calls the function directly
            _module += std::format ("@{0}.closure = internal constant {{ {{ ptr, ptr, i64, i64 }}, {{ ptr }} }} {{ {1}, {{ ptr }} {{ ptr @{0} }} }}, align 8\n\n", code, permanent_header);
            return { closure_constant (code), type };
        }

        // The collector follows the captures that are pointers: cells, and
        // values that are pointers to objects or from C
        std::vector<std::string> offsets, c_offsets;
        for (std::size_t i = 0; i < captures.size(); ++i) {
            if (cells[i] || is_reference (captures[i]))
                offsets.push_back (std::to_string (8 + value_size * i));
            else if (is_c_pointer (captures[i]))
                c_offsets.push_back (std::to_string (8 + value_size * i));
        }
        const std::string closure_layout = fixed_layout (offsets, c_offsets);
        const auto closure               = emit_value (std::format ("call ptr @lui_alloc(i64 {}, ptr {})", 8 + value_size * node.captures.size(), closure_layout));
        emit (std::format ("store ptr @{}, ptr {}", code, closure));
        for (std::size_t i = 0; i < node.captures.size(); ++i) {
            const Capture& capture = node.captures[i];
            const auto address     = capture_address (closure, static_cast<uint32_t> (i));
            switch (capture.from) {
                case Capture::local: {
                    // A variable in a cell is captured as its cell, so both see changes
                    const Local& local = *find_slot (capture.slot);
                    if (local.in_cell)
                        emit (std::format ("store ptr {}, ptr {}", emit_value ("load ptr, ptr " + local.storage), address));
                    else
                        emit (std::format ("store {} {}, ptr {}", ir_type (local.type, expr.where), read_local (local).text, address));
                    break;
                }
                case Capture::capture: {
                    // Copied from this closure's own captures, whatever it holds
                    const auto from = capture_address ("%closure", capture.slot);
                    emit (std::format ("store {{ i64, i64 }} {}, ptr {}", emit_value ("load { i64, i64 }, ptr " + from), address));
                    break;
                }
                case Capture::itself:
                    emit (std::format ("store ptr {}, ptr {}", closure, address));
                    break;
            }
        }
        return { closure, type };
    }

    // Locals

    // Makes storage for a local variable, and declares it in the innermost
    // scope. One in a cell gets its cell too.
    const Local& declare_local (const std::string& name, TypeRef type, uint32_t slot, bool in_cell, const SourceLocation& where) {
        // A pointer, or a cell, is kept in the frame, where the collector
        // finds it
        std::string storage;
        if (in_cell || is_reference (type)) {
            storage = root_slot();
        } else if (is_c_pointer (type)) {
            storage = c_root_slot();
        } else {
            storage = "%v" + std::to_string (_fn.next_tmp++) + "." + name;
            _fn.allocas += std::format ("  {} = alloca {}\n", storage, ir_type (type, where));
        }
        if (in_cell) {
            const auto cell_layout = is_reference (type) ? "@lui.layout.cell" : is_c_pointer (type) ? "@lui.layout.c_cell"
                                                                                                    : "null";
            emit (std::format ("store ptr {}, ptr {}", emit_value (std::format ("call ptr @lui_alloc(i64 {}, ptr {})", value_size, cell_layout)), storage));
        }
        return _fn.scopes.back().emplace_back (Local { name, storage, type, slot, in_cell });
    }

    // Where a local's value is: its alloca, or its cell
    std::string value_address (const Local& local) {
        return local.in_cell ? emit_value ("load ptr, ptr " + local.storage) : local.storage;
    }

    // A cell is a heap object, and only variables and array elements are
    // marked with their type: see tbaa()
    Operand read_local (const Local& local) {
        const auto ir = ir_type (local.type, {});
        return { emit_value (std::format ("load {}, ptr {}{}", ir, value_address (local), local.in_cell ? "" : tbaa (ir))), local.type };
    }

    void write_local (const Local& local, const Operand& value) {
        const auto converted = convert (value, local.type);
        const auto ir        = ir_type (local.type, {});
        emit (std::format ("store {} {}, ptr {}{}", ir, converted.text, value_address (local), local.in_cell ? "" : tbaa (ir)));
    }

    const Local* find_local (const std::string& name) const {
        for (auto scope = _fn.scopes.rbegin(); scope != _fn.scopes.rend(); ++scope) {
            for (auto local = scope->rbegin(); local != scope->rend(); ++local) {
                if (local->name == name)
                    return &*local;
            }
        }
        return nullptr;
    }

    // The innermost local in a frame slot: the one visible here
    const Local* find_slot (uint32_t slot) const {
        for (auto scope = _fn.scopes.rbegin(); scope != _fn.scopes.rend(); ++scope) {
            for (auto local = scope->rbegin(); local != scope->rend(); ++local) {
                if (local->slot == slot)
                    return &*local;
            }
        }
        throw std::logic_error ("a capture's local isn't in scope");
    }

    // Statements

    void statement (const Stmt& stmt) {
        std::visit ([&] (const auto& node) { (*this) (node, stmt); }, stmt.node);
    }

    void block_statements (const Block& block) {
        for (const auto& stmt : block)
            statement (*stmt);
    }

    void block (const Block& block) {
        _fn.scopes.emplace_back();
        block_statements (block);
        _fn.scopes.pop_back();
    }

    void operator() (const VarAssign& node, const Stmt& stmt) {
        const bool in_cell = node.binding.kind == Binding::local_cell;
        if (! node.init) {
            // A fixed-size array: its bytes are set to zero each time its
            // declaration runs. A local's are in the function's frame.
            const std::size_t bytes = node.var_type->bytes();
            if (_fn.scopes.empty()) {
                emit (std::format ("call void @llvm.memset.p0.i64(ptr @{}.bytes, i8 0, i64 {}, i1 false)", global_name (node.name), bytes));
                return;
            }
            const auto storage = "%fixed." + std::to_string (_next_label++);
            _fn.allocas += std::format ("  {} = alloca [{} x i8], align 16\n", storage, bytes);
            emit (std::format ("call void @llvm.memset.p0.i64(ptr {}, i8 0, i64 {}, i1 false)", storage, bytes));
            const Local& local = declare_local (node.name, node.var_type, node.binding.slot, in_cell, stmt.where);
            write_local (local, { storage, node.var_type });
            return;
        }
        if (_fn.scopes.empty()) {
            const auto value = convert (expression (*node.init), node.var_type);
            const auto ir    = ir_type (node.var_type, stmt.where);
            emit (std::format ("store {} {}, ptr @{}{}", ir, value.text, global_name (node.name), tbaa (ir)));
            return;
        }
        if (node.is_function) {
            // A function statement's name is visible inside it, so it can call itself
            const Local& local = declare_local (node.name, node.var_type, node.binding.slot, in_cell, stmt.where);
            write_local (local, function_value (std::get<Function> (node.init->node), *node.init, node.name));
            return;
        }
        // The initializer is worked out before the variable exists
        const auto value   = expression (*node.init);
        const Local& local = declare_local (node.name, node.var_type, node.binding.slot, in_cell, stmt.where);
        write_local (local, value);
    }

    void operator() (const Assign& node, const Stmt& stmt) {
        const auto value = expression (*node.expr);
        switch (node.binding.kind) {
            case Binding::local:
            case Binding::local_cell:
                write_local (*find_local (node.name), value);
                return;
            case Binding::capture_cell: {
                // A variable that changes after it's captured is in a cell
                const TypeRef type = _fn.captures.at (node.binding.slot);
                const auto target  = convert (value, type);
                const auto cell    = emit_value ("load ptr, ptr " + capture_address ("%closure", node.binding.slot));
                emit (std::format ("store {} {}, ptr {}", ir_type (type, stmt.where), target.text, cell));
                return;
            }
            case Binding::global: {
                const TypeRef type = _globals.at (node.name);
                const auto target  = convert (value, type);
                const auto ir      = ir_type (type, stmt.where);
                emit (std::format ("store {} {}, ptr @{}{}", ir, target.text, global_name (node.name), tbaa (ir)));
                return;
            }
            default:
                unsupported (stmt.where, "assigning a captured variable");
        }
    }

    void operator() (const ExprStmt& node, const Stmt&) { expression (*node.expr); }

    void operator() (const Return& node, const Stmt& stmt) {
        if (_fn.main) {
            if (node.value)
                expression (*node.value); // a script's result has nowhere to go in a binary
            emit_return ("ret i32 0");
            return;
        }
        if (! node.value) {
            emit_return ("ret void");
            return;
        }
        const auto value = convert (expression (*node.value), _fn.result);
        emit_return (std::format ("ret {} {}", ir_type (_fn.result, stmt.where), value.text));
    }

    void operator() (const If& node, const Stmt&) {
        const auto after = new_label ("if.end");
        for (const auto& branch : node.branches) {
            const auto then = new_label ("if.then");
            const auto next = new_label ("if.next");
            const auto test = expression (*branch.condition);
            end_block (std::format ("br i1 {}, label %{}, label %{}", test.text, then, next));
            label (then);
            block (branch.body);
            if (! _fn.ended)
                end_block ("br label %" + after);
            label (next);
        }
        block (node.otherwise);
        label (after);
    }

    void operator() (const While& node, const Stmt&) {
        const auto test  = new_label ("while.test");
        const auto body  = new_label ("while.body");
        const auto after = new_label ("while.end");
        label (test);
        if (makes_objects (node.condition) || makes_objects (node.body))
            safe_point();
        const auto condition = expression (*node.condition);
        end_block (std::format ("br i1 {}, label %{}, label %{}", condition.text, body, after));
        label (body);
        _fn.loops.push_back ({ test, after });
        block (node.body);
        _fn.loops.pop_back();
        if (! _fn.ended)
            end_block ("br label %" + test);
        label (after);
    }

    void operator() (const Break&, const Stmt&) { end_block ("br label %" + _fn.loops.back().after); }
    void operator() (const Continue&, const Stmt&) { end_block ("br label %" + _fn.loops.back().next); }
    void operator() (const TypeDecl&, const Stmt&) {}
    void operator() (const ClassDecl&, const Stmt&) {}
    void operator() (const InterfaceDecl&, const Stmt&) {}
    void operator() (const Import&, const Stmt&) {} // the module's code comes before the file's
    void operator() (const Extern&, const Stmt&) {} // each function is declared where it's first called
    void operator() (const For&, const Stmt& stmt) { unsupported (stmt.where, "a for loop"); }
    void operator() (const IndexAssign& node, const Stmt&) {
        const auto table = expression (*node.object);
        if (table.type->c_struct_type() != nullptr) {
            store_field (table, node.field, expression (*node.value));
            return;
        }
        if (calls (node.key) || calls (node.value))
            root (table);
        const auto key = expression (*node.key);
        if (calls (node.value))
            root (key);
        const auto value = expression (*node.value);
        const auto type  = element_type (table.type, *node.key);
        const auto ir    = stored_ir (table.type, *node.key);
        const auto text  = to_c (convert (value, type).text, storage (table.type));
        emit (std::format ("store {} {}, ptr {}{}", ir, text, element_address (table, key, *node.key, true), table.type->kind == Type::array ? tbaa (ir) : ""));
    }

    // `t[k] op= v`: the table and key are worked out once
    void operator() (const IndexUpdate& node, const Stmt& stmt) {
        const auto table = expression (*node.object);
        if (table.type->c_struct_type() != nullptr) {
            // A string read from a field is kept in the frame while the
            // new value is worked out
            const auto old = load_field (table, node.field, stmt.where);
            if (calls (node.value))
                root (old);
            const auto value = expression (*node.value);
            store_field (table, node.field, arithmetic (node.op, old, value, node.result, stmt.where));
            return;
        }
        if (calls (node.key) || calls (node.value))
            root (table);
        const auto key = expression (*node.key);
        if (calls (node.value))
            root (key);
        const TypeRef type = element_type (table.type, *node.key);
        std::string address;
        if (table.type->kind == Type::map) {
            // A missing key gives nil, which the operator can't use
            address           = emit_value (std::format ("call ptr @lui_map_find(ptr {}, i64 {})", table.text, map_key (key)));
            const auto found  = new_label ("update.found");
            const auto absent = new_label ("update.absent");
            end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne ptr " + address + ", null"), found, absent));
            label (absent);
            emit ("call void @lui_error_string(ptr " + string_constant (nil_operand_message (node.op)) + ")");
            end_block ("unreachable");
            label (found);
        } else {
            address = element_address (table, key, *node.key, false);
        }
        // A call working out the new value can replace the old one in the
        // table, so the old one is kept in the frame
        const auto ir    = stored_ir (table.type, *node.key);
        const auto typed = table.type->kind == Type::array ? tbaa (ir) : "";
        const Operand old { from_c (emit_value (std::format ("load {}, ptr {}{}", ir, address, typed)), storage (table.type)), type };
        if (calls (node.value))
            root (old);
        const auto value  = expression (*node.value);
        const auto result = convert (arithmetic (node.op, old, value, node.result, stmt.where), type);
        emit (std::format ("store {} {}, ptr {}{}", ir, to_c (result.text, storage (table.type)), address, typed));
    }

    // The runtime error for an operator given nil
    static const char* nil_operand_message (Token::Type op) {
        switch (op) {
            case Token::concat:
                return "attempt to concatenate a nil value";
            case Token::bit_and:
            case Token::bit_or:
            case Token::bit_xor:
            case Token::shift_left:
            case Token::shift_right:
                return "attempt to perform bitwise operation on a nil value";
            default:
                return "attempt to perform arithmetic on a nil value";
        }
    }

    // Expressions

    // A pointer an expression gives is kept in the frame when a call comes
    // before it's used: see calls()
    Operand expression (const Expr& expr) {
        return std::visit ([&] (const auto& node) { return (*this) (node, expr); }, expr.node);
    }

    // A value made into the type it's stored as: an int where a double is
    // expected becomes one, a value or nil where an optional is expected
    // becomes the optional, and an optional the checker has narrowed
    // becomes the value it holds
    Operand convert (Operand value, TypeRef to) {
        if (value.type == to)
            return value;
        if (to->kind == Type::optional) {
            if (value.type->kind == Type::nil)
                return { zero (to), to };
            if (value.type->kind == Type::optional) { // an int? where a double? is expected
                const auto has   = has_value (value);
                const auto inner = convert (unwrap (value), to->items[0]);
                return make_optional (has, inner, to);
            }
            return make_optional ("true", convert (value, to->items[0]), to);
        }
        if (value.type->kind == Type::optional)
            return convert (unwrap (value), to);
        if (value.type->kind == Type::integer && to->kind == Type::real)
            return { emit_value ("sitofp i64 " + value.text + " to double"), to };
        if (to->kind == Type::interface_)
            return { value.text, to }; // an interface's value is the object
        return value;
    }

    // An optional from whether it has a value, and the value
    Operand make_optional (const std::string& has, const Operand& value, TypeRef to) {
        if (! flagged (to))
            return { value.text, to };
        const auto ir   = ir_type (to, {});
        const auto flag = emit_value (std::format ("insertvalue {} poison, i1 {}, 0", ir, has));
        return { emit_value (std::format ("insertvalue {} {}, {} {}, 1", ir, flag, ir_type (to->items[0], {}), value.text)), to };
    }

    // Whether an optional holds a value: an i1
    std::string has_value (const Operand& optional) {
        if (flagged (optional.type))
            return emit_value (std::format ("extractvalue {} {}, 0", ir_type (optional.type, {}), optional.text));
        return emit_value ("icmp ne ptr " + optional.text + ", null");
    }

    // The value an optional holds. When it holds nil, that's a zero, or the
    // null pointer.
    Operand unwrap (const Operand& optional) {
        const TypeRef inner = optional.type->items[0];
        if (flagged (optional.type))
            return { emit_value (std::format ("extractvalue {} {}, 1", ir_type (optional.type, {}), optional.text)), inner };
        return { optional.text, inner };
    }

    // A double constant, written as its exact bits
    static std::string double_constant (double d) {
        return std::format ("0x{:016X}", std::bit_cast<uint64_t> (d));
    }

    Operand operator() (const Literal& node, const Expr& expr) {
        return literal (node.value, expr.type);
    }

    Operand literal (const Value& v, TypeRef type) {
        if (v.is_int())
            return { std::to_string (v.as_int()), type };
        if (v.is_double())
            return { double_constant (v.as_double()), type };
        if (v.is_bool())
            return { v.as_bool() ? "true" : "false", type };
        if (v.is_nil())
            return { "", type };
        return { string_constant (v.as_string()->view()), type };
    }

    // A string literal, made once however many times it's written: a
    // constant holding its length and then its bytes
    std::string string_constant (std::string_view text) {
        auto [it, added] = _strings.try_emplace (std::string (text));
        if (! added)
            return it->second;
        it->second = "@lui.s." + std::to_string (_strings.size() - 1);
        std::string bytes;
        for (const unsigned char c : text) {
            if (c >= ' ' && c <= '~' && c != '"' && c != '\\')
                bytes += static_cast<char> (c);
            else
                bytes += std::format ("\\{:02X}", c);
        }
        // The bytes end with a '\0' that the length doesn't count, for C
        const auto string_type = std::format ("{{ i64, [{} x i8] }}", text.size() + 1);
        const auto object_type = std::format ("{{ {{ ptr, ptr, i64, i64 }}, {} }}", string_type);
        _constants += std::format ("{0}.object = private constant {1} {{ {2}, {3} {{ i64 {4}, [{5} x i8] c\"{6}\\00\" }} }}, align 8\n"
                                   "{0} = private alias {3}, getelementptr inbounds ({1}, ptr {0}.object, i32 0, i32 1)\n",
                                   it->second,
                                   object_type,
                                   permanent_header,
                                   string_type,
                                   text.size(),
                                   text.size() + 1,
                                   bytes);
        return it->second;
    }

    Operand operator() (const Variable& node, const Expr& expr) {
        if (node.constant != nullptr) // a built-in module's constant
            return literal (*node.constant, expr.type);
        switch (node.binding.kind) {
            case Binding::local:
            case Binding::local_cell:
                return convert (read_local (*find_local (node.name)), expr.type);
            case Binding::capture: {
                const TypeRef type = _fn.captures.at (node.binding.slot);
                const auto value   = emit_value (std::format ("load {}, ptr {}", ir_type (type, expr.where), capture_address ("%closure", node.binding.slot)));
                return convert ({ value, type }, expr.type);
            }
            case Binding::capture_cell: {
                const TypeRef type = _fn.captures.at (node.binding.slot);
                const auto cell    = emit_value ("load ptr, ptr " + capture_address ("%closure", node.binding.slot));
                return convert ({ emit_value (std::format ("load {}, ptr {}", ir_type (type, expr.where), cell)), type }, expr.type);
            }
            case Binding::global:
                break;
        }
        // A variable is read as the type it's stored as, then made into the
        // type the checker gave this read, which is narrower when it has
        // worked out that an optional isn't nil here
        if (const auto constant = _constant_globals.find (node.name); constant != _constant_globals.end())
            return { constant->second, expr.type };
        const auto it = _globals.find (node.name);
        if (it == _globals.end())
            unsupported (expr.where, "a built-in function used as a value");
        const auto ir    = ir_type (it->second, expr.where);
        const auto value = emit_value (std::format ("load {}, ptr @{}{}", ir, global_name (node.name), tbaa (ir)));
        return convert ({ value, it->second }, expr.type);
    }

    Operand operator() (const Unary& node, const Expr& expr) {
        const auto operand = expression (*node.operand);
        switch (node.op) {
            case Token::kw_not:
                return { emit_value ("xor i1 " + operand.text + ", true"), expr.type };
            case Token::bit_not:
                return { emit_value ("xor i64 " + operand.text + ", -1"), expr.type };
            default: // Token::subtract
                if (operand.type->kind == Type::real)
                    return { emit_value ("fneg double " + operand.text), expr.type };
                return { emit_value ("sub i64 0, " + operand.text), expr.type };
        }
    }

    Operand operator() (const Logical& node, const Expr& expr) {
        // The right side is only worked out when it decides the result
        const bool is_and   = node.op == Token::kw_and;
        const auto right    = new_label (is_and ? "and.right" : "or.right");
        const auto after    = new_label (is_and ? "and.end" : "or.end");
        const auto lhs      = expression (*node.lhs);
        const auto lhs_from = _fn.block;
        end_block (is_and ? std::format ("br i1 {}, label %{}, label %{}", lhs.text, right, after)
                          : std::format ("br i1 {}, label %{}, label %{}", lhs.text, after, right));
        label (right);
        const auto rhs      = expression (*node.rhs);
        const auto rhs_from = _fn.block;
        end_block ("br label %" + after);
        label (after);
        return { emit_value (std::format ("phi i1 [ {}, %{} ], [ {}, %{} ]", is_and ? "false" : "true", lhs_from, rhs.text, rhs_from)), expr.type };
    }

    // Only the chosen branch is worked out. Each gives its value as the
    // conditional's type: an int as a double, or a string as a string?.
    Operand operator() (const Conditional& node, const Expr& expr) {
        const auto then_label      = new_label ("if.then");
        const auto otherwise_label = new_label ("if.else");
        const auto after           = new_label ("if.end");
        const auto test            = expression (*node.condition);
        end_block (std::format ("br i1 {}, label %{}, label %{}", test.text, then_label, otherwise_label));
        label (then_label);
        const auto then      = convert (expression (*node.then), expr.type);
        const auto then_from = _fn.block;
        end_block ("br label %" + after);
        label (otherwise_label);
        const auto otherwise      = convert (expression (*node.otherwise), expr.type);
        const auto otherwise_from = _fn.block;
        end_block ("br label %" + after);
        label (after);
        return { emit_value (std::format ("phi {} [ {}, %{} ], [ {}, %{} ]", ir_type (expr.type, expr.where), then.text, then_from, otherwise.text, otherwise_from)), expr.type };
    }

    Operand operator() (const Binary& node, const Expr& expr) {
        auto lhs = expression (*node.lhs);
        if (calls (node.rhs))
            root (lhs);
        auto rhs = expression (*node.rhs);

        switch (node.op) {
            case Token::equal:
            case Token::not_equal:
            case Token::less:
            case Token::less_equal:
            case Token::greater:
            case Token::greater_equal:
                return comparison (node.op, lhs, rhs, expr);
            default:
                return arithmetic (node.op, lhs, rhs, expr.type, expr.where);
        }
    }

    // An operator other than a comparison, giving a `type`
    Operand arithmetic (Token::Type op, Operand lhs, Operand rhs, TypeRef type, const SourceLocation& where) {
        if (op == Token::concat)
            return { emit_value (std::format ("call ptr @lui_concat(ptr {}, ptr {})", as_string (lhs), as_string (rhs))), type };

        const bool real = type->kind == Type::real;
        if (real) {
            lhs = convert (lhs, type);
            rhs = convert (rhs, type);
        }
        const auto both = lhs.text + ", " + rhs.text;
        switch (op) {
            case Token::add:
                return { emit_value ((real ? "fadd double " : "add i64 ") + both), type };
            case Token::subtract:
                return { emit_value ((real ? "fsub double " : "sub i64 ") + both), type };
            case Token::multiply:
                return { emit_value ((real ? "fmul double " : "mul i64 ") + both), type };
            case Token::divide: // always a double
                return { emit_value ("fdiv double " + both), type };
            case Token::modulo:
                if (real)
                    return { emit_value ("frem double " + both), type };
                return { emit_value ("call i64 @lui_remainder(i64 " + lhs.text + ", i64 " + rhs.text + ")"), type };
            case Token::bit_and:
                return { emit_value ("and i64 " + both), type };
            case Token::bit_or:
                return { emit_value ("or i64 " + both), type };
            case Token::bit_xor:
                return { emit_value ("xor i64 " + both), type };
            case Token::shift_left:
                return { emit_value ("call i64 @lui_shift_left(i64 " + lhs.text + ", i64 " + rhs.text + ")"), type };
            case Token::shift_right:
                return { emit_value ("call i64 @lui_shift_right(i64 " + lhs.text + ", i64 " + rhs.text + ")"), type };
            default:
                unsupported (where, "this operator");
        }
    }

    // A string, or a number as text, for .. to join. A number's text goes
    // in a buffer on the stack, since it's only needed until it's joined.
    std::string as_string (const Operand& value) {
        if (value.type->kind != Type::integer && value.type->kind != Type::real)
            return value.text;
        const auto buffer = tmp();
        _fn.allocas += std::format ("  {} = alloca [48 x i8], align 8\n", buffer);
        if (value.type->kind == Type::integer)
            emit (std::format ("call void @lui_int_string(ptr {}, i64 {})", buffer, value.text));
        else
            emit (std::format ("call void @lui_double_string(ptr {}, double {})", buffer, value.text));
        return buffer;
    }

    // == or != where either side is an optional or nil. Two nils are equal,
    // nil and a value aren't, and two values compare as values do.
    Operand optional_equality (bool equal, const Operand& lhs, const Operand& rhs, const Expr& expr) {
        const bool l_nil = lhs.type->kind == Type::nil;
        const bool r_nil = rhs.type->kind == Type::nil;
        if (l_nil && r_nil)
            return { equal ? "true" : "false", expr.type };
        if (l_nil || r_nil) {
            const auto has = has_value (l_nil ? rhs : lhs);
            return { equal ? emit_value ("xor i1 " + has + ", true") : has, expr.type };
        }

        // Each side's flag, and its value. A string that's nil is compared as
        // an empty string, so the comparison has something to read; the flags
        // decide the result then anyway.
        const auto side = [&] (const Operand& v) -> std::pair<std::string, Operand> {
            if (v.type->kind != Type::optional)
                return { "true", v };
            const auto has = has_value (v);
            auto value     = unwrap (v);
            if (value.type->kind == Type::string)
                value.text = emit_value (std::format ("select i1 {}, ptr {}, ptr @lui.string.empty", has, value.text));
            return { has, value };
        };
        const auto [l_has, l_value] = side (lhs);
        const auto [r_has, r_value] = side (rhs);
        const auto values_equal     = comparison (Token::equal, l_value, r_value, expr).text;

        // Equal when both are nil, or both hold equal values
        const auto same_flag = emit_value (std::format ("icmp eq i1 {}, {}", l_has, r_has));
        const auto l_nil_now = emit_value ("xor i1 " + l_has + ", true");
        const auto either    = emit_value (std::format ("or i1 {}, {}", l_nil_now, values_equal));
        const auto result    = emit_value (std::format ("and i1 {}, {}", same_flag, either));
        return { equal ? result : emit_value ("xor i1 " + result + ", true"), expr.type };
    }

    Operand comparison (Token::Type op, Operand lhs, Operand rhs, const Expr& expr) {
        const auto lk = lhs.type->kind;
        const auto rk = rhs.type->kind;
        if (lk == Type::nil || rk == Type::nil || lk == Type::optional || rk == Type::optional)
            return optional_equality (op == Token::equal, lhs, rhs, expr);
        static const std::map<Token::Type, const char*> signed_predicates {
            { Token::equal, "eq" }, { Token::not_equal, "ne" }, { Token::less, "slt" }, { Token::less_equal, "sle" }, { Token::greater, "sgt" }, { Token::greater_equal, "sge" }
        };
        // Two strings, compared by the runtime: order is -1, 0 or 1
        if (lk == Type::string) {
            const auto order = emit_value (std::format ("call i32 @lui_string_compare(ptr {}, ptr {})", lhs.text, rhs.text));
            return { emit_value (std::format ("icmp {} i32 {}, 0", signed_predicates.at (op), order)), expr.type };
        }
        // Two functions are the same function value when they're the same
        // closure, and two tables are the same table when they're one object
        if (lk == Type::function || lk == Type::array || lk == Type::map || lk == Type::record || lk == Type::object || lk == Type::interface_ || lk == Type::opaque)
            return { emit_value (std::format ("icmp {} ptr {}, {}", op == Token::equal ? "eq" : "ne", lhs.text, rhs.text)), expr.type };

        // Two ints, or two bools
        if (lk == rk && lk != Type::real)
            return { emit_value (std::format ("icmp {} {} {}, {}", signed_predicates.at (op), lk == Type::boolean ? "i1" : "i64", lhs.text, rhs.text)), expr.type };

        // Two doubles. A comparison with NaN is false, except !=.
        if (lk == Type::real && rk == Type::real) {
            static const std::map<Token::Type, const char*> predicates {
                { Token::equal, "oeq" }, { Token::not_equal, "une" }, { Token::less, "olt" }, { Token::less_equal, "ole" }, { Token::greater, "ogt" }, { Token::greater_equal, "oge" }
            };
            return { emit_value (std::format ("fcmp {} double {}, {}", predicates.at (op), lhs.text, rhs.text)), expr.type };
        }

        // An int and a double, compared exactly by the runtime. With the
        // double first, the comparison is turned around.
        if (lk == Type::real) {
            std::swap (lhs, rhs);
            switch (op) {
                case Token::less:
                    op = Token::greater;
                    break;
                case Token::less_equal:
                    op = Token::greater_equal;
                    break;
                case Token::greater:
                    op = Token::less;
                    break;
                case Token::greater_equal:
                    op = Token::less_equal;
                    break;
                default:
                    break;
            }
        }
        const auto order = emit_value (std::format ("call i32 @lui_compare_int_double(i64 {}, double {})", lhs.text, rhs.text));
        // order is -1, 0 or 1, or 2 when the double is NaN
        static const std::map<Token::Type, std::string> tests {
            { Token::equal, "icmp eq i32 {}, 0" }, { Token::not_equal, "icmp ne i32 {}, 0" }, { Token::less, "icmp eq i32 {}, -1" }, { Token::less_equal, "icmp sle i32 {}, 0" }, { Token::greater, "icmp eq i32 {}, 1" }, { Token::greater_equal, "icmp ule i32 {}, 1" }
        };
        return { emit_value (std::vformat (tests.at (op), std::make_format_args (order))), expr.type };
    }

    Operand operator() (const Call& node, const Expr& expr) {
        if (node.builtin != nullptr)
            unsupported (expr.where, "'" + node.builtin->name + "', a built-in module's function,");
        if (node.constructs != nullptr)
            return construct (node, expr);
        if (node.method != nullptr)
            return call_method (node, expr);
        if (node.interface_method >= 0)
            return call_interface (node, expr);
        if (node.external != nullptr)
            return call_external (node, expr);
        if (node.c_function != nullptr)
            return call_c_function (node, expr);
        if (node.callee->type->kind == Type::builtin) {
            if (node.callee->type->name == "print")
                return print (node);
            if (node.gc)
                return gc (node, expr);
            if (node.callee->type->name != "len")
                return string_function (node, expr);
            // len: a fixed-size array's is a constant, and a string's, and an
            // array's, is the first thing in it
            if (node.fixed_length != 0)
                return { std::to_string (node.fixed_length), expr.type };
            const auto value = expression (*node.args[0]);
            return { emit_value ("load i64, ptr " + value.text), expr.type };
        }

        // The function's code is the first thing in its closure, and takes
        // the closure first. The closure is kept in the frame while an
        // argument calls a function.
        const TypeRef type = node.callee->type;
        const auto closure = expression (*node.callee);
        if (later_calls (node, 0))
            root (closure);
        const auto code = emit_value ("load ptr, ptr " + closure.text);
        return emit_call (code, "ptr " + closure.text + call_arguments (node, type->items, 0), type->result, expr.where);
    }

    // Whether an argument from `first` on calls a function
    static bool later_calls (const Call& node, std::size_t first) {
        return std::any_of (node.args.begin() + static_cast<std::ptrdiff_t> (first), node.args.end(), [] (const ExprPtr& arg) { return calls (arg); });
    }

    // A call's arguments, each converted to the parameter that takes it,
    // as `, type value` for each: the parameters from `skipped` on take
    // them. Each is kept in the frame while a later one calls a function.
    std::string call_arguments (const Call& node, const std::vector<TypeRef>& params, std::size_t skipped) {
        std::string args;
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const TypeRef param = params[skipped + i];
            const auto arg      = convert (expression (*node.args[i]), param);
            if (later_calls (node, i + 1))
                root (arg);
            args += std::format (", {} {}", ir_type (param, node.args[i]->where), arg.text);
        }
        return args;
    }

    Operand emit_call (const std::string& code, const std::string& args, TypeRef result, const SourceLocation& where) {
        const auto call = std::format ("call {} {}({})", ir_type (result, where), code, args);
        if (result->kind == Type::none) {
            emit (call);
            return { "", result };
        }
        return { emit_value (call), result };
    }

    // Objects

    // `Name (...)`: calls the class's constructor, which init's arguments
    // are given to
    Operand construct (const Call& node, const Expr& expr) {
        const TypeRef type = node.callee->type;
        std::string args;
        if (node.method != nullptr) {
            args = call_arguments (node, _methods.at (node.method).type->items, 1);
            if (! args.empty())
                args.erase (0, 2); // the ", " before the first
        }
        return emit_call ("@" + constructor_name (*node.constructs), args, type, expr.where);
    }

    // `object.name (...)`: a call of the method's code, with the object
    // after the closure. It's direct, unless a class that extends the
    // object's class overrides the method: then the method is found in the
    // method table the object starts with. A method captures nothing, so
    // its closure is a constant, which its code never reads.
    Operand call_method (const Call& node, const Expr& expr) {
        const Method& method = _methods.at (node.method);
        const auto self      = expression (*std::get<Index> (node.callee->node).object);
        if (later_calls (node, 0))
            root (self);
        if (node.slot >= 0 && overridden (*class_of (self.type), node.slot)) {
            const auto table = emit_value ("load ptr, ptr " + self.text);
            const auto entry = emit_value (std::format ("getelementptr ptr, ptr {}, i64 {}", table, _selectors.size() + static_cast<std::size_t> (node.slot)));
            const auto code  = emit_value ("load ptr, ptr " + entry);
            const auto args  = "ptr null, ptr " + self.text + call_arguments (node, method.type->items, 1);
            return emit_call (code, args, method.type->result, expr.where);
        }
        const auto args = std::format ("ptr {}, ptr {}", closure_constant (method.code), self.text) + call_arguments (node, method.type->items, 1);
        return emit_call ("@" + method.code, args, method.type->result, expr.where);
    }

    const ClassDecl* class_of (TypeRef object) const {
        return *std::ranges::find_if (_classes, [&] (const ClassDecl* node) { return node->type == object; });
    }

    // Whether a class that extends `seen` has another method at `slot` of
    // its method table. The program is compiled whole, so every class there
    // is, is known.
    bool overridden (const ClassDecl& seen, int32_t slot) const {
        const auto at = static_cast<std::size_t> (slot);
        for (const ClassDecl* other : _classes) {
            for (const ClassDecl* above = other->extends; above != nullptr; above = above->extends) {
                if (above == &seen && other->table[at] != seen.table[at])
                    return true;
            }
        }
        return false;
    }

    // A class's method table, a constant array of pointers. An object points
    // at the methods interfaces list, one place for each name and type in
    // the program: the class's method, or null where it has none. After
    // them are its own methods, each at its place in the table. Before them
    // is the class's depth, 0 for a class that extends none, and before
    // that its bases, nearest first: the class itself, the class it
    // extends, and so on to the top. So the base at depth k is always k + 2
    // entries before where the object points, whatever its class, which is
    // what `as` reads.
    void method_table (const ClassDecl& node) {
        const auto bases = lineage (node);
        std::string entries;
        for (const ClassDecl* base : bases)
            entries += std::format ("ptr @{}, ", table_name (*base));
        entries += std::format ("ptr inttoptr (i64 {} to ptr)", bases.size() - 1);
        for (const auto& [name, type] : _selectors) {
            const auto it  = std::ranges::find (node.type->methods, name);
            const bool has = it != node.type->methods.end() && node.type->method_types[static_cast<std::size_t> (it - node.type->methods.begin())] == type;
            entries += has ? ", ptr @" + _methods.at (node.table[static_cast<std::size_t> (it - node.type->methods.begin())]).code : std::string (", ptr null");
        }
        for (const Function* method : node.table)
            entries += ", ptr @" + _methods.at (method).code;
        _module += std::format ("@{} = internal constant [{} x ptr] [{}]\n\n", table_name (node), bases.size() + 1 + _selectors.size() + node.table.size(), entries);
    }

    // Whether a class has every method of an interface, with the same names
    // and types
    static bool satisfies (TypeRef object, TypeRef interface) {
        for (std::size_t i = 0; i < interface->methods.size(); ++i) {
            const auto it = std::ranges::find (object->methods, interface->methods[i]);
            if (it == object->methods.end() || object->method_types[static_cast<std::size_t> (it - object->methods.begin())] != interface->method_types[i])
                return false;
        }
        return true;
    }

    // `value.name (...)` on an interface's value, which is the object: a
    // call of the code at the method's place in the object's method table.
    // When every class that can be used as the interface runs the same
    // code for it, the call is of that code, directly.
    Operand call_interface (const Call& node, const Expr& expr) {
        const auto& index       = std::get<Index> (node.callee->node);
        const TypeRef interface = base (index.object->type);
        const auto method       = static_cast<std::size_t> (node.interface_method);
        const TypeRef type      = interface->method_types[method];
        const auto self         = expression (*index.object);
        if (later_calls (node, 0))
            root (self);
        std::set<const Function*> runs;
        for (const ClassDecl* other : _classes) {
            if (satisfies (other->type, interface)) {
                const auto it = std::ranges::find (other->type->methods, interface->methods[method]);
                runs.insert (other->table[static_cast<std::size_t> (it - other->type->methods.begin())]);
            }
        }
        const auto args = call_arguments (node, type->items, 0);
        if (runs.size() == 1) {
            const auto& code = _methods.at (*runs.begin()).code;
            return emit_call ("@" + code, std::format ("ptr {}, ptr {}", closure_constant (code), self.text) + args, type->result, expr.where);
        }
        const std::pair<std::string, TypeRef> selector { interface->methods[method], type };
        const auto place = std::ranges::find (_selectors, selector) - _selectors.begin();
        const auto table = emit_value ("load ptr, ptr " + self.text);
        const auto entry = emit_value (std::format ("getelementptr ptr, ptr {}, i64 {}", table, place));
        const auto code  = emit_value ("load ptr, ptr " + entry);
        return emit_call (code, "ptr null, ptr " + self.text + args, type->result, expr.where);
    }

    // A class and each class above it, nearest first
    static std::vector<const ClassDecl*> lineage (const ClassDecl& node) {
        std::vector<const ClassDecl*> bases;
        for (const ClassDecl* at = &node; at != nullptr; at = at->extends)
            bases.push_back (at);
        return bases;
    }

    static std::string table_name (const ClassDecl& node) { return "lui.table." + node.name; }

    // Where an object of the class points into its method table: at the
    // first method, after the bases and the depth
    static std::string methods_of (const ClassDecl& node) {
        const auto size = lineage (node).size();
        return std::format ("getelementptr (ptr, ptr @{}, i64 {})", table_name (node), size + 1);
    }

    // `value as Class`: the object if its method table names the class at
    // the class's depth, otherwise null; null for null. The depth is checked
    // first, since a class higher up has fewer bases to read.
    Operand operator() (const Conversion& node, const Expr& expr) {
        const auto value = expression (*node.value);
        // An interface's value converted to a class no object of which can
        // be used as one, since neither it nor any class that extends it has
        // the interface's methods
        if (! _tabled.contains (node.to->type))
            return { "null", expr.type };
        const auto depth    = lineage (*node.to).size() - 1;
        const auto check    = new_label ("as.check");
        const auto base     = new_label ("as.base");
        const auto after    = new_label ("as.end");
        const bool optional = node.value->type->kind == Type::optional;
        std::string incoming;
        if (optional) {
            const auto is_nil = emit_value (std::format ("icmp eq ptr {}, null", value.text));
            incoming          = std::format ("[ null, %{} ], ", _fn.block);
            end_block (std::format ("br i1 {}, label %{}, label %{}", is_nil, after, check));
        } else {
            end_block ("br label %" + check);
        }
        label (check);
        const auto table      = emit_value ("load ptr, ptr " + value.text);
        const auto depth_slot = emit_value (std::format ("getelementptr ptr, ptr {}, i64 -1", table));
        const auto own_depth  = emit_value (std::format ("ptrtoint ptr {} to i64", emit_value ("load ptr, ptr " + depth_slot)));
        const auto deep       = emit_value (std::format ("icmp uge i64 {}, {}", own_depth, depth));
        incoming += std::format ("[ null, %{} ], ", _fn.block);
        end_block (std::format ("br i1 {}, label %{}, label %{}", deep, base, after));
        label (base);
        const auto base_slot = emit_value (std::format ("getelementptr ptr, ptr {}, i64 -{}", table, depth + 2));
        const auto named     = emit_value ("load ptr, ptr " + base_slot);
        const auto same      = emit_value (std::format ("icmp eq ptr {}, @{}", named, table_name (*node.to)));
        const auto result    = emit_value (std::format ("select i1 {}, ptr {}, ptr null", same, value.text));
        incoming += std::format ("[ {}, %{} ]", result, _fn.block);
        end_block ("br label %" + after);
        label (after);
        return { emit_value ("phi ptr " + incoming), expr.type };
    }

    static std::string constructor_name (const ClassDecl& node) { return "lui.new." + node.name; }

    // A class's constructor: it makes the object, gives each field its
    // starting value, the top class's first and each class's in the order
    // they're written, then calls the class's init, or the one it
    // inherits, with its own arguments. The object is a record, with its
    // fields in the same order, after its method table if it has one.
    void constructor (const ClassDecl& node) {
        const TypeRef type = node.type;
        const Method* init = node.init != nullptr ? &_methods.at (node.init) : nullptr;

        auto outer = std::exchange (_fn, FunctionState {});
        _fn.result = type;
        _fn.scopes.emplace_back();
        std::string params, args;
        if (init != nullptr) {
            for (std::size_t i = 1; i < init->type->items.size(); ++i) {
                const Operand param { "%p" + std::to_string (i), init->type->items[i] };
                params += std::format ("{}{} {}", i > 1 ? ", " : "", ir_type (param.type, {}), param.text);
                args += std::format (", {} {}", ir_type (param.type, {}), param.text);
                root (param); // kept while the starting values are worked out
            }
        }
        safe_point();
        const auto ir     = record_ir (type, {});
        const auto object = emit_value (std::format ("call ptr @lui_alloc(i64 {}, ptr {})", size_of (ir), record_layout (type, ir)));
        root ({ object, type });
        if (_tabled.contains (type))
            emit (std::format ("store ptr {}, ptr {}", methods_of (node), object));
        const auto classes = lineage (node);
        std::size_t i      = 0;
        for (auto at = classes.rbegin(); at != classes.rend(); ++at) {
            for (const auto& written : (*at)->fields) {
                if (written.value == nullptr) {
                    ++i; // zero until init sets it, before anything reads it
                    continue;
                }
                const auto value = convert (expression (*written.value), type->items[i]);
                const auto field = emit_value (std::format ("getelementptr {}, ptr {}, i32 0, i32 {}", ir, object, first_field (type) + i));
                emit (std::format ("store {} {}, ptr {}", ir_type (type->items[i], {}), value.text, field));
                ++i;
            }
        }
        if (init != nullptr)
            emit (std::format ("call void @{}(ptr {}, ptr {}{})", init->code, closure_constant (init->code), object, args));
        emit_return ("ret ptr " + object);
        end_function (std::format ("define internal ptr @{}({}) {{\n", constructor_name (node), params));
        _fn = std::move (outer);
    }

    // How a value of a Lui type, converted as `c` says, is given to C or
    // taken from it. A bool is an i1 that C sees as a byte holding 0 or 1,
    // which zeroext says, and a string or a pointer is a ptr, with nil as
    // null.
    std::string c_ir_type (TypeRef type, CType c, const SourceLocation& where) {
        if (c != CType::same)
            return c_number_ir (c) + c_extension (c, " ");
        if (type->kind == Type::boolean)
            return "i1 zeroext";
        if (type->kind == Type::optional || type->kind == Type::string || type->kind == Type::opaque || type->kind == Type::array || type->kind == Type::fixed)
            return "ptr";
        return ir_type (type, where);
    }

    // The IR type of one of C's number types
    static std::string c_number_ir (CType c) {
        switch (c) {
            case CType::int8:
            case CType::uint8:
                return "i8";
            case CType::int16:
            case CType::uint16:
                return "i16";
            case CType::int32:
            case CType::uint32:
                return "i32";
            default:
                return "float";
        }
    }

    // How C widens an 8 or 16 bit int it's given or gives: by its sign or
    // with zeros, after `space` (before it, for a result)
    static std::string c_extension (CType c, const std::string& space) {
        if (c == CType::int8 || c == CType::int16)
            return space == " " ? " signext" : "signext ";
        if (c == CType::uint8 || c == CType::uint16)
            return space == " " ? " zeroext" : "zeroext ";
        return {};
    }

    static bool c_signed (CType c) { return c == CType::int8 || c == CType::int16 || c == CType::int32; }

    // A value of one of C's types, as Lui code sees it: an int widened to
    // 64 bits, or a float to a double
    std::string from_c (const std::string& value, CType c) {
        if (c == CType::same)
            return value;
        if (c == CType::float32)
            return emit_value ("fpext float " + value + " to double");
        return emit_value (std::format ("{} {} {} to i64", c_signed (c) ? "sext" : "zext", c_number_ir (c), value));
    }

    // A Lui int or double as one of C's types: an int cut to its bits, or a
    // double rounded to a float
    std::string to_c (const std::string& value, CType c) {
        if (c == CType::same)
            return value;
        if (c == CType::float32)
            return emit_value ("fptrunc double " + value + " to float");
        return emit_value (std::format ("trunc i64 {} to {}", value, c_number_ir (c)));
    }

    // How a table keeps one of its values: an array of one of C's types
    // keeps C's type, and anything else the value's own IR type
    static CType storage (TypeRef table) {
        return (table->kind == Type::array || table->kind == Type::fixed) && c_is_number (table->storage) ? table->storage : CType::same;
    }
    static std::string stored_ir (TypeRef table, const Expr& key) {
        if (storage (table) != CType::same)
            return c_number_ir (storage (table));
        if (table->kind == Type::fixed && table->items[0]->kind == Type::c_struct)
            return std::format ("[{} x i8]", table->element_bytes()); // a struct, in place
        return ir_type (element_type (table, key), key.where);
    }

    // A C function's symbol, declared the first time it's used
    std::string declare_extern (const ExternFunction& function, const SourceLocation& where) {
        const auto symbol = std::format ("@\"{}\"", function.symbol);
        if (_externs_declared.insert (function.symbol).second) {
            const TypeRef type = function.type;
            std::string params;
            for (std::size_t i = 0; i < type->items.size(); ++i)
                params += (i > 0 ? ", " : "") + c_ir_type (type->items[i], function.c_params[i], where);
            _extern_declarations += std::format ("declare {} {}({})\n", c_result_ir (function, where), symbol, params);
        }
        return symbol;
    }

    std::string c_result_ir (const ExternFunction& function, const SourceLocation& where) {
        return c_result_ir (function.type->result, function.c_result, where);
    }

    std::string c_result_ir (TypeRef result, CType c_result, const SourceLocation& where) {
        if (result->kind == Type::boolean)
            return "zeroext i1";
        if (c_result != CType::same)
            return c_extension (c_result, "") + c_number_ir (c_result);
        return c_ir_type (result, c_result, where);
    }

    // A C function: a direct call, as C makes it. A string is passed as the
    // address of its bytes, which end with a '\0', and a pointer as it is,
    // with nil as NULL. An int is cut to 32 bits for an int32 or uint32,
    // and a double rounded to a float, and the other way for a result.
    Operand call_external (const Call& node, const Expr& expr) {
        const ExternFunction& function = *node.external;
        const auto symbol              = declare_extern (function, expr.where);
        return call_c (node, expr, symbol, function.type->items, function.c_params, function.type->result, function.c_result, &function.callbacks, "the C function '" + function.symbol + "'");
    }

    // A call through a C function's address: an indirect call, made the
    // same way
    Operand call_c_function (const Call& node, const Expr& expr) {
        const Type& type    = *node.c_function;
        const auto function = expression (*node.callee);
        return call_c (node, expr, function.text, type.items, type.c_fields, type.result, type.storage, nullptr, "this C function");
    }

    // Calls the C function `function`, which takes `params`, converted as
    // c_params says, and gives result_type, converted as c_result says.
    // `callbacks` says which parameters take a Lui function for C to call,
    // if any do. `name` is what an error calls it.
    //
    // C can call Lui functions while it runs, which can collect, so each
    // object given to C is kept in the frame until it returns.
    Operand call_c (const Call& node, const Expr& expr, const std::string& function, const std::vector<TypeRef>& params, const std::vector<CType>& c_params, TypeRef result_type, CType c_result, const std::vector<const Type*>* callbacks, const std::string& name) {
        std::string args;
        const auto separator = [&] { return args.empty() ? "" : ", "; };
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const TypeRef param = params[i];
            auto arg            = expression (*node.args[i]);
            if (arg.type->in_place()) { // where it's stored
                args += std::format ("{}ptr {}", separator(), arg.text);
                continue;
            }
            arg = convert (arg, param);
            root (arg);
            if (callbacks != nullptr && (*callbacks)[i] != nullptr) {
                // The function that runs it, then the handle it's given:
                // two nulls for nil
                const auto runs   = callback_function (*(*callbacks)[i], expr.where);
                const auto handle = emit_value ("call ptr @lui_callback(ptr " + arg.text + ")");
                const auto code   = param->kind == Type::optional ? emit_value (std::format ("select i1 {}, ptr {}, ptr null", emit_value ("icmp ne ptr " + arg.text + ", null"), runs)) : runs;
                args += std::format ("{}ptr {}, ptr {}", separator(), code, handle);
                continue;
            }
            if (base (param)->kind == Type::string) {
                // The bytes are 8 past the start, after the length; nil stays NULL
                const auto bytes = emit_value (std::format ("getelementptr i8, ptr {}, i64 8", arg.text));
                arg.text         = param->kind == Type::optional ? emit_value (std::format ("select i1 {}, ptr {}, ptr null", emit_value ("icmp ne ptr " + arg.text + ", null"), bytes)) : bytes;
            } else if (param->kind == Type::array) {
                // The address of its first element
                arg.text = emit_value ("load ptr, ptr " + emit_value ("getelementptr i8, ptr " + arg.text + ", i64 16"));
            } else {
                arg.text = to_c (arg.text, c_params[i]);
            }
            args += std::format ("{}{} {}", separator(), c_ir_type (param, c_params[i], expr.where), arg.text);
        }
        const auto call = std::format ("call {} {}({})", c_result_ir (result_type, c_result, expr.where), function, args);
        if (result_type->kind == Type::none) {
            emit (call);
            return { "", result_type };
        }
        auto value = emit_value (call);
        if (c_result != CType::same)
            return { from_c (value, c_result), result_type };
        if (base (result_type)->kind == Type::opaque || base (result_type)->kind == Type::string)
            return from_c_pointer (value, result_type, name + " gave NULL, but its result isn't optional: declare it as " + TypeTable::describe_optional (result_type) + " if it can");
        return { value, result_type };
    }

    // The function C calls to run a Lui function, called as `c_type` says,
    // with the handle lui_callback gave first: one for each way of calling.
    // It reads the closure from the handle, and does nothing once the
    // closure has been collected.
    std::string callback_function (const Type& c_type, const SourceLocation& where) {
        if (const auto it = _callbacks.find (&c_type); it != _callbacks.end())
            return it->second;
        const auto name = std::format ("@lui.callback.{}", _callbacks.size());
        _callbacks.emplace (&c_type, name);

        auto outer         = std::exchange (_fn, FunctionState {});
        _fn.result         = c_type.result;
        const auto result  = c_result_ir (c_type.result, c_type.storage, where);
        const auto plain   = result.substr (result.rfind (' ') + 1); // without zeroext or signext
        std::string params = "ptr %data";
        for (std::size_t i = 0; i < c_type.items.size(); ++i)
            params += std::format (", {} %p{}", c_ir_type (c_type.items[i], c_type.c_fields[i], where), i);

        const auto closure = emit_value ("load ptr, ptr %data");
        const auto alive   = new_label ("callback.alive");
        const auto gone    = new_label ("callback.gone");
        end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne ptr " + closure + ", null"), alive, gone));
        label (gone);
        end_block (c_type.result->kind == Type::none ? "ret void" : "ret " + plain + " zeroinitializer");
        label (alive);

        std::string args = "ptr " + closure;
        for (std::size_t i = 0; i < c_type.items.size(); ++i) {
            const TypeRef type = c_type.items[i];
            const CType c      = c_type.c_fields[i];
            std::string value  = "%p" + std::to_string (i);
            if (c != CType::same)
                value = from_c (value, c);
            else if (base (type)->kind == Type::opaque || base (type)->kind == Type::string)
                value = from_c_pointer (value, type, "C gave NULL as argument " + std::to_string (i + 1) + " of a function it calls, but it isn't optional: declare it as " + TypeTable::describe_optional (type) + " if it can").text;
            args += std::format (", {} {}", ir_type (type, where), value);
        }
        const auto code = emit_value ("load ptr, ptr " + closure);
        const auto call = std::format ("call {} {}({})", ir_type (c_type.result, where), code, args);
        if (c_type.result->kind == Type::none) {
            emit (call);
            end_block ("ret void");
        } else {
            std::string value = emit_value (call);
            if (c_type.storage != CType::same)
                value = to_c (value, c_type.storage);
            else if (base (c_type.result)->kind == Type::string) {
                // The bytes are 8 past the start, after the length; nil stays NULL
                const auto bytes = emit_value (std::format ("getelementptr i8, ptr {}, i64 8", value));
                value            = c_type.result->kind == Type::optional ? emit_value (std::format ("select i1 {}, ptr {}, ptr null", emit_value ("icmp ne ptr " + value + ", null"), bytes)) : bytes;
            }
            end_block (std::format ("ret {} {}", plain, value));
        }
        end_function (std::format ("define internal {} {}({}) {{\n", result, name, params));
        _fn = std::move (outer);
        return name;
    }

    // A pointer or a string from C as Lui code sees it: NULL is an error,
    // with `message`, unless the type is optional, and a string is copied
    Operand from_c_pointer (std::string value, TypeRef type, const std::string& message) {
        if (type->kind != Type::optional) {
            const auto given  = new_label ("c.given");
            const auto absent = new_label ("c.null");
            end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne ptr " + value + ", null"), given, absent));
            label (absent);
            emit ("call void @lui_error_string(ptr " + string_constant (message) + ")");
            end_block ("unreachable");
            label (given);
        }
        // A copy of a C string, or nil for NULL
        if (base (type)->kind == Type::string)
            value = emit_value ("call ptr @lui_c_string(ptr " + value + ")");
        return { value, type };
    }

    // A struct's field, read through the address of the struct: a field
    // that's a struct or a fixed-size array itself is its address
    Operand load_field (const Operand& object, uint32_t field, const SourceLocation& where) {
        const Type& c_struct = *object.type->c_struct_type();
        const TypeRef type   = c_struct.items[field];
        const CType c        = c_struct.c_fields[field];
        const auto address   = emit_value (std::format ("getelementptr i8, ptr {}, i64 {}", object.text, c_struct.offsets[field]));
        if (type->in_place())
            return { address, type };
        if (c != CType::same)
            return { from_c (emit_value (std::format ("load {}, ptr {}", c_number_ir (c), address)), c), type };
        if (type->kind == Type::boolean)
            return { emit_value ("icmp ne i8 " + emit_value ("load i8, ptr " + address) + ", 0"), type };
        if (type->is_number())
            return { emit_value (std::format ("load {}, ptr {}", ir_type (type, where), address)), type };
        return from_c_pointer (emit_value ("load ptr, ptr " + address), type, "the field '" + c_struct.fields[field] + "' of " + TypeTable::describe (&c_struct) + " holds NULL, but it isn't optional: declare it as " + TypeTable::describe_optional (type) + " if it can");
    }

    // Stores a struct's field. A string is stored as the address of its
    // bytes, and nil as NULL.
    void store_field (const Operand& object, uint32_t field, Operand value) {
        const Type& c_struct = *object.type->c_struct_type();
        const TypeRef type   = c_struct.items[field];
        const CType c        = c_struct.c_fields[field];
        const auto address   = emit_value (std::format ("getelementptr i8, ptr {}, i64 {}", object.text, c_struct.offsets[field]));
        value                = convert (value, type);
        if (c != CType::same)
            emit (std::format ("store {} {}, ptr {}", c_number_ir (c), to_c (value.text, c), address));
        else if (type->kind == Type::boolean)
            emit (std::format ("store i8 {}, ptr {}", emit_value ("zext i1 " + value.text + " to i8"), address));
        else if (type->is_number())
            emit (std::format ("store {} {}, ptr {}", ir_type (type, {}), value.text, address));
        else if (base (type)->kind == Type::string) {
            // The bytes are 8 past the start, after the length; nil stays NULL
            const auto bytes = emit_value (std::format ("getelementptr i8, ptr {}, i64 8", value.text));
            const auto text  = type->kind == Type::optional ? emit_value (std::format ("select i1 {}, ptr {}, ptr null", emit_value ("icmp ne ptr " + value.text + ", null"), bytes)) : bytes;
            emit (std::format ("store ptr {}, ptr {}", text, address));
        } else
            emit (std::format ("store ptr {}, ptr {}", value.text, address));
    }

    // gc (value, free) gives the runtime the pointer and the C function
    // that frees it, and gc (value, nil) takes it back. A nil value is null,
    // which the runtime leaves alone.
    // A built-in string function: a call to the runtime's function of the
    // same name, which checks its arguments' values
    Operand string_function (const Call& node, const Expr& expr) {
        std::vector<TypeRef> params;
        for (const auto& arg : node.args)
            params.push_back (arg->type);
        const auto& name = node.callee->type->name;
        return emit_call ("@lui_" + name, call_arguments (node, params, 0).substr (2), expr.type, expr.where);
    }

    Operand gc (const Call& node, const Expr& expr) {
        const auto value       = expression (*node.args[0]);
        const std::string free = node.finalizer != nullptr ? declare_extern (*node.finalizer, expr.where) : "null";
        emit (std::format ("call void @lui_gc_finalize(ptr {}, ptr {})", value.text, free));
        return { value.text, expr.type };
    }

    Operand print (const Call& node) {
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            if (i > 0)
                emit ("call void @lui_print_tab()");
            print_value (expression (*node.args[i]), node.args[i]->where);
        }
        emit ("call void @lui_print_newline()");
        return { "", nullptr };
    }

    // Prints one value as print shows it
    void print_value (const Operand& arg, const SourceLocation& where) {
        switch (arg.type->kind) {
            case Type::integer:
                emit ("call void @lui_print_int(i64 " + arg.text + ")");
                break;
            case Type::real:
                emit ("call void @lui_print_double(double " + arg.text + ")");
                break;
            case Type::boolean:
                emit ("call void @lui_print_bool(i1 " + arg.text + ")");
                break;
            case Type::nil:
                emit ("call void @lui_print_nil()");
                break;
            case Type::string:
                emit ("call void @lui_print_string(ptr " + arg.text + ")");
                break;
            case Type::array:
            case Type::map:
            case Type::record:
            case Type::object:
            case Type::interface_:
                emit ("call void @lui_print_table(ptr " + arg.text + ")");
                break;
            case Type::opaque:
                emit ("call void @lui_print_pointer(ptr " + arg.text + ")");
                break;
            case Type::optional: {
                const auto some  = new_label ("print.some");
                const auto none  = new_label ("print.nil");
                const auto after = new_label ("print.end");
                end_block (std::format ("br i1 {}, label %{}, label %{}", has_value (arg), some, none));
                label (some);
                print_value (unwrap (arg), where);
                end_block ("br label %" + after);
                label (none);
                emit ("call void @lui_print_nil()");
                label (after);
                break;
            }
            default:
                unsupported (where, "printing a value of type " + TypeTable::describe (arg.type));
        }
    }

    Operand operator() (const Function& node, const Expr& expr) { return function_value (node, expr, ""); }
    // Tables

    // The size of a value of an IR type, as LLVM lays it out
    std::string size_of (const std::string& ir) {
        return emit_value (std::format ("ptrtoint ptr {} to i64", emit_value (std::format ("getelementptr {}, ptr null, i64 1", ir))));
    }

    // A record is its fields, in the order its type keeps them: by name.
    // An object's are in the order its class has them, after its method
    // table if it has one.
    std::string record_ir (TypeRef record, const SourceLocation& where) const {
        std::string ir = _tabled.contains (record) ? "{ ptr" : "{ ";
        for (std::size_t i = 0; i < record->items.size(); ++i)
            ir += (i > 0 || _tabled.contains (record) ? ", " : "") + ir_type (record->items[i], where);
        return ir + " }";
    }

    // Where a record's or an object's first field is in its IR type: after
    // the method table, for an object that has one
    std::size_t first_field (TypeRef record) const { return _tabled.contains (record) ? 1 : 0; }

    // A record's or an object's layout, for the collector, from its IR
    // type. The method table is a constant, which the collector leaves alone.
    std::string record_layout (TypeRef record, const std::string& ir) {
        std::vector<std::string> offsets, c_offsets;
        for (std::size_t i = 0; i < record->items.size(); ++i) {
            const auto offset = std::format ("ptrtoint (ptr getelementptr ({}, ptr null, i32 0, i32 {}) to i64)", ir, first_field (record) + i);
            if (is_reference (record->items[i]))
                offsets.push_back (offset);
            else if (is_c_pointer (record->items[i]))
                c_offsets.push_back (offset);
        }
        return fixed_layout (offsets, c_offsets);
    }

    static std::size_t field_index (TypeRef record, const Expr& key) {
        const std::string_view name = std::get<Literal> (key.node).value.as_string()->view();
        return static_cast<std::size_t> (std::ranges::find (record->fields, name) - record->fields.begin());
    }

    // A map's key as the i64 the runtime takes
    std::string map_key (const Operand& key) {
        switch (key.type->kind) {
            case Type::boolean:
                return emit_value ("zext i1 " + key.text + " to i64");
            case Type::string:
                return emit_value ("ptrtoint ptr " + key.text + " to i64");
            default:
                return key.text;
        }
    }

    // The type a table keeps for a key: the element type, the map's value
    // type, or the field's type
    static TypeRef element_type (TypeRef table, const Expr& key) {
        switch (table->kind) {
            case Type::array:
            case Type::fixed:
                return table->items[0];
            case Type::map:
                return table->items[1];
            default:
                return table->items[field_index (table, key)];
        }
    }

    // Where the value for a key is. For an array, the key is checked against
    // the length, and storing at the length adds an element. For a map,
    // storing makes the key's slot if it's missing.
    std::string element_address (const Operand& table, const Operand& key, const Expr& key_expr, bool storing) {
        const auto ir = stored_ir (table.type, key_expr);
        switch (table.type->kind) {
            case Type::fixed: {
                // The length is a constant. Compared unsigned, so a negative
                // index is out of range too.
                const auto length = std::to_string (table.type->length);
                const auto inside = new_label ("index.inside");
                const auto out    = new_label ("index.out");
                end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value (std::format ("icmp ult i64 {}, {}", key.text, length)), inside, out));
                label (out);
                emit (std::format ("call void @lui_index_error(i64 {}, i64 {})", key.text, length));
                end_block ("unreachable");
                label (inside);
                return emit_value (std::format ("getelementptr {}, ptr {}, i64 {}", ir, table.text, key.text));
            }
            case Type::array: {
                // Compared unsigned, so a negative index is out of range too
                const auto length = emit_value ("load i64, ptr " + table.text);
                const auto inside = new_label ("index.inside");
                const auto out    = new_label ("index.out");
                end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value (std::format ("icmp ult i64 {}, {}", key.text, length)), inside, out));

                // Outside the array: storing at the length adds an element,
                // which the runtime does, and anything else is an error
                label (out);
                std::string added;
                if (storing)
                    added = emit_value (std::format ("call ptr @lui_array_store(ptr {}, i64 {}, i64 {})", table.text, key.text, size_of (ir)));
                else
                    emit (std::format ("call void @lui_index_error(i64 {}, i64 {})", key.text, length));
                const auto out_end = _fn.block;
                const auto after   = new_label ("index.end");
                end_block (storing ? "br label %" + after : std::string ("unreachable"));

                // Inside it: the element's address, worked out here
                label (inside);
                const auto data    = emit_value ("load ptr, ptr " + emit_value ("getelementptr i8, ptr " + table.text + ", i64 16"));
                const auto address = emit_value (std::format ("getelementptr {}, ptr {}, i64 {}", ir, data, key.text));
                if (! storing)
                    return address;
                const auto inside_end = _fn.block;
                label (after);
                return emit_value (std::format ("phi ptr [ {}, %{} ], [ {}, %{} ]", address, inside_end, added, out_end));
            }
            case Type::map:
                return emit_value (std::format ("call ptr @lui_map_store(ptr {}, i64 {})", table.text, map_key (key)));
            default:
                return emit_value (std::format ("getelementptr {}, ptr {}, i32 0, i32 {}", record_ir (table.type, key_expr.where), table.text, first_field (table.type) + field_index (table.type, key_expr)));
        }
    }

    Operand operator() (const TableConstructor& node, const Expr& expr) {
        const TypeRef type = expr.type;
        switch (type->kind) {
            case Type::array: {
                const TypeRef element = type->items[0];
                const auto ir         = c_is_number (type->storage) ? c_number_ir (type->storage) : ir_type (element, expr.where);
                const auto layout_of  = layout ({ "1", size_constant (ir), pointer_kind (element) });
                const auto array      = emit_value (std::format ("call ptr @lui_array_new(i64 {}, i64 {}, ptr {})", node.entries.size(), size_of (ir), layout_of));
                // Kept in the frame if working out its elements calls a function
                if (calls (expr))
                    root ({ array, type });
                if (node.entries.empty())
                    return { array, type };
                const auto data = emit_value ("load ptr, ptr " + emit_value ("getelementptr i8, ptr " + array + ", i64 16"));
                for (std::size_t i = 0; i < node.entries.size(); ++i) {
                    const auto value = convert (expression (*node.entries[i].value), element);
                    emit (std::format ("store {} {}, ptr {}{}", ir, to_c (value.text, storage (type)), emit_value (std::format ("getelementptr {}, ptr {}, i64 {}", ir, data, i)), tbaa (ir)));
                }
                return { array, type };
            }
            case Type::map: {
                const auto layout_of = layout ({ "2", type->items[0]->kind == Type::string ? "1" : "0", pointer_kind (type->items[1]) });
                const auto map       = emit_value (std::format ("call ptr @lui_map_new(ptr {})", layout_of));
                if (calls (expr))
                    root ({ map, type });
                for (const auto& entry : node.entries) {
                    const auto key = expression (*entry.key);
                    if (calls (entry.value))
                        root (key);
                    const auto value = convert (expression (*entry.value), type->items[1]);
                    const auto slot  = emit_value (std::format ("call ptr @lui_map_store(ptr {}, i64 {})", map, map_key (key)));
                    emit (std::format ("store {} {}, ptr {}", ir_type (type->items[1], expr.where), value.text, slot));
                }
                return { map, type };
            }
            default: { // a record, whose fields are worked out in the order they're written
                const auto ir     = record_ir (type, expr.where);
                const auto record = emit_value (std::format ("call ptr @lui_alloc(i64 {}, ptr {})", size_of (ir), record_layout (type, ir)));
                if (calls (expr))
                    root ({ record, type });
                for (const auto& entry : node.entries) {
                    const auto index = field_index (type, *entry.key);
                    const auto value = convert (expression (*entry.value), type->items[index]);
                    const auto field = emit_value (std::format ("getelementptr {}, ptr {}, i32 0, i32 {}", ir, record, index));
                    emit (std::format ("store {} {}, ptr {}", ir_type (type->items[index], expr.where), value.text, field));
                }
                return { record, type };
            }
        }
    }

    Operand operator() (const Index& node, const Expr& expr) {
        const auto table = expression (*node.object);
        if (table.type->c_struct_type() != nullptr)
            return load_field (table, node.field, expr.where);
        if (calls (node.key))
            root (table);
        const auto key = expression (*node.key);
        if (table.type->kind != Type::map) {
            const TypeRef type = element_type (table.type, *node.key);
            const auto ir      = stored_ir (table.type, *node.key);
            const auto address = element_address (table, key, *node.key, false);
            if (type->kind == Type::c_struct) // a fixed-size array's struct, used where it's stored
                return { address, type };
            const auto loaded = emit_value (std::format ("load {}, ptr {}{}", ir, address, table.type->kind == Type::array ? tbaa (ir) : ""));
            if (table.type->kind == Type::fixed && TypeTable::c_pointer (type)) // C can store NULL there
                return from_c_pointer (loaded, type, "an element of " + TypeTable::describe (table.type) + " holds NULL, but it isn't optional: declare it as " + TypeTable::describe_optional (type) + " if it can");
            return { from_c (loaded, storage (table.type)), type };
        }

        // A map gives nil for a missing key, and otherwise its value as an optional
        const TypeRef value = table.type->items[1];
        const auto slot     = emit_value (std::format ("call ptr @lui_map_find(ptr {}, i64 {})", table.text, map_key (key)));
        const auto found    = new_label ("map.found");
        const auto absent   = new_label ("map.absent");
        const auto after    = new_label ("map.end");
        end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne ptr " + slot + ", null"), found, absent));
        label (found);
        const auto loaded     = convert ({ emit_value (std::format ("load {}, ptr {}", ir_type (value, expr.where), slot)), value }, expr.type);
        const auto found_from = _fn.block;
        end_block ("br label %" + after);
        label (absent);
        end_block ("br label %" + after);
        label (after);
        return { emit_value (std::format ("phi {} [ {}, %{} ], [ {}, %{} ]", ir_type (expr.type, expr.where), loaded.text, found_from, zero (expr.type), absent)), expr.type };
    }
};

// A path quoted for the shell
std::string quoted (const std::filesystem::path& path) {
    std::string text = "'";
    for (const char c : path.string())
        text += c == '\'' ? std::string ("'\\''") : std::string (1, c);
    return text + "'";
}

// What a shell command prints to its standard output, or nothing if it fails
std::optional<std::string> command_output (const std::string& command) {
    FILE* pipe = popen (command.c_str(), "r");
    if (pipe == nullptr)
        return std::nullopt;
    std::string printed;
    char chunk[256];
    while (const auto n = std::fread (chunk, 1, sizeof chunk, pipe))
        printed.append (chunk, n);
    if (pclose (pipe) != 0)
        return std::nullopt;
    return printed;
}

// The arguments that link the libraries, for clang++. The ones pkg-config
// knows are asked for in one call, which names a library they share, such
// as one each requires, only once.
std::string link_flags (std::span<const std::string> libraries) {
    namespace fs = std::filesystem;
    std::string links;
    std::string known;
    for (const auto& library : libraries) {
        if (ffi::is_path (library)) {
            const auto file = fs::absolute (library);
            links += std::format (" {} -Wl,-rpath,{}", quoted (file), quoted (file.parent_path()));
        } else if (command_output ("pkg-config --exists " + quoted (fs::path (library)) + " 2>/dev/null")) {
            known += " " + quoted (fs::path (library));
        } else {
            links += " -l" + quoted (fs::path (library));
        }
    }
    if (known.empty())
        return links;
    if (auto flags = command_output ("pkg-config --libs" + known + " 2>/dev/null")) {
        while (! flags->empty() && std::isspace (static_cast<unsigned char> (flags->back())))
            flags->pop_back();
        links += " " + *flags;
    }
    return links;
}

} // namespace

std::string llvm_ir (std::span<const Program* const> programs) {
    return Compiler {}.program (programs);
}

std::vector<std::string> libraries (std::span<const Program* const> programs) {
    std::vector<std::string> names;
    for (const Program* program : programs) {
        for (const auto& stmt : *program) {
            const auto* node = std::get_if<Extern> (&stmt->node);
            if (node == nullptr)
                continue;
            for (const auto& function : node->functions) {
                if (! function.library.empty() && std::ranges::find (names, function.library) == names.end())
                    names.push_back (function.library);
            }
        }
    }
    return names;
}

void build_binary (const std::string& ir, const std::filesystem::path& output, std::span<const std::string> libraries) {
    namespace fs   = std::filesystem;
    const auto dir = fs::temp_directory_path() / std::format ("lui-{:x}", std::random_device {}());
    fs::create_directories (dir);
    const auto ir_file      = dir / "program.ll";
    const auto runtime_file = dir / "runtime.cpp";
    std::ofstream (ir_file) << ir;
    std::ofstream (runtime_file) << runtime_source;

    const std::string links = link_flags (libraries);
    const auto command      = std::format ("clang++ -std=c++20 -O2 -Wno-override-module -o {} {} {}{}",
                                      quoted (output),
                                      quoted (ir_file),
                                      quoted (runtime_file),
                                      links);
    const int status        = std::system (command.c_str());
    fs::remove_all (dir);
    if (status != 0)
        throw std::runtime_error ("clang++ couldn't build " + output.string());
}

} // namespace lui::compiler
