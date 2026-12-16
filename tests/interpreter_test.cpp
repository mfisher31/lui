#include <sstream>
#include <stdexcept>

#include <gtest/gtest.h>

#include "interpreter.hpp"
#include "parser.hpp"

namespace {
    double evaluate (std::string_view code) {
        Interpreter interpreter;
        return interpreter.evaluate (*Parser::parse_expression (code));
    }

    // Runs a whole program and returns everything it printed
    std::string run (std::string_view code) {
        std::ostringstream out;
        Interpreter interpreter { out };
        interpreter.run (Parser::parse (code));
        return out.str();
    }
}

TEST (Interpreter, Precedence) {
    EXPECT_DOUBLE_EQ (evaluate ("1 + 2 * 3"), 7.0);
}

TEST (Interpreter, Parentheses) {
    EXPECT_DOUBLE_EQ (evaluate ("(1 + 2) * 3"), 9.0);
}

TEST (Interpreter, TrailingInputIsAnError) {
    EXPECT_THROW (evaluate ("1 + 2 3"), std::runtime_error);
}

TEST (Interpreter, Print) {
    EXPECT_EQ (run ("print 1 + 2"), "3\n");
}

TEST (Interpreter, MultiplePrints) {
    EXPECT_EQ (run ("print 1\nprint 2 * 3"), "1\n6\n");
    EXPECT_EQ (run ("print 1 print 2"), "1\n2\n");   // no separator needed
}

TEST (Interpreter, EmptyProgram) {
    EXPECT_EQ (run (""), "");
}

TEST (Interpreter, NotAStatement) {
    EXPECT_THROW (run ("1 + 2"), std::runtime_error);
}
