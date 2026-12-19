// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <cmath>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "ffi.hpp"
#include "stateimpl.hpp"

using namespace lui;

// C functions for the tests' scripts to call, with what libm doesn't have:
// bools, and ints and doubles mixed. They're defined here, so dlsym finds
// them in the test program.
extern "C" {
bool lui_test_and (bool a, bool b) { return a && b; }
bool lui_test_is_even (int64_t x) { return x % 2 == 0; }
double lui_test_mixed (double a, int64_t b, double c, int64_t d) { return a * static_cast<double> (b) + c * static_cast<double> (d); }
int64_t lui_test_eight_ints (int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f, int64_t g, int64_t h) {
    return a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f + 1000000 * g + 10000000 * h;
}
double lui_test_all (int64_t a, double b, int64_t c, double d, int64_t e, double f, int64_t g, double h,
                     int64_t i, double j, int64_t k, double l, int64_t m, double n, int64_t o, double p) {
    return static_cast<double> (a + c + e + g + i + k + m + o) + (b + d + f + h + j + l + n + p) / 100;
}
int64_t lui_test_calls = 0;
void lui_test_count() { ++lui_test_calls; }
}

namespace {
std::string run (std::string_view code) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    try {
        impl (state).run (code);
    } catch (const std::runtime_error& e) {
        out << e.what() << "\n";
    }
    return out.str();
}

constexpr std::string_view libm = R"(
    extern
        function floor (x: double): double
        function pow (x: double, y: double): double
        function ldexp (x: double, e: int): double
        function llabs (x: int): int
    end
)";

std::string with_libm (std::string_view code) {
    return run (std::string (libm) + std::string (code));
}
} // namespace

// ---------------------------------------------------------------------------
// Calling

TEST (Extern, CallsTheMathLibrary) {
    if constexpr (! ffi::supported)
        GTEST_SKIP() << "calling C functions isn't supported on this platform";
    EXPECT_EQ (with_libm ("print (floor (2.75), pow (2.0, 10.0), llabs (-42))"), "2.0\t1024.0\t42\n");
}

TEST (Extern, AnIntIsGivenAsADoubleWhereOneIsExpected) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (with_libm ("print (pow (2, 10), floor (7))"), "1024.0\t7.0\n");
}

TEST (Extern, IntsAndDoublesCanBeMixed) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (with_libm ("print (ldexp (1.5, 4))"), "24.0\n");
    EXPECT_EQ (run ("extern function lui_test_mixed (a: double, b: int, c: double, d: int): double end print (lui_test_mixed (1.5, 2, 0.25, 8))"), "5.0\n");
}

TEST (Extern, Bools) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    const std::string declarations = "extern function lui_test_and (a: bool, b: bool): bool function lui_test_is_even (x: int): bool end ";
    EXPECT_EQ (run (declarations + "print (lui_test_and (true, true), lui_test_and (true, false), lui_test_is_even (4), lui_test_is_even (7))"), "true\tfalse\ttrue\tfalse\n");
    EXPECT_EQ (run (declarations + "if lui_test_is_even (10) then print (\"even\") end"), "even\n");
}

TEST (Extern, EightIntsAndEightDoubles) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run ("extern function lui_test_eight_ints (a: int, b: int, c: int, d: int, e: int, f: int, g: int, h: int): int end "
                    "print (lui_test_eight_ints (1, 2, 3, 4, 5, 6, 7, 8))"),
               "87654321\n");
    EXPECT_EQ (run ("extern function lui_test_all (a: int, b: double, c: int, d: double, e: int, f: double, g: int, h: double, "
                    "i: int, j: double, k: int, l: double, m: int, n: double, o: int, p: double): double end "
                    "print (lui_test_all (1, 1.0, 2, 2.0, 3, 3.0, 4, 4.0, 5, 5.0, 6, 6.0, 7, 7.0, 8, 8.0))"),
               "36.36\n");
}

TEST (Extern, AFunctionWithNoResult) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    lui_test_calls = 0;
    EXPECT_EQ (run ("extern function lui_test_count() end lui_test_count() lui_test_count()"), "");
    EXPECT_EQ (lui_test_calls, 2);
    EXPECT_EQ (run ("extern function lui_test_count() end var x = lui_test_count()"), "error:1:60 this call doesn't give a value\n");
}

TEST (Extern, AFunctionCanCallOneDeclaredBelowIt) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run ("function f(): double return floor (1.5) end extern function floor (x: double): double end print (f())"), "1.0\n");
}

TEST (Extern, DeclarationsAreKeptBetweenRuns) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    impl (state).run ("extern function floor (x: double): double end");
    impl (state).run ("print (floor (3.5))");
    impl (state).run ("extern function floor (x: double): double end print (floor (4.5))");
    EXPECT_EQ (out.str(), "3.0\n4.0\n");
}

// ---------------------------------------------------------------------------
// Errors

TEST (Extern, AMissingFunctionIsAnErrorBeforeAnythingRuns) {
    EXPECT_EQ (run ("print (\"first\") extern function no_such_function (x: int): int end"),
               "error:1:24 there's no C function named 'no_such_function' in this program\n");
}

TEST (Extern, ParametersNeedTypesTheInterpreterCanPass) {
    EXPECT_EQ (run ("extern function floor (x): double end"), "error:1:25 expected ':' and a type after the parameter name: a C function's parameters need types, found ')'\n");
    EXPECT_EQ (run ("extern function floor (x: string): double end"), "error:1:27 a C function's parameter can only be an int, a double or a bool, not a string\n");
    EXPECT_EQ (run ("extern function floor (x: double): [double] end"), "error:1:36 a C function can only return an int, a double or a bool, not a value of type [double]\n");
    EXPECT_EQ (run ("extern function llabs (a: int, b: int, c: int, d: int, e: int, f: int, g: int, h: int, i: int) end"),
               "error:1:8 'llabs' has too many parameters for a C function: it can have up to 8 ints and bools, and 8 doubles\n");
}

TEST (Extern, ACFunctionCanOnlyBeCalled) {
    EXPECT_EQ (with_libm ("var f = floor"), "error:8:9 'floor' is a C function, so it can only be called, as in floor (x)\n");
    EXPECT_EQ (with_libm ("floor = floor"), "error:8:1 'floor' is a C function, so it can't be changed\n");
    EXPECT_EQ (with_libm ("function floor (x: double): double return x end"), "error:8:1 'floor' is a C function, so it can't be declared again\n");
}

TEST (Extern, ArgumentsAreChecked) {
    EXPECT_EQ (with_libm ("floor (\"x\")"), "error:8:8 argument 1 of 'floor' must be a double, not a string\n");
    EXPECT_EQ (with_libm ("pow (1.0)"), "error:8:5 'pow' takes 2 arguments, not 1\n");
}

TEST (Extern, ANameCanOnlyBeOneThing) {
    // Functions and C functions are declared before the rest of the file is
    // checked, so a variable is the second declaration wherever it's written
    EXPECT_EQ (run ("var floor = 1 extern function floor (x: double): double end"), "error:1:1 'floor' is a C function, so it can't be declared again\n");
    EXPECT_EQ (run ("function floor (x: double): double return x end extern function floor (x: double): double end"),
               "error:1:56 'floor' is already a variable, so it can't be declared as a C function\n");
    EXPECT_EQ (run ("extern function floor (x: double): double function floor (x: int): double end"),
               "error:1:43 'floor' is already a C function (double) -> double, so it can't be declared again as (int) -> double\n");
}

TEST (Extern, OnlyAtTheTopLevel) {
    EXPECT_EQ (run ("if true then extern function floor (x: double): double end end"), "error:1:14 'extern' only at the top level of a file\n");
}

TEST (Extern, LibrariesArentSupportedYet) {
    EXPECT_EQ (run ("extern \"m\" function floor (x: double): double end").substr (0, 46), "error:1:8 loading a library isn't supported ye");
}
