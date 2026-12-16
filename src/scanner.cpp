#include <array>
#include <utility>

#include "scanner.hpp"

namespace {
constexpr std::array<std::pair<std::string_view, Token::Type>, 2> keywords { {
    { "print", Token::kw_print },
    { "var", Token::kw_var },
} };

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

bool is_whitespace (char c) {
    return c == '\n' || c == '\r' || c == '\t' || c == ' ';
}
} // namespace

Scanner::Scanner (std::string_view code)
    : _code (code) {}

Token Scanner::next() {
    skip_whitespace();
    _start = _current;

    if (! is_end()) {
        const char c = advance();
        if (is_number (c) || (c == '.' && is_number (peak())))
            return number();
        if (is_alpha (c))
            return identifier();

        switch (c) {
            case '+':
                return make (Token::add);
                break;
            case '-':
                return make (Token::subtract);
                break;
            case '*':
                return make (Token::multiply);
                break;
            case '/':
                return make (Token::divide);
                break;
            case '(':
                return make (Token::lparen);
                break;
            case ')':
                return make (Token::rparen);
                break;

            case '=':
                return make (Token::assign);
                break;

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

void Scanner::skip_whitespace() {
    while (is_whitespace (peak())) {
        ++_current;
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
    // next() already consumed the first character; count it if it was the dot
    int pc = _code[_start] == '.' ? 1 : 0;
    while (is_number (peak(), pc))
        ++_current;
    return make (Token::number);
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
