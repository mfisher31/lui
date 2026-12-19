// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstdint>
#include <ostream>
#include <string_view>

namespace lui {

struct SourceLocation {
    uint32_t line { 1 };
    uint32_t col { 1 };

    friend std::ostream& operator<< (std::ostream& out, const SourceLocation& loc) {
        return out << loc.line << ":" << loc.col;
    }
};

inline SourceLocation line_col (std::string_view code, uint32_t pos) {
    SourceLocation loc;
    for (uint32_t i = 0; i < pos && i < code.size(); ++i) {
        const char c = code[i];
        if (c == '\n') {
            ++loc.line;
            loc.col = 1;
        } else {
            ++loc.col;
        }
    }
    return loc;
}

} // namespace lui
