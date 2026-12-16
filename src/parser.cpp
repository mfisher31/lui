#include <stdexcept>
#include <string>
#include <charconv>

#include "parser.hpp"
#include "syntaxtree.hpp"
#include "token.hpp"

namespace {
    double to_number (std::string_view lexeme) {
        double value { 0.0 };
        std::from_chars(lexeme.data(), 
            lexeme.data() + lexeme.size(),
            value);
        return value;
    }
}
Parser::Parser (std::string_view code)
    : _scanner (code) {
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
    auto expr = p.additive();
    if (p._current.type != Token::end)
        throw std::runtime_error ("unexpected input after expression");
    return expr;
}

void Parser::advance() {
    _current = _scanner.next();
}

StmtPtr Parser::statement() {
    if (_current.type == Token::kw_print) {
        advance();
        return make_stmt (Print { additive() });
    }

    throw std::runtime_error ("expected a statement");
}

ExprPtr Parser::additive() {
    auto expr = multiplicative();
    while (_current.type == Token::add || _current.type == Token::subtract) {
        char op = _current.lexeme[0];
        advance();
        Binary b { std::move (expr), op, multiplicative() };
        expr = make_expr (std::move (b));
    }
    return expr;
}

ExprPtr Parser::multiplicative() {
    auto expr = primary();
    while (_current.type == Token::multiply || _current.type == Token::divide) {
        char op = _current.lexeme[0];
        advance();
        Binary b { std::move (expr), op, primary() };
        expr = make_expr (std::move (b));
    }
    return expr;
}

ExprPtr Parser::primary() {
    if (_current.type == Token::number) {
        Number num { to_number (_current.lexeme) };
        advance();
        return make_expr (num);
    }

    if (_current.type == Token::lparen) {
        advance();
        auto expr = additive();
        if (_current.type == Token::rparen) {
            advance();
            return expr;
        } else {
            throw std::runtime_error("expected closing ')'");
        }
    }

    throw std::runtime_error("error parsing primary expression");
    return nullptr;
}
