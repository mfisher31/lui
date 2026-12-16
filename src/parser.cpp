#include <charconv>
#include <sstream>
#include <stdexcept>
#include <string>

#include "parser.hpp"
#include "source.hpp"
#include "syntaxtree.hpp"
#include "token.hpp"

namespace {
double to_number (std::string_view lexeme) {
    double value { 0.0 };
    std::from_chars (lexeme.data(),
                     lexeme.data() + lexeme.size(),
                     value);
    return value;
}
} // namespace
Parser::Parser (std::string_view code)
    : _code (code),
      _scanner (code) {
    _current = _scanner.next();
}
Parser::~Parser() {}

Program Parser::parse (std::string_view code) {
    Parser p { code };
    Program program;
    while (p._current.type != Token::end)
        program.push_back (p.statement());
    return program;
}

ExprPtr Parser::parse_expression (std::string_view code) {
    Parser p { code };
    auto expr = p.expression();
    if (p._current.type != Token::end)
        p.error ("end of expression");
    return expr;
}

void Parser::advance() {
    _current = _scanner.next();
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
    msg << "error:" << line_col (_code, _current.position);
    msg << " expected " << what << ", found ";
    if (_current.type == Token::end) {
        msg << "end of input";
    } else {
        msg << "'" << _current.lexeme << "'";
    }
    throw std::runtime_error (msg.str());
}

StmtPtr Parser::statement() {
    if (_current.type == Token::kw_print) {
        advance();
        return make_stmt<Print> (expression());
    }

    if (_current.type == Token::kw_var) {
        advance();
        std::string name { expect (Token::identifier, "a variable name").lexeme };
        expect (Token::assign, "'=' after variable name");
        return make_stmt<VarAssign> (name, expression());
    }

    if (_current.type == Token::identifier) {
        std::string name { _current.lexeme };
        advance();
        expect (Token::assign, "'=' after identifier in statement");
        return make_stmt<VarAssign> (name, expression());
    }

    error ("a statement");
}

ExprPtr Parser::expression() {
    return additive();
}

ExprPtr Parser::additive() {
    auto expr = multiplicative();
    while (_current.type == Token::add || _current.type == Token::subtract) {
        char op = _current.lexeme[0];
        advance();
        expr = make_expr<Binary> (std::move (expr), op, multiplicative());
    }
    return expr;
}

ExprPtr Parser::multiplicative() {
    auto expr = primary();
    while (_current.type == Token::multiply || _current.type == Token::divide) {
        char op = _current.lexeme[0];
        advance();
        expr = make_expr<Binary> (std::move (expr), op, primary());
    }
    return expr;
}

ExprPtr Parser::primary() {
    if (_current.type == Token::number) {
        double value = to_number (_current.lexeme);
        advance();
        return make_expr<Number> (value);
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

    error ("an expression");
}
