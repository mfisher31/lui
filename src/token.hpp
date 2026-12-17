#pragma once

#include <cstdint>
#include <string_view>

struct Token {
    enum Type {
        add,
        subtract,
        multiply,
        divide,
        modulo,
        concat,

        assign,

        equal,         // ==
        not_equal,     // !=
        less,          // <
        less_equal,    // <=
        greater,       // >
        greater_equal, // >=

        lparen,
        rparen,
        lbrace,
        rbrace,
        lbracket,
        rbracket,
        dot,
        semicolon,
        comma,

        number,
        string,
        identifier,

        // keywords: prefixed because most (if, for, and, not...) are C++ keywords too
        kw_var,
        kw_true,
        kw_false,
        kw_nil,
        kw_not,
        kw_and,
        kw_or,
        kw_return,
        kw_if,
        kw_then,
        kw_elseif,
        kw_else,
        kw_end,
        kw_function,
        kw_while,
        kw_do,

        end,
        error
    };

    Type type;
    std::string_view lexeme;
    uint32_t position;
};
