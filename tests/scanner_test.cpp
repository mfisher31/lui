#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "scanner.hpp"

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

TEST (Scanner, LoneDotIsNotANumber) {
    auto tokens = scan (".");
    ASSERT_EQ (tokens.size(), 1u);
    EXPECT_EQ (tokens[0].type, Token::error);

    tokens = scan ("1 . 2");
    ASSERT_EQ (tokens.size(), 3u);
    EXPECT_EQ (tokens[0].type, Token::number);
    EXPECT_EQ (tokens[1].type, Token::error);
    EXPECT_EQ (tokens[2].type, Token::number);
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
    auto tokens = scan ("print var");
    ASSERT_EQ (tokens.size(), 2u);
    EXPECT_EQ (tokens[0].type, Token::kw_print);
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
