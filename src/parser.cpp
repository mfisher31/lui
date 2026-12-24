// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <algorithm>
#include <charconv>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include "parser.hpp"
#include "resolver.hpp"
#include "source.hpp"
#include "syntaxtree.hpp"
#include "token.hpp"

namespace lui {

namespace {
uint32_t height (const ExprPtr& expr) { return expr ? expr->height : 0; }
uint32_t height (const StmtPtr& stmt) { return stmt->height; }

uint32_t height (const Block& block) {
    uint32_t tallest = 0;
    for (const auto& stmt : block)
        tallest = std::max (tallest, height (stmt));
    return tallest;
}

template <typename... Children>
uint32_t tallest (const Children&... children) {
    return std::max ({ uint32_t { 0 }, height (children)... });
}

// The height of a node's tallest child, or 0 if it has none
struct ChildHeight {
    // Expressions
    uint32_t operator() (const Literal&) const { return 0; }
    uint32_t operator() (const Variable&) const { return 0; }
    uint32_t operator() (const Unary& u) const { return height (u.operand); }
    uint32_t operator() (const Binary& b) const { return tallest (b.lhs, b.rhs); }
    uint32_t operator() (const Logical& l) const { return tallest (l.lhs, l.rhs); }
    uint32_t operator() (const Conditional& c) const { return tallest (c.condition, c.then, c.otherwise); }
    uint32_t operator() (const Index& i) const { return tallest (i.object, i.key); }
    uint32_t operator() (const Conversion& c) const { return height (c.value); }
    uint32_t operator() (const Function& f) const { return height (f.body); }
    uint32_t operator() (const Call& c) const {
        uint32_t h = height (c.callee);
        for (const auto& arg : c.args)
            h = std::max (h, height (arg));
        return h;
    }
    uint32_t operator() (const TableConstructor& t) const {
        uint32_t h = 0;
        for (const auto& entry : t.entries)
            h = std::max ({ h, height (entry.key), height (entry.value) });
        return h;
    }

    // Statements
    uint32_t operator() (const For&) const { return 0; }
    uint32_t operator() (const TypeDecl&) const { return 0; }
    uint32_t operator() (const Import&) const { return 0; }
    uint32_t operator() (const Extern&) const { return 0; }
    uint32_t operator() (const InterfaceDecl&) const { return 0; }
    uint32_t operator() (const ClassDecl& c) const {
        uint32_t h = 0;
        for (const auto& field : c.fields)
            h = std::max (h, height (field.value));
        for (const auto& method : c.methods)
            h = std::max (h, height (method.function));
        return h;
    }
    uint32_t operator() (const Break&) const { return 0; }
    uint32_t operator() (const Continue&) const { return 0; }
    uint32_t operator() (const Return& r) const { return height (r.value); }
    uint32_t operator() (const ExprStmt& e) const { return height (e.expr); }
    uint32_t operator() (const VarAssign& v) const { return height (v.init); }
    uint32_t operator() (const Assign& a) const { return height (a.expr); }
    uint32_t operator() (const IndexAssign& a) const { return tallest (a.object, a.key, a.value); }
    uint32_t operator() (const IndexUpdate& u) const { return tallest (u.object, u.key, u.value); }
    uint32_t operator() (const While& w) const { return tallest (w.condition, w.body); }
    uint32_t operator() (const If& i) const {
        uint32_t h = height (i.otherwise);
        for (const auto& branch : i.branches)
            h = std::max ({ h, height (branch.condition), height (branch.body) });
        return h;
    }
};
} // namespace

// Every node is made through these, so no tree gets deeper than max_nesting:
// later passes walk the tree recursively, and would overflow the C++ stack.
template <class Nd, typename... Args>
ExprPtr Parser::make_expr (uint32_t position, Args&&... args) {
    auto expr    = lui::make_expr<Nd> (std::forward<Args> (args)...);
    expr->where  = location (position);
    expr->height = 1 + std::visit (ChildHeight {}, expr->node);
    if (expr->height > max_nesting)
        fail ("nesting too deep");
    return expr;
}

template <class Nd, typename... Args>
StmtPtr Parser::make_stmt (Args&&... args) {
    auto stmt    = lui::make_stmt<Nd> (std::forward<Args> (args)...);
    stmt->height = 1 + std::visit (ChildHeight {}, stmt->node);
    if (stmt->height > max_nesting)
        fail ("nesting too deep");
    return stmt;
}

// Counts a level of the parser's own recursion, which can go deep before
// any node is made, as in ((((1))))
Parser::Nesting::Nesting (Parser& p)
    : parser (p) {
    if (parser._nesting == max_nesting || parser._stack_limit.reached())
        parser.fail ("nesting too deep");
    ++parser._nesting;
}

Parser::Nesting::~Nesting() { --parser._nesting; }

namespace {
// A literal with a '.' is a double, otherwise an int. A hex literal is an int's
// 64 bits, so 0xFFFFFFFFFFFFFFFF is -1. Returns nothing if an int literal is
// too large for an int, or a hex one for 64 bits.
std::optional<Value> to_number (std::string_view lexeme) {
    const char* first = lexeme.data();
    const char* last  = first + lexeme.size();

    if (lexeme.starts_with ("0x") || lexeme.starts_with ("0X")) {
        uint64_t bits { 0 };
        if (std::from_chars (first + 2, last, bits, 16).ec == std::errc::result_out_of_range)
            return std::nullopt;
        return Value (static_cast<int64_t> (bits));
    }

    if (lexeme.find ('.') != std::string_view::npos) {
        double d { 0.0 };
        std::from_chars (first, last, d);
        return Value (d);
    }

    int64_t i { 0 };
    if (std::from_chars (first, last, i).ec == std::errc::result_out_of_range)
        return std::nullopt;
    return Value (i);
}

// True if a token of this type can begin an expression: the tokens unary()
// and primary() accept first. Add to it when a new kind of expression is added.
bool starts_expression (Token::Type type) {
    switch (type) {
        case Token::number:
        case Token::string:
        case Token::identifier:
        case Token::kw_self:
        case Token::kw_super:
        case Token::kw_true:
        case Token::kw_false:
        case Token::kw_nil:
        case Token::kw_function:
        case Token::kw_if:
        case Token::lbrace:
        case Token::lparen:
        case Token::subtract:
        case Token::bit_not:
        case Token::kw_not:
            return true;
        default:
            return false;
    }
}

// The operator an updating assignment applies: `+` for both `+=` and `++`.
// Token::assign for a plain `=`, and nothing if `type` doesn't assign.
std::optional<Token::Type> assignment_operator (Token::Type type) {
    switch (type) {
        case Token::assign:
            return Token::assign;
        case Token::add_assign:
        case Token::increment:
            return Token::add;
        case Token::subtract_assign:
        case Token::decrement:
            return Token::subtract;
        case Token::multiply_assign:
            return Token::multiply;
        case Token::divide_assign:
            return Token::divide;
        case Token::modulo_assign:
            return Token::modulo;
        case Token::concat_assign:
            return Token::concat;
        case Token::and_assign:
            return Token::bit_and;
        case Token::or_assign:
            return Token::bit_or;
        case Token::xor_assign:
            return Token::bit_xor;
        case Token::left_assign:
            return Token::shift_left;
        case Token::right_assign:
            return Token::shift_right;
        default:
            return std::nullopt;
    }
}
} // namespace
Parser::Parser (std::string_view code, StringTable& strings)
    : _code (code),
      _strings (strings),
      _scanner (code) {
    _line_starts.push_back (0);
    for (uint32_t i = 0; i < code.size(); ++i) {
        if (code[i] == '\n')
            _line_starts.push_back (i + 1);
    }
    _current = _scanner.next();
}

// The line and column of a byte position, found by a binary search of where
// each line starts
SourceLocation Parser::location (uint32_t position) const {
    const auto after = std::upper_bound (_line_starts.begin(), _line_starts.end(), position);
    const auto line  = static_cast<uint32_t> (after - _line_starts.begin()); // counting from 1
    return { line, position - _line_starts[line - 1] + 1 };
}
Parser::~Parser() {}

Program Parser::parse (std::string_view code, StringTable& strings) {
    Program program = syntax (code, strings);
    resolver::resolve (program);
    return program;
}

Program Parser::syntax (std::string_view code, StringTable& strings) {
    Parser p { code, strings };
    Program program { p.block() };
    // block() stops at a keyword that ends a block; at the top level there's
    // no block for it to end
    if (p._current.type != Token::end)
        p.error ("a statement");
    return program;
}

// Statements up to the end of the block: `end`, `else`, `elseif` or the end of the input
Block Parser::block() {
    const Nesting level { *this };
    ++_blocks;
    Block statements;
    skip_semicolons();
    while (! at_block_end()) {
        statements.push_back (statement());
        skip_semicolons();
    }
    --_blocks;
    return statements;
}

ExprPtr Parser::parse_expression (std::string_view code, StringTable& strings) {
    auto expr = expression_syntax (code, strings);
    resolver::resolve (*expr);
    return expr;
}

ExprPtr Parser::expression_syntax (std::string_view code, StringTable& strings) {
    Parser p { code, strings };
    auto expr = p.expression();
    if (p._current.type != Token::end)
        p.error ("end of expression");
    return expr;
}

TypeExpr Parser::type_syntax (std::string_view code, StringTable& strings) {
    Parser p { code, strings };
    auto type = p.type_expression();
    if (p._current.type != Token::end)
        p.error ("end of type");
    return type;
}

void Parser::advance() {
    _current = _scanner.next();
}

// The token after the current one, without consuming anything
Token Parser::peek() const {
    Scanner ahead = _scanner;
    return ahead.next();
}

// Consumes the current token if it has the given type, otherwise reports what was expected
Token Parser::expect (Token::Type type, std::string_view what) {
    if (_current.type != type)
        error (what);
    Token token = _current;
    advance();
    return token;
}

void Parser::error (std::string_view what) const {
    std::ostringstream msg;
    msg << "expected " << what << ", found ";
    if (_current.type == Token::end) {
        msg << "end of input";
    } else {
        msg << "'" << _current.lexeme << "'";
    }
    fail (msg.str());
}

// Reports an error at the current token
void Parser::fail (std::string_view message) const {
    fail_at (_current.position, message);
}

// Reports an error at a byte position in the source
void Parser::fail_at (uint32_t position, std::string_view message) const {
    std::ostringstream msg;
    msg << "error:" << location (position) << " " << message;
    throw std::runtime_error (msg.str());
}

// The text of a string literal token: the quotes removed and escape sequences
// decoded. Supported escapes are \n \t \\ and \"; any other is an error.
std::string Parser::string_value (const Token& token) const {
    const std::string_view body = token.lexeme.substr (1, token.lexeme.size() - 2);
    std::string text;
    text.reserve (body.size());

    for (std::size_t i = 0; i < body.size(); ++i) {
        if (body[i] != '\\') {
            text += body[i];
            continue;
        }

        // The scanner guarantees a character follows each backslash
        const char escaped = body[++i];
        switch (escaped) {
            case 'n':
                text += '\n';
                break;
            case 't':
                text += '\t';
                break;
            case '\\':
                text += '\\';
                break;
            case '"':
                text += '"';
                break;
            default: {
                // Point at the backslash: +1 skips the opening quote
                const auto position = token.position + 1 + static_cast<uint32_t> (i - 1);
                fail_at (position, std::string ("invalid escape sequence '\\") + escaped + "' in string");
            }
        }
    }
    return text;
}

// Every statement starts here, so each gets its position
StmtPtr Parser::statement() {
    const uint32_t start = _current.position;
    auto stmt            = statement_node();
    stmt->where          = location (start);
    return stmt;
}

StmtPtr Parser::statement_node() {
    if (_current.type == Token::kw_return)
        return return_statement();

    if (_current.type == Token::kw_import || _current.type == Token::kw_from)
        return import_statement();

    if (_current.type == Token::kw_export)
        return export_statement();

    if (_current.type == Token::kw_extern)
        return extern_block();

    if (_current.type == Token::kw_class)
        return class_declaration();

    if (_current.type == Token::kw_interface)
        return interface_declaration();

    if (_current.type == Token::kw_if)
        return if_statement();

    if (_current.type == Token::kw_while)
        return while_statement();

    if (_current.type == Token::kw_break || _current.type == Token::kw_continue) {
        if (_loops == 0)
            fail ("'" + std::string (_current.lexeme) + "' outside a loop");
        const bool is_break = _current.type == Token::kw_break;
        advance();
        return is_break ? make_stmt<Break>() : make_stmt<Continue>();
    }

    // var name = value, or var name: T = value
    if (_current.type == Token::kw_var) {
        advance();
        std::string name { expect (Token::identifier, "a variable name").lexeme };
        TypeExprPtr type;
        if (_current.type == Token::colon) {
            advance();
            type = std::make_unique<TypeExpr> (type_expression());
        }
        // Only a fixed-size array has no value, which the type checker checks
        if (type && _current.type != Token::assign)
            return make_stmt<VarAssign> (name, nullptr, false, std::move (type));
        expect (Token::assign, type ? "'=' after the type" : "'=' after variable name");
        return make_stmt<VarAssign> (name, expression(), false, std::move (type));
    }

    // type Name = T
    if (_current.type == Token::kw_type) {
        advance();
        std::string name { expect (Token::identifier, "a type name").lexeme };
        expect (Token::assign, "'=' after the type name");
        return make_stmt<TypeDecl> (name, type_expression());
    }

    // A name starts an assignment, `x = 1` or `t[k] = 1`, or an expression
    // statement such as a call. Parse the expression first; an assignment
    // operator after it decides which, and what it assigns to. So does
    // `self`, as in `self.count = 0` or `self.bump()`, and `super`, as in
    // `super.init (x)`.
    if (_current.type == Token::identifier || _current.type == Token::kw_self || _current.type == Token::kw_super) {
        const uint32_t at = _current.position;
        auto expr         = expression();
        if (assignment_operator (_current.type))
            return assignment (std::move (expr));
        // Any other expression would be worked out and thrown away. `print x`
        // is two of them, `print` and `x`, and does nothing.
        if (! std::holds_alternative<Call> (expr->node))
            fail_at (at, "a statement that's only an expression has to be a call, as in print (x)");
        return make_stmt<ExprStmt> (std::move (expr));
    }

    if (_current.type == Token::kw_function) {
        const uint32_t at = _current.position;
        advance();
        std::string name { expect (Token::identifier, "a function name").lexeme };
        return make_stmt<VarAssign> (name, function (at), true);
    }

    error ("a statement");
}

// import a.b (as c)?, or from a.b import x (as y)? (, z (as w)?)*
StmtPtr Parser::import_statement() {
    const bool from = _current.type == Token::kw_from;
    if (_blocks > 1)
        fail (std::string ("'") + (from ? "from" : "import") + "' only at the top level of a file");
    advance();
    Import node;
    node.module = module_name();
    if (! from) {
        // The last part of the name, unless `as` gives another
        node.alias = node.module.substr (node.module.rfind ('.') + 1);
        if (_current.type == Token::kw_as) {
            advance();
            node.alias = expect (Token::identifier, "a name after 'as'").lexeme;
        }
        return make_stmt<Import> (std::move (node));
    }

    expect (Token::kw_import, "'import' after the module name");
    while (true) {
        Import::Name name;
        name.where = location (_current.position);
        name.name  = expect (Token::identifier, "a name to import").lexeme;
        name.alias = name.name;
        if (_current.type == Token::kw_as) {
            advance();
            name.alias = expect (Token::identifier, "a name after 'as'").lexeme;
        }
        node.names.push_back (std::move (name));
        if (_current.type != Token::comma)
            break;
        advance();
    }
    return make_stmt<Import> (std::move (node));
}

// extern "library"? (export? (type name | function name (params): result (= "symbol")?))* end
StmtPtr Parser::extern_block() {
    if (_blocks > 1)
        fail ("'extern' only at the top level of a file");
    advance();
    std::string library;
    if (_current.type == Token::string) {
        library = string_value (_current);
        if (library.empty())
            error ("a library's name, such as \"lilv-0\", or no name for C functions already in the program");
        advance();
    }

    Extern node;
    while (_current.type != Token::kw_end) {
        ExternFunction function;
        function.where = location (_current.position);
        if (_current.type == Token::kw_export) {
            function.exported = true;
            advance();
        }
        if (_current.type == Token::kw_type) {
            advance();
            Extern::Type type { std::string (expect (Token::identifier, "a type name").lexeme), function.exported, function.where };
            if (_current.type == Token::assign)
                fail ("a type in an extern block is a pointer C gives and takes, so it has no '=': write type " + type.name);
            node.types.push_back (std::move (type));
            continue;
        }
        if (_current.type == Token::kw_struct) {
            // struct Name, then a field on each line, `name: type`, then end
            advance();
            Extern::Type type { std::string (expect (Token::identifier, "a struct name").lexeme), function.exported, function.where, true };
            while (_current.type != Token::kw_end) {
                type.fields.emplace_back (expect (Token::identifier, "a field name, or 'end' after the struct's last field").lexeme);
                expect (Token::colon, "':' and a type after the field name");
                type.field_types.push_back (type_expression());
            }
            advance();
            if (type.fields.empty())
                fail ("the struct '" + type.name + "' needs at least one field");
            node.types.push_back (std::move (type));
            continue;
        }
        if (_current.type != Token::kw_function)
            error ("'type', 'struct', 'function' or 'end' in an extern block");
        advance();
        function.name    = expect (Token::identifier, "a function name").lexeme;
        function.symbol  = function.name;
        function.library = library;

        // Every parameter needs a type: it says how the value is given to C
        expect (Token::lparen, "'(' after the function name");
        while (_current.type != Token::rparen) {
            if (! function.params.empty())
                expect (Token::comma, "',' or ')' after a parameter");
            function.params.emplace_back (expect (Token::identifier, "a parameter name").lexeme);
            expect (Token::colon, "':' and a type after the parameter name: a C function's parameters need types");
            function.param_types.push_back (type_expression());
        }
        advance();
        if (_current.type == Token::colon) {
            advance();
            function.result = std::make_unique<TypeExpr> (type_expression());
        }

        // A different name in C, such as a library's prefix that Lui code
        // leaves out
        if (_current.type == Token::assign) {
            advance();
            if (_current.type != Token::string)
                error ("the C function's name, in quotes, after '='");
            function.symbol = string_value (_current);
            if (function.symbol.empty())
                error ("the C function's name, in quotes, after '='");
            advance();
        }
        node.functions.push_back (std::move (function));
    }
    advance();
    return make_stmt<Extern> (std::move (node));
}

// class Name, then its fields, `name: T = value`, and its methods,
// `function name (...) ... end`, in any order, then end
StmtPtr Parser::class_declaration() {
    if (_blocks > 1)
        fail ("'class' only at the top level of a file");
    advance();
    ClassDecl node;
    node.name = expect (Token::identifier, "a class name").lexeme;
    if (_current.type == Token::colon) {
        advance();
        node.base = std::make_unique<TypeExpr> (type_expression());
        while (_current.type == Token::comma) {
            advance();
            node.interfaces.push_back (type_expression());
        }
    }
    _has_base = node.base != nullptr;
    while (_current.type != Token::kw_end) {
        const uint32_t at    = _current.position;
        const bool overrides = _current.type == Token::kw_override;
        if (overrides) {
            advance();
            if (_current.type != Token::kw_function)
                error ("'function' after 'override': only a method can override one of its base class's");
        }
        if (_current.type == Token::kw_function) {
            advance();
            std::string name { expect (Token::identifier, "a method name").lexeme };
            _in_method  = true;
            auto method = function (at);
            _in_method  = false;
            // Its first parameter is self, the object it's called on
            auto& f = std::get<Function> (method->node);
            TypeExpr self;
            self.name  = node.name;
            self.where = location (at);
            f.args.insert (f.args.begin(), "self");
            f.arg_types.insert (f.arg_types.begin(), std::make_unique<TypeExpr> (std::move (self)));
            node.methods.push_back ({ std::move (name), std::move (method), location (at), overrides });
            continue;
        }
        if (_current.type != Token::identifier)
            error ("a field, 'function' or 'end' in a class");
        std::string name { _current.lexeme };
        advance();
        expect (Token::colon, "':' and a type after the field name");
        TypeExpr type = type_expression();
        ExprPtr value;
        if (_current.type == Token::assign) {
            advance();
            value = expression();
        }
        const Value key { _strings.intern_fixed (name) };
        node.fields.push_back ({ std::move (name), std::move (type), std::move (value), location (at), key });
    }
    advance();
    return make_stmt<ClassDecl> (std::move (node));
}

// interface Name (function name (param: type, ...): result)* end. Each
// method is only its signature: a class that satisfies the interface
// writes the body.
StmtPtr Parser::interface_declaration() {
    if (_blocks > 1)
        fail ("'interface' only at the top level of a file");
    advance();
    InterfaceDecl node;
    node.name = expect (Token::identifier, "an interface name").lexeme;
    while (_current.type != Token::kw_end) {
        const uint32_t at = _current.position;
        if (_current.type != Token::kw_function)
            error ("'function' or 'end' in an interface: it lists methods without bodies, as in function now(): double");
        advance();
        std::string name { expect (Token::identifier, "a method name").lexeme };
        expect (Token::lparen, "'(' after the method's name");
        TypeExpr type;
        type.kind  = TypeExpr::function;
        type.where = location (at);
        if (_current.type != Token::rparen) {
            while (true) {
                expect (Token::identifier, "a parameter name");
                expect (Token::colon, "':' and the parameter's type: an interface gives every parameter's type");
                type.items.push_back (type_expression());
                if (_current.type != Token::comma)
                    break;
                advance();
            }
        }
        expect (Token::rparen, "')' after the parameters");
        if (_current.type == Token::colon) {
            advance();
            type.items.push_back (type_expression());
            type.has_result = true;
        }
        node.methods.push_back ({ std::move (name), std::move (type), location (at) });
    }
    advance();
    return make_stmt<InterfaceDecl> (std::move (node));
}

// A module's name: names joined by dots, such as filters.biquad
std::string Parser::module_name() {
    std::string name { expect (Token::identifier, "a module name").lexeme };
    while (_current.type == Token::dot) {
        advance();
        name += ".";
        name += expect (Token::identifier, "a name after '.'").lexeme;
    }
    return name;
}

// export var ..., export function ..., export type ... or export class ...
StmtPtr Parser::export_statement() {
    if (_blocks > 1)
        fail ("'export' only at the top level of a file");
    advance();
    if (_current.type != Token::kw_var && _current.type != Token::kw_function && _current.type != Token::kw_type && _current.type != Token::kw_class && _current.type != Token::kw_interface)
        error ("'var', 'function', 'type', 'class' or 'interface' after 'export'");
    auto stmt = statement_node();
    if (auto* var = std::get_if<VarAssign> (&stmt->node))
        var->exported = true;
    else if (auto* node = std::get_if<ClassDecl> (&stmt->node))
        node->exported = true;
    else if (auto* node = std::get_if<InterfaceDecl> (&stmt->node))
        node->exported = true;
    else
        std::get<TypeDecl> (stmt->node).exported = true;
    return stmt;
}

// `target = value`, `target += value` and the like, or `target++` / `target--`,
// with the target already parsed. `++` and `--` add and subtract 1. They're
// statements only: an assignment has no value.
StmtPtr Parser::assignment (ExprPtr target) {
    auto* var   = std::get_if<Variable> (&target->node);
    auto* index = std::get_if<Index> (&target->node);
    if (var == nullptr && index == nullptr)
        fail ("can't assign to this expression: only a variable, t[key] or t.name can be assigned");

    const bool step   = _current.type == Token::increment || _current.type == Token::decrement;
    const auto op     = *assignment_operator (_current.type);
    const uint32_t at = _current.position;
    advance();
    auto value = step ? make_expr<Literal> (at, Value { 1 }) : expression();

    if (index != nullptr) {
        if (op == Token::assign)
            return make_stmt<IndexAssign> (std::move (index->object), std::move (index->key), std::move (value));
        return make_stmt<IndexUpdate> (std::move (index->object), std::move (index->key), op, std::move (value));
    }

    // Reading a variable has no side effects, so `x += v` can be `x = x + v`
    std::string name = var->name;
    if (op != Token::assign)
        value = make_expr<Binary> (at, std::move (target), op, std::move (value));
    return make_stmt<Assign> (std::move (name), std::move (value));
}

// Semicolons are optional separators: any number may appear before or after a statement
void Parser::skip_semicolons() {
    while (_current.type == Token::semicolon)
        advance();
}

// True when the current token ends a block
bool Parser::at_block_end() const {
    switch (_current.type) {
        case Token::end:
        case Token::kw_end:
        case Token::kw_else:
        case Token::kw_elseif:
            return true;
        default:
            return false;
    }
}

// if c then ... (elseif c then ...)* (else ...)? end
StmtPtr Parser::if_statement() {
    const auto if_line = location (_current.position).line;
    If node;

    do {
        advance(); // `if` or `elseif`
        If::Branch branch;
        branch.condition = expression();
        expect (Token::kw_then, "'then' after the condition");
        branch.body = block();
        node.branches.push_back (std::move (branch));
    } while (_current.type == Token::kw_elseif);

    if (_current.type == Token::kw_else) {
        advance();
        node.otherwise = block();
    }

    expect (Token::kw_end, "'end' to close the 'if' on line " + std::to_string (if_line));
    return make_stmt<If> (std::move (node));
}

// `return [expression]`, which must be the last statement in its block
StmtPtr Parser::return_statement() {
    advance();

    // A value follows only if the next token can begin an expression, so
    // `return` followed by a statement, `end` or `;` has no value
    ExprPtr value;
    if (starts_expression (_current.type))
        value = expression();

    // Anything left before the end of the block comes after the return
    skip_semicolons();
    if (! at_block_end())
        fail ("'return' must be the last statement in its block");

    return make_stmt<Return> (std::move (value));
}

StmtPtr Parser::while_statement() {
    const auto line = location (_current.position).line;
    advance();
    auto condition = expression();
    expect (Token::kw_do, "'do' after while condition");
    ++_loops;
    auto body = block();
    --_loops;
    expect (Token::kw_end, "'end' to close the 'while' on line " + std::to_string (line));
    return make_stmt<While> (std::move (condition), std::move (body));
}

// The rest of a function after `function` and any name, which starts at
// `position`: (a: A, b: B): R body end
ExprPtr Parser::function (uint32_t position) {
    expect (Token::lparen, "'(' after function");

    std::vector<std::string> args;
    std::vector<TypeExprPtr> types;
    auto parameter = [&]() {
        args.emplace_back (expect (Token::identifier, "a parameter name").lexeme);
        TypeExprPtr type;
        if (_current.type == Token::colon) {
            advance();
            type = std::make_unique<TypeExpr> (type_expression());
        }
        types.push_back (std::move (type));
    };

    if (_current.type != Token::rparen) {
        parameter();
        while (_current.type == Token::comma) {
            advance();
            parameter();
        }
    }

    expect (Token::rparen, "')' after the parameters");

    TypeExprPtr result;
    if (_current.type == Token::colon) {
        advance();
        result = std::make_unique<TypeExpr> (type_expression());
    }

    // A loop around the function isn't one that break and continue in it can leave
    const auto loops = std::exchange (_loops, 0);
    auto blk         = block();
    _loops           = loops;
    expect (Token::kw_end, "'end' after function body");
    return make_expr<Function> (position, std::move (args), std::move (types), std::move (result), std::move (blk));
}

// A type: a name such as `int`, `[T]`, `[K: V]`, `{ a: A, b: B }` or
// `(A, B) -> R`, with `?` after it if it can be nil
TypeExpr Parser::type_expression() {
    const Nesting level { *this };
    TypeExpr type = base_type();
    if (_current.type == Token::multiply) {
        // S*: a pointer to a struct
        TypeExpr pointer;
        pointer.kind  = TypeExpr::pointer;
        pointer.where = type.where;
        pointer.items.push_back (std::move (type));
        type = std::move (pointer);
        advance();
    }
    if (_current.type != Token::question)
        return type;

    TypeExpr optional;
    optional.kind  = TypeExpr::optional;
    optional.where = type.where;
    optional.items.push_back (std::move (type));
    advance();
    return optional;
}

TypeExpr Parser::base_type() {
    TypeExpr type;
    type.where = location (_current.position);

    switch (_current.type) {
        // A name, or a module's type, as in biquad.Coeffs
        case Token::identifier:
            type.name = _current.lexeme;
            advance();
            if (_current.type == Token::dot) {
                advance();
                type.name += ".";
                type.name += expect (Token::identifier, "a type name after '.'").lexeme;
            }
            return type;

        // [T], [T, N] or [K: V]
        case Token::lbracket:
            advance();
            type.kind = TypeExpr::array;
            type.items.push_back (type_expression());
            if (_current.type == Token::comma) {
                advance();
                const auto length = _current.type == Token::number ? to_number (_current.lexeme) : std::nullopt;
                if (! length || ! length->is_int() || length->as_int() <= 0)
                    fail ("expected a fixed-size array's length, a whole number above 0, as in [float, 256]");
                advance();
                type.kind   = TypeExpr::fixed;
                type.length = static_cast<std::size_t> (length->as_int());
            } else if (_current.type == Token::colon) {
                advance();
                type.kind = TypeExpr::map;
                type.items.push_back (type_expression());
            }
            expect (Token::rbracket, "']' to close the type");
            return type;

        // { a: A, b: B }, with an optional ',' after the last field
        case Token::lbrace:
            advance();
            type.kind = TypeExpr::record;
            while (_current.type != Token::rbrace) {
                type.fields.emplace_back (expect (Token::identifier, "a field name").lexeme);
                expect (Token::colon, "':' after the field name");
                type.items.push_back (type_expression());
                if (_current.type != Token::comma)
                    break;
                advance();
            }
            if (type.fields.empty())
                fail ("a record type needs at least one field");
            expect (Token::rbrace, "'}' to close the record type");
            return type;

        // (A, B) -> R is a function type, and (A, B) -> () one whose
        // function returns no value. (T) alone is T: brackets group a type,
        // as in ((int) -> int)?, an optional function.
        case Token::lparen: {
            advance();
            std::vector<TypeExpr> items;
            if (_current.type != Token::rparen) {
                items.push_back (type_expression());
                while (_current.type == Token::comma) {
                    advance();
                    items.push_back (type_expression());
                }
            }
            expect (Token::rparen, "')' to close the brackets");
            if (_current.type != Token::arrow) {
                if (items.empty()) {
                    type.kind = TypeExpr::nothing;
                    return type;
                }
                if (items.size() > 1)
                    error ("'->' and a result type after a function type's parameters");
                return std::move (items[0]);
            }
            advance();
            type.kind       = TypeExpr::function;
            type.items      = std::move (items);
            TypeExpr result = type_expression();
            if (result.kind != TypeExpr::nothing) {
                type.items.push_back (std::move (result));
                type.has_result = true;
            }
            return type;
        }

        default:
            error ("a type");
    }
}

// { entry, entry, ... }: entries are separated by ',' or ';', with an
// optional one after the last. An entry is `[key] = value`, `name = value`
// (the string key "name"), or a value alone, which gets the next key from 0.
ExprPtr Parser::table_constructor() {
    const uint32_t at = _current.position;
    advance(); // '{'
    TableConstructor node;

    while (_current.type != Token::rbrace && _current.type != Token::end) {
        TableConstructor::Entry entry;
        if (_current.type == Token::lbracket) {
            advance();
            entry.key = expression();
            expect (Token::rbracket, "']' after the key");
            expect (Token::assign, "'=' after the key");
        } else if (_current.type == Token::identifier && peek().type == Token::assign) {
            entry.key   = make_expr<Literal> (_current.position, Value { _strings.intern_fixed (_current.lexeme) });
            entry.named = true;
            advance(); // the name
            advance(); // '='
        } else {
            ++node.positional;
        }
        entry.value = expression();
        node.entries.push_back (std::move (entry));

        if (_current.type != Token::comma && _current.type != Token::semicolon)
            break;
        advance();
    }

    expect (Token::rbrace, "'}' to close the table");
    return make_expr<TableConstructor> (at, std::move (node));
}

ExprPtr Parser::expression() {
    const Nesting level { *this };
    return binary (1);
}

namespace {
// How tightly each binary operator binds, from `or` (1) to `*` (11), or 0 for
// a token that isn't one. Unary operators bind tighter than all of them.
// `&`, `^` and `|` bind more loosely than `==`: x & mask == 0 is x & (mask == 0).
int precedence (Token::Type type) {
    switch (type) {
        case Token::kw_or:
            return 1;
        case Token::kw_and:
            return 2;
        case Token::bit_or:
            return 3;
        case Token::bit_xor:
            return 4;
        case Token::bit_and:
            return 5;
        case Token::equal:
        case Token::not_equal:
            return 6;
        case Token::less:
        case Token::less_equal:
        case Token::greater:
        case Token::greater_equal:
            return 7;
        case Token::shift_left:
        case Token::shift_right:
            return 8;
        case Token::concat:
            return 9;
        case Token::add:
        case Token::subtract:
            return 10;
        case Token::multiply:
        case Token::divide:
        case Token::modulo:
            return 11;
        default:
            return 0;
    }
}
} // namespace

// Operators that bind at least as tightly as `min_precedence`, and their
// operands, by precedence climbing: the right operand takes only operators
// that bind tighter, so a - b - c is (a - b) - c and a + b * c is a + (b * c).
// `..` is right-associative, so its right operand also takes more `..`:
// a .. b .. c is a .. (b .. c).
ExprPtr Parser::binary (int min_precedence) {
    auto expr = unary();
    while (true) {
        const auto op     = _current.type;
        const int level   = precedence (op);
        const uint32_t at = _current.position;
        if (level == 0 || level < min_precedence)
            return expr;
        advance();

        ExprPtr rhs;
        if (op == Token::concat) {
            // The only recursion here that a long chain makes deeper
            const Nesting nested { *this };
            rhs = binary (level);
        } else {
            rhs = binary (level + 1);
        }

        if (op == Token::kw_and || op == Token::kw_or)
            expr = make_expr<Logical> (at, std::move (expr), op, std::move (rhs));
        else
            expr = make_expr<Binary> (at, std::move (expr), op, std::move (rhs));
    }
}

// Right-associative: the operand is itself a unary, so `- - x` and `not not x` nest
ExprPtr Parser::unary() {
    if (_current.type == Token::subtract || _current.type == Token::bit_not || _current.type == Token::kw_not) {
        const auto op     = _current.type;
        const uint32_t at = _current.position;
        advance();
        const Nesting level { *this };
        return make_expr<Unary> (at, op, unary());
    }
    return conversion();
}

// A call followed by any number of `as Class`, which bind tighter than any
// binary operator: s as Circle != nil compares the conversion with nil
ExprPtr Parser::conversion() {
    auto expr = call();
    while (_current.type == Token::kw_as) {
        const uint32_t at = _current.position;
        advance();
        const Nesting level { *this };
        expr = make_expr<Conversion> (at, std::move (expr), std::make_unique<TypeExpr> (type_expression()));
    }
    return expr;
}

// A primary followed by any number of calls `(args)`, indexes `[key]` and
// fields `.name`, applied left to right: t.items[0] (x) indexes t, then
// indexes the result, then calls that.
ExprPtr Parser::call() {
    auto expr = primary();

    while (true) {
        const uint32_t at = _current.position;
        if (_current.type == Token::lparen) {
            expr = make_expr<Call> (at, std::move (expr), arguments());
        } else if (_current.type == Token::lbracket) {
            advance();
            auto key = expression();
            expect (Token::rbracket, "']' after the index");
            expr = make_expr<Index> (at, std::move (expr), std::move (key));
        } else if (_current.type == Token::dot) {
            advance();
            const Token name = expect (Token::identifier, "a field name after '.'");
            auto key         = make_expr<Literal> (name.position, Value { _strings.intern_fixed (name.lexeme) });
            expr             = make_expr<Index> (at, std::move (expr), std::move (key));
        } else {
            return expr;
        }
    }
}

// `( a, b, ... )`: a call's arguments, from its '('
std::vector<ExprPtr> Parser::arguments() {
    advance();
    std::vector<ExprPtr> args;
    if (_current.type != Token::rparen) {
        args.push_back (expression());
        while (_current.type == Token::comma) {
            advance();
            args.push_back (expression());
        }
    }
    expect (Token::rparen, "')' after the arguments");
    return args;
}

// if c then a (elseif c then b)* else d. There's no `end`: the `else` branch
// is a whole expression, so it reaches as far right as it can.
ExprPtr Parser::conditional() {
    const uint32_t at = _current.position;
    advance(); // `if` or `elseif`
    auto condition = expression();
    expect (Token::kw_then, "'then' after the condition");
    auto then = expression();
    ExprPtr otherwise;
    if (_current.type == Token::kw_elseif) {
        otherwise = conditional();
    } else {
        expect (Token::kw_else, "'else': a conditional expression needs one, so it always has a value");
        otherwise = expression();
    }
    return make_expr<Conditional> (at, std::move (condition), std::move (then), std::move (otherwise));
}

ExprPtr Parser::primary() {
    const uint32_t at = _current.position;
    if (_current.type == Token::number) {
        auto value = to_number (_current.lexeme);
        if (! value)
            fail ("integer literal '" + std::string (_current.lexeme) + "' is too large");
        advance();
        return make_expr<Literal> (at, *value);
    }

    if (_current.type == Token::string) {
        const Value value { _strings.intern_fixed (string_value (_current)) };
        advance();
        return make_expr<Literal> (at, value);
    }

    if (_current.type == Token::kw_true || _current.type == Token::kw_false) {
        const bool value = _current.type == Token::kw_true;
        advance();
        return make_expr<Literal> (at, Value (value));
    }

    if (_current.type == Token::kw_nil) {
        advance();
        return make_expr<Literal> (at, Value());
    }

    if (_current.type == Token::lparen) {
        advance();
        auto expr = expression();
        expect (Token::rparen, "closing ')'");
        return expr;
    }

    if (_current.type == Token::kw_if)
        return conditional();

    if (_current.type == Token::identifier) {
        std::string name { _current.lexeme };
        advance();
        return make_expr<Variable> (at, name);
    }

    // The object a method was called on: its first parameter
    if (_current.type == Token::kw_self) {
        if (! _in_method)
            fail ("'self' is only in a class's methods, where it's the object the method was called on");
        advance();
        return make_expr<Variable> (at, std::string ("self"));
    }

    // `super.name (...)`: a call of the base class's version of a method on
    // self. It's only ever a call, so it's parsed whole here.
    if (_current.type == Token::kw_super) {
        if (! _in_method || ! _has_base)
            fail ("'super' is only in the methods of a class that extends another, where super.name (...) calls the base class's version");
        advance();
        expect (Token::dot, "'.' and a method's name after 'super', as in super.init (...)");
        const Token name = expect (Token::identifier, "a method's name after 'super.'");
        if (_current.type != Token::lparen)
            error ("'(' after super." + std::string (name.lexeme) + ": super only calls a method");
        auto self                              = make_expr<Variable> (at, std::string ("self"));
        auto key                               = make_expr<Literal> (name.position, Value { _strings.intern_fixed (name.lexeme) });
        auto callee                            = make_expr<Index> (at, std::move (self), std::move (key));
        const uint32_t call_at                 = _current.position;
        auto call                              = make_expr<Call> (call_at, std::move (callee), arguments());
        std::get<Call> (call->node).super_call = true;
        return call;
    }

    if (_current.type == Token::kw_function) {
        advance();
        return function (at);
    }

    if (_current.type == Token::lbrace)
        return table_constructor();

    if (_current.type == Token::error && _current.lexeme.starts_with ('"'))
        fail ("unterminated string");

    error ("an expression");
}

} // namespace lui
