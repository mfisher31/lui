#include <bit>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "compiler.hpp"
#include "types.hpp"

namespace lui::compiler {

namespace {

// The runtime library: what compiled code calls for printing, for runtime
// errors, and for operations whose rules LLVM's own instructions don't
// follow, such as shifting by 64 or more. It's built along with each binary.
constexpr const char* runtime_source = R"runtime(
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {

[[noreturn]] void lui_error (const char* message) {
    std::fflush (stdout);
    std::fprintf (stderr, "%s\n", message);
    std::exit (1);
}

void lui_print_int (int64_t v) {
    char text[32];
    const auto end = std::to_chars (text, text + sizeof text, v).ptr;
    std::fwrite (text, 1, static_cast<size_t> (end - text), stdout);
}

// The shortest text that reads back as the same double, with ".0" added if
// it would otherwise look like an int
void lui_print_double (double d) {
    if (std::isnan (d)) {
        std::fputs ("nan", stdout);
        return;
    }
    if (std::isinf (d)) {
        std::fputs (d < 0 ? "-inf" : "inf", stdout);
        return;
    }
    char text[40];
    char* end        = std::to_chars (text, text + 32, d).ptr;
    const size_t len = static_cast<size_t> (end - text);
    if (std::memchr (text, '.', len) == nullptr && std::memchr (text, 'e', len) == nullptr) {
        *end++ = '.';
        *end++ = '0';
    }
    std::fwrite (text, 1, static_cast<size_t> (end - text), stdout);
}

void lui_print_bool (bool b) { std::fputs (b ? "true" : "false", stdout); }
void lui_print_nil() { std::fputs ("nil", stdout); }
void lui_print_tab() { std::fputc ('\t', stdout); }
void lui_print_newline() { std::fputc ('\n', stdout); }

// a % b with the sign of a. The smallest int % -1 is 0.
int64_t lui_remainder (int64_t a, int64_t b) {
    if (b == 0)
        lui_error ("integer remainder by zero");
    return b == -1 ? 0 : a % b;
}

int64_t lui_shift_left (int64_t a, int64_t n) {
    if (n < 0)
        lui_error ("negative shift amount");
    return n >= 64 ? 0 : static_cast<int64_t> (static_cast<uint64_t> (a) << n);
}

// Copies the sign bit, so shifting a negative number 64 or more gives -1
int64_t lui_shift_right (int64_t a, int64_t n) {
    if (n < 0)
        lui_error ("negative shift amount");
    return n >= 64 ? (a < 0 ? -1 : 0) : a >> n;
}

// Compares an int with a double exactly, without rounding the int to a
// double first: -1, 0 or 1 as i is less, equal or greater, and 2 if d is NaN
int32_t lui_compare_int_double (int64_t i, double d) {
    if (std::isnan (d))
        return 2;
    if (d >= 9223372036854775808.0)
        return -1;
    if (d < -9223372036854775808.0)
        return 1;
    const auto whole = static_cast<int64_t> (d); // d with its fraction dropped, which is exact
    if (i != whole)
        return i < whole ? -1 : 1;
    const double rest = d - static_cast<double> (whole);
    return rest > 0 ? -1 : rest < 0 ? 1 : 0;
}

}
)runtime";

// What the generated code calls in the runtime library
constexpr const char* runtime_declarations = R"(declare void @lui_print_int(i64)
declare void @lui_print_double(double)
declare void @lui_print_bool(i1)
declare void @lui_print_nil()
declare void @lui_print_tab()
declare void @lui_print_newline()
declare i64 @lui_remainder(i64, i64)
declare i64 @lui_shift_left(i64, i64)
declare i64 @lui_shift_right(i64, i64)
declare i32 @lui_compare_int_double(i64, double)
)";

[[noreturn]] void unsupported (const SourceLocation& where, const std::string& what) {
    throw std::runtime_error (std::format ("error:{}:{} the compiler can't compile {} yet", where.line, where.col, what));
}

// A value in the generated code: an instruction's result such as %t3, or a
// constant such as 42, with its type
struct Operand {
    std::string text;
    TypeRef type;
};

class Compiler {
public:
    std::string program (const Program& program) {
        // Globals and top-level functions are known before anything is
        // compiled, since a function can use ones declared after it
        for (const auto& stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node)) {
                if (node->is_function)
                    _functions.emplace (node->name, node);
                else if (_globals.emplace (node->name, node->var_type).second)
                    _module += std::format ("@{} = internal global {} {}\n", global_name (node->name), ir_type (node->var_type, stmt->where), zero (node->var_type));
            }
        }
        if (! _module.empty())
            _module += "\n";

        for (const auto& [name, node] : _functions)
            function (name, *node);

        // The top-level code is main
        begin_function (nullptr);
        for (const auto& stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node); node && node->is_function)
                continue;
            statement (*stmt);
        }
        end_function ("define i32 @main() {\n");

        return std::string (runtime_declarations) + "\n" + _module;
    }

private:
    std::string _module;                                // everything made so far
    std::map<std::string, TypeRef> _globals;            // each global variable's type
    std::map<std::string, const VarAssign*> _functions; // each top-level function statement

    // The function being compiled
    std::string _allocas;  // its local variables' storage, which goes at its start
    std::string _body;     // its instructions
    std::string _block;    // the label of the block being added to
    bool _ended { false }; // whether that block has ended with a branch or return
    bool _main { false };  // whether it's main
    TypeRef _result {};    // what it returns: nullptr for main
    std::size_t _next_tmp { 0 };
    std::size_t _next_label { 0 };

    struct Local {
        std::string name;
        std::string storage; // where its value is kept: an alloca
        TypeRef type;
    };
    std::vector<std::vector<Local>> _scopes; // innermost last

    struct Loop {
        std::string next;  // where `continue` goes: the condition
        std::string after; // where `break` goes
    };
    std::vector<Loop> _loops;

    // Names

    static std::string global_name (const std::string& name) { return "lui.g." + name; }
    static std::string function_name (const std::string& name) { return "lui.f." + name; }

    std::string tmp() { return "%t" + std::to_string (_next_tmp++); }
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
            default:
                unsupported (where, "a value of type " + TypeTable::describe (type));
        }
    }

    static std::string zero (TypeRef type) {
        return type->kind == Type::real ? "0.0" : type->kind == Type::boolean ? "false"
                                                                              : "0";
    }

    // Instructions

    void emit (const std::string& instruction) {
        // Code after a return, break or continue is never reached, but it
        // still needs a block to be in
        if (_ended)
            label (new_label ("dead"));
        _body += "  " + instruction + "\n";
    }

    std::string emit_value (const std::string& instruction) {
        const auto result = tmp();
        emit (result + " = " + instruction);
        return result;
    }

    // Ends the block with a branch or return
    void end_block (const std::string& instruction) {
        emit (instruction);
        _ended = true;
    }

    // Starts a new block, which the one before falls through into if it
    // hasn't ended
    void label (const std::string& name) {
        if (! _ended)
            _body += "  br label %" + name + "\n";
        _body += name + ":\n";
        _block = name;
        _ended = false;
    }

    // Functions

    void begin_function (TypeRef result) {
        _allocas.clear();
        _body.clear();
        _block    = "entry";
        _ended    = false;
        _main     = result == nullptr;
        _result   = result;
        _next_tmp = 0;
        _scopes.clear();
    }

    void end_function (const std::string& header) {
        if (! _ended) {
            if (_main)
                emit ("ret i32 0");
            else if (_result->kind == Type::none)
                emit ("ret void");
            else
                emit ("unreachable"); // the type checker has made sure every path returns
        }
        _module += header + "entry:\n" + _allocas + _body + "}\n\n";
    }

    void function (const std::string& name, const VarAssign& declaration) {
        const auto& node   = std::get<Function> (declaration.init->node);
        const TypeRef type = declaration.var_type;
        const auto& where  = declaration.init->where;

        begin_function (type->result);
        _scopes.emplace_back();
        std::string params;
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const auto ir   = ir_type (type->items[i], where);
            const auto slot = local_storage (node.args[i], type->items[i], where);
            params += std::format ("{}{} %p{}", i > 0 ? ", " : "", ir, i);
            emit (std::format ("store {} %p{}, ptr {}", ir, i, slot));
        }
        block_statements (node.body);
        end_function (std::format ("define internal {} @{}({}) {{\n", ir_type (type->result, where), function_name (name), params));
    }

    // Makes storage for a local variable, and declares it in the innermost scope
    std::string local_storage (const std::string& name, TypeRef type, const SourceLocation& where) {
        const auto storage = "%v" + std::to_string (_next_tmp++) + "." + name;
        _allocas += std::format ("  {} = alloca {}\n", storage, ir_type (type, where));
        _scopes.back().push_back ({ name, storage, type });
        return storage;
    }

    const Local* find_local (const std::string& name) const {
        for (auto scope = _scopes.rbegin(); scope != _scopes.rend(); ++scope) {
            for (auto local = scope->rbegin(); local != scope->rend(); ++local) {
                if (local->name == name)
                    return &*local;
            }
        }
        return nullptr;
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
        _scopes.emplace_back();
        block_statements (block);
        _scopes.pop_back();
    }

    void operator() (const VarAssign& node, const Stmt& stmt) {
        if (node.is_function)
            unsupported (stmt.where, "a function inside a block");
        const auto value = convert (expression (*node.init), node.var_type);
        if (_scopes.empty()) {
            emit (std::format ("store {} {}, ptr @{}", ir_type (node.var_type, stmt.where), value.text, global_name (node.name)));
            return;
        }
        // The initializer is worked out before the variable exists
        const auto storage = local_storage (node.name, node.var_type, stmt.where);
        emit (std::format ("store {} {}, ptr {}", ir_type (node.var_type, stmt.where), value.text, storage));
    }

    void operator() (const Assign& node, const Stmt& stmt) {
        std::string storage;
        TypeRef type = nullptr;
        if (const Local* local = find_local (node.name)) {
            storage = local->storage;
            type    = local->type;
        } else if (const auto it = _globals.find (node.name); it != _globals.end()) {
            storage = "@" + global_name (node.name);
            type    = it->second;
        } else {
            unsupported (stmt.where, "assigning a function");
        }
        const auto value = convert (expression (*node.expr), type);
        emit (std::format ("store {} {}, ptr {}", ir_type (type, stmt.where), value.text, storage));
    }

    void operator() (const ExprStmt& node, const Stmt&) { expression (*node.expr); }

    void operator() (const Return& node, const Stmt& stmt) {
        if (_main) {
            if (node.value)
                expression (*node.value); // a script's result has nowhere to go in a binary
            end_block ("ret i32 0");
            return;
        }
        if (! node.value) {
            end_block ("ret void");
            return;
        }
        const auto value = convert (expression (*node.value), _result);
        end_block (std::format ("ret {} {}", ir_type (_result, stmt.where), value.text));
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
            if (! _ended)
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
        const auto condition = expression (*node.condition);
        end_block (std::format ("br i1 {}, label %{}, label %{}", condition.text, body, after));
        label (body);
        _loops.push_back ({ test, after });
        block (node.body);
        _loops.pop_back();
        if (! _ended)
            end_block ("br label %" + test);
        label (after);
    }

    void operator() (const Break&, const Stmt&) { end_block ("br label %" + _loops.back().after); }
    void operator() (const Continue&, const Stmt&) { end_block ("br label %" + _loops.back().next); }
    void operator() (const TypeDecl&, const Stmt&) {}
    void operator() (const For&, const Stmt& stmt) { unsupported (stmt.where, "a for loop"); }
    void operator() (const IndexAssign&, const Stmt& stmt) { unsupported (stmt.where, "a table"); }
    void operator() (const IndexUpdate&, const Stmt& stmt) { unsupported (stmt.where, "a table"); }

    // Expressions

    Operand expression (const Expr& expr) {
        return std::visit ([&] (const auto& node) { return (*this) (node, expr); }, expr.node);
    }

    // An int where a double is expected becomes one
    Operand convert (Operand value, TypeRef to) {
        if (value.type->kind == Type::integer && to->kind == Type::real)
            return { emit_value ("sitofp i64 " + value.text + " to double"), to };
        return value;
    }

    // A double constant, written as its exact bits
    static std::string double_constant (double d) {
        return std::format ("0x{:016X}", std::bit_cast<uint64_t> (d));
    }

    Operand operator() (const Literal& node, const Expr& expr) {
        const Value& v = node.value;
        if (v.is_int())
            return { std::to_string (v.as_int()), expr.type };
        if (v.is_double())
            return { double_constant (v.as_double()), expr.type };
        if (v.is_bool())
            return { v.as_bool() ? "true" : "false", expr.type };
        if (v.is_nil())
            return { "", expr.type };
        unsupported (expr.where, "a string");
    }

    Operand operator() (const Variable& node, const Expr& expr) {
        if (const Local* local = find_local (node.name))
            return { emit_value (std::format ("load {}, ptr {}", ir_type (local->type, expr.where), local->storage)), local->type };
        if (const auto it = _globals.find (node.name); it != _globals.end())
            return { emit_value (std::format ("load {}, ptr @{}", ir_type (it->second, expr.where), global_name (node.name))), it->second };
        unsupported (expr.where, "a function used as a value");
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
        const auto lhs_from = _block;
        end_block (is_and ? std::format ("br i1 {}, label %{}, label %{}", lhs.text, right, after)
                          : std::format ("br i1 {}, label %{}, label %{}", lhs.text, after, right));
        label (right);
        const auto rhs      = expression (*node.rhs);
        const auto rhs_from = _block;
        end_block ("br label %" + after);
        label (after);
        return { emit_value (std::format ("phi i1 [ {}, %{} ], [ {}, %{} ]", is_and ? "false" : "true", lhs_from, rhs.text, rhs_from)), expr.type };
    }

    Operand operator() (const Binary& node, const Expr& expr) {
        auto lhs = expression (*node.lhs);
        auto rhs = expression (*node.rhs);

        switch (node.op) {
            case Token::equal:
            case Token::not_equal:
            case Token::less:
            case Token::less_equal:
            case Token::greater:
            case Token::greater_equal:
                return comparison (node.op, lhs, rhs, expr);
            case Token::concat:
                unsupported (expr.where, "a string");
            default:
                break;
        }

        const bool real = expr.type->kind == Type::real;
        if (real) {
            lhs = convert (lhs, expr.type);
            rhs = convert (rhs, expr.type);
        }
        const auto both = lhs.text + ", " + rhs.text;
        switch (node.op) {
            case Token::add:
                return { emit_value ((real ? "fadd double " : "add i64 ") + both), expr.type };
            case Token::subtract:
                return { emit_value ((real ? "fsub double " : "sub i64 ") + both), expr.type };
            case Token::multiply:
                return { emit_value ((real ? "fmul double " : "mul i64 ") + both), expr.type };
            case Token::divide: // always a double
                return { emit_value ("fdiv double " + both), expr.type };
            case Token::modulo:
                if (real)
                    return { emit_value ("frem double " + both), expr.type };
                return { emit_value ("call i64 @lui_remainder(i64 " + lhs.text + ", i64 " + rhs.text + ")"), expr.type };
            case Token::bit_and:
                return { emit_value ("and i64 " + both), expr.type };
            case Token::bit_or:
                return { emit_value ("or i64 " + both), expr.type };
            case Token::bit_xor:
                return { emit_value ("xor i64 " + both), expr.type };
            case Token::shift_left:
                return { emit_value ("call i64 @lui_shift_left(i64 " + lhs.text + ", i64 " + rhs.text + ")"), expr.type };
            case Token::shift_right:
                return { emit_value ("call i64 @lui_shift_right(i64 " + lhs.text + ", i64 " + rhs.text + ")"), expr.type };
            default:
                unsupported (expr.where, "this operator");
        }
    }

    Operand comparison (Token::Type op, Operand lhs, Operand rhs, const Expr& expr) {
        const auto lk = lhs.type->kind;
        const auto rk = rhs.type->kind;
        if (lk == Type::nil || rk == Type::nil || lk == Type::optional || rk == Type::optional)
            unsupported (expr.where, "an optional");
        if (lk == Type::string)
            unsupported (expr.where, "a string");
        if (lk == Type::function)
            unsupported (expr.where, "comparing functions");

        // Two ints, or two bools
        if (lk == rk && lk != Type::real) {
            static const std::map<Token::Type, const char*> predicates {
                { Token::equal, "eq" }, { Token::not_equal, "ne" }, { Token::less, "slt" }, { Token::less_equal, "sle" }, { Token::greater, "sgt" }, { Token::greater_equal, "sge" }
            };
            return { emit_value (std::format ("icmp {} {} {}, {}", predicates.at (op), lk == Type::boolean ? "i1" : "i64", lhs.text, rhs.text)), expr.type };
        }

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
        const auto* callee = std::get_if<Variable> (&node.callee->node);
        if (callee == nullptr || find_local (callee->name) != nullptr)
            unsupported (expr.where, "a call to a function value");

        if (callee->name == "print" && node.callee->type->kind == Type::builtin)
            return print (node);

        const auto it = _functions.find (callee->name);
        if (it == _functions.end())
            unsupported (expr.where, "a call to '" + callee->name + "'");
        const TypeRef type = it->second->var_type;

        std::string args;
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const auto arg = convert (expression (*node.args[i]), type->items[i]);
            args += std::format ("{}{} {}", i > 0 ? ", " : "", ir_type (type->items[i], node.args[i]->where), arg.text);
        }
        const auto call = std::format ("call {} @{}({})", ir_type (type->result, expr.where), function_name (callee->name), args);
        if (type->result->kind == Type::none) {
            emit (call);
            return { "", type->result };
        }
        return { emit_value (call), type->result };
    }

    Operand print (const Call& node) {
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            if (i > 0)
                emit ("call void @lui_print_tab()");
            const auto arg = expression (*node.args[i]);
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
                default:
                    unsupported (node.args[i]->where, "printing a value of type " + TypeTable::describe (arg.type));
            }
        }
        emit ("call void @lui_print_newline()");
        return { "", nullptr };
    }

    Operand operator() (const Function&, const Expr& expr) { unsupported (expr.where, "a function expression"); }
    Operand operator() (const TableConstructor&, const Expr& expr) { unsupported (expr.where, "a table"); }
    Operand operator() (const Index&, const Expr& expr) { unsupported (expr.where, "a table"); }
};

// A path quoted for the shell
std::string quoted (const std::filesystem::path& path) {
    std::string text = "'";
    for (const char c : path.string())
        text += c == '\'' ? std::string ("'\\''") : std::string (1, c);
    return text + "'";
}

} // namespace

std::string llvm_ir (const Program& program) {
    return Compiler {}.program (program);
}

void build_binary (const std::string& ir, const std::filesystem::path& output) {
    namespace fs   = std::filesystem;
    const auto dir = fs::temp_directory_path() / std::format ("lui-{:x}", std::random_device {}());
    fs::create_directories (dir);
    const auto ir_file      = dir / "program.ll";
    const auto runtime_file = dir / "runtime.cpp";
    std::ofstream (ir_file) << ir;
    std::ofstream (runtime_file) << runtime_source;

    const auto command = std::format ("clang++ -std=c++20 -O2 -Wno-override-module -o {} {} {}",
                                      quoted (output),
                                      quoted (ir_file),
                                      quoted (runtime_file));
    const int status   = std::system (command.c_str());
    fs::remove_all (dir);
    if (status != 0)
        throw std::runtime_error ("clang++ couldn't build " + output.string());
}

} // namespace lui::compiler
