// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <compare>
#include <cstdint>
#include <cstddef>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>

#include <gtest/gtest.h>

#include "syntaxtree.hpp"
#include "table.hpp"
#include "value.hpp"

using namespace lui;

// Value has no accessors yet, so these tests check what a Value holds through
// its is_* predicates and by comparing it with values of known contents.
// Comparisons are written out with EXPECT_TRUE / EXPECT_FALSE so each test
// says exactly which operator it exercises.

namespace {
    // Not called `nan`: that name is taken by the C library's nan() function
    constexpr double not_a_number = std::numeric_limits<double>::quiet_NaN();
    constexpr double inf = std::numeric_limits<double>::infinity();

    constexpr int64_t int_max = std::numeric_limits<int64_t>::max();
    constexpr int64_t int_min = std::numeric_limits<int64_t>::min();

    // Largest power of two where doubles stop holding every whole number
    constexpr int64_t two_53 = int64_t { 1 } << 53;
    // 2^63, one past int_max; exact as a double, but not representable as int64
    constexpr double two_63 = 9223372036854775808.0;
}

// ---------------------------------------------------------------------------
// Construction and type predicates

TEST (Value, DefaultIsNil) {
    Value v;
    EXPECT_TRUE (v.is_nil());
    EXPECT_FALSE (v.is_int());
    EXPECT_FALSE (v.is_double());
    EXPECT_FALSE (v.is_number());
    EXPECT_FALSE (v.is_bool());
}

TEST (Value, FromInt64) {
    Value v { int64_t { 42 } };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v.is_number());
    EXPECT_FALSE (v.is_nil());
    EXPECT_FALSE (v.is_double());
    EXPECT_FALSE (v.is_bool());
}

TEST (Value, FromIntIsInt) {
    Value v { 42 };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (int64_t { 42 }));
}

TEST (Value, FromNegativeInt) {
    Value v { -7 };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (int64_t { -7 }));
}

TEST (Value, FromUint32IsInt) {
    Value v { uint32_t { 7 } };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (int64_t { 7 }));
}

TEST (Value, FromUint32MaxKeepsItsValue) {
    // Every uint32 fits in int64, so nothing wraps
    Value v { std::numeric_limits<uint32_t>::max() };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (int64_t { 4294967295 }));
}

TEST (Value, FromUint64IsInt) {
    Value v { uint64_t { 7 } };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (int64_t { 7 }));
}

TEST (Value, FromUint64KeepsTheBits) {
    // Above int_max a uint64 becomes the negative int with the same bits
    EXPECT_TRUE (Value (std::numeric_limits<uint64_t>::max()) == Value (-1));
    EXPECT_TRUE (Value (uint64_t { 1 } << 63) == Value (int_min));
}

TEST (Value, FromDouble) {
    Value v { 2.5 };
    EXPECT_TRUE (v.is_double());
    EXPECT_TRUE (v.is_number());
    EXPECT_FALSE (v.is_nil());
    EXPECT_FALSE (v.is_int());
    EXPECT_FALSE (v.is_bool());
}

TEST (Value, WholeDoubleStaysDouble) {
    // 3.0 is not turned into the int 3
    Value v { 3.0 };
    EXPECT_TRUE (v.is_double());
    EXPECT_FALSE (v.is_int());
}

TEST (Value, FromFloatIsDouble) {
    Value v { 1.5f };
    EXPECT_TRUE (v.is_double());
    EXPECT_TRUE (v == Value (1.5));
}

TEST (Value, FromBool) {
    Value t { true };
    Value f { false };
    EXPECT_TRUE (t.is_bool());
    EXPECT_TRUE (f.is_bool());
    EXPECT_FALSE (t.is_int());
    EXPECT_FALSE (t.is_number());
    EXPECT_FALSE (t.is_nil());
}

TEST (Value, BoolIsNotConvertedToInt) {
    EXPECT_FALSE (Value (true) == Value (1));
    EXPECT_FALSE (Value (false) == Value (0));
}

// ---------------------------------------------------------------------------
// Assignment

TEST (Value, AssignChangesType) {
    Value v;
    v = 5;
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (5));

    v = 2.5;
    EXPECT_TRUE (v.is_double());
    EXPECT_TRUE (v == Value (2.5));

    v = 1.5f;
    EXPECT_TRUE (v.is_double());
    EXPECT_TRUE (v == Value (1.5));

    v = int64_t { 9 };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (9));

    v = true;
    EXPECT_TRUE (v.is_bool());
    EXPECT_TRUE (v == Value (true));

    v = Value();
    EXPECT_TRUE (v.is_nil());
}

TEST (Value, AssignUnsigned) {
    Value v;
    v = uint32_t { 3 };
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (3));

    v = std::numeric_limits<uint64_t>::max();
    EXPECT_TRUE (v.is_int());
    EXPECT_TRUE (v == Value (-1));
}

// ---------------------------------------------------------------------------
// Copying

TEST (Value, CopyIsEqual) {
    Value a { 2.5 };
    Value b { a };
    EXPECT_TRUE (b.is_double());
    EXPECT_TRUE (a == b);
}

TEST (Value, CopiesAreIndependent) {
    Value a { 1 };
    Value b = a;
    b = 2;
    EXPECT_TRUE (a == Value (1));
    EXPECT_TRUE (b == Value (2));
}

TEST (Value, CopyAssign) {
    Value a { true };
    Value b { 3 };
    b = a;
    EXPECT_TRUE (b.is_bool());
    EXPECT_TRUE (b == Value (true));
}

// ---------------------------------------------------------------------------
// Truthiness: only nil and false are falsy (Lua's rule)

TEST (Value, NilIsFalsy) {
    EXPECT_FALSE (static_cast<bool> (Value()));
}

TEST (Value, FalseIsFalsy) {
    EXPECT_FALSE (static_cast<bool> (Value (false)));
}

TEST (Value, TrueIsTruthy) {
    EXPECT_TRUE (static_cast<bool> (Value (true)));
}

TEST (Value, NumbersAreTruthyEvenZero) {
    EXPECT_TRUE (static_cast<bool> (Value (0)));
    EXPECT_TRUE (static_cast<bool> (Value (0.0)));
    EXPECT_TRUE (static_cast<bool> (Value (-0.0)));
    EXPECT_TRUE (static_cast<bool> (Value (not_a_number)));
    EXPECT_TRUE (static_cast<bool> (Value (7)));
    EXPECT_TRUE (static_cast<bool> (Value (-2.5)));
}

TEST (Value, WorksInIf) {
    bool taken = false;
    if (Value (1))
        taken = true;
    EXPECT_TRUE (taken);

    if (Value())
        taken = false;
    EXPECT_TRUE (taken);
}

TEST (Value, BoolConversionIsExplicit) {
    // A Value can be tested in an if, but never silently becomes a bool or int
    static_assert (std::is_constructible_v<bool, Value>);
    static_assert (! std::is_convertible_v<Value, bool>);
    static_assert (! std::is_convertible_v<Value, int>);
}

// ---------------------------------------------------------------------------
// Equality

TEST (Value, IntEquality) {
    EXPECT_TRUE (Value (3) == Value (3));
    EXPECT_FALSE (Value (3) == Value (4));
    EXPECT_TRUE (Value (3) != Value (4));
    EXPECT_FALSE (Value (3) != Value (3));
}

TEST (Value, DoubleEquality) {
    EXPECT_TRUE (Value (2.5) == Value (2.5));
    EXPECT_FALSE (Value (2.5) == Value (2.25));
    EXPECT_TRUE (Value (2.5) != Value (2.25));
}

TEST (Value, PositiveAndNegativeZeroAreEqual) {
    EXPECT_TRUE (Value (0.0) == Value (-0.0));
    EXPECT_TRUE (Value (0) == Value (-0.0));
    EXPECT_TRUE (Value (-0.0) == Value (0));
}

TEST (Value, IntEqualsWholeDouble) {
    EXPECT_TRUE (Value (1) == Value (1.0));
    EXPECT_TRUE (Value (1.0) == Value (1));
    EXPECT_TRUE (Value (-5) == Value (-5.0));
    EXPECT_FALSE (Value (1) != Value (1.0));
}

TEST (Value, IntNotEqualToFractionalDouble) {
    EXPECT_FALSE (Value (1) == Value (1.5));
    EXPECT_FALSE (Value (1.5) == Value (1));
    EXPECT_FALSE (Value (-1) == Value (-1.5));
    EXPECT_TRUE (Value (1) != Value (1.5));
}

TEST (Value, NilEqualsNil) {
    EXPECT_TRUE (Value() == Value());
    EXPECT_FALSE (Value() != Value());
}

TEST (Value, BoolEquality) {
    EXPECT_TRUE (Value (true) == Value (true));
    EXPECT_TRUE (Value (false) == Value (false));
    EXPECT_FALSE (Value (true) == Value (false));
    EXPECT_TRUE (Value (true) != Value (false));
}

TEST (Value, DifferentTypesAreNeverEqual) {
    EXPECT_FALSE (Value() == Value (false));
    EXPECT_FALSE (Value() == Value (0));
    EXPECT_FALSE (Value() == Value (0.0));
    EXPECT_FALSE (Value (false) == Value (0));
    EXPECT_FALSE (Value (true) == Value (1.0));
    EXPECT_TRUE (Value() != Value (false));
    EXPECT_TRUE (Value (true) != Value (1));
}

TEST (Value, NanIsNotEqualToAnything) {
    EXPECT_FALSE (Value (not_a_number) == Value (not_a_number));
    EXPECT_TRUE (Value (not_a_number) != Value (not_a_number));
    EXPECT_FALSE (Value (not_a_number) == Value (0));
    EXPECT_FALSE (Value (0) == Value (not_a_number));
    EXPECT_FALSE (Value (not_a_number) == Value());
}

TEST (Value, InfinityEquality) {
    EXPECT_TRUE (Value (inf) == Value (inf));
    EXPECT_FALSE (Value (inf) == Value (-inf));
    EXPECT_FALSE (Value (int_max) == Value (inf));
    EXPECT_FALSE (Value (int_min) == Value (-inf));
}

TEST (Value, EqualityWithPlainValuesOnEitherSide) {
    // The implicit constructors let plain C++ values be compared directly
    EXPECT_TRUE (Value (1) == 1);
    EXPECT_TRUE (1 == Value (1));
    EXPECT_TRUE (Value (1) == 1.0);
    EXPECT_TRUE (2.5 == Value (2.5));
    EXPECT_TRUE (Value (true) == true);
    EXPECT_TRUE (Value (1) != 2);
}

// ---------------------------------------------------------------------------
// Ordering

TEST (Value, IntOrdering) {
    EXPECT_TRUE (Value (1) < Value (2));
    EXPECT_FALSE (Value (2) < Value (1));
    EXPECT_FALSE (Value (2) < Value (2));
    EXPECT_TRUE (Value (2) <= Value (2));
    EXPECT_TRUE (Value (3) > Value (2));
    EXPECT_TRUE (Value (3) >= Value (3));
    EXPECT_TRUE (Value (-5) < Value (5));
}

TEST (Value, IntOrderingAtTheLimits) {
    EXPECT_TRUE (Value (int_min) < Value (int_max));
    EXPECT_TRUE (Value (int_max) > Value (int_max - 1));
    EXPECT_TRUE (Value (int_min) < Value (int_min + 1));
}

TEST (Value, DoubleOrdering) {
    EXPECT_TRUE (Value (1.5) < Value (2.5));
    EXPECT_FALSE (Value (2.5) < Value (1.5));
    EXPECT_TRUE (Value (2.5) <= Value (2.5));
    EXPECT_TRUE (Value (2.5) > Value (-2.5));
    EXPECT_TRUE (Value (-inf) < Value (inf));
}

TEST (Value, MixedOrdering) {
    EXPECT_TRUE (Value (2) < Value (2.5));
    EXPECT_TRUE (Value (2.5) > Value (2));
    EXPECT_TRUE (Value (3) > Value (2.5));
    EXPECT_TRUE (Value (2.5) < Value (3));
    EXPECT_TRUE (Value (2) <= Value (2.0));
    EXPECT_TRUE (Value (2.0) >= Value (2));
    EXPECT_FALSE (Value (2) < Value (2.0));
    EXPECT_FALSE (Value (2.0) > Value (2));
}

TEST (Value, MixedOrderingWithNegatives) {
    // The fractional part of a negative double is negative: -2.5 is below -2
    EXPECT_TRUE (Value (-2) > Value (-2.5));
    EXPECT_TRUE (Value (-2.5) < Value (-2));
    EXPECT_TRUE (Value (-3) < Value (-2.5));
    EXPECT_TRUE (Value (-2.5) > Value (-3));
}

TEST (Value, MixedOrderingWithTinyFractions) {
    double just_above_one = 1.0 + std::numeric_limits<double>::epsilon();
    EXPECT_TRUE (Value (1) < Value (just_above_one));
    EXPECT_TRUE (Value (just_above_one) > Value (1));
    EXPECT_FALSE (Value (1) == Value (just_above_one));
}

TEST (Value, ThreeWayResults) {
    EXPECT_EQ (Value (1) <=> Value (2), std::partial_ordering::less);
    EXPECT_EQ (Value (2) <=> Value (2), std::partial_ordering::equivalent);
    EXPECT_EQ (Value (3) <=> Value (2), std::partial_ordering::greater);
    EXPECT_EQ (Value (1) <=> Value (1.5), std::partial_ordering::less);
    EXPECT_EQ (Value (1.5) <=> Value (1), std::partial_ordering::greater);
    EXPECT_EQ (Value (2) <=> Value (2.0), std::partial_ordering::equivalent);
    EXPECT_EQ (Value (2.0) <=> Value (2), std::partial_ordering::equivalent);
}

TEST (Value, OrderingWithPlainValues) {
    EXPECT_TRUE (Value (1) < 2);
    EXPECT_TRUE (0 < Value (1));
    EXPECT_TRUE (Value (2) > 1.5);
    EXPECT_TRUE (1.5 < Value (2));
}

// ---------------------------------------------------------------------------
// NaN and infinity

TEST (Value, NanIsUnordered) {
    EXPECT_EQ (Value (not_a_number) <=> Value (not_a_number), std::partial_ordering::unordered);
    EXPECT_EQ (Value (not_a_number) <=> Value (1.0), std::partial_ordering::unordered);
    EXPECT_EQ (Value (1) <=> Value (not_a_number), std::partial_ordering::unordered);
    EXPECT_EQ (Value (not_a_number) <=> Value (1), std::partial_ordering::unordered);
}

TEST (Value, EveryComparisonWithNanIsFalse) {
    for (Value other : { Value (1), Value (1.0), Value (not_a_number) }) {
        EXPECT_FALSE (Value (not_a_number) < other);
        EXPECT_FALSE (Value (not_a_number) <= other);
        EXPECT_FALSE (Value (not_a_number) > other);
        EXPECT_FALSE (Value (not_a_number) >= other);
        EXPECT_FALSE (other < Value (not_a_number));
        EXPECT_FALSE (other > Value (not_a_number));
    }
}

TEST (Value, InfinityIsBeyondEveryInt) {
    EXPECT_TRUE (Value (int_max) < Value (inf));
    EXPECT_TRUE (Value (inf) > Value (int_max));
    EXPECT_TRUE (Value (int_min) > Value (-inf));
    EXPECT_TRUE (Value (-inf) < Value (int_min));
}

// ---------------------------------------------------------------------------
// Exact int / double comparison
//
// Converting the int to double would round large ints, so these pairs would
// wrongly compare equal. Each test here fails with that naive approach.

TEST (Value, LargeIntIsNotRoundedToDouble) {
    // 2^53 + 1 has no double; as a double it would round to 2^53
    Value i { two_53 + 1 };
    Value d { static_cast<double> (two_53) };
    EXPECT_FALSE (i == d);
    EXPECT_TRUE (i != d);
    EXPECT_TRUE (i > d);
    EXPECT_TRUE (d < i);
}

TEST (Value, LargeIntEqualsExactDouble) {
    EXPECT_TRUE (Value (two_53) == Value (static_cast<double> (two_53)));
    EXPECT_TRUE (Value (two_53 + 2) == Value (static_cast<double> (two_53 + 2)));
}

TEST (Value, IntMaxIsBelowTwoToThe63) {
    // int_max as a double rounds up to 2^63, which is bigger than every int64
    EXPECT_FALSE (Value (int_max) == Value (two_63));
    EXPECT_TRUE (Value (int_max) < Value (two_63));
    EXPECT_TRUE (Value (two_63) > Value (int_max));
}

TEST (Value, IntMinEqualsMinusTwoToThe63) {
    // -2^63 is both int_min and an exact double
    EXPECT_TRUE (Value (int_min) == Value (-two_63));
    EXPECT_TRUE (Value (-two_63) == Value (int_min));
    EXPECT_TRUE (Value (int_min) <= Value (-two_63));
    EXPECT_TRUE (Value (int_min) >= Value (-two_63));
}

TEST (Value, DoublesOutsideIntRange) {
    EXPECT_TRUE (Value (int_max) < Value (1e19));
    EXPECT_TRUE (Value (int_min) > Value (-1e19));
    EXPECT_TRUE (Value (1e300) > Value (int_max));
    EXPECT_TRUE (Value (-1e300) < Value (int_min));
}

// ---------------------------------------------------------------------------
// Values that aren't numbers have no order. The interpreter reports these as
// "attempt to compare" errors; here they give unordered, so every ordering
// operator is false.

TEST (Value, NonNumbersAreUnordered) {
    EXPECT_EQ (Value() <=> Value(), std::partial_ordering::unordered);
    EXPECT_EQ (Value() <=> Value (1), std::partial_ordering::unordered);
    EXPECT_EQ (Value (1) <=> Value(), std::partial_ordering::unordered);
    EXPECT_EQ (Value (true) <=> Value (false), std::partial_ordering::unordered);
    EXPECT_EQ (Value (true) <=> Value (1), std::partial_ordering::unordered);
    EXPECT_EQ (Value (2.5) <=> Value (false), std::partial_ordering::unordered);
}

TEST (Value, OrderingOperatorsAreFalseForNonNumbers) {
    EXPECT_FALSE (Value() < Value (1));
    EXPECT_FALSE (Value() > Value (1));
    EXPECT_FALSE (Value (true) < Value (false));
    EXPECT_FALSE (Value (true) > Value (false));
    EXPECT_FALSE (Value (true) <= Value (true));
    EXPECT_FALSE (Value() >= Value());
}

TEST (Value, UnorderedNonNumbersCanStillBeEqual) {
    // == doesn't go through <=> for non-numbers
    EXPECT_TRUE (Value() == Value());
    EXPECT_TRUE (Value (true) == Value (true));
}

// ---------------------------------------------------------------------------
// Accessors

TEST (Value, AsInt) {
    EXPECT_EQ (Value (42).as_int(), 42);
    EXPECT_EQ (Value (int_min).as_int(), int_min);
}

TEST (Value, AsDouble) {
    EXPECT_EQ (Value (2.5).as_double(), 2.5);
}

TEST (Value, AsBool) {
    EXPECT_TRUE (Value (true).as_bool());
    EXPECT_FALSE (Value (false).as_bool());
}

TEST (Value, AccessorsThrowOnTheWrongType) {
    EXPECT_THROW ((void) Value (2.5).as_int(), std::bad_variant_access);
    EXPECT_THROW ((void) Value (1).as_double(), std::bad_variant_access);
    EXPECT_THROW ((void) Value (1).as_bool(), std::bad_variant_access);
    EXPECT_THROW ((void) Value().as_int(), std::bad_variant_access);
}

TEST (Value, ToDouble) {
    EXPECT_EQ (Value (3).to_double(), 3.0);
    EXPECT_EQ (Value (-7).to_double(), -7.0);
    EXPECT_EQ (Value (2.5).to_double(), 2.5);
}

TEST (Value, ToDoubleThrowsForNonNumbers) {
    EXPECT_THROW ((void) Value().to_double(), std::bad_variant_access);
    EXPECT_THROW ((void) Value (true).to_double(), std::bad_variant_access);
}

// ---------------------------------------------------------------------------
// Printing

namespace {
    std::string str (const Value& v) {
        std::ostringstream out;
        out << v;
        return out.str();
    }
}

TEST (Value, PrintNilAndBools) {
    EXPECT_EQ (str (Value()), "nil");
    EXPECT_EQ (str (Value (true)), "true");
    EXPECT_EQ (str (Value (false)), "false");
}

TEST (Value, PrintInts) {
    EXPECT_EQ (str (Value (0)), "0");
    EXPECT_EQ (str (Value (42)), "42");
    EXPECT_EQ (str (Value (-7)), "-7");
    EXPECT_EQ (str (Value (int_max)), "9223372036854775807");
    EXPECT_EQ (str (Value (int_min)), "-9223372036854775808");
}

TEST (Value, PrintWholeDoublesWithPointZero) {
    EXPECT_EQ (str (Value (3.0)), "3.0");
    EXPECT_EQ (str (Value (0.0)), "0.0");
    EXPECT_EQ (str (Value (-2.0)), "-2.0");
    EXPECT_EQ (str (Value (-0.0)), "-0.0");
    EXPECT_EQ (str (Value (100.0)), "100.0");
}

TEST (Value, PrintFractionalDoubles) {
    EXPECT_EQ (str (Value (2.5)), "2.5");
    EXPECT_EQ (str (Value (-0.25)), "-0.25");
    EXPECT_EQ (str (Value (3.5)), "3.5");
}

TEST (Value, PrintDoublesShortestRoundTrip) {
    // The shortest text that reads back as the same double, not 0.1000000000000000055...
    EXPECT_EQ (str (Value (0.1)), "0.1");
    EXPECT_EQ (str (Value (0.1 + 0.2)), "0.30000000000000004");
    EXPECT_EQ (str (Value (1.3433)), "1.3433");
}

TEST (Value, PrintLargeAndSmallDoubles) {
    // An exponent already shows it's a double, so no ".0" is added
    EXPECT_EQ (str (Value (1e300)), "1e+300");
    EXPECT_EQ (str (Value (1e-300)), "1e-300");
}

TEST (Value, PrintSpecialDoubles) {
    EXPECT_EQ (str (Value (inf)), "inf");
    EXPECT_EQ (str (Value (-inf)), "-inf");
    EXPECT_EQ (str (Value (not_a_number)), "nan");
}

TEST (Value, TypeName) {
    EXPECT_STREQ (Value().type_name(), "nil");
    EXPECT_STREQ (Value (true).type_name(), "bool");
    EXPECT_STREQ (Value (1).type_name(), "int");
    EXPECT_STREQ (Value (1.0).type_name(), "double");
}

// ---------------------------------------------------------------------------
// Strings

TEST (Value, FromString) {
    StringTable table;
    Value v { table.intern ("hi") };
    EXPECT_TRUE (v.is_string());
    EXPECT_FALSE (v.is_nil());
    EXPECT_FALSE (v.is_number());
    EXPECT_FALSE (v.is_bool());
    EXPECT_EQ (v.as_string()->view(), "hi");
    EXPECT_STREQ (v.type_name(), "string");
}

TEST (Value, StringLiteralsAndNullptrDontConvert) {
    // Without the deleted constructors, these would silently become bools
    static_assert (! std::is_constructible_v<Value, const char*>);
    static_assert (! std::is_constructible_v<Value, std::nullptr_t>);
}

TEST (Value, StringsAreTruthy) {
    StringTable table;
    EXPECT_TRUE (static_cast<bool> (Value (table.intern ("hi"))));
    EXPECT_TRUE (static_cast<bool> (Value (table.intern (""))));
}

TEST (Value, StringEquality) {
    StringTable table;
    Value a { table.intern ("freq") };
    Value b { table.intern ("freq") };
    Value c { table.intern ("gain") };
    EXPECT_TRUE (a == b);
    EXPECT_FALSE (a != b);
    EXPECT_FALSE (a == c);
    EXPECT_TRUE (a != c);
}

TEST (Value, StringNeverEqualsOtherTypes) {
    StringTable table;
    EXPECT_FALSE (Value (table.intern ("1")) == Value (1));
    EXPECT_FALSE (Value (table.intern ("")) == Value());
    EXPECT_FALSE (Value (table.intern ("true")) == Value (true));
}

TEST (Value, StringOrdering) {
    StringTable table;
    auto s = [&] (std::string_view text) { return Value (table.intern (text)); };
    EXPECT_TRUE (s ("a") < s ("b"));
    EXPECT_TRUE (s ("a") < s ("ab"));
    EXPECT_TRUE (s ("") < s ("a"));
    EXPECT_TRUE (s ("B") < s ("a"));   // byte order: 'B' is 66, 'a' is 97
    EXPECT_TRUE (s ("abc") <= s ("abc"));
    EXPECT_TRUE (s ("b") > s ("abc"));
    EXPECT_EQ (s ("x") <=> s ("x"), std::partial_ordering::equivalent);
}

TEST (Value, StringBytesCompareAsUnsigned) {
    // "\xff" is above "a" when bytes are unsigned
    StringTable table;
    EXPECT_TRUE (Value (table.intern ("a")) < Value (table.intern ("\xff")));
}

TEST (Value, StringAndNumberAreUnordered) {
    StringTable table;
    EXPECT_EQ (Value (table.intern ("1")) <=> Value (1), std::partial_ordering::unordered);
    EXPECT_FALSE (Value (table.intern ("1")) < Value (2));
}

TEST (Value, PrintString) {
    StringTable table;
    EXPECT_EQ (str (Value (table.intern ("hi"))), "hi");
    EXPECT_EQ (str (Value (table.intern (""))), "");
    EXPECT_EQ (str (Value (table.intern ("a\nb"))), "a\nb");
}

// ---------------------------------------------------------------------------
// Functions

namespace {
    Value return_one (State::Impl&, std::span<const Value>) { return 1; }
    const NativeFunction native_one { "one", &return_one };
    const NativeFunction native_other { "other", &return_one };
}

TEST (Value, NativeFunction) {
    Value v { &native_one };
    EXPECT_TRUE (v.is_function());
    EXPECT_TRUE (v.is_native_function());
    EXPECT_FALSE (v.is_script_function());
    EXPECT_STREQ (v.type_name(), "function");
    EXPECT_EQ (v.as_native_function(), &native_one);
}

TEST (Value, ScriptFunction) {
    Closure f;
    Value v { &f };
    EXPECT_TRUE (v.is_function());
    EXPECT_TRUE (v.is_script_function());
    EXPECT_FALSE (v.is_native_function());
    EXPECT_STREQ (v.type_name(), "function");
    EXPECT_EQ (v.as_script_function(), &f);
}

TEST (Value, FunctionsAreTruthy) {
    Closure f;
    EXPECT_TRUE (static_cast<bool> (Value { &native_one }));
    EXPECT_TRUE (static_cast<bool> (Value { &f }));
}

TEST (Value, FunctionsAreEqualOnlyToThemselves) {
    Closure f, g;
    EXPECT_TRUE (Value { &native_one } == Value { &native_one });
    EXPECT_FALSE (Value { &native_one } == Value { &native_other });
    EXPECT_TRUE (Value { &f } == Value { &f });
    EXPECT_FALSE (Value { &f } == Value { &g });
    EXPECT_FALSE (Value { &f } == Value { &native_one });
    EXPECT_FALSE (Value { &native_one } == Value (1));
}

TEST (Value, FunctionsAreUnordered) {
    Closure f, g;
    EXPECT_EQ (Value { &f } <=> Value { &g }, std::partial_ordering::unordered);
}

TEST (Value, PrintNativeFunction) {
    std::ostringstream out;
    out << Value { &native_one };
    EXPECT_EQ (out.str(), "function: one");
}

TEST (Value, PrintScriptFunction) {
    Closure f;
    std::ostringstream out;
    out << Value { &f };
    EXPECT_EQ (out.str().rfind ("function: 0x", 0), 0u) << out.str();
}

// ---------------------------------------------------------------------------
// Tables

TEST (Value, Table) {
    Heap heap;
    Table t { heap };
    Value v { &t };
    EXPECT_TRUE (v.is_table());
    EXPECT_FALSE (v.is_function());
    EXPECT_STREQ (v.type_name(), "table");
    EXPECT_EQ (v.as_table(), &t);
    EXPECT_TRUE (static_cast<bool> (v));   // even an empty table is truthy
}

TEST (Value, TablesAreEqualOnlyToThemselves) {
    Heap heap;
    Table a { heap }, b { heap };
    EXPECT_TRUE (Value { &a } == Value { &a });
    EXPECT_FALSE (Value { &a } == Value { &b });
    EXPECT_FALSE (Value { &a } == Value());
    EXPECT_EQ (Value { &a } <=> Value { &b }, std::partial_ordering::unordered);
}

TEST (Value, PrintTable) {
    Heap heap;
    Table t { heap };
    std::ostringstream out;
    out << Value { &t };
    EXPECT_EQ (out.str().rfind ("table: 0x", 0), 0u) << out.str();
}

// A pointer of any other type would otherwise convert to bool without a word
static_assert (! std::is_constructible_v<Value, const char*>);
static_assert (! std::is_constructible_v<Value, int*>);
static_assert (! std::is_constructible_v<Value, Value (*) (State::Impl&, std::span<const Value>)>);
static_assert (! std::is_constructible_v<Value, const Function*>); // only a Closure is a value
static_assert (std::is_constructible_v<Value, Table*>);
static_assert (std::is_constructible_v<Value, const Closure*>);
static_assert (std::is_constructible_v<Value, const NativeFunction*>);
