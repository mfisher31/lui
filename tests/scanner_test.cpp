// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "scanner.hpp"

using namespace lui;

namespace {
    // Scans all of `code`, returning every token before Token::end
    std::vector<Token> scan (std::string_view code) {
        Scanner scanner { code };
        std::vector<Token> tokens;
        for (Token token = scanner.next(); token.type != Token::end; token = scanner.next())
            tokens.push_back (token);
        return tokens;
    }
}

TEST (Scanner, Empty) {
    EXPECT_TRUE (scan ("").empty());
    EXPECT_TRUE (scan ("  \t\n").empty());
}

TEST (Scanner, Integer) {
    auto tokens = scan ("7");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, "7");
}

TEST (Scanner, Decimal) {
    auto tokens = scan ("1.5");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, "1.5");
}

TEST (Scanner, DecimalFollowedByTokens) {
    auto tokens = scan ("12.25 + 3");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, "12.25");
    EXPECT_EQ (tokens[1].type, Token::add);
    EXPECT_EQ (tokens[2].type, Token::number);
    EXPECT_EQ (tokens[2].lexeme, "3");
}

TEST (Scanner, SecondDotEndsNumber) {
    auto tokens = scan ("1.2.3");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, "1.2");
    EXPECT_EQ (tokens[1].type, Token::number);
    EXPECT_EQ (tokens[1].lexeme, ".3");
}

TEST (Scanner, TrailingDot) {
    auto tokens = scan ("1.");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, "1.");
}

TEST (Scanner, LeadingDot) {
    auto tokens = scan (".5");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, ".5");
}

TEST (Scanner, LeadingDotThenSecondDot) {
    auto tokens = scan (".5.3");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, ".5");
    EXPECT_EQ (tokens[1].type, Token::number);
    EXPECT_EQ (tokens[1].lexeme, ".3");
}

TEST (Scanner, LoneDotIsTheDotToken) {
    auto tokens = scan (".");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::dot);

    tokens = scan ("1 . 2");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[1].type, Token::dot);
    EXPECT_EQ (tokens[2].type, Token::number);
}

TEST (Scanner, FieldAccess) {
    auto tokens = scan ("t.x .. a.b");
    ASSERT_EQ (tokens.size(), 7u);
    EXPECT_EQ (tokens[1].type, Token::dot);
    EXPECT_EQ (tokens[3].type, Token::concat);
    EXPECT_EQ (tokens[5].type, Token::dot);
}

TEST (Scanner, Brackets) {
    auto tokens = scan ("t[0]");
    ASSERT_EQ (tokens.size(), 4u);
    EXPECT_EQ (tokens[1].type, Token::lbracket);
    EXPECT_EQ (tokens[3].type, Token::rbracket);
}

TEST (Scanner, Identifier) {
    auto tokens = scan ("x _tmp gain2 Left_Channel");
    ASSERT_EQ (tokens.size(), 4u);
    for (const auto& token : tokens)
        EXPECT_EQ (token.type, Token::identifier);
    EXPECT_EQ (tokens[0].lexeme, "x");
    EXPECT_EQ (tokens[1].lexeme, "_tmp");
    EXPECT_EQ (tokens[2].lexeme, "gain2");
    EXPECT_EQ (tokens[3].lexeme, "Left_Channel");
}

TEST (Scanner, Keywords) {
    auto tokens = scan ("and var");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::kw_and);
    EXPECT_EQ (tokens[1].type, Token::kw_var);
}

TEST (Scanner, KeywordPrefixIsAnIdentifier) {
    auto tokens = scan ("printer variable");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::identifier);
    EXPECT_EQ (tokens[1].type, Token::identifier);
}

TEST (Scanner, NumberThenIdentifier) {
    auto tokens = scan ("2x");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[1].type, Token::identifier);
}

TEST (Scanner, Positions) {
    auto tokens = scan ("12 + 3.5");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].position, 0u);
    EXPECT_EQ (tokens[1].position, 3u);
    EXPECT_EQ (tokens[2].position, 5u);
}

TEST (Scanner, LiteralKeywords) {
    auto tokens = scan ("true false nil");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::kw_true);
    EXPECT_EQ (tokens[1].type, Token::kw_false);
    EXPECT_EQ (tokens[2].type, Token::kw_nil);
}

TEST (Scanner, LiteralKeywordPrefixIsAnIdentifier) {
    auto tokens = scan ("truth nilly falsey");
    ASSERT_EQ (tokens.size(), 3u);
    for (const auto& token : tokens)
        EXPECT_EQ (token.type, Token::identifier);
}

TEST (Scanner, Modulo) {
    auto tokens = scan ("7%3");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[1].type, Token::modulo);
    EXPECT_EQ (tokens[1].lexeme, "%");
}

TEST (Scanner, NotKeyword) {
    auto tokens = scan ("not nothing");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::kw_not);
    EXPECT_EQ (tokens[1].type, Token::identifier);
}

TEST (Scanner, String) {
    auto tokens = scan ("\"hi\"");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::string);
    EXPECT_EQ (tokens[0].lexeme, "\"hi\"");   // the quotes are part of the lexeme
}

TEST (Scanner, EmptyString) {
    auto tokens = scan ("\"\"");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::string);
}

TEST (Scanner, StringFollowedByTokens) {
    auto tokens = scan ("print \"a b\" + 1");
    ASSERT_EQ (tokens.size(), 4u);
    EXPECT_EQ (tokens[1].type, Token::string);
    EXPECT_EQ (tokens[1].lexeme, "\"a b\"");
    EXPECT_EQ (tokens[1].position, 6u);
    EXPECT_EQ (tokens[2].type, Token::add);
}

TEST (Scanner, EscapedQuoteDoesNotEndString) {
    auto tokens = scan (R"("say \"hi\"")");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::string);
    EXPECT_EQ (tokens[0].lexeme, R"("say \"hi\"")");
}

TEST (Scanner, EscapedBackslashBeforeQuote) {
    // "a\\" is a complete string: the backslash escapes the backslash, not the quote
    auto tokens = scan (R"("a\\" x)");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::string);
    EXPECT_EQ (tokens[0].lexeme, R"("a\\")");
    EXPECT_EQ (tokens[1].type, Token::identifier);
}

TEST (Scanner, UnterminatedStringIsAnError) {
    auto tokens = scan ("\"hi");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::error);
    EXPECT_EQ (tokens[0].lexeme, "\"hi");
}

TEST (Scanner, EscapedClosingQuoteLeavesStringUnterminated) {
    auto tokens = scan (R"("hi\")");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::error);
}

TEST (Scanner, NewlineEndsAnUnterminatedString) {
    auto tokens = scan ("\"hi\nvar 1");
    ASSERT_GE (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::error);
    EXPECT_EQ (tokens[0].lexeme, "\"hi");
    // Scanning carries on from the next line
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[1].type, Token::kw_var);
    EXPECT_EQ (tokens[2].type, Token::number);
}

TEST (Scanner, Concat) {
    auto tokens = scan ("\"a\" .. \"b\"");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[1].type, Token::concat);
    EXPECT_EQ (tokens[1].lexeme, "..");
}

TEST (Scanner, ConcatAfterIntWithoutSpaces) {
    // 1..2 is 1 .. 2, not the double 1. followed by .2
    auto tokens = scan ("1..2");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[0].lexeme, "1");
    EXPECT_EQ (tokens[1].type, Token::concat);
    EXPECT_EQ (tokens[2].type, Token::number);
    EXPECT_EQ (tokens[2].lexeme, "2");
}

TEST (Scanner, ConcatAfterDoubleWithoutSpaces) {
    auto tokens = scan ("1.5..2");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].lexeme, "1.5");
    EXPECT_EQ (tokens[1].type, Token::concat);
    EXPECT_EQ (tokens[2].lexeme, "2");
}

TEST (Scanner, ConcatBeforeLeadingDotNumber) {
    // x...5 is x .. .5
    auto tokens = scan ("x...5");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[1].type, Token::concat);
    EXPECT_EQ (tokens[2].type, Token::number);
    EXPECT_EQ (tokens[2].lexeme, ".5");
}

TEST (Scanner, ConcatBetweenIdentifiers) {
    auto tokens = scan ("a..b");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::identifier);
    EXPECT_EQ (tokens[1].type, Token::concat);
    EXPECT_EQ (tokens[2].type, Token::identifier);
}

TEST (Scanner, ComparisonOperators) {
    auto tokens = scan ("== != < <= > >= =");
    ASSERT_EQ (tokens.size(), 7u);
    EXPECT_EQ (tokens[0].type, Token::equal);
    EXPECT_EQ (tokens[1].type, Token::not_equal);
    EXPECT_EQ (tokens[2].type, Token::less);
    EXPECT_EQ (tokens[3].type, Token::less_equal);
    EXPECT_EQ (tokens[4].type, Token::greater);
    EXPECT_EQ (tokens[5].type, Token::greater_equal);
    EXPECT_EQ (tokens[6].type, Token::assign);
    EXPECT_EQ (tokens[1].lexeme, "!=");
    EXPECT_EQ (tokens[3].lexeme, "<=");
}

TEST (Scanner, ComparisonWithoutSpaces) {
    auto tokens = scan ("a<=b");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[1].type, Token::less_equal);
}

TEST (Scanner, LoneBangIsAnError) {
    auto tokens = scan ("!x");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::error);
}

TEST (Scanner, AndOrKeywords) {
    auto tokens = scan ("and or android order");
    ASSERT_EQ (tokens.size(), 4u);
    EXPECT_EQ (tokens[0].type, Token::kw_and);
    EXPECT_EQ (tokens[1].type, Token::kw_or);
    EXPECT_EQ (tokens[2].type, Token::identifier);
    EXPECT_EQ (tokens[3].type, Token::identifier);
}

TEST (Scanner, ReturnKeyword) {
    auto tokens = scan ("return returned");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::kw_return);
    EXPECT_EQ (tokens[1].type, Token::identifier);
}

TEST (Scanner, Semicolon) {
    auto tokens = scan ("x = 1; print x;");
    ASSERT_EQ (tokens.size(), 7u);
    EXPECT_EQ (tokens[3].type, Token::semicolon);
    EXPECT_EQ (tokens[6].type, Token::semicolon);
}

TEST (Scanner, IfKeywords) {
    auto tokens = scan ("if then elseif else end endless");
    ASSERT_EQ (tokens.size(), 6u);
    EXPECT_EQ (tokens[0].type, Token::kw_if);
    EXPECT_EQ (tokens[1].type, Token::kw_then);
    EXPECT_EQ (tokens[2].type, Token::kw_elseif);
    EXPECT_EQ (tokens[3].type, Token::kw_else);
    EXPECT_EQ (tokens[4].type, Token::kw_end);
    EXPECT_EQ (tokens[5].type, Token::identifier);
}

TEST (Scanner, Comma) {
    auto tokens = scan ("f (a, b)");
    ASSERT_EQ (tokens.size(), 6u);
    EXPECT_EQ (tokens[3].type, Token::comma);
}

TEST (Scanner, FunctionKeyword) {
    auto tokens = scan ("function functions");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::kw_function);
    EXPECT_EQ (tokens[1].type, Token::identifier);   // only the whole word is the keyword
}

TEST (Scanner, ExternKeyword) {
    auto tokens = scan ("extern externs");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::kw_extern);
    EXPECT_EQ (tokens[1].type, Token::identifier);
}

TEST (Scanner, PrintIsAnIdentifier) {
    auto tokens = scan ("print");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::identifier);
}

TEST (Scanner, WhileAndDoKeywords) {
    auto tokens = scan ("while do done");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::kw_while);
    EXPECT_EQ (tokens[1].type, Token::kw_do);
    EXPECT_EQ (tokens[2].type, Token::identifier);   // only the whole word is the keyword
}

TEST (Scanner, Braces) {
    auto tokens = scan ("{}{ }");
    ASSERT_EQ (tokens.size(), 4u);
    EXPECT_EQ (tokens[0].type, Token::lbrace);
    EXPECT_EQ (tokens[1].type, Token::rbrace);
    EXPECT_EQ (tokens[2].type, Token::lbrace);
    EXPECT_EQ (tokens[3].type, Token::rbrace);
}

TEST (Scanner, Comments) {
    EXPECT_TRUE (scan ("# only a comment").empty());
    EXPECT_TRUE (scan ("#").empty());
    EXPECT_TRUE (scan ("# one\n  # two # still two\n").empty());

    auto tokens = scan ("a # b \"c\n+ #!d\nb");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].lexeme, "a");
    EXPECT_EQ (tokens[1].type, Token::add);
    EXPECT_EQ (tokens[2].lexeme, "b");
}

TEST (Scanner, HashInAStringIsNotAComment) {
    auto tokens = scan ("\"a # b\" c");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].lexeme, "\"a # b\"");
}

TEST (Scanner, AssignmentOperators) {
    auto tokens = scan ("= += -= *= /= %= ..= ++ --");
    const Token::Type expected[] = { Token::assign, Token::add_assign, Token::subtract_assign, Token::multiply_assign,
                                     Token::divide_assign, Token::modulo_assign, Token::concat_assign,
                                     Token::increment, Token::decrement };
    ASSERT_EQ (tokens.size(), std::size (expected));
    for (std::size_t i = 0; i < tokens.size(); ++i)
        EXPECT_EQ (tokens[i].type, expected[i]) << tokens[i].lexeme;
}

TEST (Scanner, SpacedOperatorsStaySeparate) {
    auto tokens = scan ("a - -b x=-1 1..2");
    ASSERT_EQ (tokens.size(), 11u);
    EXPECT_EQ (tokens[1].type, Token::subtract);
    EXPECT_EQ (tokens[2].type, Token::subtract);
    EXPECT_EQ (tokens[5].type, Token::assign);
    EXPECT_EQ (tokens[6].type, Token::subtract);
    EXPECT_EQ (tokens[9].type, Token::concat);
}

TEST (Scanner, BitwiseOperators) {
    auto tokens = scan ("& | ^ ~ << >> &= |= ^= <<= >>= < <= > >=");
    const Token::Type expected[] = { Token::bit_and, Token::bit_or, Token::bit_xor, Token::bit_not,
                                     Token::shift_left, Token::shift_right, Token::and_assign, Token::or_assign,
                                     Token::xor_assign, Token::left_assign, Token::right_assign,
                                     Token::less, Token::less_equal, Token::greater, Token::greater_equal };
    ASSERT_EQ (tokens.size(), std::size (expected));
    for (std::size_t i = 0; i < tokens.size(); ++i)
        EXPECT_EQ (tokens[i].type, expected[i]) << tokens[i].lexeme;
}

TEST (Scanner, HexNumbers) {
    auto tokens = scan ("0xFF 0Xa0 0x1..2 0");
    ASSERT_EQ (tokens.size(), 6u);
    EXPECT_EQ (tokens[0].lexeme, "0xFF");
    EXPECT_EQ (tokens[1].lexeme, "0Xa0");
    EXPECT_EQ (tokens[2].lexeme, "0x1");
    EXPECT_EQ (tokens[3].type, Token::concat);
    EXPECT_EQ (scan ("0x").at (0).type, Token::error);
    EXPECT_EQ (scan ("0xg").at (0).type, Token::error);
}

TEST (Scanner, BreakAndContinueKeywords) {
    auto tokens = scan ("break continue breaks");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::kw_break);
    EXPECT_EQ (tokens[1].type, Token::kw_continue);
    EXPECT_EQ (tokens[2].type, Token::identifier);
}
