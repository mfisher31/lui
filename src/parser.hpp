#pragma once

#include <string_view>

#include "scanner.hpp"
#include "stringtable.hpp"
#include "syntaxtree.hpp"
#include "token.hpp"

class Parser final {
public:
    ~Parser();
    /** Parses a whole program, and resolves its variables (see resolver.hpp).
        String literals are interned in `strings`, which must outlive the
        program. */
    static Program parse (std::string_view code, StringTable& strings);

    /** Parses a single expression, for tests and tools. */
    static ExprPtr parse_expression (std::string_view code, StringTable& strings);

private:
    Parser (std::string_view code, StringTable& strings);
    std::string_view _code;
    StringTable& _strings;
    Scanner _scanner;
    Token _current;
    uint32_t _loops { 0 }; // how many loops the current position is inside, in its function

    void advance();
    Token peek() const;
    Token expect (Token::Type type, std::string_view what);
    [[noreturn]] void error (std::string_view what) const;
    [[noreturn]] void fail (std::string_view message) const;
    [[noreturn]] void fail_at (uint32_t position, std::string_view message) const;

    std::string string_value (const Token& token) const;

    Block block();

    StmtPtr statement();
    StmtPtr if_statement();
    StmtPtr assignment (ExprPtr target);
    StmtPtr return_statement();
    StmtPtr while_statement();

    bool at_block_end() const;
    void skip_semicolons();

    ExprPtr function();
    ExprPtr table_constructor();

    ExprPtr expression();
    ExprPtr logical_or();
    ExprPtr logical_and();
    ExprPtr bit_or();
    ExprPtr bit_xor();
    ExprPtr bit_and();
    ExprPtr equality();
    ExprPtr comparison();
    ExprPtr shift();
    ExprPtr concat();
    ExprPtr additive();
    ExprPtr multiplicative();
    ExprPtr unary();
    ExprPtr call();
    ExprPtr primary();
};
