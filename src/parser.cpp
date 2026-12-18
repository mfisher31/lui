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
    uint32_t operator() (const Index& i) const { return tallest (i.object, i.key); }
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
ExprPtr Parser::make_expr (Args&&... args) {
    auto expr    = ::make_expr<Nd> (std::forward<Args> (args)...);
    expr->height = 1 + std::visit (ChildHeight {}, expr->node);
    if (expr->height > max_nesting)
        fail ("nesting too deep");
    return expr;
}

template <class Nd, typename... Args>
StmtPtr Parser::make_stmt (Args&&... args) {
    auto stmt    = ::make_stmt<Nd> (std::forward<Args> (args)...);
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
        case Token::kw_true:
        case Token::kw_false:
        case Token::kw_nil:
        case Token::kw_function:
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
    _current = _scanner.next();
}
Parser::~Parser() {}

Program Parser::parse (std::string_view code, StringTable& strings) {
    Parser p { code, strings };
    Program program { p.block() };
    // block() stops at a keyword that ends a block; at the top level there's
    // no block for it to end
    if (p._current.type != Token::end)
        p.error ("a statement");
    resolver::resolve (program);
    return program;
}

// Statements up to the end of the block: `end`, `else`, `elseif` or the end of the input
Block Parser::block() {
    const Nesting level { *this };
    Block statements;
    skip_semicolons();
    while (! at_block_end()) {
        statements.push_back (statement());
        skip_semicolons();
    }
    return statements;
}

ExprPtr Parser::parse_expression (std::string_view code, StringTable& strings) {
    Parser p { code, strings };
    auto expr = p.expression();
    if (p._current.type != Token::end)
        p.error ("end of expression");
    resolver::resolve (*expr);
    return expr;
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
    msg << "error:" << line_col (_code, position) << " " << message;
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

StmtPtr Parser::statement() {
    if (_current.type == Token::kw_return)
        return return_statement();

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

    if (_current.type == Token::kw_var) {
        advance();
        std::string name { expect (Token::identifier, "a variable name").lexeme };
        expect (Token::assign, "'=' after variable name");
        return make_stmt<VarAssign> (name, expression());
    }

    // A name starts an assignment, `x = 1` or `t[k] = 1`, or an expression
    // statement such as a call. Parse the expression first; an assignment
    // operator after it decides which, and what it assigns to.
    if (_current.type == Token::identifier) {
        auto expr = expression();
        if (assignment_operator (_current.type))
            return assignment (std::move (expr));
        return make_stmt<ExprStmt> (std::move (expr));
    }

    if (_current.type == Token::kw_function) {
        advance();
        std::string name { expect (Token::identifier, "a function name").lexeme };
        return make_stmt<VarAssign> (name, function(), true);
    }

    error ("a statement");
}

// `target = value`, `target += value` and the like, or `target++` / `target--`,
// with the target already parsed. `++` and `--` add and subtract 1. They're
// statements only: an assignment has no value.
StmtPtr Parser::assignment (ExprPtr target) {
    auto* var   = std::get_if<Variable> (&target->node);
    auto* index = std::get_if<Index> (&target->node);
    if (var == nullptr && index == nullptr)
        fail ("can't assign to this expression: only a variable, t[key] or t.name can be assigned");

    const bool step = _current.type == Token::increment || _current.type == Token::decrement;
    const auto op   = *assignment_operator (_current.type);
    advance();
    auto value = step ? make_expr<Literal> (Value { 1 }) : expression();

    if (index != nullptr) {
        if (op == Token::assign)
            return make_stmt<IndexAssign> (std::move (index->object), std::move (index->key), std::move (value));
        return make_stmt<IndexUpdate> (std::move (index->object), std::move (index->key), op, std::move (value));
    }

    // Reading a variable has no side effects, so `x += v` can be `x = x + v`
    std::string name = var->name;
    if (op != Token::assign)
        value = make_expr<Binary> (std::move (target), op, std::move (value));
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
    const auto if_line = line_col (_code, _current.position).line;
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
    const auto line = line_col (_code, _current.position).line;
    advance();
    auto condition = expression();
    expect (Token::kw_do, "'do' after while condition");
    ++_loops;
    auto body = block();
    --_loops;
    expect (Token::kw_end, "'end' to close the 'while' on line " + std::to_string (line));
    return make_stmt<While> (std::move (condition), std::move (body));
}

ExprPtr Parser::function() {
    expect (Token::lparen, "'(' after function");

    std::vector<std::string> args;
    auto emplace_arg = [&]() {
        args.emplace_back (expect (Token::identifier, "an argument name").lexeme);
    };

    if (_current.type != Token::rparen) {
        emplace_arg();
        while (_current.type == Token::comma) {
            advance();
            emplace_arg();
        }
    }

    expect (Token::rparen, "')' after argument list");

    // A loop around the function isn't one that break and continue in it can leave
    const auto loops = std::exchange (_loops, 0);
    auto blk         = block();
    _loops           = loops;
    expect (Token::kw_end, "'end' after function body");
    return make_expr<Function> (std::move (args), std::move (blk));
}

// { entry, entry, ... }: entries are separated by ',' or ';', with an
// optional one after the last. An entry is `[key] = value`, `name = value`
// (the string key "name"), or a value alone, which gets the next key from 0.
ExprPtr Parser::table_constructor() {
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
            entry.key = make_expr<Literal> (Value { _strings.intern (_current.lexeme) });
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
    return make_expr<TableConstructor> (std::move (node));
}

ExprPtr Parser::expression() {
    const Nesting level { *this };
    return logical_or();
}

ExprPtr Parser::logical_or() {
    auto expr = logical_and();
    while (_current.type == Token::kw_or) {
        advance();
        expr = make_expr<Logical> (std::move (expr), Token::kw_or, logical_and());
    }
    return expr;
}

ExprPtr Parser::logical_and() {
    auto expr = bit_or();
    while (_current.type == Token::kw_and) {
        advance();
        expr = make_expr<Logical> (std::move (expr), Token::kw_and, bit_or());
    }
    return expr;
}

// `&`, `^` and `|` bind more loosely than `==`: x & mask == 0 is x & (mask == 0)
ExprPtr Parser::bit_or() {
    auto expr = bit_xor();
    while (_current.type == Token::bit_or) {
        advance();
        expr = make_expr<Binary> (std::move (expr), Token::bit_or, bit_xor());
    }
    return expr;
}

ExprPtr Parser::bit_xor() {
    auto expr = bit_and();
    while (_current.type == Token::bit_xor) {
        advance();
        expr = make_expr<Binary> (std::move (expr), Token::bit_xor, bit_and());
    }
    return expr;
}

ExprPtr Parser::bit_and() {
    auto expr = equality();
    while (_current.type == Token::bit_and) {
        advance();
        expr = make_expr<Binary> (std::move (expr), Token::bit_and, equality());
    }
    return expr;
}

ExprPtr Parser::equality() {
    auto expr = comparison();
    while (_current.type == Token::equal || _current.type == Token::not_equal) {
        const auto op = _current.type;
        advance();
        expr = make_expr<Binary> (std::move (expr), op, comparison());
    }
    return expr;
}

ExprPtr Parser::comparison() {
    auto expr = shift();
    while (_current.type == Token::less || _current.type == Token::less_equal
           || _current.type == Token::greater || _current.type == Token::greater_equal) {
        const auto op = _current.type;
        advance();
        expr = make_expr<Binary> (std::move (expr), op, shift());
    }
    return expr;
}

ExprPtr Parser::shift() {
    auto expr = concat();
    while (_current.type == Token::shift_left || _current.type == Token::shift_right) {
        const auto op = _current.type;
        advance();
        expr = make_expr<Binary> (std::move (expr), op, concat());
    }
    return expr;
}

// Right-associative: a .. b .. c is a .. (b .. c)
ExprPtr Parser::concat() {
    auto expr = additive();
    if (_current.type == Token::concat) {
        advance();
        const Nesting level { *this };
        return make_expr<Binary> (std::move (expr), Token::concat, concat());
    }
    return expr;
}

ExprPtr Parser::additive() {
    auto expr = multiplicative();
    while (_current.type == Token::add || _current.type == Token::subtract) {
        const auto op = _current.type;
        advance();
        expr = make_expr<Binary> (std::move (expr), op, multiplicative());
    }
    return expr;
}

ExprPtr Parser::multiplicative() {
    auto expr = unary();
    while (_current.type == Token::multiply || _current.type == Token::divide || _current.type == Token::modulo) {
        const auto op = _current.type;
        advance();
        expr = make_expr<Binary> (std::move (expr), op, unary());
    }
    return expr;
}

// Right-associative: the operand is itself a unary, so `- - x` and `not not x` nest
ExprPtr Parser::unary() {
    if (_current.type == Token::subtract || _current.type == Token::bit_not || _current.type == Token::kw_not) {
        const auto op = _current.type;
        advance();
        const Nesting level { *this };
        return make_expr<Unary> (op, unary());
    }
    return call();
}

// A primary followed by any number of calls `(args)`, indexes `[key]` and
// fields `.name`, applied left to right: t.items[0] (x) indexes t, then
// indexes the result, then calls that.
ExprPtr Parser::call() {
    auto expr = primary();

    while (true) {
        if (_current.type == Token::lparen) {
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
            expr = make_expr<Call> (std::move (expr), std::move (args));
        } else if (_current.type == Token::lbracket) {
            advance();
            auto key = expression();
            expect (Token::rbracket, "']' after the index");
            expr = make_expr<Index> (std::move (expr), std::move (key));
        } else if (_current.type == Token::dot) {
            advance();
            const Token name = expect (Token::identifier, "a field name after '.'");
            auto key         = make_expr<Literal> (Value { _strings.intern (name.lexeme) });
            expr             = make_expr<Index> (std::move (expr), std::move (key));
        } else {
            return expr;
        }
    }
}

ExprPtr Parser::primary() {
    if (_current.type == Token::number) {
        auto value = to_number (_current.lexeme);
        if (! value)
            fail ("integer literal '" + std::string (_current.lexeme) + "' is too large");
        advance();
        return make_expr<Literal> (*value);
    }

    if (_current.type == Token::string) {
        const Value value { _strings.intern (string_value (_current)) };
        advance();
        return make_expr<Literal> (value);
    }

    if (_current.type == Token::kw_true || _current.type == Token::kw_false) {
        const bool value = _current.type == Token::kw_true;
        advance();
        return make_expr<Literal> (Value (value));
    }

    if (_current.type == Token::kw_nil) {
        advance();
        return make_expr<Literal> (Value());
    }

    if (_current.type == Token::lparen) {
        advance();
        auto expr = expression();
        expect (Token::rparen, "closing ')'");
        return expr;
    }

    if (_current.type == Token::identifier) {
        std::string name { _current.lexeme };
        advance();
        return make_expr<Variable> (name);
    }

    if (_current.type == Token::kw_function) {
        // std::string name { _current.lexeme };
        advance();
        return function();
    }

    if (_current.type == Token::lbrace)
        return table_constructor();

    if (_current.type == Token::error && _current.lexeme.starts_with ('"'))
        fail ("unterminated string");

    error ("an expression");
}
