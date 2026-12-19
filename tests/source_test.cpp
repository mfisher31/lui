// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include "parser.hpp"
#include "source.hpp"

using namespace lui;

TEST (Source, StartOfInput) {
    auto loc = line_col ("print 1", 0);
    EXPECT_EQ (loc.line, 1u);
    EXPECT_EQ (loc.col, 1u);
}

TEST (Source, SameLine) {
    auto loc = line_col ("print 1", 6);
    EXPECT_EQ (loc.line, 1u);
    EXPECT_EQ (loc.col, 7u);
}

TEST (Source, StartOfLaterLine) {
    //                   0123456 789
    auto loc = line_col ("print 1\nprint 2", 8);
    EXPECT_EQ (loc.line, 2u);
    EXPECT_EQ (loc.col, 1u);
}

TEST (Source, MiddleOfLaterLine) {
    auto loc = line_col ("a\nbb\nccc", 7);
    EXPECT_EQ (loc.line, 3u);
    EXPECT_EQ (loc.col, 3u);
}

TEST (Source, EmptyLines) {
    auto loc = line_col ("\n\n\nx", 3);
    EXPECT_EQ (loc.line, 4u);
    EXPECT_EQ (loc.col, 1u);
}

TEST (Source, EndOfInput) {
    // The end token's position is one past the last character
    auto loc = line_col ("x\ny", 3);
    EXPECT_EQ (loc.line, 2u);
    EXPECT_EQ (loc.col, 2u);
}

TEST (Source, ParserErrorReportsLineAndColumn) {
    try {
        StringTable strings;
        Parser::parse ("print (1)\nvar x = 2\nprint ($)", strings);
        FAIL() << "expected a parse error";
    } catch (const std::runtime_error& e) {
        EXPECT_EQ (std::string (e.what()).rfind ("error:3:8 ", 0), 0u) << e.what();
    }
}
