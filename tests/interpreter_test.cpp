// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <cstdint>
#include <sstream>
#include <string_view>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#if defined(__APPLE__) || defined(__linux__)
    #include <pthread.h>
#endif

#include "stateimpl.hpp"
#include "parser.hpp"

using namespace lui;

namespace {
    // Evaluates a single expression. The interpreter, and so its string table,
    // is gone when this returns: don't use it for expressions giving a string.
    Value evaluate (std::string_view code) {
        State state;
        auto& interpreter = impl (state);
        return interpreter.evaluate (code).value_or (Value());
    }

    // Runs a whole program and returns everything it printed
    std::string run (std::string_view code) {
        std::ostringstream out;
        State state;
        state.set_output (out);
        impl (state).run (code);
        return out.str();
    }

    // The same helpers without type checking, for code that uses tables,
    // which the type checker doesn't cover yet
    std::string run_unchecked (std::string_view code) {
        std::ostringstream out;
        State state;
        state.set_output (out);
        impl (state).run_unchecked (code);
        return out.str();
    }

    // The message of the error running `code` throws, or "" if it doesn't
    // throw: a type error, or an error while running
    std::string run_error (std::string_view code) {
        try {
            run (code);
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "";
    }

    std::string run_error_unchecked (std::string_view code) {
        try {
            run_unchecked (code);
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "";
    }
}

TEST (Interpreter, Precedence) {
    EXPECT_EQ (evaluate ("1 + 2 * 3"), Value (7));
}

TEST (Interpreter, Parentheses) {
    EXPECT_EQ (evaluate ("(1 + 2) * 3"), Value (9));
}

TEST (Interpreter, TrailingInputIsAnError) {
    EXPECT_THROW (evaluate ("1 + 2 3"), std::runtime_error);
}

TEST (Interpreter, Print) {
    EXPECT_EQ (run ("print (1 + 2)"), "3\n");
}

TEST (Interpreter, MultiplePrints) {
    EXPECT_EQ (run ("print (1)\nprint (2 * 3)"), "1\n6\n");
    EXPECT_EQ (run ("print (1) print (2)"), "1\n2\n");   // no separator needed
}

TEST (Interpreter, EmptyProgram) {
    EXPECT_EQ (run (""), "");
}

TEST (Interpreter, NotAStatement) {
    EXPECT_THROW (run ("1 + 2"), std::runtime_error);
}

// ---------------------------------------------------------------------------
// Arithmetic types

TEST (Interpreter, IntArithmeticGivesInt) {
    for (std::string_view code : { "2 + 3", "2 - 3", "2 * 3" }) {
        SCOPED_TRACE (code);
        EXPECT_TRUE (evaluate (code).is_int());
    }
    EXPECT_EQ (evaluate ("2 + 3").as_int(), 5);
    EXPECT_EQ (evaluate ("2 - 3").as_int(), -1);
    EXPECT_EQ (evaluate ("2 * 3").as_int(), 6);
}

TEST (Interpreter, MixedArithmeticGivesDouble) {
    for (std::string_view code : { "2 + 0.5", "2.5 - 1", "2 * 1.5", "1.5 + 1.5" }) {
        SCOPED_TRACE (code);
        EXPECT_TRUE (evaluate (code).is_double());
    }
    EXPECT_EQ (evaluate ("2 + 0.5").as_double(), 2.5);
    EXPECT_EQ (evaluate ("2.5 - 1").as_double(), 1.5);
    EXPECT_EQ (evaluate ("2 * 1.5").as_double(), 3.0);
}

TEST (Interpreter, DivisionAlwaysGivesDouble) {
    EXPECT_TRUE (evaluate ("7 / 2").is_double());
    EXPECT_EQ (evaluate ("7 / 2").as_double(), 3.5);
    EXPECT_TRUE (evaluate ("6 / 2").is_double());
    EXPECT_EQ (evaluate ("6 / 2").as_double(), 3.0);
    EXPECT_EQ (evaluate ("1 / 4.0").as_double(), 0.25);
}

TEST (Interpreter, DivisionByZero) {
    EXPECT_EQ (run ("print (1 / 0)"), "inf\n");
    EXPECT_EQ (run ("print (0 / 0)"), "nan\n");
    EXPECT_EQ (run ("print (1.5 / 0.0)"), "inf\n");
}

TEST (Interpreter, IntOverflowWraps) {
    EXPECT_EQ (evaluate ("9223372036854775807 + 1").as_int(), INT64_MIN);
    EXPECT_EQ (evaluate ("0 - 9223372036854775807 - 2").as_int(), INT64_MAX);
    EXPECT_EQ (evaluate ("9223372036854775807 * 2").as_int(), -2);
    EXPECT_EQ (evaluate ("4294967296 * 4294967296").as_int(), 0);
}

TEST (Interpreter, PrintShowsTheType) {
    EXPECT_EQ (run ("print (6 / 2)"), "3.0\n");
    EXPECT_EQ (run ("print (2 * 3)"), "6\n");
    EXPECT_EQ (run ("print (2.0 * 3)"), "6.0\n");
    EXPECT_EQ (run ("print (1 + 2 + 3.2)"), "6.2\n");
}

// ---------------------------------------------------------------------------
// Variables

TEST (Interpreter, VariableKeepsItsType) {
    EXPECT_EQ (run ("var x = 5 print (x)"), "5\n");
    EXPECT_EQ (run ("var x = 5.0 print (x)"), "5.0\n");
}

TEST (Interpreter, VariableInExpression) {
    EXPECT_EQ (run ("var x = 2 var y = x * 3 print (x + y)"), "8\n");
}

TEST (Interpreter, AssignmentKeepsTheVariablesType) {
    EXPECT_EQ (run ("var x = 100 x = x * 2 print (x)"), "200\n");
    EXPECT_EQ (run_error ("var x = 100 x = x / 4"), "error:1:19 'x' is an int, so it can't hold a double");
    EXPECT_EQ (run ("var y: double = 100 print (y) y = y / 8 print (y)"), "100.0\n12.5\n");
}

TEST (Interpreter, UndefinedVariableIsAnError) {
    EXPECT_THROW (run ("print (y)"), std::runtime_error);
}

TEST (Interpreter, AssigningUndefinedVariableIsAnError) {
    EXPECT_THROW (run ("y = 5"), std::runtime_error);
}

// ---------------------------------------------------------------------------
// Literals

TEST (Interpreter, PrintLiterals) {
    EXPECT_EQ (run ("print (true)"), "true\n");
    EXPECT_EQ (run ("print (false)"), "false\n");
    EXPECT_EQ (run ("print (nil)"), "nil\n");
}

TEST (Interpreter, VariablesKeepTheirType) {
    EXPECT_EQ (run ("var x = true print (x)"), "true\n");
    EXPECT_EQ (run_error ("var x = true x = 3"), "error:1:18 'x' is a bool, so it can't hold an int");
    EXPECT_EQ (run_error ("var x = true x = nil"), "error:1:18 'x' is a bool, so it can't hold nil");
}

// ---------------------------------------------------------------------------
// Type errors


TEST (Interpreter, ArithmeticOnNilIsAnError) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("print (nil + 1)"), "error:1:12 '+' needs two numbers, not nil and an int");
    EXPECT_EQ (run_error ("print (1 * nil)"), "error:1:10 '*' needs two numbers, not an int and nil");
    // Code it doesn't check, such as code with tables, finds them while running
    EXPECT_EQ (run_error_unchecked ("print (nil + 1)"), "attempt to perform arithmetic on a nil value");
    EXPECT_EQ (run_error_unchecked ("print (1 * nil)"), "attempt to perform arithmetic on a nil value");
}

TEST (Interpreter, ArithmeticOnBoolIsAnError) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("print (true + 1)"), "error:1:13 '+' needs two numbers, not a bool and an int");
    EXPECT_EQ (run_error ("print (2 / false)"), "error:1:10 '/' needs two numbers, not an int and a bool");
    EXPECT_EQ (run_error ("print (7 % true)"), "error:1:10 '%' needs two numbers, not an int and a bool");
    // Code it doesn't check, such as code with tables, finds them while running
    EXPECT_EQ (run_error_unchecked ("print (true + 1)"), "attempt to perform arithmetic on a bool value");
    EXPECT_EQ (run_error_unchecked ("print (2 / false)"), "attempt to perform arithmetic on a bool value");
    EXPECT_EQ (run_error_unchecked ("print (7 % true)"), "attempt to perform arithmetic on a bool value");
}

TEST (Interpreter, TypeErrorThroughVariable) {
    EXPECT_EQ (run_error ("var x: int? = nil print (x - 1)"), "error:1:28 '-' needs two numbers, not an int? and an int");
}

// ---------------------------------------------------------------------------
// Remainder

TEST (Interpreter, IntRemainder) {
    EXPECT_TRUE (evaluate ("7 % 3").is_int());
    EXPECT_EQ (evaluate ("7 % 3").as_int(), 1);
    EXPECT_EQ (evaluate ("6 % 3").as_int(), 0);
    EXPECT_EQ (evaluate ("2 % 5").as_int(), 2);
}

TEST (Interpreter, RemainderHasTheSignOfTheLeftOperand) {
    EXPECT_EQ (evaluate ("(0 - 7) % 3").as_int(), -1);
    EXPECT_EQ (evaluate ("7 % (0 - 3)").as_int(), 1);
    EXPECT_EQ (evaluate ("(0 - 7) % (0 - 3)").as_int(), -1);
}

TEST (Interpreter, IntRemainderByZeroIsAnError) {
    EXPECT_EQ (run_error ("print (7 % 0)"), "integer remainder by zero");
}

TEST (Interpreter, IntMinRemainderMinusOne) {
    // 0 - 9223372036854775807 - 1 is the smallest int
    EXPECT_EQ (evaluate ("(0 - 9223372036854775807 - 1) % (0 - 1)").as_int(), 0);
    EXPECT_EQ (evaluate ("5 % (0 - 1)").as_int(), 0);
}

TEST (Interpreter, DoubleRemainder) {
    EXPECT_TRUE (evaluate ("7.5 % 2").is_double());
    EXPECT_EQ (evaluate ("7.5 % 2").as_double(), 1.5);
    EXPECT_EQ (evaluate ("(0 - 7.5) % 2").as_double(), -1.5);
    EXPECT_EQ (evaluate ("7 % 2.5").as_double(), 2.0);
}

TEST (Interpreter, DoubleRemainderByZeroIsNan) {
    EXPECT_EQ (run ("print (7.0 % 0)"), "nan\n");
}

TEST (Interpreter, RemainderPrecedence) {
    EXPECT_EQ (evaluate ("1 + 7 % 3").as_int(), 2);
    EXPECT_EQ (evaluate ("2 * 7 % 4").as_int(), 2);   // (2 * 7) % 4, left to right
}

// ---------------------------------------------------------------------------
// Unary operators

TEST (Interpreter, NegateInt) {
    EXPECT_TRUE (evaluate ("-5").is_int());
    EXPECT_EQ (evaluate ("-5").as_int(), -5);
    EXPECT_EQ (evaluate ("- -5").as_int(), 5);
    EXPECT_EQ (evaluate ("-0").as_int(), 0);
}

TEST (Interpreter, NegateDouble) {
    EXPECT_TRUE (evaluate ("-2.5").is_double());
    EXPECT_EQ (evaluate ("-2.5").as_double(), -2.5);
    EXPECT_EQ (run ("print (-0.0)"), "-0.0\n");
}

TEST (Interpreter, NegateIntMinWraps) {
    // -9223372036854775807 - 1 is the smallest int; negating it wraps back to itself
    EXPECT_EQ (evaluate ("-(-9223372036854775807 - 1)").as_int(), INT64_MIN);
}

TEST (Interpreter, NegateInExpressions) {
    EXPECT_EQ (evaluate ("-2 * 3").as_int(), -6);
    EXPECT_EQ (evaluate ("1 - -2").as_int(), 3);
    EXPECT_EQ (evaluate ("-(1 + 2)").as_int(), -3);
    EXPECT_EQ (run ("var x = 4 print (-x)"), "-4\n");
}

TEST (Interpreter, RemainderWithNegatives) {
    EXPECT_EQ (evaluate ("-7 % 3").as_int(), -1);
    EXPECT_EQ (evaluate ("7 % -3").as_int(), 1);
}

TEST (Interpreter, NegateNonNumberIsAnError) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("print (-nil)"), "error:1:8 '-' needs a number, not nil");
    EXPECT_EQ (run_error ("print (-true)"), "error:1:8 '-' needs a number, not a bool");
    // Code it doesn't check, such as code with tables, finds them while running
    EXPECT_EQ (run_error_unchecked ("print (-nil)"), "attempt to perform arithmetic on a nil value");
    EXPECT_EQ (run_error_unchecked ("print (-true)"), "attempt to perform arithmetic on a bool value");
}

TEST (Interpreter, Not) {
    EXPECT_EQ (run ("print (not true)"), "false\n");
    EXPECT_EQ (run ("print (not false)"), "true\n");
}

TEST (Interpreter, NotNeedsABool) {
    EXPECT_EQ (run_error ("print (not 0)"), "error:1:8 'not' needs a bool, not an int");
    EXPECT_EQ (run_error ("print (not \"\")"), "error:1:8 'not' needs a bool, not a string");
    EXPECT_EQ (run_error ("print (not nil)"), "error:1:8 'not' needs a bool, not nil");
}

TEST (Interpreter, NotGivesABool) {
    EXPECT_TRUE (evaluate ("not true").is_bool());
    EXPECT_TRUE (evaluate ("not not true").as_bool());
}

TEST (Interpreter, NotBindsTighterThanArithmetic) {
    // not true + 1 is (not true) + 1, which is false + 1
    EXPECT_EQ (run_error ("print (not true + 1)"), "error:1:17 '+' needs two numbers, not a bool and an int");
}

// ---------------------------------------------------------------------------
// Strings

TEST (Interpreter, PrintString) {
    EXPECT_EQ (run ("print (\"hi\")"), "hi\n");
    EXPECT_EQ (run ("print (\"\")"), "\n");
}

TEST (Interpreter, PrintStringWithEscapes) {
    EXPECT_EQ (run (R"(print ("a\tb\nc"))"), "a\tb\nc\n");
    EXPECT_EQ (run (R"(print ("say \"hi\""))"), "say \"hi\"\n");
}

TEST (Interpreter, StringVariable) {
    EXPECT_EQ (run ("var name = \"osc\" print (name) name = \"saw\" print (name)"), "osc\nsaw\n");
    EXPECT_EQ (run_error ("var name = \"osc\" name = 5"), "error:1:25 'name' is a string, so it can't hold an int");
}

TEST (Interpreter, ArithmeticOnStringIsAnError) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("print (\"a\" + 1)"), "error:1:12 '+' needs two numbers, not a string and an int");
    EXPECT_EQ (run_error ("print (2 * \"b\")"), "error:1:10 '*' needs two numbers, not an int and a string");
    EXPECT_EQ (run_error ("print (-\"c\")"), "error:1:8 '-' needs a number, not a string");
    // Code it doesn't check, such as code with tables, finds them while running
    EXPECT_EQ (run_error_unchecked ("print (\"a\" + 1)"), "attempt to perform arithmetic on a string value");
    EXPECT_EQ (run_error_unchecked ("print (2 * \"b\")"), "attempt to perform arithmetic on a string value");
    EXPECT_EQ (run_error_unchecked ("print (-\"c\")"), "attempt to perform arithmetic on a string value");
}

TEST (Interpreter, SampleScript) {
    EXPECT_EQ (run ("print (1 + 2 + 3.2)\nvar x = 100\nprint (x)\nx = x * 2\nprint (x)\n\nvar y = 1.3433\nprint (\"hi\")\n"),
               "6.2\n100\n200\nhi\n");
}

// ---------------------------------------------------------------------------
// Concatenation

TEST (Interpreter, ConcatStrings) {
    EXPECT_EQ (run ("print (\"ab\" .. \"cd\")"), "abcd\n");
    EXPECT_EQ (run ("print (\"\" .. \"x\" .. \"\")"), "x\n");
}

TEST (Interpreter, ConcatNumbers) {
    EXPECT_EQ (run ("print (\"n = \" .. 3)"), "n = 3\n");
    EXPECT_EQ (run ("print (\"gain = \" .. 0.5)"), "gain = 0.5\n");
    EXPECT_EQ (run ("print (\"x\" .. 3.0)"), "x3.0\n");      // a double always shows it's a double
    EXPECT_EQ (run ("print (3 .. \" voices\")"), "3 voices\n");
    EXPECT_EQ (run ("print (1 .. 2)"), "12\n");
    EXPECT_EQ (run ("print (1..2)"), "12\n");
    EXPECT_EQ (run ("print (-7 .. \"\")"), "-7\n");
    EXPECT_EQ (run ("print (1 / 0 .. \"\")"), "inf\n");
}

TEST (Interpreter, ConcatGivesString) {
    State state;
    auto& interpreter = impl (state);
    Value v = *interpreter.evaluate ("1 .. 2");
    ASSERT_TRUE (v.is_string());
    EXPECT_EQ (v.as_string()->view(), "12");
}

TEST (Interpreter, ConcatResultIsInterned) {
    // The joined string is the same String as an equal literal
    State state;
    auto& interpreter = impl (state);
    Value joined = *interpreter.evaluate ("\"fr\" .. \"eq\"");
    EXPECT_EQ (joined.as_string(), interpreter.strings().intern ("freq"));
}

TEST (Interpreter, ConcatPrecedence) {
    EXPECT_EQ (run ("print (\"n = \" .. 1 + 2)"), "n = 3\n");
    EXPECT_EQ (run ("print (\"n = \" .. 2 * 3)"), "n = 6\n");
    EXPECT_EQ (run ("print ((\"a\" .. \"b\") .. \"c\")"), "abc\n");
}

TEST (Interpreter, ConcatWithVariables) {
    EXPECT_EQ (run ("var name = \"osc\" var n = 2 print (name .. n)"), "osc2\n");
    EXPECT_EQ (run ("var s = \"a\" s = s .. \"b\" s = s .. \"c\" print (s)"), "abc\n");
}

TEST (Interpreter, ConcatNilOrBoolIsAnError) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("print (\"a\" .. nil)"), "error:1:12 '..' joins strings and numbers, not nil");
    EXPECT_EQ (run_error ("print (nil .. \"a\")"), "error:1:12 '..' joins strings and numbers, not nil");
    EXPECT_EQ (run_error ("print (\"a\" .. true)"), "error:1:12 '..' joins strings and numbers, not a bool");
    // Code it doesn't check, such as code with tables, finds them while running
    EXPECT_EQ (run_error_unchecked ("print (\"a\" .. nil)"), "attempt to concatenate a nil value");
    EXPECT_EQ (run_error_unchecked ("print (nil .. \"a\")"), "attempt to concatenate a nil value");
    EXPECT_EQ (run_error_unchecked ("print (\"a\" .. true)"), "attempt to concatenate a bool value");
}

TEST (Interpreter, PlusDoesNotConcatenate) {
    EXPECT_EQ (run_error ("print (\"a\" + \"b\")"), "error:1:12 '+' needs two numbers, not a string and a string");
}

// ---------------------------------------------------------------------------
// Comparison

TEST (Interpreter, ComparisonGivesBool) {
    for (std::string_view code : { "1 == 1", "1 != 1", "1 < 2", "1 <= 2", "1 > 2", "1 >= 2" }) {
        SCOPED_TRACE (code);
        EXPECT_TRUE (evaluate (code).is_bool());
    }
}

TEST (Interpreter, IntComparison) {
    EXPECT_EQ (run ("print (1 < 2) print (2 < 1) print (2 < 2)"), "true\nfalse\nfalse\n");
    EXPECT_EQ (run ("print (2 <= 2) print (3 <= 2)"), "true\nfalse\n");
    EXPECT_EQ (run ("print (3 > 2) print (2 > 2)"), "true\nfalse\n");
    EXPECT_EQ (run ("print (2 >= 2) print (1 >= 2)"), "true\nfalse\n");
    EXPECT_EQ (run ("print (-5 < 3)"), "true\n");
}

TEST (Interpreter, MixedNumberComparison) {
    EXPECT_EQ (run ("print (1 == 1.0)"), "true\n");
    EXPECT_EQ (run ("print (2 < 2.5)"), "true\n");
    EXPECT_EQ (run ("print (3.0 >= 3)"), "true\n");
    EXPECT_EQ (run ("print (-2 > -2.5)"), "true\n");
}

TEST (Interpreter, LargeIntComparisonIsExact) {
    EXPECT_EQ (run ("print (9007199254740993 == 9007199254740992.0)"), "false\n");
    EXPECT_EQ (run ("print (9007199254740993 > 9007199254740992.0)"), "true\n");
}

TEST (Interpreter, NanComparesFalse) {
    EXPECT_EQ (run ("var nan = 0 / 0 print (nan == nan) print (nan != nan) print (nan < 1) print (nan >= 1)"),
               "false\ntrue\nfalse\nfalse\n");
}

TEST (Interpreter, StringEquality) {
    EXPECT_EQ (run ("print (\"a\" == \"a\") print (\"a\" == \"b\") print (\"a\" != \"b\")"), "true\nfalse\ntrue\n");
    EXPECT_EQ (run ("print (\"fr\" .. \"eq\" == \"freq\")"), "true\n");
}

TEST (Interpreter, StringOrdering) {
    EXPECT_EQ (run ("print (\"a\" < \"b\") print (\"ab\" > \"a\") print (\"\" < \"a\")"), "true\ntrue\ntrue\n");
    EXPECT_EQ (run ("print (\"B\" < \"a\")"), "true\n");    // byte order
    EXPECT_EQ (run ("print (\"abc\" <= \"abc\") print (\"abc\" >= \"abd\")"), "true\nfalse\n");
}

TEST (Interpreter, EqualityAcrossTypes) {
    EXPECT_EQ (run ("print (true == true) print (true != false) print (\"a\" == \"a\")"), "true\ntrue\ntrue\n");
    // Comparing values that can't be the same type is a mistake, found before running
    EXPECT_EQ (run_error ("print (1 == \"1\")"), "error:1:10 '==' compares values of the same type, not an int and a string");
    EXPECT_EQ (run_error ("print (0 == false)"), "error:1:10 '==' compares values of the same type, not an int and a bool");
    EXPECT_EQ (run_error ("print (1 != nil)"), "error:1:10 an int is never nil");
    // An optional can be compared with nil
    EXPECT_EQ (run ("var x: int? = 1 print (x != nil, x == 1) x = nil print (x == nil)"), "true\ttrue\ntrue\n");
    // An int and a double compare by value
    EXPECT_EQ (run ("print (1 == 1.0, 2 != 2.5)"), "true\ttrue\n");
}

TEST (Interpreter, OrderingDifferentTypesIsAnError) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("print (1 < \"2\")"), "error:1:10 '<' compares two numbers or two strings, not an int and a string");
    EXPECT_EQ (run_error ("print (\"a\" >= 2.5)"), "error:1:12 '>=' compares two numbers or two strings, not a string and a double");
    EXPECT_EQ (run_error ("print (nil < 1)"), "error:1:12 '<' compares two numbers or two strings, not nil and an int");
    EXPECT_EQ (run_error ("print (true > false)"), "error:1:13 '>' compares two numbers or two strings, not a bool and a bool");
    EXPECT_EQ (run_error ("print (nil <= nil)"), "error:1:12 '<=' compares two numbers or two strings, not nil and nil");
    // Code it doesn't check, such as code with tables, finds them while running
    EXPECT_EQ (run_error_unchecked ("print (1 < \"2\")"), "attempt to compare int with string");
    EXPECT_EQ (run_error_unchecked ("print (\"a\" >= 2.5)"), "attempt to compare string with double");
    EXPECT_EQ (run_error_unchecked ("print (nil < 1)"), "attempt to compare nil with int");
    EXPECT_EQ (run_error_unchecked ("print (true > false)"), "attempt to compare bool with bool");
    EXPECT_EQ (run_error_unchecked ("print (nil <= nil)"), "attempt to compare nil with nil");
}

TEST (Interpreter, ChainedComparisonIsAnError) {
    // 1 < 2 < 3 is (1 < 2) < 3, which compares a bool with an int
    EXPECT_EQ (run_error ("print (1 < 2 < 3)"), "error:1:14 '<' compares two numbers or two strings, not a bool and an int");
}

TEST (Interpreter, ComparisonPrecedence) {
    EXPECT_EQ (run ("print (1 + 2 == 3)"), "true\n");
    EXPECT_EQ (run ("print (2 * 3 > 5)"), "true\n");
    EXPECT_EQ (run ("print (1 < 2 == 3 < 4)"), "true\n");
    EXPECT_EQ (run_error ("print (not 1 == 2)"), "error:1:8 'not' needs a bool, not an int");   // (not 1) == 2
}

TEST (Interpreter, ComparisonWithVariables) {
    EXPECT_EQ (run ("var a = 3 var b = 4.5 var less = a < b print (less)"), "true\n");
}

// ---------------------------------------------------------------------------
// and / or

TEST (Interpreter, AndTruthTable) {
    EXPECT_EQ (run ("print (true and true) print (true and false) print (false and true) print (false and false)"),
               "true\nfalse\nfalse\nfalse\n");
}

TEST (Interpreter, OrTruthTable) {
    EXPECT_EQ (run ("print (true or true) print (true or false) print (false or true) print (false or false)"),
               "true\ntrue\ntrue\nfalse\n");
}

TEST (Interpreter, AndOrTakeBools) {
    EXPECT_EQ (run ("print (true or false, true and false, false or false)"), "true\tfalse\tfalse\n");
    EXPECT_EQ (run_error ("print (5 or 0)"), "error:1:10 'or' needs two bools, not an int and an int");
    EXPECT_EQ (run_error ("print (nil and true)"), "error:1:12 'and' needs two bools, not nil and a bool");
}

TEST (Interpreter, AndShortCircuits) {
    // The right side would be an error if it were evaluated
    EXPECT_EQ (run ("print (false and 1 % 0 == 0)"), "false\n");
    EXPECT_EQ (run_error ("print (true and 1 % 0 == 0)"), "integer remainder by zero");
}

TEST (Interpreter, OrShortCircuits) {
    EXPECT_EQ (run ("print (true or 1 % 0 == 0)"), "true\n");
    EXPECT_EQ (run_error ("print (false or 1 % 0 == 0)"), "integer remainder by zero");
}

TEST (Interpreter, AConditionalGivesTheChosenBranch) {
    EXPECT_EQ (run ("var muted = false var gain = if muted then 0.0 else 0.75 print (gain)"), "0.75\n");
    EXPECT_EQ (run ("function sign (x: int): int return if x < 0 then -1 elseif x > 0 then 1 else 0 end print (sign (-5), sign (0), sign (9))"),
               "-1\t0\t1\n");
    EXPECT_EQ (run ("print (if true then 1 else 2 + 10, (if false then 1 else 2) + 10)"), "1\t12\n");
    EXPECT_EQ (run ("print (\"n is \" .. if 3 % 2 == 0 then \"even\" else \"odd\")"), "n is odd\n");
}

TEST (Interpreter, AConditionalEvaluatesOnlyOneBranch) {
    // The other branch would be an error if it were evaluated
    EXPECT_EQ (run ("print (if true then 1 else 1 % 0)"), "1\n");
    EXPECT_EQ (run ("print (if false then 1 % 0 else 2)"), "2\n");
    EXPECT_EQ (run ("print (if false then 1 elseif true then 2 else 1 % 0)"), "2\n");
}

TEST (Interpreter, AndOrPrecedence) {
    EXPECT_EQ (run ("print (true or false and false)"), "true\n");     // true or (false and false)
    EXPECT_EQ (run ("print ((true or false) and false)"), "false\n");
    EXPECT_EQ (run ("var x = 5 print (x > 0 and x < 10)"), "true\n");
    EXPECT_EQ (run ("var x = 15 print (x < 0 or x > 10)"), "true\n");
    EXPECT_EQ (run ("print (not false and false)"), "false\n");       // (not false) and false
}

// ---------------------------------------------------------------------------
// return

TEST (Interpreter, ProgramReturnsValue) {
    State state;
    auto& interpreter = impl (state);
    Value result = interpreter.run ("var x = 20 return x * 2 + 2");
    ASSERT_TRUE (result.is_int());
    EXPECT_EQ (result.as_int(), 42);
}

TEST (Interpreter, ProgramWithoutReturnGivesNil) {
    State state;
    auto& interpreter = impl (state);
    EXPECT_TRUE (interpreter.run ("var x = 1").is_nil());
    EXPECT_TRUE (interpreter.run ("").is_nil());
}

TEST (Interpreter, BareReturnGivesNil) {
    State state;
    auto& interpreter = impl (state);
    EXPECT_TRUE (interpreter.run ("return").is_nil());
}

TEST (Interpreter, ReturnString) {
    // A returned string lives as long as the interpreter
    State state;
    auto& interpreter = impl (state);
    Value result = interpreter.run ("return \"osc\" .. 1");
    ASSERT_TRUE (result.is_string());
    EXPECT_EQ (result.as_string()->view(), "osc1");
}

TEST (Interpreter, ReturnAnyType) {
    State state;
    auto& interpreter = impl (state);
    EXPECT_TRUE (interpreter.run ("return 1 < 2").as_bool());
    EXPECT_EQ (interpreter.run ("return 7 / 2").as_double(), 3.5);
    EXPECT_TRUE (interpreter.run ("return nil").is_nil());
}

TEST (Interpreter, StatementsBeforeReturnRun) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    Value result = interpreter.run ("print (\"before\") return 5");
    EXPECT_EQ (out.str(), "before\n");
    EXPECT_EQ (result.as_int(), 5);
}

TEST (Interpreter, ReturnErrorsPropagate) {
    EXPECT_EQ (run_error ("return 1 % 0"), "integer remainder by zero");
}

// ---------------------------------------------------------------------------
// Semicolons

TEST (Interpreter, SemicolonSeparatedStatements) {
    EXPECT_EQ (run ("var x = 1; x = x + 1; print (x);"), "2\n");
    EXPECT_EQ (run ("print (1); print (2)"), "1\n2\n");
}

TEST (Interpreter, ReturnWithSemicolon) {
    State state;
    auto& interpreter = impl (state);
    EXPECT_EQ (interpreter.run ("var x = 4; return x * 2;").as_int(), 8);
}

// ---------------------------------------------------------------------------
// if statements

namespace {
    // Runs a program and returns its result. Don't use for programs returning a string.
    Value result (std::string_view code) {
        State state;
        auto& interpreter = impl (state);
        return interpreter.run (code);
    }
}

TEST (Interpreter, IfTakesTheBranch) {
    EXPECT_EQ (run ("if true then print (1) end"), "1\n");
    EXPECT_EQ (run ("if false then print (1) end"), "");
}

TEST (Interpreter, IfElse) {
    EXPECT_EQ (run ("if 1 > 2 then print (\"a\") else print (\"b\") end"), "b\n");
    EXPECT_EQ (run ("if 1 < 2 then print (\"a\") else print (\"b\") end"), "a\n");
}

TEST (Interpreter, IfElseifChain) {
    const char* code = "if x < 0 then print (\"negative\") elseif x == 0 then print (\"zero\") else print (\"positive\") end";
    EXPECT_EQ (run (std::string ("var x = -3 ") + code), "negative\n");
    EXPECT_EQ (run (std::string ("var x = 0 ") + code), "zero\n");
    EXPECT_EQ (run (std::string ("var x = 7 ") + code), "positive\n");
}

TEST (Interpreter, OnlyTheFirstTrueBranchRuns) {
    EXPECT_EQ (run ("if true then print (1) elseif true then print (2) else print (3) end"), "1\n");
}

TEST (Interpreter, LaterConditionsAreNotEvaluated) {
    // The elseif condition would be an error if it were evaluated
    EXPECT_EQ (run ("if true then print (1) elseif 1 % 0 == 0 then print (2) end"), "1\n");
}

TEST (Interpreter, IfConditionMustBeABool) {
    EXPECT_EQ (run_error ("if 0 then print (1) end"), "error:1:4 a condition must be a bool, not an int");
    EXPECT_EQ (run_error ("if \"\" then print (1) end"), "error:1:4 a condition must be a bool, not a string");
    EXPECT_EQ (run_error ("if nil then print (1) end"), "error:1:4 a condition must be a bool, not nil");
}

TEST (Interpreter, NestedIf) {
    EXPECT_EQ (run ("var a = true var b = false "
                    "if a then if b then print (1) else print (2) end print (3) end"),
               "2\n3\n");
}

TEST (Interpreter, ConditionErrorPropagates) {
    EXPECT_EQ (run_error ("if 1 % 0 < 1 then print (1) end"), "integer remainder by zero");
}

// ---------------------------------------------------------------------------
// Scope

TEST (Interpreter, VariableDeclaredInBlockEndsWithIt) {
    EXPECT_EQ (run ("if true then var inner = 1 print (inner) end"), "1\n");
    EXPECT_EQ (run_error ("if true then var inner = 1 end print (inner)"), "error:1:39 undefined variable 'inner'");
}

TEST (Interpreter, InnerVariableShadowsOuter) {
    EXPECT_EQ (run ("var x = 1 if true then var x = 2 print (x) end print (x)"), "2\n1\n");
}

TEST (Interpreter, AssignmentUpdatesOuterVariable) {
    EXPECT_EQ (run ("var x = 1 if true then x = 2 end print (x)"), "2\n");
}

TEST (Interpreter, AssignmentUpdatesInnermostVariable) {
    EXPECT_EQ (run ("var x = 1 if true then var x = 2 x = 3 print (x) end print (x)"), "3\n1\n");
}

TEST (Interpreter, DeclarationCanUseOuterVariableOfSameName) {
    // The initializer is evaluated before the new variable exists
    EXPECT_EQ (run ("var x = 1 if true then var x = x + 10 print (x) end print (x)"), "11\n1\n");
}

TEST (Interpreter, EachBranchHasItsOwnScope) {
    EXPECT_EQ (run_error ("if false then var a = 1 else print (a) end"), "error:1:37 undefined variable 'a'");
}

TEST (Interpreter, ScopeEndsWhenBlockThrows) {
    // After an error inside a block, the interpreter's scopes are back to the top level
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    EXPECT_THROW (interpreter.run ("if true then var inner = 1 print (nil + 1) end"),
                  std::runtime_error);
    EXPECT_THROW (interpreter.run ("print (inner)"), std::runtime_error);
}

TEST (Interpreter, TopLevelVariablesPersistBetweenRuns) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("var x = 5");
    interpreter.run ("print (x)");
    EXPECT_EQ (out.str(), "5\n");
}

// ---------------------------------------------------------------------------
// return from inside blocks

TEST (Interpreter, ReturnFromIf) {
    EXPECT_EQ (result ("if true then return 1 end return 2").as_int(), 1);
    EXPECT_EQ (result ("if false then return 1 end return 2").as_int(), 2);
}

TEST (Interpreter, ReturnFromElseAndElseif) {
    const char* code = "if x < 0 then return -1 elseif x == 0 then return 0 else return 1 end";
    EXPECT_EQ (result (std::string ("var x = -5 ") + code).as_int(), -1);
    EXPECT_EQ (result (std::string ("var x = 0 ") + code).as_int(), 0);
    EXPECT_EQ (result (std::string ("var x = 5 ") + code).as_int(), 1);
}

TEST (Interpreter, ReturnStopsTheRestOfTheProgram) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    Value v = interpreter.run ("print (1) if true then print (2) return 3 end print (4)");
    EXPECT_EQ (out.str(), "1\n2\n");
    EXPECT_EQ (v.as_int(), 3);
}

TEST (Interpreter, ReturnFromNestedIf) {
    EXPECT_EQ (result ("if true then if true then return 7 end return 8 end return 9").as_int(), 7);
}

TEST (Interpreter, BareReturnFromIfGivesNil) {
    EXPECT_TRUE (result ("if true then return end return 1").is_nil());
}

TEST (Interpreter, IfWithoutReturnGivesNil) {
    EXPECT_TRUE (result ("if false then return 1 end").is_nil());
}

// ---------------------------------------------------------------------------
// Calls and built-in functions

TEST (Interpreter, PrintIsAFunction) {
    EXPECT_EQ (run_unchecked ("print (print)"), "function: print\n");
}

TEST (Interpreter, PrintSeveralArguments) {
    EXPECT_EQ (run ("print (1, \"a\", true, nil)"), "1\ta\ttrue\tnil\n");
}

TEST (Interpreter, PrintNoArguments) {
    EXPECT_EQ (run ("print()"), "\n");
}

TEST (Interpreter, PrintGivesNoValue) {
    EXPECT_EQ (run_error ("print (print (1))"), "error:1:14 this call doesn't give a value");
}

TEST (Interpreter, BuiltInFunctionsCanOnlyBeCalled) {
    EXPECT_EQ (run_error ("var p = print"), "error:1:9 'print' is a built-in function, so it can only be called");
    EXPECT_EQ (run_error ("print (len)"), "error:1:8 'len' is a built-in function, so it can only be called");
    EXPECT_EQ (run_error ("function call (f: (string) -> int, x: string): int return f (x) end print (call (len, \"hi\"))"),
               "error:1:82 'len' is a built-in function, so it can only be called");
}

TEST (Interpreter, BuiltInFunctionsCantBeReplaced) {
    EXPECT_EQ (run_error ("print = 1"), "error:1:9 'print' is a built-in function, so it can't hold an int");
}

TEST (Interpreter, CallingANonFunctionIsAnError) {
    EXPECT_EQ (run_error ("var x = 5 x (1)"), "error:1:13 an int can't be called");
    EXPECT_EQ (run_error ("nil_value()"), "error:1:1 undefined variable 'nil_value'");
    EXPECT_EQ (run_error ("var s = \"f\" s()"), "error:1:14 a string can't be called");
    EXPECT_EQ (run_error_unchecked ("var x = 5 x (1)"), "attempt to call a int value");
}

TEST (Interpreter, ArgumentsAreEvaluatedLeftToRight) {
    EXPECT_EQ (run ("function f (x: int): int print (x) return x end print (f (1), f (2))"), "1\n2\n1\t2\n");
}

TEST (Interpreter, ACallStatementDiscardsItsValue) {
    EXPECT_EQ (run ("function f(): int return 1 end f()"), "");
}

TEST (Interpreter, AStatementThatsOnlyAnExpressionHasToBeACall) {
    EXPECT_EQ (run_error ("var x = 1 x + 2"), "error:1:11 a statement that's only an expression has to be a call, as in print (x)");
    EXPECT_EQ (run_error ("var x = 1\nprint x"), "error:2:1 a statement that's only an expression has to be a call, as in print (x)");
}

// ---------------------------------------------------------------------------
// Script functions

TEST (Interpreter, FunctionStatement) {
    EXPECT_EQ (run ("function add (a: int, b: int): int return a + b end print (add (2, 3))"), "5\n");
}

TEST (Interpreter, FunctionExpression) {
    EXPECT_EQ (run ("var sq = function (x: int): int return x * x end print (sq (4))"), "16\n");
}

TEST (Interpreter, FunctionIsAValue) {
    EXPECT_EQ (run ("function f() end print (f == f) var g = f print (g == f)"), "true\ntrue\n");
    EXPECT_EQ (run ("function f() end function g() end print (f == g)"), "false\n");
}

TEST (Interpreter, FunctionTypeName) {
    EXPECT_EQ (run_error ("function f() end print (f + 1)"), "error:1:27 '+' needs two numbers, not a function () -> () and an int");
    EXPECT_EQ (run_error_unchecked ("function f() end print (f + 1)"), "attempt to perform arithmetic on a function value");
}

TEST (Interpreter, DefiningAFunctionDoesntRunIt) {
    EXPECT_EQ (run ("function f() print (1) end"), "");
}

TEST (Interpreter, FunctionWithoutAResultTypeGivesNoValue) {
    EXPECT_EQ (run_error ("function f() var x = 1 end print (f())"), "error:1:36 this call doesn't give a value");
    EXPECT_EQ (run ("function f() return end f() print (1)"), "1\n");
}

TEST (Interpreter, ReturnStopsTheFunctionNotTheProgram) {
    EXPECT_EQ (run ("function f(): int print (1) return 2 end print (f()) print (3)"), "1\n2\n3\n");
}

TEST (Interpreter, ReturnFromInsideIfInAFunction) {
    const char* code = "function sign (x: int): int if x < 0 then return -1 elseif x == 0 then return 0 end return 1 end "
                       "print (sign (-5), sign (0), sign (5))";
    EXPECT_EQ (run (code), "-1\t0\t1\n");
}

TEST (Interpreter, Recursion) {
    EXPECT_EQ (run ("function fact (n: int): int if n <= 1 then return 1 end return n * fact (n - 1) end print (fact (10))"),
               "3628800\n");
}

TEST (Interpreter, FunctionAsArgument) {
    EXPECT_EQ (run ("function twice (f: (int) -> int, x: int): int return f (f (x)) end "
                    "print (twice (function (x: int): int return x * 3 end, 2))"),
               "18\n");
}

TEST (Interpreter, FunctionReturningAFunction) {
    EXPECT_EQ (run ("function make(): (int) -> int return function (x: int): int return x + 1 end end print (make() (1))"), "2\n");
}

TEST (Interpreter, ArgumentsMustMatchTheParameters) {
    EXPECT_EQ (run_error ("function f (a: int) print (a) end f (1, 2, 3)"), "error:1:37 'f' takes 1 argument, not 3");
    EXPECT_EQ (run_error ("function f (a: int, b: int) print (a, b) end f (1)"), "error:1:48 'f' takes 2 arguments, not 1");
}

TEST (Interpreter, ParametersAreLocal) {
    EXPECT_EQ (run_error ("function f (a: int) end f (1) print (a)"), "error:1:38 undefined variable 'a'");
}

TEST (Interpreter, ParametersShadowGlobals) {
    EXPECT_EQ (run ("var a = 1 function f (a: int) print (a) end f (2) print (a)"), "2\n1\n");
}

TEST (Interpreter, AssigningAParameterDoesntChangeTheArgument) {
    EXPECT_EQ (run ("var x = 1 function f (a: int) a = 5 end f (x) print (x)"), "1\n");
}

TEST (Interpreter, LocalsInAFunctionAreLocal) {
    EXPECT_EQ (run_error ("function f() var inner = 1 end f() print (inner)"), "error:1:43 undefined variable 'inner'");
}

TEST (Interpreter, FunctionCanReadAndWriteGlobals) {
    EXPECT_EQ (run ("var count = 0 function bump() count = count + 1 end bump() bump() print (count)"), "2\n");
}

TEST (Interpreter, FunctionDoesntSeeTheCallersLocals) {
    // No dynamic scoping: a function sees its own scope and the top level only
    EXPECT_EQ (run_error ("function show() print (secret) end if true then var secret = 42 show() end"), "error:1:24 undefined variable 'secret'");
    EXPECT_EQ (run_error ("function inner() print (x) end function outer() var x = 1 inner() end outer()"), "error:1:25 undefined variable 'x'");
}

TEST (Interpreter, EachCallHasItsOwnLocals) {
    EXPECT_EQ (run ("function f (n: int) var local = n if n > 0 then f (n - 1) end print (local) end f (2)"),
               "0\n1\n2\n");
}

TEST (Interpreter, ErrorInAFunctionRestoresTheCallersScopes) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("var x = 1 function bad(): int var y = 2 return 1 % 0 end");
    EXPECT_THROW (interpreter.run ("if true then var z = 3 bad() end"), std::runtime_error);
    interpreter.run ("print (x)");
    EXPECT_EQ (out.str(), "1\n");
}

TEST (Interpreter, GlobalChangedInAFailedCallIsKept) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("var x = 1 function bad(): int x = 2 return 1 % 0 end");
    EXPECT_THROW (interpreter.run ("bad()"), std::runtime_error);
    interpreter.run ("print (x)");
    EXPECT_EQ (out.str(), "2\n");
}

// ---------------------------------------------------------------------------
// Global slots

namespace {
    // Runs each program in turn on one interpreter, as the console does, and
    // returns what they printed, with each error's message on its own line
    std::string run_each (std::vector<std::string_view> codes) {
        std::ostringstream out;
        State state;
        state.set_output (out);
        auto& interpreter = impl (state);
        for (const auto code : codes) {
            try {
                interpreter.run (code);
            } catch (const std::runtime_error& e) {
                out << e.what() << "\n";
            }
        }
        return out.str();
    }
}

TEST (Interpreter, AFunctionUsesOnlyGlobalsDeclaredBeforeIt) {
    // A global is declared before code that uses it, functions included
    EXPECT_EQ (run_each ({ "function f(): int return g end",
                           "var g = 1 function f(): int return g end print (f())",
                           "g = 2 print (f())" }),
               "error:1:26 undefined variable 'g'\n1\n2\n");
}

TEST (Interpreter, AssigningAGlobalBeforeItsDeclaredIsAnError) {
    EXPECT_EQ (run_each ({ "function set() h = 5 end",
                           "var h = 0 function set() h = 5 end set() print (h)" }),
               "error:1:16 cannot assign undefined variable 'h'\n5\n");
}

TEST (Interpreter, RedeclaringAGlobalKeepsItsSlot) {
    EXPECT_EQ (run_each ({ "var x = 1 function f(): int return x end",
                           "var x = 2 print (f())",
                           "var x = 3 print (f(), x)",
                           "var x = \"four\"" }),
               "2\n3\t3\nerror:1:1 'x' is already an int, so it can't be declared again as a string\n");
}

TEST (Interpreter, AGlobalWhoseInitializerFailsIsntDefined) {
    EXPECT_EQ (run_each ({ "var y = 1 % 0", "print (y)" }),
               "integer remainder by zero\nundefined variable 'y'\n");
}

TEST (Interpreter, BuiltInFunctionsAreGlobals) {
    EXPECT_EQ (run ("function size (s: string): int return len (s) end print (size (\"abc\"))"), "3\n");
}

TEST (Interpreter, ManyGlobals) {
    std::string defs, sum = "var total = 0 ";
    for (int i = 0; i < 1000; ++i) {
        defs += "var g" + std::to_string (i) + " = " + std::to_string (i) + " ";
        sum += "total += g" + std::to_string (999 - i) + " ";
    }
    EXPECT_EQ (run_each ({ defs, sum + "print (total)" }), "499500\n");
}

TEST (Interpreter, ReturningAFunctionFromTheProgram) {
    State state;
    auto& interpreter = impl (state);
    const std::string_view program = "return function() end";
    Value v = interpreter.run (program);
    EXPECT_TRUE (v.is_script_function());
}

// ---------------------------------------------------------------------------
// while loops

TEST (Interpreter, While) {
    EXPECT_EQ (run ("var i = 0 while i < 3 do print (i) i = i + 1 end"), "0\n1\n2\n");
}

TEST (Interpreter, WhileFalseNeverRunsItsBody) {
    EXPECT_EQ (run ("while false do print (1) end"), "");
    EXPECT_EQ (run ("var i = 5 while i < 3 do print (i) end print (\"done\")"), "done\n");
}

TEST (Interpreter, WhileConditionIsCheckedBeforeEachPass) {
    EXPECT_EQ (run ("var i = 0 while i < 2 do i = i + 1 print (i) end print (i)"), "1\n2\n2\n");
}

TEST (Interpreter, WhileConditionMustBeABool) {
    EXPECT_EQ (run_error ("var x = 3 while x do x = x - 1 end"), "error:1:17 a condition must be a bool, not an int");
    EXPECT_EQ (run ("var x = 3 while x > 0 do print (x) x = x - 1 end"), "3\n2\n1\n");
}

TEST (Interpreter, WhileConditionErrorStopsTheProgram) {
    EXPECT_EQ (run_error ("while 1 % 0 < 1 do end"), "integer remainder by zero");
}

TEST (Interpreter, WhileBodyHasItsOwnScope) {
    EXPECT_EQ (run_error ("var i = 0 while i < 1 do var inner = 1 i = i + 1 end print (inner)"), "error:1:61 undefined variable 'inner'");
}

TEST (Interpreter, WhileBodyScopeIsNewEachPass) {
    // `var` in the body starts fresh on every pass: it doesn't see last pass's value
    EXPECT_EQ (run ("var i = 0 while i < 3 do var seen = i * 10 print (seen) i = i + 1 end"), "0\n10\n20\n");
}

TEST (Interpreter, WhileBodyCanShadowAndUpdateOuterVariables) {
    EXPECT_EQ (run ("var i = 0 var total = 0 while i < 4 do var i2 = i * i total = total + i2 i = i + 1 end print (total)"),
               "14\n");
    EXPECT_EQ (run ("var x = 1 var n = 0 while n < 1 do var x = 5 n = n + 1 end print (x)"), "1\n");
}

TEST (Interpreter, NestedWhile) {
    const char* code = "var i = 0 "
                       "while i < 2 do "
                       "    var j = 0 "
                       "    while j < 2 do print (i .. \",\" .. j) j = j + 1 end "
                       "    i = i + 1 "
                       "end";
    EXPECT_EQ (run (code), "0,0\n0,1\n1,0\n1,1\n");
}

TEST (Interpreter, ReturnFromWhileInAFunction) {
    EXPECT_EQ (run ("function f(): int var i = 0 while true do if i == 2 then return i end i = i + 1 end end print (f())"),
               "2\n");
}

TEST (Interpreter, ReturnFromNestedWhileStopsBothLoops) {
    EXPECT_EQ (run ("function f(): int while true do while true do return 7 end print (1) end end print (f())"), "7\n");
}

TEST (Interpreter, ReturnFromWhileStopsTheProgram) {
    EXPECT_EQ (result ("var i = 0 while true do i = i + 1 if i == 3 then return i end end return 0").as_int(), 3);
}

TEST (Interpreter, WhileCallingFunctions) {
    EXPECT_EQ (run ("function sum (n: int): int var total = 0 var i = 0 while i < n do i = i + 1 total = total + i end return total end "
                    "print (sum (10))"),
               "55\n");
}

TEST (Interpreter, WhileInRecursion) {
    // Each call has its own loop counter
    EXPECT_EQ (run ("function f (depth: int) var i = 0 while i < 2 do i = i + 1 if depth > 0 then f (depth - 1) end end print (depth) end "
                    "f (1)"),
               "0\n0\n1\n");
}

TEST (Interpreter, ReturnAFunctionExpression) {
    EXPECT_EQ (run ("function make(): (int) -> int return function (x: int): int return x * 2 end end print (make() (4))"), "8\n");
}

// ---------------------------------------------------------------------------
// Tables

TEST (Interpreter, EmptyTable) {
    EXPECT_EQ (run_unchecked ("var t = {} print (t)").rfind ("table: 0x", 0), 0u);
}

TEST (Interpreter, TableIsSharedNotCopied) {
    EXPECT_EQ (run_unchecked ("var a = {} var b = a print (a == b)"), "true\n");
}

TEST (Interpreter, EachConstructorMakesANewTable) {
    EXPECT_EQ (run_unchecked ("print ({} == {})"), "false\n");
    EXPECT_EQ (run_unchecked ("function make() return {} end print (make() == make())"), "false\n");
}

TEST (Interpreter, TablesAreTruthy) {
    EXPECT_EQ (run_unchecked ("if {} then print (\"yes\") end print (not {})"), "yes\nfalse\n");
}

TEST (Interpreter, TableTypeErrors) {
    EXPECT_EQ (run_error_unchecked ("print ({} + 1)"), "attempt to perform arithmetic on a table value");
    EXPECT_EQ (run_error_unchecked ("print ({} < {})"), "attempt to compare table with table");
    EXPECT_EQ (run_error_unchecked ("print ({} .. \"\")"), "attempt to concatenate a table value");
    EXPECT_EQ (run_error_unchecked ("var t = {} t()"), "attempt to call a table value");
}

TEST (Interpreter, ReturnATable) {
    State state;
    EXPECT_TRUE (impl (state).run_unchecked ("return {}").is_table());
}

namespace {
    // Runs `code`, which returns a table, and checks it with `check`. The
    // interpreter lives until `check` returns, since it owns the table.
    template <class Check>
    void with_table (std::string_view code, Check check) {
        State state;
        auto& interpreter = impl (state);
        Value v           = interpreter.run_unchecked (code);
        ASSERT_TRUE (v.is_table()) << code;
        check (*v.as_table(), interpreter.strings());
    }
}

TEST (Interpreter, PositionalEntriesCountFromZero) {
    with_table ("return { 10, 20, 30 }", [] (const Table& t, StringTable&) {
        EXPECT_EQ (t.array_size(), 3u);
        EXPECT_EQ (t.hash_slots_used(), 0u);
        EXPECT_EQ (t.get (int64_t { 0 }), Value (10));
        EXPECT_EQ (t.get (int64_t { 2 }), Value (30));
        EXPECT_TRUE (t.get (int64_t { 3 }).is_nil());
    });
}

TEST (Interpreter, NamedEntriesHaveStringKeys) {
    with_table ("return { freq = 440, gain = 0.5 }", [] (const Table& t, StringTable& strings) {
        EXPECT_EQ (t.get (Value { strings.intern ("freq") }), Value (440));
        EXPECT_EQ (t.get (Value { strings.intern ("gain") }), Value (0.5));
        EXPECT_EQ (t.array_size(), 0u);
    });
}

TEST (Interpreter, BracketedKeysAreEvaluated) {
    with_table ("var k = \"key\" return { [k .. 1] = true, [2 * 3] = \"six\", [1.5] = 1 }", [] (const Table& t, StringTable& strings) {
        EXPECT_EQ (t.get (Value { strings.intern ("key1") }), Value (true));
        EXPECT_EQ (t.get (Value { strings.intern ("six") }), Value());
        EXPECT_EQ (t.get (Value (6)).as_string()->view(), "six");
        EXPECT_EQ (t.get (Value (1.5)), Value (1));
    });
}

TEST (Interpreter, MixedEntries) {
    with_table ("return { 1, name = \"osc\", 2, [10] = 3 }", [] (const Table& t, StringTable& strings) {
        EXPECT_EQ (t.get (int64_t { 0 }), Value (1));
        EXPECT_EQ (t.get (int64_t { 1 }), Value (2));   // positional entries count only themselves
        EXPECT_EQ (t.get (Value { strings.intern ("name") }).as_string()->view(), "osc");
        EXPECT_EQ (t.get (int64_t { 10 }), Value (3));
    });
}

TEST (Interpreter, NilEntriesLeaveHoles) {
    with_table ("return { 1, nil, 3, nil }", [] (const Table& t, StringTable&) {
        EXPECT_EQ (t.array_size(), 3u);   // the trailing nil isn't kept
        EXPECT_TRUE (t.get (int64_t { 1 }).is_nil());
        EXPECT_EQ (t.get (int64_t { 2 }), Value (3));
    });
    with_table ("return { x = nil }", [] (const Table& t, StringTable&) {
        EXPECT_EQ (t.hash_slots_used(), 0u);
    });
}

TEST (Interpreter, EntriesAreStoredLeftToRight) {
    with_table ("return { x = 1, x = 2, [0] = \"a\", \"b\" }", [] (const Table& t, StringTable& strings) {
        EXPECT_EQ (t.get (Value { strings.intern ("x") }), Value (2));
        EXPECT_EQ (t.get (int64_t { 0 }).as_string()->view(), "b");
    });
    EXPECT_EQ (run_unchecked ("var t = { print (1), print (2), x = print (3) }"), "1\n2\n3\n");
}

TEST (Interpreter, EntriesCanBeAnyValue) {
    with_table ("function f() end return { f, {}, \"s\", true, 1.5 }", [] (const Table& t, StringTable&) {
        EXPECT_TRUE (t.get (int64_t { 0 }).is_script_function());
        EXPECT_TRUE (t.get (int64_t { 1 }).is_table());
        EXPECT_TRUE (t.get (int64_t { 2 }).is_string());
        EXPECT_EQ (t.get (int64_t { 3 }), Value (true));
        EXPECT_EQ (t.get (int64_t { 4 }), Value (1.5));
    });
}

TEST (Interpreter, NestedTables) {
    with_table ("return { { 1, 2 }, inner = { 3 } }", [] (const Table& t, StringTable& strings) {
        const Table& first = *t.get (int64_t { 0 }).as_table();
        EXPECT_EQ (first.get (int64_t { 1 }), Value (2));
        EXPECT_EQ (t.get (Value { strings.intern ("inner") }).as_table()->get (int64_t { 0 }), Value (3));
    });
}

TEST (Interpreter, ConstructorWholeNumberKeysJoinTheArrayPart) {
    with_table ("return { [0] = \"a\", [1.0] = \"b\" }", [] (const Table& t, StringTable&) {
        EXPECT_EQ (t.array_size(), 2u);
        EXPECT_EQ (t.get (int64_t { 1 }).as_string()->view(), "b");
    });
}

TEST (Interpreter, NilOrNanKeyIsAnError) {
    EXPECT_EQ (run_error_unchecked ("var t = { [nil] = 1 }"), "table key is nil");
    EXPECT_EQ (run_error_unchecked ("var t = { [0 / 0] = 1 }"), "table key is NaN");
    EXPECT_EQ (run_error_unchecked ("var k = nil var t = { [k] = 1 }"), "table key is nil");
}

TEST (Interpreter, TableConstructorArgument) {
    EXPECT_EQ (run_unchecked ("function count (t) return t end print (count ({ 1, 2 }) == nil)"), "false\n");
}

// ---------------------------------------------------------------------------
// Indexing

TEST (Interpreter, IndexReads) {
    EXPECT_EQ (run_unchecked ("var t = { 10, 20, 30 } print (t[0], t[2])"), "10\t30\n");
    EXPECT_EQ (run_unchecked ("var t = { freq = 440 } print (t.freq, t[\"freq\"])"), "440\t440\n");
}

TEST (Interpreter, MissingKeysAreNil) {
    EXPECT_EQ (run_unchecked ("var t = { 1 } print (t[1], t[-1], t.nothing, t[nil], t[0 / 0])"), "nil\tnil\tnil\tnil\tnil\n");
}

TEST (Interpreter, IndexWrites) {
    EXPECT_EQ (run_unchecked ("var t = {} t[0] = \"a\" t.x = 5 t[\"y\"] = 6 print (t[0], t.x, t.y)"), "a\t5\t6\n");
}

TEST (Interpreter, IndexWriteReplacesAndRemoves) {
    EXPECT_EQ (run_unchecked ("var t = { x = 1 } t.x = 2 print (t.x) t.x = nil print (t.x)"), "2\nnil\n");
}

TEST (Interpreter, FillAnArrayInALoop) {
    EXPECT_EQ (run_unchecked ("var t = {} var i = 0 while i < 5 do t[i] = i * i i = i + 1 end print (t[0], t[2], t[4])"),
               "0\t4\t16\n");
}

TEST (Interpreter, WholeNumberDoubleIndexesTheSameKey) {
    EXPECT_EQ (run_unchecked ("var t = { \"a\", \"b\" } print (t[1.0], t[1 / 1]) t[0.0] = \"z\" print (t[0])"), "b\tb\nz\n");
}

TEST (Interpreter, NestedIndexing) {
    EXPECT_EQ (run_unchecked ("var t = { inner = { 1, { deep = \"yes\" } } } print (t.inner[1].deep)"), "yes\n");
    EXPECT_EQ (run_unchecked ("var grid = { { 1, 2 }, { 3, 4 } } grid[1][0] = 9 print (grid[1][0], grid[0][1])"), "9\t2\n");
}

TEST (Interpreter, FieldsHoldFunctions) {
    EXPECT_EQ (run_unchecked ("var m = { double = function (x) return x * 2 end } print (m.double (21))"), "42\n");
    EXPECT_EQ (run_unchecked ("var t = {} t.say = print t.say (\"hi\")"), "hi\n");
}

TEST (Interpreter, IndexTheResultOfACall) {
    EXPECT_EQ (run_unchecked ("function make() return { 1, 2, 3 } end print (make()[2])"), "3\n");
    EXPECT_EQ (run_unchecked ("print ({ x = 7 }.x, { 4, 5 }[1])"), "7\t5\n");
}

TEST (Interpreter, TablesAreSharedThroughIndexing) {
    EXPECT_EQ (run_unchecked ("var a = {} var b = a b.x = 1 print (a.x)"), "1\n");
    EXPECT_EQ (run_unchecked ("function set (t) t.done = true end var t = {} set (t) print (t.done)"), "true\n");
}

TEST (Interpreter, KeysCanBeAnyValue) {
    EXPECT_EQ (run_unchecked ("var t = {} var k = {} t[k] = 1 t[true] = 2 t[print] = 3 t[1.5] = 4 print (t[k], t[true], t[print], t[1.5])"),
               "1\t2\t3\t4\n");
}

TEST (Interpreter, IndexingANonTableIsAnError) {
    EXPECT_EQ (run_error_unchecked ("var x = 5 print (x[0])"), "attempt to index a int value");
    EXPECT_EQ (run_error_unchecked ("var x = nil print (x.y)"), "attempt to index a nil value");
    EXPECT_EQ (run_error_unchecked ("var s = \"str\" print (s.len)"), "attempt to index a string value");
    EXPECT_EQ (run_error_unchecked ("var x = nil x.y = 1"), "attempt to index a nil value");
    EXPECT_EQ (run_error_unchecked ("var t = {} t.a.b = 1"), "attempt to index a nil value");
}

TEST (Interpreter, AssigningANilOrNanKeyIsAnError) {
    EXPECT_EQ (run_error_unchecked ("var t = {} t[nil] = 1"), "table key is nil");
    EXPECT_EQ (run_error_unchecked ("var t = {} t[0 / 0] = 1"), "table key is NaN");
}

TEST (Interpreter, IndexAssignmentEvaluatesTableThenKeyThenValue) {
    EXPECT_EQ (run_unchecked ("var t = {} function f (x) print (x) return x end "
                    "function get() print (\"t\") return t end "
                    "get()[f (\"k\")] = f (\"v\") print (t.k)"),
               "t\nk\nv\nv\n");
}

TEST (Interpreter, IndexErrorStopsBeforeTheValueIsEvaluated) {
    EXPECT_EQ (run_error_unchecked ("var x = nil x.y = print (\"never\")"), "attempt to index a nil value");
    EXPECT_EQ (run_unchecked ("var x = nil if false then x.y = 1 end print (\"ok\")"), "ok\n");
}

TEST (Interpreter, TableAsAStruct) {
    const char* code = "function make_voice (note) return { note = note, gain = 0.5, on = true } end "
                       "var v = make_voice (60) v.gain = v.gain * 2 v.on = false "
                       "print (v.note, v.gain, v.on)";
    EXPECT_EQ (run_unchecked (code), "60\t1.0\tfalse\n");
}

// ---------------------------------------------------------------------------
// Frames and slots

TEST (Interpreter, TopLevelVariablesCarryOverBetweenPrograms) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("var x = 1 function f(): int return x * 10 end");
    interpreter.run ("x = x + 1 print (f())");
    EXPECT_EQ (out.str(), "20\n");
}

TEST (Interpreter, BlockLocalsDontCarryOverBetweenPrograms) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("if true then var inner = 1 end");
    EXPECT_THROW (interpreter.run ("print (inner)"), std::runtime_error);
}

TEST (Interpreter, SiblingBlocksReusingASlotDontShareValues) {
    EXPECT_EQ (run ("function f() if true then var a = 1 print (a) end if true then var b = 2 print (b) end end f()"),
               "1\n2\n");
}

TEST (Interpreter, DeepRecursionGetsAFrameEachCall) {
    EXPECT_EQ (run ("function depth (n: int): int var here = n if n == 0 then return 0 end return depth (n - 1) + here - n + 1 end "
                    "print (depth (1000))"),
               "1000\n");
}

TEST (Interpreter, FramesArePoppedAfterAnError) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("function bad (a: int, b: int, c: int): int var d = 1 return 1 % 0 end "
                     "function sum (a: int, b: int): int return a + b end");
    for (int i = 0; i < 100; ++i)
        EXPECT_THROW (interpreter.run ("bad (1, 2, 3)"), std::runtime_error);
    interpreter.run ("print (sum (2, 3))");
    EXPECT_EQ (out.str(), "5\n");
}

TEST (Interpreter, LoopLocalsInsideAFunction) {
    EXPECT_EQ (run ("function f(): int var total = 0 var i = 0 while i < 4 do var sq = i * i total = total + sq i = i + 1 end return total end "
                    "print (f())"),
               "14\n");
}

TEST (Interpreter, LocalFunctionInsideAFunction) {
    EXPECT_EQ (run ("function outer (x: int): int function twice (y: int): int return y * 2 end return twice (x) + 1 end print (outer (5))"), "11\n");
}

TEST (Interpreter, ExpressionFunctionsGetFrames) {
    State state;
    auto& interpreter = impl (state);
    auto expr = Parser::expression_syntax ("(function (a: int, b: int): int var c = a + b return c * 2 end) (3, 4)", interpreter.strings());
    EXPECT_EQ (*interpreter.evaluate (std::move (expr)), Value (14));
}

// ---------------------------------------------------------------------------
// String functions

TEST (Interpreter, StringFunctions) {
    // A 2-byte character, é, at bytes 1 and 2
    EXPECT_EQ (run (R"(
        var s = "héllo"
        print (substr (s, 0, 1), substr (s, 1, 3), substr (s, 3, len (s)), substr (s, 2, 2) == "", substr (s, 0, len (s)) == s)
        print (find (s, "l", 0), find (s, "l", 4), find (s, "l", 5), find (s, "z", 0), find (s, "", 6))
        print (byte (s, 0), byte (s, 1), byte (s, 2))
        print (char (104), char (233), char (8364), char (128512), char (233) == substr (s, 1, 3), len (char (128512)))
        print (next_char (s, 0), next_char (s, 1), next_char (s, 5), prev_char (s, 3), prev_char (s, 1), prev_char (s, 6))
    )"),
               "h\té\tllo\ttrue\ttrue\n3\t4\t-1\t-1\t6\n104\t195\t169\nh\té\t€\t😀\ttrue\t4\n1\t3\t6\t1\t0\t5\n");
}

TEST (Interpreter, StringFunctionsCheckTheirRange) {
    EXPECT_EQ (run_error ("print (substr (\"abc\", 2, 1))"), "substr from 2 to 1 is out of range for a string of length 3");
    EXPECT_EQ (run_error ("print (substr (\"abc\", -1, 2))"), "substr from -1 to 2 is out of range for a string of length 3");
    EXPECT_EQ (run_error ("print (substr (\"abc\", 0, 4))"), "substr from 0 to 4 is out of range for a string of length 3");
    EXPECT_EQ (run_error ("print (find (\"abc\", \"a\", 4))"), "find from 4 is out of range for a string of length 3");
    EXPECT_EQ (run_error ("print (byte (\"abc\", 3))"), "index 3 is out of range for a string of length 3");
    EXPECT_EQ (run_error ("print (char (-1))"), "-1 isn't a character's code");
    EXPECT_EQ (run_error ("print (char (55296))"), "55296 isn't a character's code");
    EXPECT_EQ (run_error ("print (char (1114112))"), "1114112 isn't a character's code");
    EXPECT_EQ (run_error ("print (next_char (\"abc\", 3))"), "next_char from 3 is out of range for a string of length 3");
    EXPECT_EQ (run_error ("print (prev_char (\"abc\", 0))"), "prev_char from 0 is out of range for a string of length 3");
}

// ---------------------------------------------------------------------------
// len

TEST (Interpreter, LenOfArray) {
    EXPECT_EQ (run_unchecked ("print (len ({}))"), "0\n");
    EXPECT_EQ (run_unchecked ("print (len ({ 10, 20, 30 }))"), "3\n");
}

TEST (Interpreter, LenCountsHolesInTheMiddle) {
    EXPECT_EQ (run_unchecked ("print (len ({ 10, nil, 30 }))"), "3\n");
}

TEST (Interpreter, LenDropsTrailingNils) {
    EXPECT_EQ (run_unchecked ("print (len ({ 10, 20, nil }))"), "2\n");
    EXPECT_EQ (run_unchecked ("var t = { 10, 20, 30 } t[2] = nil print (len (t))"), "2\n");
    EXPECT_EQ (run_unchecked ("var t = { 10, nil, 30 } t[2] = nil print (len (t))"), "1\n");
}

TEST (Interpreter, LenIgnoresKeysPastAGap) {
    EXPECT_EQ (run_unchecked ("var t = {} t[5] = 1 print (len (t))"), "0\n");
    EXPECT_EQ (run_unchecked ("var t = {} t[0] = 1 t[2] = 3 print (len (t))"), "1\n");
}

TEST (Interpreter, LenGrowsWhenAGapIsFilled) {
    EXPECT_EQ (run_unchecked ("var t = {} t[0] = 1 t[2] = 3 t[1] = 2 print (len (t))"), "3\n");
}

TEST (Interpreter, LenIgnoresNonIntegerKeys) {
    EXPECT_EQ (run_unchecked ("print (len ({ x = 1, y = 2 }))"), "0\n");
    EXPECT_EQ (run_unchecked ("print (len ({ 1, 2, name = \"osc\" }))"), "2\n");
    EXPECT_EQ (run_unchecked ("var t = {} t[-1] = 1 t[0.5] = 2 print (len (t))"), "0\n");
}

TEST (Interpreter, LenCountsWholeNumberDoubleKeys) {
    EXPECT_EQ (run_unchecked ("var t = {} t[0.0] = 1 t[1.0] = 2 print (len (t))"), "2\n");
}

TEST (Interpreter, LenAfterAFillLoop) {
    EXPECT_EQ (run_unchecked (R"(
        var t = {}
        var i = 0
        while i < 10 do t[i] = i * i i = i + 1 end
        print (len (t))
        print (t[len (t) - 1])
    )"),
               "10\n81\n");
}

TEST (Interpreter, LenWalksAnArray) {
    EXPECT_EQ (run_unchecked (R"(
        var t = { 1, 2, 3, 4 }
        var sum = 0
        var i = 0
        while i < len (t) do sum = sum + t[i] i = i + 1 end
        print (sum)
    )"),
               "10\n");
}

TEST (Interpreter, LenOfString) {
    EXPECT_EQ (run ("print (len (\"\"))"), "0\n");
    EXPECT_EQ (run ("print (len (\"hello\"))"), "5\n");
    EXPECT_EQ (run ("print (len (\"a\" .. \"bc\"))"), "3\n");
}

TEST (Interpreter, LenOfStringCountsBytes) {
    EXPECT_EQ (run ("print (len (\"a\\tb\"))"), "3\n");
}

TEST (Interpreter, LenReturnsAnInt) {
    EXPECT_EQ (run_unchecked ("print (len ({ 1, 2 }) / 2)"), "1.0\n");
    EXPECT_EQ (run_unchecked ("print (len ({ 1, 2 }) * 2)"), "4\n");
}

TEST (Interpreter, LenOfOtherTypesIsAnError) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("len (1)"), "error:1:6 'len' takes a string or an array, not an int");
    EXPECT_EQ (run_error ("len (1.5)"), "error:1:6 'len' takes a string or an array, not a double");
    EXPECT_EQ (run_error ("len (nil)"), "error:1:6 'len' takes a string or an array, not nil");
    EXPECT_EQ (run_error ("len (true)"), "error:1:6 'len' takes a string or an array, not a bool");
    EXPECT_EQ (run_error ("len (print)"), "error:1:6 'print' is a built-in function, so it can only be called");
    EXPECT_EQ (run_error ("len ({ [\"a\"] = 1 })"), "error:1:6 'len' takes a string or an array, not a value of type [string: int]");
    EXPECT_EQ (run_error ("len (\"a\", \"b\")"), "error:1:5 'len' takes 1 argument, not 2");
    // Code it doesn't check finds them while running
    EXPECT_EQ (run_error_unchecked ("len (1)"), "attempt to get length of a int value");
    EXPECT_EQ (run_error_unchecked ("len (1.5)"), "attempt to get length of a double value");
    EXPECT_EQ (run_error_unchecked ("len (nil)"), "attempt to get length of a nil value");
    EXPECT_EQ (run_error_unchecked ("len (true)"), "attempt to get length of a bool value");
    EXPECT_EQ (run_error_unchecked ("len (print)"), "attempt to get length of a function value");
}

TEST (Interpreter, LenWithoutAnArgumentIsAnError) {
    EXPECT_EQ (run_error ("len()"), "error:1:4 'len' takes 1 argument, not 0");
    EXPECT_EQ (run_error_unchecked ("len()"), "len expects 1 argument");
}

TEST (Interpreter, LenIgnoresExtraArguments) {
    EXPECT_EQ (run_unchecked ("print (len ({ 1 }, { 1, 2 }))"), "1\n");
}

TEST (Interpreter, LenIsAnOrdinaryGlobal) {
    EXPECT_EQ (run_unchecked ("print (len)"), "function: len\n");
    EXPECT_EQ (run_unchecked ("var n = len print (n ({ 1, 2 }))"), "2\n");
}

// ---------------------------------------------------------------------------
// Closures

TEST (Interpreter, ClosureOutlivesTheCallThatMadeIt) {
    EXPECT_EQ (run ("function make (x: int): () -> int return function(): int return x end end var f = make (7) make (8) print (f())"), "7\n");
}

TEST (Interpreter, ClosureKeepsStateBetweenCalls) {
    EXPECT_EQ (run (R"(
        function make_counter(): () -> int
            var count = 0
            return function(): int count = count + 1 return count end
        end
        var a = make_counter()
        var b = make_counter()
        a() a()
        print (a(), b())
    )"),
               "3\t1\n");
}

TEST (Interpreter, ClosuresFromOneCallShareTheVariable) {
    EXPECT_EQ (run_unchecked (R"(
        function Printer()
            var val = 0
            return {
                value = function() return val end,
                set   = function (v) val = v end
            }
        end
        var a = Printer()
        var b = Printer()
        a.set (5)
        print (a.value(), b.value())
    )"),
               "5\t0\n");
}

TEST (Interpreter, ClosureAndItsCreatorShareTheVariable) {
    EXPECT_EQ (run (R"(
        function f()
            var x = 1
            var get = function(): int return x end
            var set = function (v: int) x = v end
            x = 2
            print (get())
            set (3)
            print (x)
        end
        f()
    )"),
               "2\n3\n");
}

TEST (Interpreter, ClosureCapturesParameters) {
    EXPECT_EQ (run ("function f (a: int, b: int): () -> int return function(): int b = b + 1 return a + b end end var g = f (10, 1) g() print (g())"), "13\n");
    EXPECT_EQ (run ("function f (a: int): (int) -> int return function (v: int): int a = v return a end end print (f (0) (4))"), "4\n");
}

TEST (Interpreter, ChangeBeforeTheCaptureIsSeen) {
    EXPECT_EQ (run ("function f (x: int?): () -> int? if x == nil then x = 9 end return function(): int? return x end end print (f (nil) (), f (1) ())"), "9\t1\n");
}

TEST (Interpreter, EachLoopPassHasItsOwnVariables) {
    const char* const code = R"(
        function f()
            var fs = {}
            var i = 0
            while i < 3 do
                var copied = i * 10
                var shared = i
                fs[i] = function() shared = shared + 1 return copied + shared end
                i = i + 1
            end
            fs[0] ()
            print (fs[0] (), fs[1] (), fs[2] ())
        end
        f()
    )";
    EXPECT_EQ (run_unchecked (code), "2\t12\t23\n");
}

TEST (Interpreter, VariableOutsideTheLoopIsShared) {
    EXPECT_EQ (run_unchecked (R"(
        function f()
            var fs = {}
            var i = 0
            while i < 3 do fs[i] = function() return i end i = i + 1 end
            print (fs[0] (), fs[1] (), fs[2] ())
        end
        f()
    )"),
               "3\t3\t3\n");
}

TEST (Interpreter, ClosureInsideAClosure) {
    EXPECT_EQ (run ("function add (a: int): (int) -> (int) -> int return function (b: int): (int) -> int return function (c: int): int return a + b + c end end end print (add (1) (20) (300))"), "321\n");
    EXPECT_EQ (run (R"(
        function f(): int
            var n = 0
            var outer = function() var inner = function() n = n + 1 end inner() inner() end
            outer()
            outer()
            return n
        end
        print (f())
    )"),
               "4\n");
}

TEST (Interpreter, LocalFunctionCanCallItself) {
    EXPECT_EQ (run ("function f(): (int) -> int function fact (n: int): int if n < 2 then return 1 end return n * fact (n - 1) end return fact end print (f() (10))"), "3628800\n");
    EXPECT_EQ (run ("if true then function down (n: int): string if n == 0 then return \"done\" end return down (n - 1) end print (down (50)) end"), "done\n");
}

TEST (Interpreter, LocalFunctionSeesItsReassignedName) {
    EXPECT_EQ (run (R"(
        function f()
            function g (n: int): string if n == 0 then return "old" end return g (n - 1) end
            var first = g
            g = function (n: int): string return "new" end
            print (first (0), first (1))
        end
        f()
    )"),
               "old\tnew\n");
}

TEST (Interpreter, LocalFunctionsCanCallEachOther) {
    EXPECT_EQ (run (R"(
        function f (n: int): bool
            var odd = function (n: int): bool return false end
            function even (n: int): bool if n == 0 then return true end return odd (n - 1) end
            odd = function (n: int): bool if n == 0 then return false end return even (n - 1) end
            return even (n)
        end
        print (f (10), f (7))
    )"),
               "true\tfalse\n");
}

TEST (Interpreter, TopLevelBlockLocalsAreCaptured) {
    EXPECT_EQ (run (R"(
        var tick = function(): int return 0 end
        if true then
            var n = 0
            tick = function(): int n = n + 1 return n end
        end
        if true then var other = 100 end
        tick()
        print (tick())
    )"),
               "2\n");
}

TEST (Interpreter, ClosuresWorkAcrossPrograms) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("function make(): () -> int var n = 0 return function(): int n = n + 1 return n end end var f = make() f()");
    interpreter.run ("print (f())");
    EXPECT_EQ (out.str(), "2\n");
}

TEST (Interpreter, EachClosureIsADifferentValue) {
    EXPECT_EQ (run ("function make (x: int): () -> int return function(): int return x end end var f = make (1) print (f == f, f == make (1))"), "true\tfalse\n");
}

TEST (Interpreter, FunctionWithoutCapturesIsOneValue) {
    EXPECT_EQ (run ("function make(): () -> int return function(): int return 1 end end print (make() == make())"), "true\n");
}

TEST (Interpreter, CallerIsRestoredAfterAnErrorInAClosure) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("function make (x: int): (bool) -> int "
                     "return function (bad: bool): int if bad then return 1 % 0 end return x end end "
                     "var f = make (5)");
    EXPECT_THROW (interpreter.run ("print (1, 2, f (true))"), std::runtime_error);
    interpreter.run ("print (f (false))");
    EXPECT_EQ (out.str(), "5\n");
}

TEST (Interpreter, RunawayRecursionIsAnError) {
    EXPECT_EQ (run_error ("function f() f() end f()"), "stack overflow");
    EXPECT_EQ (run_error ("function f (n: int): int return f (n + 1) + 1 end f (0)"), "stack overflow");
    // Each call goes through more C++ frames
    EXPECT_EQ (run_error ("function f (n: int): int while true do if n >= 0 then return 1 + f (n + 1) end end end f (0)"),
               "stack overflow");
}

// Debug builds use about 5 KB of C++ stack for each script call, so the depths
// in these tests stay well under what an 8 MB stack holds there
TEST (Interpreter, RecursionWorksAfterAStackOverflow) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& interpreter = impl (state);
    interpreter.run ("function forever (n: int): int return forever (n + 1) end "
                     "function depth (n: int): int if n == 0 then return 0 end return depth (n - 1) + 1 end");
    for (int i = 0; i < 3; ++i) {
        EXPECT_THROW (interpreter.run ("forever (0)"), std::runtime_error);
        interpreter.run ("print (depth (500))");
    }
    EXPECT_EQ (out.str(), "500\n500\n500\n");
}

#if defined(__APPLE__) || defined(__linux__)
TEST (Interpreter, RunawayRecursionOnASmallThreadStackIsAnError) {
    // Audio threads often have small stacks
    struct Result {
        std::string error;
        std::string printed;
    } result;

    pthread_attr_t attr;
    pthread_attr_init (&attr);
    pthread_attr_setstacksize (&attr, 512 * 1024);
    pthread_t thread;
    const auto body = [] (void* r) -> void* {
        auto& result = *static_cast<Result*> (r);
        result.error = run_error ("function f (n: int): int return f (n + 1) end f (0)");
        try {
            result.printed = run ("function d (n: int): int if n == 0 then return 0 end return d (n - 1) + 1 end print (d (20))");
        } catch (const std::runtime_error& e) {
            result.printed = e.what();
        }
        return nullptr;
    };
    ASSERT_EQ (pthread_create (&thread, &attr, body, &result), 0);
    pthread_join (thread, nullptr);
    pthread_attr_destroy (&attr);

    EXPECT_EQ (result.error, "stack overflow");
    EXPECT_EQ (result.printed, "20\n");
}

#endif

namespace {
    // The deepest code of each kind that the parser allows, and what it prints
    std::vector<std::pair<std::string, std::string>> deepest_programs() {
        const auto repeat = [] (std::string_view text, int times) {
            std::string out;
            for (int i = 0; i < times; ++i)
                out += text;
            return out;
        };
        return {
            { "print (" + repeat ("- ", 197) + "1)", "-1\n" },
            { "var a = 1 print (a" + repeat (" + a", 197) + ")", "198\n" },
            { "var s = \"\" " + repeat ("if true then ", 198) + "s = \"deep\"" + repeat (" end", 198) + " print (s)", "deep\n" },
            { "print " + repeat ("(", 198) + "2" + repeat (")", 198), "2\n" },
            { "var t = " + repeat ("{ ", 196) + "3" + repeat (" }", 196) + " print (len (t))", "1\n" },
        };
    }
}

TEST (Interpreter, TheDeepestCodeTheParserAllowsRuns) {
    // Parsing, resolving and running all walk the tree recursively
    for (const auto& [code, printed] : deepest_programs())
        EXPECT_EQ (run_unchecked (code), printed);
}

#if defined(__APPLE__) || defined(__linux__)
TEST (Interpreter, DeepCodeOnASmallThreadStackRunsOrIsAnError) {
    // Each level of parentheses is several functions deep in the parser, so
    // on a small stack deep code can be too deep before the limit.
    // 512 KB is the default for a new thread on macOS. A release build is safe
    // on 128 KB, but a debug build needs about 384 KB to walk and destroy a
    // tree 200 levels deep, which isn't checked.
    struct Job {
        std::vector<std::pair<std::string, std::string>> programs;
        std::vector<std::string> results;
    } job { deepest_programs(), {} };

    pthread_attr_t attr;
    pthread_attr_init (&attr);
    pthread_attr_setstacksize (&attr, 512 * 1024);
    pthread_t thread;
    const auto body = [] (void* j) -> void* {
        auto& job = *static_cast<Job*> (j);
        for (const auto& program : job.programs) {
            try {
                job.results.push_back (run_unchecked (program.first));
            } catch (const std::runtime_error& e) {
                job.results.push_back (e.what());
            }
        }
        return nullptr;
    };
    ASSERT_EQ (pthread_create (&thread, &attr, body, &job), 0);
    pthread_join (thread, nullptr);
    pthread_attr_destroy (&attr);

    ASSERT_EQ (job.results.size(), job.programs.size());
    for (std::size_t i = 0; i < job.results.size(); ++i) {
        if (job.results[i] != job.programs[i].second)
            EXPECT_TRUE (job.results[i].ends_with (" nesting too deep")) << job.results[i];
    }
}
#endif

// ---------------------------------------------------------------------------
// Arguments on the stack

TEST (Interpreter, CallsInsideArguments) {
    EXPECT_EQ (run ("function add (a: int, b: int): int var sum = a + b return sum end print (add (1, add (2, add (3, 4))), add (add (1, 1), 1), 5)"), "10\t3\t5\n");
}

TEST (Interpreter, TooManyArgumentsForTheStackIsAnError) {
    // 2^18 slots: filled by calls nested in arguments would also overflow the
    // C++ stack, so use one call with more arguments than fit
    std::string code = "print (0";
    for (int i = 0; i < (1 << 18); ++i)
        code += ",0";
    EXPECT_EQ (run_error (code + ")"), "stack overflow");
}

// ---------------------------------------------------------------------------
// Comments

TEST (Interpreter, Comments) {
    EXPECT_EQ (run ("#!/usr/bin/env lui\n# a comment\nprint (1 # inside a call\n + 2) # at the end"), "3\n");
    EXPECT_EQ (run ("print (\"# not a comment\")"), "# not a comment\n");
}

// ---------------------------------------------------------------------------
// Updating assignments

TEST (Interpreter, IncrementAndDecrement) {
    EXPECT_EQ (run ("var i = 5 i++ print (i) i-- i-- print (i)"), "6\n4\n");
    EXPECT_EQ (run ("var d = 0.5 d++ print (d)"), "1.5\n");
}

TEST (Interpreter, CompoundAssignment) {
    EXPECT_EQ (run ("var x = 10 x += 5 print (x) x -= 3 print (x) x *= 2 print (x) x %= 7 print (x)"),
               "15\n12\n24\n3\n");
    EXPECT_EQ (run ("var d: double = 3 d /= 2 print (d)"), "1.5\n");
    EXPECT_EQ (run ("var s = \"a\" s ..= \"b\" s ..= 1 print (s)"), "ab1\n");
    EXPECT_EQ (run ("var x = 10 x -= 2 + 3 print (x)"), "5\n");
}

TEST (Interpreter, DivideAssignNeedsADouble) {
    EXPECT_EQ (run ("var x: double = 6 x /= 2 print (x)"), "3.0\n");
    EXPECT_EQ (run_error ("var x = 6 x /= 2"), "error:1:13 'x' is an int, so it can't hold a double");
}

TEST (Interpreter, UpdatingTableFields) {
    EXPECT_EQ (run_unchecked ("var t = { 1, 2, n = 3 } t[0]++ t[1] *= 10 t.n -= 4 print (t[0], t[1], t.n)"), "2\t20\t-1\n");
    EXPECT_EQ (run_unchecked ("var t = { a = { b = 1 } } t.a.b += 1 print (t.a.b)"), "2\n");
}

TEST (Interpreter, UpdateEvaluatesTheTableAndKeyOnce) {
    EXPECT_EQ (run_unchecked (R"(
        var t = { 1, 2 }
        function table() print ("table") return t end
        function key() print ("key") return 1 end
        function value() print ("value") return 5 end
        table()[key()] = 0
        t[key()] += value()
        print (t[1])
    )"),
               "table\nkey\nkey\nvalue\n5\n");
}

TEST (Interpreter, UpdateReadsTheOldValueFirst) {
    EXPECT_EQ (run ("var x = 1 function f(): int x = 100 return 1 end x += f() print (x)"), "2\n");
    EXPECT_EQ (run_unchecked ("var t = { 1 } function f() t[0] = 100 return 1 end t[0] += f() print (t[0])"), "2\n");
}

TEST (Interpreter, UpdatingLocalsAndCaptures) {
    EXPECT_EQ (run ("function f (n: int): int n++ var m = n m += n return m end print (f (2))"), "6\n");
    EXPECT_EQ (run ("function make(): () -> int var n = 0 return function(): int n++ return n end end var tick = make() tick() print (tick())"), "2\n");
    EXPECT_EQ (run ("function f(): int var n = 0 var get = function(): int return n end n++ return get() end print (f())"), "1\n");
}

TEST (Interpreter, UpdateErrors) {
    EXPECT_EQ (run_error_unchecked ("missing++"), "undefined variable 'missing'");
    EXPECT_EQ (run_error_unchecked ("var s = \"a\" s++"), "attempt to perform arithmetic on a string value");
    EXPECT_EQ (run_error_unchecked ("var t = {} t.count++"), "attempt to perform arithmetic on a nil value");
    EXPECT_EQ (run_error_unchecked ("var t = {} t.name ..= \"x\""), "attempt to concatenate a nil value");
    EXPECT_EQ (run_error_unchecked ("var n = 1 n.x += 1"), "attempt to index a int value");
}

// ---------------------------------------------------------------------------
// Bitwise operators

TEST (Interpreter, HexLiterals) {
    EXPECT_EQ (evaluate ("0xFF"), Value (255));
    EXPECT_EQ (evaluate ("0xff + 0X01"), Value (256));
    EXPECT_EQ (evaluate ("0x0000000000000000001"), Value (1));   // leading zeros don't count
    EXPECT_EQ (evaluate ("0xFFFFFFFFFFFFFFFF"), Value (-1));
    EXPECT_EQ (evaluate ("0x8000000000000000"), Value (std::numeric_limits<int64_t>::min()));
}

TEST (Interpreter, AndOrXorNot) {
    EXPECT_EQ (evaluate ("12 & 10"), Value (8));
    EXPECT_EQ (evaluate ("12 | 10"), Value (14));
    EXPECT_EQ (evaluate ("12 ^ 10"), Value (6));
    EXPECT_EQ (evaluate ("~0"), Value (-1));
    EXPECT_EQ (evaluate ("~~5"), Value (5));
    EXPECT_EQ (evaluate ("-1 & 0xFFFFFFFF"), Value (int64_t { 4294967295 }));
}

TEST (Interpreter, Shifts) {
    EXPECT_EQ (evaluate ("1 << 10"), Value (1024));
    EXPECT_EQ (evaluate ("1024 >> 3"), Value (128));
    EXPECT_EQ (evaluate ("-8 >> 1"), Value (-4));
    EXPECT_EQ (evaluate ("1 << 63"), Value (std::numeric_limits<int64_t>::min()));
    EXPECT_EQ (evaluate ("3 << 63"), Value (std::numeric_limits<int64_t>::min()));
    EXPECT_EQ (evaluate ("-1 >> 63"), Value (-1));
}

TEST (Interpreter, ShiftsOfSixtyFourOrMore) {
    EXPECT_EQ (evaluate ("1 << 64"), Value (0));
    EXPECT_EQ (evaluate ("-1 << 1000"), Value (0));
    EXPECT_EQ (evaluate ("5 >> 64"), Value (0));
    EXPECT_EQ (evaluate ("-5 >> 64"), Value (-1));
    EXPECT_EQ (evaluate ("1 >> 0x7FFFFFFFFFFFFFFF"), Value (0));
}

TEST (Interpreter, NegativeShiftIsAnError) {
    EXPECT_EQ (run_error ("print (1 << -1)"), "negative shift amount");
    EXPECT_EQ (run_error ("print (1 >> -1)"), "negative shift amount");
}

TEST (Interpreter, BitwisePrecedence) {
    EXPECT_EQ (evaluate ("1 | 6 ^ 3 & 2"), Value (1 | (6 ^ (3 & 2))));
    EXPECT_EQ (evaluate ("1 << 2 + 1"), Value (8));
    EXPECT_EQ (evaluate ("64 >> 2 >> 1"), Value (8));
    EXPECT_EQ (evaluate ("1 << 2 < 5"), Value (true));
    EXPECT_EQ (evaluate ("(6 & 1) == 0 and (4 | 1) == 5"), Value (true));
    EXPECT_EQ (evaluate ("-1 & 7"), Value (7));
    EXPECT_EQ (run_error ("print (6 & 1 == 0)"), "error:1:10 '&' needs two ints, not an int and a bool");   // 6 & (1 == 0)
}

TEST (Interpreter, BitwiseOperandsMustBeInts) {
    // The type checker finds these before the program runs
    EXPECT_EQ (run_error ("print (1.0 & 1)"), "error:1:12 '&' needs two ints, not a double and an int");
    EXPECT_EQ (run_error ("print (1 | nil)"), "error:1:10 '|' needs two ints, not an int and nil");
    EXPECT_EQ (run_error ("print (\"a\" << 1)"), "error:1:12 '<<' needs two ints, not a string and an int");
    EXPECT_EQ (run_error ("print (~1.5)"), "error:1:8 '~' needs an int, not a double");
    // Code it doesn't check, such as code with tables, finds them while running
    EXPECT_EQ (run_error_unchecked ("print (1.0 & 1)"), "attempt to perform bitwise operation on a double value");
    EXPECT_EQ (run_error_unchecked ("print (1 | nil)"), "attempt to perform bitwise operation on a nil value");
    EXPECT_EQ (run_error_unchecked ("print (\"a\" << 1)"), "attempt to perform bitwise operation on a string value");
    EXPECT_EQ (run_error_unchecked ("print (~1.5)"), "attempt to perform bitwise operation on a double value");
}

TEST (Interpreter, BitwiseAssignment) {
    EXPECT_EQ (run_unchecked ("var x = 12 x &= 10 print (x) x |= 1 print (x) x ^= 3 print (x) x <<= 4 print (x) x >>= 5 print (x)"),
               "8\n9\n10\n160\n5\n");
    EXPECT_EQ (run_unchecked ("var t = { flags = 1 } t.flags |= 1 << 3 print (t.flags)"), "9\n");
}

// ---------------------------------------------------------------------------
// break and continue

TEST (Interpreter, Break) {
    EXPECT_EQ (run ("var i = 0 while true do if i == 3 then break end print (i) i++ end print (\"done\", i)"), "0\n1\n2\ndone\t3\n");
}

TEST (Interpreter, Continue) {
    EXPECT_EQ (run ("var i = 0 while i < 6 do i++ if i % 2 == 0 then continue end print (i) end"), "1\n3\n5\n");
}

TEST (Interpreter, ContinueTestsTheConditionAgain) {
    EXPECT_EQ (run ("var i = 0 while i < 3 do i++ continue print (\"never\") end print (i)"), "3\n");
}

TEST (Interpreter, BreakLeavesOnlyTheInnermostLoop) {
    EXPECT_EQ (run (R"(
        var i = 0
        while i < 3 do
            var j = 0
            while true do
                if j == i then break end
                j++
            end
            print (i, j)
            i++
        end
    )"),
               "0\t0\n1\t1\n2\t2\n");
}

TEST (Interpreter, ContinueInANestedLoop) {
    EXPECT_EQ (run (R"(
        var total = 0
        var i = 0
        while i < 3 do
            i++
            var j = 0
            while j < 3 do
                j++
                if j == 2 then continue end
                total += i * j
            end
        end
        print (total)
    )"),
               "24\n");
}

TEST (Interpreter, BreakAndContinueInsideAFunction) {
    EXPECT_EQ (run_unchecked (R"(
        function index_of (t, x)
            var i = 0
            var at = -1
            while i < len (t) do
                if t[i] == x then at = i break end
                i++
            end
            return at
        end
        print (index_of ({ 5, 6, 7 }, 6), index_of ({ 5 }, 9))
    )"),
               "1\t-1\n");
}

TEST (Interpreter, LoopInACalledFunctionDoesntAffectTheCaller) {
    EXPECT_EQ (run (R"(
        function first(): int var i = 0 while true do i++ if i > 2 then break end end return i end
        var n = 0
        while n < 3 do n++ print (first()) end
    )"),
               "3\n3\n3\n");
}

TEST (Interpreter, BreakAtTheTopLevel) {
    EXPECT_EQ (run ("var n = 0 while true do n++ if n == 4 then break end end print (n)"), "4\n");
}

TEST (Interpreter, ReturnStillLeavesAFunctionFromALoop) {
    EXPECT_EQ (run ("function f(): int while true do while true do return 7 end end end print (f())"), "7\n");
}

TEST (Interpreter, ClosureMadeBeforeBreakKeepsTheLoopVariable) {
    EXPECT_EQ (run (R"(
        function f(): int
            var got = function(): int return -1 end
            var i = 0
            while true do
                var k = i * 10
                if i == 2 then got = function(): int return k end break end
                i++
            end
            return got()
        end
        print (f())
    )"),
               "20\n");
}


// ---------------------------------------------------------------------------
// Classes

TEST (Interpreter, AnObjectsMethodsWorkOnItsFields) {
    EXPECT_EQ (run (R"(
        class Counter
            count: int = 0
            step: int = 1
            function bump()
                self.count = self.count + self.step
            end
            function value(): int
                return self.count
            end
        end
        var c = Counter()
        c.bump()
        c.bump()
        var d = Counter()
        d.step = 10
        d.bump()
        print (c.value(), d.value(), c.count)
    )"),
               "2\t10\t2\n");
}

TEST (Interpreter, InitRunsAfterTheStartingValues) {
    EXPECT_EQ (run (R"(
        var made = 0
        function next(): int
            made += 1
            return made
        end
        class Voice
            id: int = next()
            freq: double = 440
            gain: double = 1
            function init (freq: double)
                print ("init sees", self.freq, self.id)
                self.freq = freq
            end
        end
        var a = Voice (220)
        var b = Voice (110.5)
        print (a.freq, a.gain, a.id, b.freq, b.id)
    )"),
               "init sees\t440.0\t1\ninit sees\t440.0\t2\n220.0\t1.0\t1\t110.5\t2\n");
}

TEST (Interpreter, EachObjectGetsItsOwnStartingValues) {
    EXPECT_EQ (run (R"(
        class Bag
            items: [int] = {}
        end
        var a = Bag()
        var b = Bag()
        a.items[0] = 1
        print (len (a.items), len (b.items))
    )"),
               "1\t0\n");
}

TEST (Interpreter, ObjectsHoldObjects) {
    EXPECT_EQ (run (R"(
        class Node
            value: int = 0
            children: [Node] = {}
            parent: Node? = nil
            function init (value: int)
                self.value = value
            end
            function add (child: Node): Node
                child.parent = self
                self.children[len (self.children)] = child
                return child
            end
            function sum(): int
                var total = self.value
                var i = 0
                while i < len (self.children) do
                    total += self.children[i].sum()
                    i += 1
                end
                return total
            end
        end
        var root = Node (1)
        var kid = root.add (Node (2))
        kid.add (Node (3))
        var up = kid.parent
        print (root.sum(), up == root, root == kid, kid.children[0].parent == kid)
    )"),
               "6\ttrue\tfalse\ttrue\n");
}

TEST (Interpreter, AFunctionMadeInAMethodKeepsSelf) {
    EXPECT_EQ (run (R"(
        class Clicker
            clicks: int = 0
            function handler(): () -> ()
                return function() self.clicks += 1 end
            end
        end
        var c = Clicker()
        var click = c.handler()
        click()
        click()
        print (c.clicks)
    )"),
               "2\n");
}

TEST (Interpreter, AFieldCanHoldAFunction) {
    EXPECT_EQ (run (R"(
        class Op
            apply: (int) -> int = function (x: int): int return x * 2 end
        end
        var op = Op()
        print (op.apply (21))
        op.apply = function (x: int): int return x + 1 end
        print (op.apply (21))
    )"),
               "42\n22\n");
}

TEST (Interpreter, AClassIsUsedInLaterPrograms) {
    State state;
    std::ostringstream out;
    state.set_output (out);
    impl (state).run ("class Counter count: int = 0 function bump() self.count += 1 end end var c = Counter()");
    impl (state).run ("c.bump() var d = Counter() d.bump() d.bump() print (c.count, d.count)");
    EXPECT_EQ (out.str(), "1\t2\n");
}

namespace {
    const std::string shapes = R"(
        var log = ""
        function note (s: string): double log ..= s return 0 end
        class Shape
            x: double = note ("x")
            name: string = "shape"
            function init (x: double)
                self.x = x
                log ..= "S"
            end
            function area(): double return 0 end
            function describe(): string return self.name .. " " .. self.area() end
        end
        class Circle : Shape
            radius: double = note ("r") + 1
            function init (x: double, r: double)
                super.init (x)
                self.radius = r
                self.name = "circle"
                log ..= "C"
            end
            override function area(): double return 3 * self.radius * self.radius end
        end
        class Ring : Circle
            inner: double = note ("i") + 0.5
            override function area(): double return super.area() - 3 * self.inner * self.inner end
        end
    )";
}

// A subclass's object gets each field's starting value, its base's first,
// then runs its init, which runs its base's first
TEST (Interpreter, ASubclassesObjectIsSetUpBaseFirst) {
    EXPECT_EQ (run (shapes + R"(
        var r = Ring (3, 2)
        print (log, r.x, r.radius, r.inner, r.name)
    )"),
               "xriSC\t3.0\t2.0\t0.5\tcircle\n");
}

// A method's call runs the version the object's own class has, whatever
// type the object is seen as; super's runs the base's
TEST (Interpreter, MethodsAreCalledOnTheObjectsOwnClass) {
    EXPECT_EQ (run (shapes + R"(
        var all: [Shape] = { Shape (1), Circle (2, 1), Ring (3, 2) }
        var i = 0
        while i < len (all) do
            print (all[i].describe(), all[i].x)
            i += 1
        end
        var s: Shape = all[2]
        print (s.area(), s == all[2], s == all[1])
    )"),
               "shape 0.0\t1.0\ncircle 3.0\t2.0\ncircle 11.25\t3.0\n11.25\ttrue\tfalse\n");
}

// A subclass without init is made with its base's arguments
TEST (Interpreter, ASubclassCanUseItsBasesInit) {
    EXPECT_EQ (run (shapes + "class Dot : Shape r: double = 0.1 end var d = Dot (4) print (d.x, d.r, d.describe(), log)"), "4.0\t0.1\tshape 0.0\txS\n");
}

// A class a later program declares can override a method, and code an
// earlier program wrote runs the override
// `as` gives the object when its class is the one named or extends it, and
// nil otherwise, or for nil
TEST (Interpreter, AsConvertsToASubclass) {
    EXPECT_EQ (run (shapes + R"(
        function radius (s: Shape?): double
            var c = s as Circle
            if c != nil then return c.radius end
            return -1
        end
        var all: [Shape] = { Shape (1), Circle (2, 1), Ring (3, 2) }
        var i = 0
        while i < len (all) do
            print (radius (all[i]), all[i] as Ring != nil, all[i] as Circle == all[i])
            i += 1
        end
        print (radius (nil))
        var c: Circle = Ring (1, 4)
        var r = c as Ring
        if r != nil then print (r.inner) end
    )"),
               "-1.0\tfalse\tfalse\n1.0\tfalse\ttrue\n2.0\ttrue\ttrue\n-1.0\n0.5\n");
}

// A class a later program declares can be converted to, and an earlier
// program's code converts to its own classes when given the later one's
TEST (Interpreter, AsWorksAcrossPrograms) {
    State state;
    std::ostringstream out;
    state.set_output (out);
    impl (state).run ("class Shape end class Circle : Shape end function round (s: Shape): bool return s as Circle != nil end");
    impl (state).run ("class Ring : Circle end class Square : Shape end var s: Shape = Ring() print (round (s), round (Square()), s as Ring != nil, s as Square != nil)");
    EXPECT_EQ (out.str(), "true\tfalse\ttrue\tfalse\n");
}

// A field without a starting value is set by init, and a subclass's
// after its base's
TEST (Interpreter, InitSetsFieldsWithoutStartingValues) {
    EXPECT_EQ (run (R"(
        class Node
            name: string
            parent: Node?
            children: [Node] = {}
            function init (name: string, parent: Node?)
                self.name = name
                self.parent = parent
                if parent != nil then parent.children[len (parent.children)] = self end
            end
        end
        class Leaf : Node
            weight: double
            function init (name: string, parent: Node, weight: int)
                super.init (name, parent)
                self.weight = weight
            end
        end
        var root = Node ("root", nil)
        var leaf = Leaf ("leaf", root, 2)
        print (root.name, len (root.children), leaf.parent == root, leaf.weight, root.children[0].name)
    )"),
               "root\t1\ttrue\t2.0\tleaf\n");
}

// A call through an interface runs the method of the object's own class,
// whichever class that is, and an override in a subclass
TEST (Interpreter, InterfacesCallTheObjectsMethods) {
    EXPECT_EQ (run (R"(
        interface Clock
            function now(): double
            function at (beats: int): double
        end
        class Steady
            function now(): double return 1 end
            function at (beats: int): double return beats * 0.5 end
        end
        class Faster : Steady
            override function at (beats: int): double return beats * 0.25 end
        end
        class Fake : Clock
            t: double
            function init (t: double) self.t = t end
            function at (beats: int): double return self.t + beats end
            function now(): double return self.t end
        end
        class Metronome
            clock: Clock
            last: double = 0
            function init (clock: Clock) self.clock = clock end
            function due (interval: double): bool return self.clock.now() - self.last >= interval end
        end
        var clocks: [Clock] = { Steady(), Faster(), Fake (0.5), Steady(), Steady() }
        var total = 0.0
        var i = 0
        while i < len (clocks) do
            total += clocks[i].at (4)
            print (clocks[i].now(), clocks[i] as Fake != nil, clocks[i] == clocks[0])
            i += 1
        end
        var maybe: Clock? = nil
        maybe = Fake (2)
        print (total, Metronome (Fake (2)).due (1), Metronome (Fake (0.5)).due (1), maybe as Fake != nil)
    )"),
               "1.0\tfalse\ttrue\n1.0\tfalse\tfalse\n0.5\ttrue\tfalse\n1.0\tfalse\tfalse\n1.0\tfalse\tfalse\n11.5\ttrue\tfalse\ttrue\n");
}

// An earlier program's code calls through an interface on a class a later
// program declares
TEST (Interpreter, InterfacesWorkAcrossPrograms) {
    State state;
    std::ostringstream out;
    state.set_output (out);
    impl (state).run ("interface Voice function play (note: int): string end function all (vs: [Voice]): string var s = \"\" var i = 0 while i < len (vs) do s ..= vs[i].play (i) i += 1 end return s end");
    impl (state).run ("class Beep function play (note: int): string return \"b\" .. note end end class Hum function play (note: int): string return \"h\" .. note end end print (all ({ Beep(), Hum(), Beep() }))");
    EXPECT_EQ (out.str(), "b0h1b2\n");
}

TEST (Interpreter, ALaterProgramsSubclassOverrides) {
    State state;
    std::ostringstream out;
    state.set_output (out);
    impl (state).run ("class Shape function area(): double return 1 end end function total (s: Shape): double return s.area() * 2 end");
    impl (state).run ("class Square : Shape side: double = 3 override function area(): double return self.side * self.side end end print (total (Shape()), total (Square()))");
    EXPECT_EQ (out.str(), "2.0\t18.0\n");
}
