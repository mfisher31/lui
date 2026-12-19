// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstdint>
#include <string_view>

#include "token.hpp"

namespace lui {

class Scanner {
public:
    explicit Scanner (std::string_view code);
    Token next();

private:
    std::string_view _code;
    uint32_t _start { 0 };
    uint32_t _current { 0 };

    bool is_end() const;
    char advance();
    char peak() const;
    char peak_next() const;
    bool match (char expected);
    void skip_ignored();
    Token make (Token::Type type) const;
    Token number();
    Token string_literal();
    Token identifier();
};

} // namespace lui
