// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstdint>
#include <string_view>

namespace lui {

struct Token {
    enum Type {
        add,
        subtract,
        multiply,
        divide,
        modulo,
        concat,

        bit_and,     // &
        bit_or,      // |
        bit_xor,     // ^
        bit_not,     // ~
        shift_left,  // <<
        shift_right, // >>

        assign,
        add_assign,      // +=
        subtract_assign, // -=
        multiply_assign, // *=
        divide_assign,   // /=
        modulo_assign,   // %=
        concat_assign,   // ..=
        and_assign,      // &=
        or_assign,       // |=
        xor_assign,      // ^=
        left_assign,     // <<=
        right_assign,    // >>=
        increment,       // ++
        decrement,       // --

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
        colon,    // :, before a type
        question, // ?, after a type: it can be nil
        arrow,    // ->, before a function type's result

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
        kw_break,
        kw_continue,
        kw_type,
        kw_import,
        kw_from,
        kw_export,
        kw_as,
        kw_extern,
        kw_struct,
        kw_class,
        kw_self,
        kw_super,
        kw_override,
        kw_interface,

        end,
        error
    };

    Type type;
    std::string_view lexeme;
    uint32_t position;
};

} // namespace lui
