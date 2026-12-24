// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <array>
#include <utility>

#include "scanner.hpp"

namespace lui {

namespace {
constexpr std::array<std::pair<std::string_view, Token::Type>, 30> keywords { { { "var", Token::kw_var },
                                                                                { "true", Token::kw_true },
                                                                                { "false", Token::kw_false },
                                                                                { "nil", Token::kw_nil },
                                                                                { "not", Token::kw_not },
                                                                                { "and", Token::kw_and },
                                                                                { "or", Token::kw_or },
                                                                                { "return", Token::kw_return },
                                                                                { "if", Token::kw_if },
                                                                                { "then", Token::kw_then },
                                                                                { "elseif", Token::kw_elseif },
                                                                                { "else", Token::kw_else },
                                                                                { "end", Token::kw_end },
                                                                                { "function", Token::kw_function },
                                                                                { "while", Token::kw_while },
                                                                                { "do", Token::kw_do },
                                                                                { "break", Token::kw_break },
                                                                                { "continue", Token::kw_continue },
                                                                                { "type", Token::kw_type },
                                                                                { "import", Token::kw_import },
                                                                                { "from", Token::kw_from },
                                                                                { "export", Token::kw_export },
                                                                                { "as", Token::kw_as },
                                                                                { "extern", Token::kw_extern },
                                                                                { "struct", Token::kw_struct },
                                                                                { "class", Token::kw_class },
                                                                                { "self", Token::kw_self },
                                                                                { "super", Token::kw_super },
                                                                                { "override", Token::kw_override },
                                                                                { "interface", Token::kw_interface } } };

bool is_alpha (char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_number (char c) {
    return c >= '0' && c <= '9';
}

bool is_number (char c, int& pc) {
    if (c == '.') {
        ++pc;
        return pc < 2;
    }
    return is_number (c);
}

bool is_hex_digit (char c) {
    return is_number (c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool is_whitespace (char c) {
    return c == '\n' || c == '\r' || c == '\t' || c == ' ';
}
} // namespace

Scanner::Scanner (std::string_view code)
    : _code (code) {}

Token Scanner::next() {
    skip_ignored();
    _start = _current;

    if (! is_end()) {
        const char c = advance();
        if (is_number (c) || (c == '.' && is_number (peak())))
            return number();
        if (is_alpha (c))
            return identifier();
        if (c == '"')
            return string_literal();

        switch (c) {
            case '+':
                if (match ('+'))
                    return make (Token::increment);
                return make (match ('=') ? Token::add_assign : Token::add);
            case '-':
                if (match ('-'))
                    return make (Token::decrement);
                if (match ('>'))
                    return make (Token::arrow);
                return make (match ('=') ? Token::subtract_assign : Token::subtract);
            case '*':
                return make (match ('=') ? Token::multiply_assign : Token::multiply);
            case '/':
                return make (match ('=') ? Token::divide_assign : Token::divide);
            case '%':
                return make (match ('=') ? Token::modulo_assign : Token::modulo);
            case '.':
                // ".." is concatenation; a '.' starting a number, as in .5,
                // was handled above; any other '.' is field access, as in t.x
                if (match ('.'))
                    return make (match ('=') ? Token::concat_assign : Token::concat);
                return make (Token::dot);
            case '(':
                return make (Token::lparen);
                break;
            case '{':
                return make (Token::lbrace);
            case '}':
                return make (Token::rbrace);
            case '[':
                return make (Token::lbracket);
            case ']':
                return make (Token::rbracket);
            case ')':
                return make (Token::rparen);
                break;
            case ';':
                return make (Token::semicolon);
            case ',':
                return make (Token::comma);
            case ':':
                return make (Token::colon);
            case '?':
                return make (Token::question);

            case '=':
                return make (match ('=') ? Token::equal : Token::assign);
            case '!':
                // `not` is the logical operator; '!' only appears in "!="
                return make (match ('=') ? Token::not_equal : Token::error);
            case '&':
                return make (match ('=') ? Token::and_assign : Token::bit_and);
            case '|':
                return make (match ('=') ? Token::or_assign : Token::bit_or);
            case '^':
                return make (match ('=') ? Token::xor_assign : Token::bit_xor);
            case '~':
                return make (Token::bit_not);
            case '<':
                if (match ('<'))
                    return make (match ('=') ? Token::left_assign : Token::shift_left);
                return make (match ('=') ? Token::less_equal : Token::less);
            case '>':
                if (match ('>'))
                    return make (match ('=') ? Token::right_assign : Token::shift_right);
                return make (match ('=') ? Token::greater_equal : Token::greater);

            default:
                return make (Token::error);
        }
    }

    return make (Token::end);
}

bool Scanner::is_end() const {
    return _current >= _code.size();
}

char Scanner::advance() {
    if (is_end()) {
        return '\0';
    }

    return _code.at (_current++);
}

char Scanner::peak() const {
    return _current < _code.size() ? _code.at (_current) : '\0';
}

// Consumes the next character if it's `expected`
bool Scanner::match (char expected) {
    if (peak() != expected)
        return false;
    ++_current;
    return true;
}

// The character after peak()
char Scanner::peak_next() const {
    return _current + 1 < _code.size() ? _code.at (_current + 1) : '\0';
}

// Skips whitespace and comments. A comment runs from '#' to the end of the line.
void Scanner::skip_ignored() {
    while (! is_end()) {
        if (peak() == '#') {
            while (! is_end() && peak() != '\n')
                ++_current;
        } else if (is_whitespace (peak())) {
            ++_current;
        } else {
            break;
        }
    }
}

Token Scanner::make (Token::Type type) const {
    return {
        type,
        _code.substr (_start, _current - _start),
        _start
    };
}

Token Scanner::number() {
    // Hex: 0x and at least one digit. Without one it's an error token.
    if (_code[_start] == '0' && (match ('x') || match ('X'))) {
        if (! is_hex_digit (peak()))
            return make (Token::error);
        while (is_hex_digit (peak()))
            ++_current;
        return make (Token::number);
    }

    // next() already consumed the first character; count it if it was the dot
    int pc = _code[_start] == '.' ? 1 : 0;
    while (is_number (peak(), pc)) {
        // A '.' followed by another '.' is the concatenation operator, not
        // part of the number: 1..2 is 1 .. 2
        if (peak() == '.' && peak_next() == '.')
            break;
        ++_current;
    }
    return make (Token::number);
}

// A string literal, quotes included in the lexeme. Escape sequences are left
// for the parser to decode; here a backslash only stops the next character
// from ending the string, so "a\"b" is one token. A string that reaches a
// newline or the end of the input without its closing quote is an error token.
Token Scanner::string_literal() {
    while (! is_end()) {
        const char c = peak();
        if (c == '"') {
            ++_current;
            return make (Token::string);
        }
        if (c == '\n')
            break;
        ++_current;
        if (c == '\\' && ! is_end() && peak() != '\n')
            ++_current;
    }
    return make (Token::error);
}

Token Scanner::identifier() {
    while (is_alpha (peak()) || is_number (peak()))
        ++_current;

    const auto word = _code.substr (_start, _current - _start);
    for (const auto& [text, type] : keywords) {
        if (word == text)
            return make (type);
    }
    return make (Token::identifier);
}

} // namespace lui
