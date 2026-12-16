#pragma once

#include <cstdint>
#include <string_view>

struct Token {
    enum Type {
        add,
        subtract,
        multiply,
        divide,

        assign,

        lparen,
        rparen,

        number,
        identifier,

        // keywords: prefixed because most (if, for, and, not...) are C++ keywords too
        kw_print,
        kw_var,

        end,
        error
    };

    Type type;
    std::string_view lexeme;
    uint32_t position;
};
