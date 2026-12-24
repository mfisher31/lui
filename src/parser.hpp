// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <string_view>
#include <vector>

#include "scanner.hpp"
#include "source.hpp"
#include "stringtable.hpp"
#include "syntaxtree.hpp"
#include "threadstack.hpp"
#include "token.hpp"

namespace lui {

class Parser final {
public:
    ~Parser();
    /** Parses a whole program, and resolves its variables (see resolver.hpp).
        String literals are interned in `strings`, which must outlive the
        program. */
    static Program parse (std::string_view code, StringTable& strings);

    /** Parses a single expression, for tests and tools. */
    static ExprPtr parse_expression (std::string_view code, StringTable& strings);

    /** Parses a whole program without resolving its variables. Code that
        imports modules is resolved after they're loaded. */
    static Program syntax (std::string_view code, StringTable& strings);

    /** Parses a single expression without resolving its variables. */
    static ExprPtr expression_syntax (std::string_view code, StringTable& strings);

    /** Parses a type on its own, such as "(double) -> int". */
    static TypeExpr type_syntax (std::string_view code, StringTable& strings);

private:
    Parser (std::string_view code, StringTable& strings);
    std::string_view _code;
    StringTable& _strings;
    Scanner _scanner;
    Token _current;
    uint32_t _loops { 0 };     // how many loops the current position is inside, in its function
    uint32_t _blocks { 0 };    // how many blocks the current position is inside: 1 at the top level of a file
    bool _in_method { false }; // inside a class's method, or a function inside one, where `self` is the object
    bool _has_base { false };  // the class whose methods are being parsed extends another, so `super` means its base

    // How deep code can nest: both the syntax tree's height and the parser's
    // own recursion. Deeper is the error "nesting too deep", and so is
    // nesting that would use up the stack of the thread parsing.
    static constexpr uint32_t max_nesting = 200;
    uint32_t _nesting { 0 }; // the parser's recursion, in levels
    StackLimit _stack_limit;

    struct Nesting {
        Parser& parser;
        explicit Nesting (Parser& p);
        ~Nesting();
        Nesting (const Nesting&)            = delete;
        Nesting& operator= (const Nesting&) = delete;
    };

    // Where each line starts, as a byte position
    std::vector<uint32_t> _line_starts;
    SourceLocation location (uint32_t position) const;

    // Makes an expression node written at `position`
    template <class Nd, typename... Args>
    ExprPtr make_expr (uint32_t position, Args&&... args);
    template <class Nd, typename... Args>
    StmtPtr make_stmt (Args&&... args);

    void advance();
    Token peek() const;
    Token expect (Token::Type type, std::string_view what);
    [[noreturn]] void error (std::string_view what) const;
    [[noreturn]] void fail (std::string_view message) const;
    [[noreturn]] void fail_at (uint32_t position, std::string_view message) const;

    std::string string_value (const Token& token) const;

    Block block();

    StmtPtr statement();
    StmtPtr statement_node();
    StmtPtr if_statement();
    StmtPtr assignment (ExprPtr target);
    StmtPtr return_statement();
    StmtPtr while_statement();
    StmtPtr import_statement();
    StmtPtr export_statement();
    std::string module_name();

    bool at_block_end() const;
    void skip_semicolons();

    ExprPtr function (uint32_t position);
    ExprPtr table_constructor();

    StmtPtr extern_block();
    StmtPtr class_declaration();
    TypeExpr type_expression();
    TypeExpr base_type();

    ExprPtr expression();
    ExprPtr binary (int min_precedence);
    ExprPtr conditional();
    StmtPtr interface_declaration();
    ExprPtr unary();
    ExprPtr conversion();
    ExprPtr call();
    std::vector<ExprPtr> arguments();
    ExprPtr primary();
};

} // namespace lui
