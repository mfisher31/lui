// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <cmath>
#include <cstdint>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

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

// Things for gc to free. Each is a made-up address, never read, and freeing
// one records it, so a test can see which were freed.
std::vector<int64_t> lui_test_freed;
void* lui_test_thing (int64_t n) { return reinterpret_cast<void*> (static_cast<std::intptr_t> (n * 16)); }
void lui_test_free_thing (void* thing) { lui_test_freed.push_back (static_cast<int64_t> (reinterpret_cast<std::intptr_t> (thing)) / 16); }
int64_t lui_test_close_thing (void* thing) {
    lui_test_free_thing (thing);
    return 0;
}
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
    const std::string types = "an int, a double, a bool, a string, a type declared in an extern block, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer";
    const std::string params = types + ", or an array of one of C's number types, such as [float]";
    EXPECT_EQ (run ("extern function floor (x: [int]): double end"), "error:1:27 a C function's parameter can only be " + params + ", not a value of type [int]\n");
    EXPECT_EQ (run ("extern function floor (x: int?): double end"), "error:1:27 a C function's parameter can only be " + params + ", not an int?\n");
    EXPECT_EQ (run ("extern function floor(): [float] end"), "error:1:26 a C function can only return " + types + ", not a value of type [float]\n");
    EXPECT_EQ (run ("extern function floor (x: double): [double] end"), "error:1:36 a C function can only return " + types + ", not a value of type [double]\n");
    EXPECT_EQ (run ("extern function llabs (a: int, b: int, c: int, d: int, e: int, f: int, g: int, h: int, i: int) end"),
               "error:1:8 'llabs' has too many parameters for a C function: it can have up to 8 doubles, and 8 of everything else\n");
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

// ---------------------------------------------------------------------------
// Libraries

namespace {
// An extern block for the test library, loaded by its path
std::string library_block (std::string_view functions) {
    return "extern \"" LUI_TEST_LIBRARY "\" " + std::string (functions) + " end ";
}
} // namespace

TEST (ExternLibrary, NamesBecomeFilesForEachPlatform) {
#if defined(__APPLE__)
    EXPECT_EQ (ffi::library_file ("lilv-0"), "liblilv-0.dylib");
#elif defined(_WIN32)
    EXPECT_EQ (ffi::library_file ("lilv-0"), "lilv-0.dll");
#else
    EXPECT_EQ (ffi::library_file ("lilv-0"), "liblilv-0.so");
#endif
    EXPECT_EQ (ffi::library_file ("/opt/lib/libx.so"), "/opt/lib/libx.so");
    EXPECT_TRUE (ffi::is_path ("./libx.so"));
    EXPECT_FALSE (ffi::is_path ("lilv-0"));
}

TEST (ExternLibrary, CallsAFunctionInALibrary) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block ("function lui_library_add (a: int, b: int): int function lui_library_scale (x: double, times: int): double") +
                    "print (lui_library_add (2, 3), lui_library_scale (1.5, 4))"),
               "5\t6.0\n");
}

TEST (ExternLibrary, AFunctionCanBeRenamed) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block ("function add (a: int, b: int): int = \"lui_library_add\"") + "print (add (20, 22))"), "42\n");
    EXPECT_EQ (run ("extern function round_down (x: double): double = \"floor\" end print (round_down (2.5))"), "2.0\n");
}

TEST (ExternLibrary, ALibrarysFunctionsArentInTheProgram) {
    // Without the library, its function isn't found among the program's
    EXPECT_EQ (run ("extern function lui_library_add (a: int, b: int): int end"),
               "error:1:8 there's no C function named 'lui_library_add' in this program\n");
}

TEST (ExternLibrary, AMissingLibraryIsAnError) {
    const auto message = run ("print (\"first\") extern \"lui-no-such-library\" function f() end");
    // The reason after it is the system's
    EXPECT_TRUE (message.starts_with ("error:1:17 can't load the library \"lui-no-such-library\": ")) << message;
}

TEST (ExternLibrary, AMissingFunctionInALibraryIsAnError) {
    EXPECT_EQ (run (library_block ("function lui_library_nothing()")),
               "error:1:" + std::to_string (std::string_view ("extern \"" LUI_TEST_LIBRARY "\" ").size() + 1) +
                   " there's no C function named 'lui_library_nothing' in the library \"" LUI_TEST_LIBRARY "\"\n");
}

TEST (ExternLibrary, ANameIsOneCFunction) {
    EXPECT_EQ (run ("extern function f (x: double): double = \"floor\" end extern function f (x: double): double = \"ceil\" end"),
               "error:1:60 'f' is already declared as a different C function, 'floor'\n");
    EXPECT_EQ (run ("extern function floor (x: double): double function floor (x: double): double end"), "");
}

// ---------------------------------------------------------------------------
// Opaque types and strings

namespace {
// The test library's counter: an opaque type, made from a string
std::string counter_block() {
    return library_block (R"(
        type Counter
        function counter_new (name: string): Counter = "lui_library_counter_new"
        function counter_add (counter: Counter, n: int) = "lui_library_counter_add"
        function counter_total (counter: Counter): int = "lui_library_counter_total"
        function counter_name (counter: Counter): string = "lui_library_counter_name"
        function counter_free (counter: Counter) = "lui_library_counter_free"
        function no_counter(): Counter? = "lui_library_no_counter"
        function maybe (give: bool): string? = "lui_library_maybe"
        function length (text: string?): int = "lui_library_length"
    )");
}
} // namespace

TEST (ExternOpaque, APointerIsPassedBackToC) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (counter_block() + R"(
        var c = counter_new ("beats")
        counter_add (c, 3)
        counter_add (c, 4)
        print (counter_name (c), counter_total (c))
        counter_free (c)
    )"),
               "beats\t7\n");
}

TEST (ExternOpaque, NullIsNil) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (counter_block() + "print (no_counter(), maybe (true), maybe (false), length (nil), length (\"four\"))"), "nil\tgiven\tnil\t-1\t4\n");
    EXPECT_EQ (run (counter_block() + "var c = no_counter() if c == nil then print (\"none\") end"), "none\n");
}

TEST (ExternOpaque, NullWhereTheResultIsntOptionalIsAnError) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    const auto block = library_block ("type Counter function lui_library_no_counter(): Counter function lui_library_maybe (give: bool): string");
    EXPECT_EQ (run (block + "lui_library_no_counter()"), "the C function 'lui_library_no_counter' gave NULL, but its result isn't optional: declare it as Counter? if it can\n");
    EXPECT_EQ (run (block + "lui_library_maybe (false)"), "the C function 'lui_library_maybe' gave NULL, but its result isn't optional: declare it as string? if it can\n");
}

TEST (ExternOpaque, APointerPrintsItsAddress) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_TRUE (run (counter_block() + "var c = counter_new (\"x\") print (c) counter_free (c)").starts_with ("pointer: 0x"));
}

TEST (ExternOpaque, PointersAreEqualWhenTheyreTheSameAddress) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (counter_block() + R"(
        var a = counter_new ("a")
        var b = counter_new ("b")
        var same = a
        print (a == same, a == b, a != b)
        counter_free (a)
        counter_free (b)
    )"),
               "true\tfalse\ttrue\n");
}

TEST (ExternOpaque, EachTypeIsItsOwn) {
    // free is in the C library, so it's found
    const std::string free_world = "extern type World type Plugin function free (w: World) end function f (p: Plugin) free (p) end";
    EXPECT_EQ (run (free_world), "error:1:" + std::to_string (free_world.find ("free (p)") + 7) + " argument 1 of 'free' must be a World, not a Plugin\n");
    EXPECT_EQ (run ("extern type Iter end function f (i: Iter): int return i end"), "error:1:55 'f' returns an int, not an Iter\n");
    EXPECT_EQ (run ("extern type Iter end function f (a: Iter, b: Iter): bool return a < b end"), "error:1:67 '<' compares two numbers or two strings, not an Iter and an Iter\n");
    EXPECT_EQ (run ("extern type Iter end var i: Iter = nil"), "error:1:36 'i' is an Iter, so it can't hold nil\n");
}

TEST (ExternOpaque, ANameIsOneType) {
    EXPECT_EQ (run ("type World = int extern type World end"), "error:1:25 the type 'World' is already int, so it can't be declared again as a type from C\n");
    EXPECT_EQ (run ("extern type World end extern type World end var w: World? = nil print (w)"), "nil\n");
}

TEST (ExternOpaque, AModuleExportsItsTypes) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    impl (state).find_module = [] (const std::string& name) -> std::optional<std::string> {
        if (name == "counter")
            return "extern \"" LUI_TEST_LIBRARY "\" export type Counter export function new (name: string): Counter = \"lui_library_counter_new\" "
                   "export function total (c: Counter): int = \"lui_library_counter_total\" end";
        return std::nullopt;
    };
    try {
        impl (state).run ("import counter function count (c: counter.Counter): int return counter.total (c) end print (count (counter.new (\"x\")))");
    } catch (const std::runtime_error& e) {
        out << e.what() << "\n";
    }
    EXPECT_EQ (out.str(), "0\n");
}

// ---------------------------------------------------------------------------
// Freeing with gc

namespace {
constexpr std::string_view things = R"(
    extern
        type Thing
        function lui_test_thing (n: int): Thing
        function lui_test_free_thing (thing: Thing)
        function lui_test_close_thing (thing: Thing): int
    end
)";

// Runs each piece of code in one state, collecting after each, and gives
// which things were freed, in order, and when: "|" after each piece, and
// "end" after the state is destroyed
std::string frees (std::initializer_list<std::string_view> pieces) {
    lui_test_freed.clear();
    std::string happened;
    const auto add_freed = [&] {
        for (const auto n : lui_test_freed)
            happened += std::to_string (n) + " ";
        lui_test_freed.clear();
    };
    {
        State state;
        bool first = true;
        for (const auto piece : pieces) {
            impl (state).run (first ? std::string (things) + std::string (piece) : std::string (piece));
            first = false;
            state.collect();
            add_freed();
            happened += "| ";
        }
    }
    add_freed();
    return happened + "end";
}
} // namespace

TEST (GcFree, FreesAPointerNothingRefersTo) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (frees ({ "gc (lui_test_thing (1), lui_test_free_thing)" }), "1 | end");
}

TEST (GcFree, KeepsAPointerAVariableHolds) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (frees ({ "var t: Thing? = gc (lui_test_thing (2), lui_test_free_thing)", "print (t != nil)", "t = nil" }), "| | 2 | end");
}

TEST (GcFree, KeepsAPointerTablesAndClosuresHold) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (frees ({ "var a: [Thing] = { gc (lui_test_thing (3), lui_test_free_thing) }", "a = {}" }), "| 3 | end");
    EXPECT_EQ (frees ({ "var r = { thing = gc (lui_test_thing (4), lui_test_free_thing) }", "r = { thing = lui_test_thing (5) }" }), "| 4 | end");
    EXPECT_EQ (frees ({ "var f = function(): Thing var t = gc (lui_test_thing (6), lui_test_free_thing) return t end", "var held = f() function g(): Thing return held end", "print (g() == held)" }),
               "| | | 6 end");
}

TEST (GcFree, GcWithNilTakesItBack) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    // Freed by hand, straight away, and never again
    EXPECT_EQ (frees ({ "var t = gc (lui_test_thing (7), lui_test_free_thing) lui_test_free_thing (gc (t, nil))" }), "7 | end");
}

TEST (GcFree, WhatsLeftIsFreedWhenTheStateIsDestroyed) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (frees ({ "var t = gc (lui_test_thing (8), lui_test_free_thing)" }), "| 8 end");
}

TEST (GcFree, AFreeFunctionCanGiveAResult) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    // As fclose does
    EXPECT_EQ (frees ({ "gc (lui_test_thing (9), lui_test_close_thing)" }), "9 | end");
}

TEST (GcFree, NilIsLeftAlone) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (frees ({ "var t: Thing? = nil print (gc (t, lui_test_free_thing))" }), "| end");
}

TEST (GcFree, Errors) {
    const std::string block (things);
    EXPECT_EQ (run (block + "gc (1, lui_test_free_thing)"), "error:8:5 'gc' frees pointers from C, of a type declared in an extern block, not an int\n");
    EXPECT_EQ (run (block + "gc (lui_test_thing (1))"), "error:8:4 'gc' takes 2 arguments, a pointer from C and the C function that frees it, not 1\n");
    EXPECT_EQ (run (block + "gc (lui_test_thing (1), print)"), "error:8:25 the second argument of 'gc' is the C function that frees the value, or nil to take it back\n");
    EXPECT_EQ (run (block + "extern type Other function lui_test_count() end function f (o: Other) end gc (lui_test_thing (1), lui_test_count)"),
               "error:8:99 'lui_test_count' can't free a Thing: it has to take one, and only that\n");
    EXPECT_EQ (run (block + "var f = gc"), "error:8:9 'gc' can only be called, as in gc (value, free)\n");
}

// ---------------------------------------------------------------------------
// C's own types

namespace {
std::string c_types_block() {
    return library_block (R"(
        function lui_library_negate32 (x: int32): int32
        function lui_library_uint32_max(): uint32
        function lui_library_widen32 (x: int32): int
        function lui_library_widen_u32 (x: uint32): int
        function lui_library_halve (x: float): float
        function lui_library_floats (a: float, b: double, c: float): double
        function lui_library_negate8 (x: int8): int8
        function lui_library_uint16_max(): uint16
        function lui_library_widen8 (x: int8): int
        function lui_library_widen_u16 (x: uint16): int
        function lui_library_sum_floats (values: [float], count: int): double
        function lui_library_ramp (out: [float], count: int)
        function lui_library_sum_int16 (values: [int16], count: int): int
        function lui_library_sum_doubles (values: [double, 3], count: int): double
        function lui_library_fill_bytes (out: [uint8], count: int, value: uint8)
    )");
}
} // namespace

TEST (ExternCTypes, Int32AndUint32) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    // A result is sign-extended, or zero-extended, to an int
    EXPECT_EQ (run (c_types_block() + "print (lui_library_negate32 (5), lui_library_negate32 (-7), lui_library_uint32_max())"), "-5\t7\t4294967295\n");
    // An int is cut to its low 32 bits, as a cast in C does
    EXPECT_EQ (run (c_types_block() + "print (lui_library_widen32 (4294967296 + 5), lui_library_widen32 (2147483648), lui_library_widen_u32 (-1))"), "5\t-2147483648\t4294967295\n");
}

TEST (ExternCTypes, Floats) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    // Floats and doubles mixed, each in its own register, and an int given as a float
    EXPECT_EQ (run (c_types_block() + "print (lui_library_halve (3.0), lui_library_halve (5), lui_library_floats (1.5, 2.0, 3.25))"), "1.5\t2.5\t173.25\n");
    // A double is rounded to the nearest float: 0.1 isn't one exactly
    EXPECT_EQ (run (c_types_block() + "print (lui_library_halve (0.2) == 0.1)"), "false\n");
}

TEST (ExternCTypes, SmallInts) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (c_types_block() + "print (lui_library_negate8 (5), lui_library_negate8 (-128), lui_library_uint16_max())"), "-5\t-128\t65535\n");
    // Cut to 8 or 16 bits, as a cast in C does
    EXPECT_EQ (run (c_types_block() + "print (lui_library_widen8 (255), lui_library_widen8 (256 + 7), lui_library_widen_u16 (-1))"), "-1\t7\t65535\n");
}

TEST (ExternCTypes, Arrays) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    // C reads the elements, and writes them where Lui reads them
    EXPECT_EQ (run (c_types_block() + R"(
        var samples: [float] = { 0.5, 1, 2.25 }
        print (lui_library_sum_floats (samples, len (samples)))
        lui_library_ramp (samples, 3)
        print (samples[0], samples[1], samples[2])
        var shorts: [int16] = { 1000, -2000, 30000 }
        print (lui_library_sum_int16 (shorts, len (shorts)))
        var bytes: [uint8] = { 0, 0, 0, 0 }
        lui_library_fill_bytes (bytes, 3, 255)
        print (bytes[0], bytes[2], bytes[3])
    )"),
               "3.75\n0.0\t0.5\t1.0\n29000\n255\t255\t0\n");
}

TEST (CArrays, ElementsAreCutToCsType) {
    // A float keeps a float's precision, and an int its type's bits
    EXPECT_EQ (run ("var f: [float] = { 0.1 } print (f[0] == 0.1, f[0])"), "false\t0.10000000149011612\n");
    EXPECT_EQ (run ("var b: [uint8] = { 300, -1 } var c: [int8] = { 255 } print (b[0], b[1], c[0])"), "44\t255\t-1\n");
    EXPECT_EQ (run ("var s: [int16] = { 32767 } s[0] += 1 var u: [uint32] = { -1 } print (s[0], u[0])"), "-32768\t4294967295\n");
    // Arrays grow, and an int is stored in a float as its double
    EXPECT_EQ (run ("var f: [float] = {} f[0] = 3 f[1] = 1.5 print (len (f), f[0], f[1])"), "2\t3.0\t1.5\n");
}

TEST (CArrays, AreTheirOwnTypes) {
    EXPECT_EQ (run ("var d: [double] = { 1.0 } var f: [float] = d"), "error:1:44 'f' is a value of type [float], so it can't hold a value of type [double]\n");
    EXPECT_EQ (run ("var f: [float] = { \"x\" }"), "error:1:20 an array's elements are doubles, not strings\n");
}

TEST (FixedArrays, AreStoredInPlace) {
    EXPECT_EQ (run (R"(
        var counts: [int, 3]
        function bump (into: [int, 3], at: int)
            into[at] += 1
        end
        bump (counts, 1)
        bump (counts, 1)
        bump (counts, 2)
        print (counts[0], counts[1], counts[2], len (counts))

        function sum(): double
            var values: [double, 4]
            var i = 0
            while i < len (values) do
                values[i] = i * 0.5
                i += 1
            end
            return values[0] + values[1] + values[2] + values[3]
        end
        print (sum(), sum())

        var i = 0
        while i < 3 do
            var fresh: [int16, 2]
            print (fresh[0])
            fresh[0] = 40000
            i += 1
        end

        var small: [float, 2]
        small[1] = 0.1
        var bytes: [uint8, 2]
        bytes[0] = 300
        print (small[1], bytes[0], bytes[1])

        function read_global(): int return counts[1] end
        print (read_global())
)"),
               "0\t2\t1\t3\n3.0\t3.0\n0\n0\n0\n0.10000000149011612\t44\t0\n2\n");
}

TEST (FixedArrays, GoToCWhereTheyAre) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (c_types_block() + R"(
        var samples: [float, 3]
        lui_library_ramp (samples, len (samples))
        print (lui_library_sum_floats (samples, 3), samples[2])
        var bytes: [uint8, 4]
        lui_library_fill_bytes (bytes, 2, 7)
        print (bytes[0], bytes[1], bytes[2])
        var doubles: [double, 3]
        doubles[0] = 0.25
        doubles[2] = 2
        print (lui_library_sum_doubles (doubles, 3))
    )"),
               "1.5\t1.0\n7\t7\t0\n2.25\n");
}

TEST (FixedArrays, IndexesAreChecked) {
    EXPECT_EQ (run ("var a: [int, 2] print (a[2])"), "index 2 is out of range for an array of length 2\n");
    EXPECT_EQ (run ("var a: [int, 2] a[-1] = 1"), "index -1 is out of range for an array of length 2\n");
}

TEST (FixedArrays, TakeTheirCallsBytes) {
    // Each call's arrays are given back when it returns, and too many at once is an error
    const std::string deep = "function deep (n: int) var a: [uint8, 300000] a[0] = n if n > 0 then deep (n - 1) end end ";
    EXPECT_EQ (run (deep + "deep (2) deep (2) print (\"done\")"), "done\n");
    EXPECT_EQ (run (deep + "deep (10)"), "stack overflow: the fixed-size arrays of the calls in progress need more than 1 MB\n");
}

TEST (FixedArrays, StayInTheirVariable) {
    const std::string stored = "is a fixed-size array, stored in its variable, so it can only ";
    EXPECT_EQ (run ("var a: [float, 4] var b = a"), "error:1:27 this [float, 4] " + stored + "be indexed, given to len, or passed to a function\n");
    EXPECT_EQ (run ("var a: [int, 2] print (a)"), "error:1:24 this [int, 2] " + stored + "be indexed, given to len, or passed to a function\n");
    EXPECT_EQ (run ("function f(): [int, 2] end"), "error:1:15 [int, 2] " + stored + "be a variable's or a parameter's type, not part of another type\n");
    EXPECT_EQ (run ("var m: [[int, 2]] = {}"), "error:1:9 [int, 2] " + stored + "be a variable's or a parameter's type, not part of another type\n");
    EXPECT_EQ (run ("var a: [int, 2] a = a"), "error:1:17 'a' is a fixed-size array, so it can't be assigned as a whole: set its elements one by one\n");
    EXPECT_EQ (run ("function f() var a: [int, 2] var g = function(): int return a[0] end end"),
               "error:1:61 'a' is a fixed-size array, which is gone when its function returns, so a function inside it can't use it: pass it as an argument\n");
    EXPECT_EQ (run ("function g (x: [int, 3]) end var a: [int, 2] g (a)"), "error:1:49 argument 1 of 'g' must be a value of type [int, 3], not a value of type [int, 2]\n");
}

TEST (FixedArrays, AreDeclaredWithoutAValue) {
    EXPECT_EQ (run ("var a: [float, 4] = {}"), "error:1:21 'a' is a fixed-size array, which starts with every element zero, so it isn't given a value: set its elements one by one\n");
    EXPECT_EQ (run ("var x: int"), "error:1:1 'x' needs a value: only a fixed-size array, such as [float, 256], or a struct is declared without one\n");
    EXPECT_EQ (run ("var a: [string, 2]"), "error:1:9 a fixed-size array's elements are numbers, pointers or structs: ints, doubles, one of C's number types such as float, a type declared in an extern block, a pointer to a struct, or a struct, not strings\n");
    EXPECT_EQ (run ("var a: [int, 0]"), "error:1:14 expected a fixed-size array's length, a whole number above 0, as in [float, 256]\n");
    EXPECT_EQ (run ("var a: [int, 1.5]"), "error:1:14 expected a fixed-size array's length, a whole number above 0, as in [float, 256]\n");
}

TEST (Structs, AreLaidOutAsCLaysThemOut) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block (R"(
        struct Point
            x: int32
            y: double
            flag: uint8
            name: string?
        end
        struct Box
            corner: Point
            size: [float, 3]
            visible: bool
        end
        function lui_library_point_size(): int
        function lui_library_box_size(): int
        function lui_library_point_sum (p: Point*): double
        function lui_library_point_move (p: Point*, dx: int32)
        function lui_library_the_point(): Point*
        function lui_library_box_sum (b: Box*): double
)") + R"(
        print (lui_library_point_size(), lui_library_box_size())
        var p: Point
        p.x = 2
        p.y = 0.25
        p.flag = 1
        print (p.name, lui_library_point_sum (p))
        lui_library_point_move (p, 10)
        print (p.x, p.y, p.name)
        var c = lui_library_the_point()
        print (c.x, c.name)
        c.x += 1
        print (lui_library_point_sum (c))
        c.x -= 1
        var b: Box
        b.corner.x = 1
        b.size[2] = 0.5
        b.visible = true
        print (lui_library_box_sum (b), b.visible, b.corner.x)
        function bump (q: Point) q.x += 100 end
        bump (p)
        p.name = "named"
        p.flag = 300
        print (p.x, p.name, p.flag)
)"),
               "32\t48\nnil\t3.25\n12\t0.75\tmoved\n7\torigin\n16.5\n101.5\ttrue\t1\n112\tnamed\t44\n");
}

TEST (Structs, ArraysHoldStructsAndPointers) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block (R"(
        struct Point
            x: int32
            y: double
            flag: uint8
            name: string?
        end
        function lui_library_points_sum (points: Point*, count: int): double
        function lui_library_points_number (points: Point*, count: int)
        function lui_library_list_sum (list: [Point*?]): int
        function lui_library_list_fill (list: [Point*?, 2])
        function lui_library_the_point(): Point*
)") + R"(
        var points: [Point, 3]
        points[1].y = 0.5
        points[2].name = "ab"
        lui_library_points_number (points, len (points))
        print (points[0].x, points[1].x, points[2].x, points[2].name)
        print (lui_library_points_sum (points, 3))
        var list: [Point*?] = { lui_library_the_point(), lui_library_the_point(), nil }
        print (lui_library_list_sum (list), len (list), list[2])
        list[1] = nil
        print (lui_library_list_sum (list))
        var fixed: [Point*?, 2]
        print (fixed[0], fixed[1])
        lui_library_list_fill (fixed)
        var first = fixed[0]
        if first != nil then print (first.x, first.name, fixed[1]) end
)"),
               "0\t10\t20\tab\n32.5\n14\t3\tnil\n7\nnil\tnil\n7\torigin\tnil\n");
    EXPECT_EQ (run (library_block ("struct Point x: int32 end") + "var held: [Point*, 2] print (held[1])"),
               "an element of [Point*, 2] holds NULL, but it isn't optional: declare it as Point*? if it can\n");
}

TEST (CFunctions, AreCalledThroughTheirAddresses) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block (R"(
        struct Point
            x: int32
            y: double
            flag: uint8
            name: string?
        end
        struct Ops
            name: string
            add: (int, int) -> int
            half: (float) -> float
            scale: (double, int32) -> double
            touch: (Point*) -> ()
            label: (bool) -> string?
            missing: (() -> ())?
        end
        function lui_library_the_ops(): Ops*
        function lui_library_adder(): (int, int) -> int
        function lui_library_apply (ops: Ops*): int
)") + R"(
        var ops = lui_library_the_ops()
        print (ops.name, ops.add (2, 3), ops.half (3), ops.scale (1.5, 4))
        var p: Point
        ops.touch (p)
        ops.touch (p)
        print (p.x, ops.label (true), ops.label (false), ops.missing)
        var add = lui_library_adder()
        print (add (40, 2))
        var local: Ops
        local.add = add
        print (lui_library_apply (local))
        local.add = ops.add
        print (local.add (1, 1))
        var missing = ops.missing
        if missing != nil then missing() else print ("none") end
)"),
               "ops\t5\t1.5\t6.0\n2\tOPS\tnil\tnil\n42\n42\n2\nnone\n");
}

TEST (CFunctions, AreOnlyCsOwn) {
    const std::string s = "extern struct S f: (int) -> int end end var s: S ";
    EXPECT_EQ (run (s + "s.f = function (x: int): int return x end"), "error:1:56 this element is a C function (int) -> int, so it can't hold a function (int) -> int\n");
    EXPECT_EQ (run (s + "var g: (int) -> int = s.f"), "error:1:73 'g' is a function (int) -> int, so it can't hold a C function (int) -> int\n");
    EXPECT_EQ (run (s + "print (s.f (1))"), "the field 'f' of S holds NULL, but it isn't optional: declare it as ((int) -> int)? if it can\n");
    EXPECT_EQ (run (s + "print (s.f (1.5))"), "error:1:62 argument 1 of this function must be an int, not a double\n");
    EXPECT_EQ (run ("extern struct S f: ((int) -> int)? end end var s: S s.f (1)"), "error:1:57 a value of type ((int) -> int)? can't be called\n");
    EXPECT_EQ (run ("extern struct S f: (int, [string]) -> int end end"), "error:1:26 a C function's parameter can only be an int, a double, a bool, a string, a type declared in an extern block, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer, or an array of one of C's number types, such as [float], not a value of type [string]\n");
}

namespace {
constexpr std::string_view callbacks = R"(
        struct Point
            x: int32
            y: double
            flag: uint8
            name: string?
        end
        function lui_library_call_twice (f: (int) -> int, x: int): int
        function lui_library_halve_with (f: (float) -> float, x: float): double
        function lui_library_test_point (f: (Point*) -> bool): bool
        function lui_library_name_length (f: (int) -> string?): int
        function lui_library_given (f: (() -> ())?): bool
        function lui_library_keep (f: (int32, double, string?) -> ())
        function lui_library_fire (n: int32): int
        function lui_library_length_after (text: string, f: () -> ()): int
)";
} // namespace

TEST (Callbacks, RunLuiFunctionsForC) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block (callbacks) + R"(
        var calls = 0
        print (lui_library_call_twice (function (x: int): int calls += 1 return x * 10 end, 3), calls)
        print (lui_library_halve_with (function (x: double): double return x / 2 end, 5))
        print (lui_library_test_point (function (p: Point*): bool return p.x == 7 end))
        print (lui_library_name_length (function (n: int): string? return if n == 3 then "three" else nil end))
        print (lui_library_name_length (function (n: int): string? return nil end))
        print (lui_library_given (nil), lui_library_given (function() end))
        var log = ""
        lui_library_keep (function (n: int, half: double, name: string?)
            log = log .. n .. ":" .. half .. ":" .. (if name != nil then name else "none") .. " "
        end)
        lui_library_fire (1)
        lui_library_fire (2)
        print (log)
        print (lui_library_call_twice (function (x: int): int return lui_library_call_twice (function (y: int): int return y + 1 end, x) end, 0))
        function churn()
            var i = 0
            while i < 100 do
                var t = { "x" .. i }
                i += 1
            end
        end
        var n = 12
        print (lui_library_length_after ("made " .. n .. " times", churn))
)"),
               "300\t2\n2.5\ntrue\n5\n-1\nfalse\ttrue\n1:0.5:none 2:1.0:even \n4\n13\n");
}

TEST (Callbacks, AnErrorIsThrownWhenCReturns) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block (callbacks) + "lui_library_keep (function (n: int, half: double, name: string?) var t = { 1 } t[n] = 1 end) lui_library_fire (5) print (\"not reached\")"),
               "index 5 is out of range for an array of length 1\n");
    EXPECT_EQ (run (library_block ("function keep_strict (f: (int32, double, string) -> ()) = \"lui_library_keep\" function lui_library_fire (n: int32): int") + "keep_strict (function (n: int, half: double, name: string) end) lui_library_fire (1)"),
               "C gave NULL as argument 3 of a function it calls, but it isn't optional: declare it as string? if it can\n");
}

TEST (Callbacks, DontKeepTheirFunctions) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    // C refers to a function weakly: once nothing in Lui does, a collection
    // frees it, and C calling it does nothing
    std::ostringstream out;
    State state;
    state.set_output (out);
    impl (state).run (library_block (callbacks) + R"(
        function keep_adder (k: int)
            lui_library_keep (function (n: int, half: double, name: string?) print (k + n) end)
        end
        function adder (k: int): (int, double, string?) -> ()
            return function (n: int, half: double, name: string?) print (k + n) end
        end
        keep_adder (10)
        lui_library_fire (1)
    )");
    state.collect();
    impl (state).run ("lui_library_fire (2) var held = adder (100) lui_library_keep (held)");
    state.collect();
    impl (state).run ("lui_library_fire (3)");
    EXPECT_EQ (out.str(), "11\n103\n");
}

TEST (Callbacks, AreCsTypes) {
    EXPECT_EQ (run ("extern function floor (f: ([int]) -> ()): double end"), "error:1:28 a C function's parameter can only be an int, a double, a bool, a string, a type declared in an extern block, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer, or an array of one of C's number types, such as [float], not a value of type [int]\n");
    EXPECT_EQ (run ("extern function floor (f: ([float]) -> ()): double end"), "error:1:27 a function C calls can only take an int, a double, a bool, a string, a type declared in an extern block, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer, not a value of type [float]\n");
    EXPECT_EQ (run ("extern struct S f: ((int) -> ()) -> () end end"), "error:1:21 a C function's address can't take a function yet\n");
    EXPECT_EQ (run (library_block (callbacks) + "lui_library_call_twice (function (x: int): double return 1.5 end, 1)"), "error:16:30 argument 1 of 'lui_library_call_twice' must be a function (int) -> int, not a function (int) -> double\n");
}

// A plugin shaped like an LV2 one: made, connected, run and freed through
// the function pointers in its descriptor, with a list of features
TEST (CFunctions, RunAPluginThroughItsDescriptor) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (library_block (R"(
            type Handle
            struct Feature
                uri: string
                data: pointer?
            end
            struct Descriptor
                uri: string
                instantiate: (Descriptor*, double, string, [Feature*?]) -> Handle?
                connect_port: (Handle, uint32, [float]) -> ()
                activate: (Handle) -> ()
                run: (Handle, uint32) -> ()
                deactivate: (Handle) -> ()
                cleanup: (Handle) -> ()
                extension_data: ((string) -> pointer?)?
            end
            function lui_library_descriptor (index: uint32): Descriptor*?
            function lui_library_feature_named (uri: string): Feature*
)") + R"(
        var plugin = lui_library_descriptor (0)
        print (lui_library_descriptor (1))
        if plugin != nil then
            print (plugin.uri, plugin.extension_data)
            var features: [Feature*?] = { lui_library_feature_named ("urn:test:other"), lui_library_feature_named ("urn:test:boost"), nil }
            print (plugin.instantiate (plugin, 0, "/plugins/amp.lv2", features))
            var amp = plugin.instantiate (plugin, 48000, "/plugins/amp.lv2", features)
            if amp != nil then
                var gain: [float, 1]
                var input: [float, 4]
                var output: [float, 4]
                gain[0] = 0.25
                var i = 0
                while i < len (input) do
                    input[i] = i + 1
                    i += 1
                end
                plugin.connect_port (amp, 0, gain)
                plugin.connect_port (amp, 1, input)
                plugin.connect_port (amp, 2, output)
                plugin.activate (amp)
                plugin.run (amp, len (output))
                print (output[0], output[1], output[2], output[3])
                plugin.deactivate (amp)
                plugin.cleanup (amp)
            end
        end
)"),
               "nil\nurn:test:amp\tnil\nnil\n0.5\t1.0\t1.5\t2.0\n");
}

TEST (Structs, NullIsNilOnlyWhenOptional) {
    EXPECT_EQ (run ("extern struct S name: string end end var s: S print (s.name)"),
               "the field 'name' of S holds NULL, but it isn't optional: declare it as string? if it can\n");
    EXPECT_EQ (run ("extern type T struct S t: T? u: pointer? end end var s: S print (s.t, s.u)"), "nil\tnil\n");
}

TEST (Structs, StayInTheirVariable) {
    const std::string s = "extern struct S x: int end end ";
    EXPECT_EQ (run (s + "var a: S = {}"), "error:1:43 'a' is a struct, which starts with every field zero, so it isn't given a value: set its fields one by one\n");
    EXPECT_EQ (run (s + "var a: S var b = a"), "error:1:49 this S is a struct, stored in its variable, so only its fields can be used, or it can be passed to a function\n");
    EXPECT_EQ (run (s + "var a: S a = a"), "error:1:41 'a' is a struct, so it can't be assigned as a whole: set its fields one by one\n");
    EXPECT_EQ (run (s + "var a: [S] = {}"), "error:1:40 an array of structs has a fixed size, such as [S, 4], since a growing array moves its elements\n");
    EXPECT_EQ (run (s + "var a: S print (a.y)"), "error:1:50 the struct S has no field 'y'\n");
    EXPECT_EQ (run (s + "var a: int*"), "error:1:39 only a struct has a pointer type, written with *, not an int\n");
    EXPECT_EQ (run (s + "extern function floor (s: S): double end"), "error:1:58 a C function can't take a struct itself yet, only a pointer to one: write S*\n");
}

TEST (Structs, CanPointToThemselves) {
    EXPECT_EQ (run ("extern struct Node value: int next: Node*? end end var n: Node n.value = 3 print (n.value, n.next)"), "3\tnil\n");
    EXPECT_EQ (run ("extern struct D run: (D*) -> () end end print (\"ok\")"), "ok\n");
    EXPECT_EQ (run ("extern struct A b: B*? end struct B a: A*? end end print (\"ok\")"), "ok\n");
    EXPECT_EQ (run ("extern struct S s: S end end"), "error:1:20 the struct 'S' can't hold itself, only a pointer to itself, such as S*\n");
    EXPECT_EQ (run ("extern struct A b: B end struct B a: A end end"), "error:1:38 the struct 'A' can't hold itself, only a pointer to itself, such as A*\n");
    EXPECT_EQ (run ("extern struct S s: [S, 2] end end"), "error:1:21 the struct 'S' can't hold itself, only a pointer to itself, such as S*\n");
}

TEST (Structs, FieldsAreCsTypes) {
    EXPECT_EQ (run ("extern struct S x: [float] end end"),
               "error:1:20 a struct's field can only be an int, a double, a bool, a string, a type declared in an extern block, a pointer to a struct, another struct, a fixed-size array, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer, not a value of type [float]\n");
    EXPECT_EQ (run ("extern struct S x: int? end end"),
               "error:1:20 a struct's field can only be an int, a double, a bool, a string, a type declared in an extern block, a pointer to a struct, another struct, a fixed-size array, or one of C's types: int8, uint8, int16, uint16, int32, uint32, float or pointer, not an int?\n");
    EXPECT_EQ (run ("extern struct S x: int x: int end end"), "error:1:27 the field 'x' is written twice\n");
    EXPECT_EQ (run ("extern struct S end"), "error:1:20 the struct 'S' needs at least one field\n");
}

TEST (ExternCTypes, TheCLibrary) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    EXPECT_EQ (run (R"(
        extern
            function strcmp (a: string, b: string): int32
            function sinf (x: float): float
        end
        print (strcmp ("a", "b") < 0, strcmp ("b", "a") > 0, strcmp ("same", "same"), sinf (0.0))
    )"),
               "true\ttrue\t0\t0.0\n");
}

TEST (ExternCTypes, APointerIsAnyPointer) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    // free takes a pointer, so one declaration frees values of every type
    EXPECT_EQ (run (R"(
        extern
            type Text
            type Buffer
            function strdup (text: string): Text?
            function make_buffer (size: int): Buffer? = "malloc"
            function free (p: pointer?)
        end
        var text = strdup ("x")
        var buffer = make_buffer (16)
        free (text)
        free (buffer)
        free (nil)
        var kept = gc (strdup ("y"), free)
        print ("freed")
    )"),
               "freed\n");
}

TEST (ExternCTypes, OnlyInExternDeclarations) {
    EXPECT_EQ (run ("var x: int32 = 1"), "error:1:8 'int32' is one of C's types, so it's only written in an extern declaration\n");
    EXPECT_EQ (run ("function f (x: float) end"), "error:1:16 'float' is one of C's types, so it's only written in an extern declaration\n");
    EXPECT_EQ (run ("extern type float end"), "error:1:8 'float' is one of C's types already, so it can't be declared again\n");
    EXPECT_EQ (run ("var x: uint8 = 1"), "error:1:8 'uint8' is one of C's types, so it's only written in an extern declaration\n");
    EXPECT_EQ (run ("type pointer = int"), "error:1:1 'pointer' is a built-in type, and can't be declared again\n");
    // A pointer can't be given where a C function takes a pointer of a type declared in Lui
    EXPECT_EQ (run ("extern type Text function malloc (n: int): pointer function strlen (t: Text): int end print (strlen (malloc (1)))"),
               "error:1:109 argument 1 of 'strlen' must be a Text, not a pointer\n");
}
