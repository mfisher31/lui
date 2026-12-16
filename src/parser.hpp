#pragma once

#include <string_view>

#include "scanner.hpp"
#include "syntaxtree.hpp"
#include "token.hpp"

class Parser final {
public:
    ~Parser();
    static Program parse (std::string_view code);
    static ExprPtr parse_expression (std::string_view code);

private:
    explicit Parser (std::string_view code);
    std::string_view _code;
    Scanner _scanner;
    Token _current;

    void advance();
    Token expect (Token::Type type, std::string_view what);
    [[noreturn]] void error (std::string_view what) const;

    StmtPtr statement();

    ExprPtr expression();
    ExprPtr additive();
    ExprPtr multiplicative();
    ExprPtr primary();
};
