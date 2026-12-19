// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include "stringtable.hpp"
#include "table.hpp"

using namespace lui;

namespace {
    Value key (StringTable& strings, const std::string& text) {
        return Value { strings.intern (text) };
    }
}

TEST (Table, MissingKeysAreNil) {
    StringTable strings;
    Heap heap;
    Table t { heap };
    EXPECT_TRUE (t.get (int64_t { 0 }).is_nil());
    EXPECT_TRUE (t.get (Value (-1)).is_nil());
    EXPECT_TRUE (t.get (key (strings, "x")).is_nil());
    EXPECT_TRUE (t.get (Value (1.5)).is_nil());
    EXPECT_TRUE (t.get (Value (true)).is_nil());
}

TEST (Table, KeysCountingFromZeroGoInTheArrayPart) {
    Heap heap;
    Table t { heap };
    for (int64_t i = 0; i < 100; ++i)
        t.set (i, Value (i * 10));
    EXPECT_EQ (t.array_size(), 100u);
    EXPECT_EQ (t.hash_slots_used(), 0u);
    for (int64_t i = 0; i < 100; ++i)
        EXPECT_EQ (t.get (i), Value (i * 10));
}

TEST (Table, OtherIntKeysGoInTheHashPart) {
    Heap heap;
    Table t { heap };
    t.set (int64_t { 5 }, Value (1));
    t.set (int64_t { -1 }, Value (2));
    EXPECT_EQ (t.array_size(), 0u);
    EXPECT_EQ (t.hash_slots_used(), 2u);
    EXPECT_EQ (t.get (int64_t { 5 }), Value (1));
    EXPECT_EQ (t.get (int64_t { -1 }), Value (2));
}

TEST (Table, HashKeysMoveToTheArrayPartWhenItReachesThem) {
    Heap heap;
    Table t { heap };
    t.set (int64_t { 2 }, Value (30));
    t.set (int64_t { 1 }, Value (20));
    EXPECT_EQ (t.array_size(), 0u);
    t.set (int64_t { 0 }, Value (10));
    EXPECT_EQ (t.array_size(), 3u);
    EXPECT_EQ (t.get (int64_t { 0 }), Value (10));
    EXPECT_EQ (t.get (int64_t { 1 }), Value (20));
    EXPECT_EQ (t.get (int64_t { 2 }), Value (30));
}

TEST (Table, WholeNumberDoublesAreIntKeys) {
    Heap heap;
    Table t { heap };
    t.set (Value (1.0), Value (true));
    t.set (Value (0.0), Value (false));
    EXPECT_EQ (t.array_size(), 2u);   // keys 0 and 1, in the array part
    EXPECT_EQ (t.get (Value (1)), Value (true));
    EXPECT_EQ (t.get (Value (-0.0)), Value (false));   // -0.0 == 0
    t.set (Value (1.5), Value (3));
    EXPECT_EQ (t.get (Value (1.5)), Value (3));
    EXPECT_TRUE (t.get (Value (1)) != Value (3));
}

TEST (Table, StringKeys) {
    StringTable strings;
    Heap heap;
    Table t { heap };
    t.set (key (strings, "freq"), Value (440));
    t.set (key (strings, "gain"), Value (0.5));
    EXPECT_EQ (t.get (key (strings, "freq")), Value (440));
    EXPECT_EQ (t.get (key (strings, "gain")), Value (0.5));
    EXPECT_TRUE (t.get (key (strings, "other")).is_nil());
}

TEST (Table, StringAndNumberKeysAreDifferent) {
    StringTable strings;
    Heap heap;
    Table t { heap };
    t.set (key (strings, "1"), Value (1));
    t.set (Value (1), Value (2));
    EXPECT_EQ (t.get (key (strings, "1")), Value (1));
    EXPECT_EQ (t.get (Value (1)), Value (2));
}

TEST (Table, BoolAndObjectKeys) {
    Heap heap;
    Table t { heap }, other { heap };
    t.set (Value (true), Value (1));
    t.set (Value (false), Value (2));
    t.set (Value (&other), Value (3));
    EXPECT_EQ (t.get (Value (true)), Value (1));
    EXPECT_EQ (t.get (Value (false)), Value (2));
    EXPECT_EQ (t.get (Value (&other)), Value (3));
    EXPECT_TRUE (t.get (Value (&t)).is_nil());
}

TEST (Table, ReplacingAValue) {
    StringTable strings;
    Heap heap;
    Table t { heap };
    t.set (key (strings, "x"), Value (1));
    t.set (key (strings, "x"), Value (2));
    EXPECT_EQ (t.get (key (strings, "x")), Value (2));
    EXPECT_EQ (t.hash_slots_used(), 1u);
}

TEST (Table, NilAndNanKeysAreErrors) {
    Heap heap;
    Table t { heap };
    EXPECT_THROW (t.set (Value(), Value (1)), std::runtime_error);
    EXPECT_THROW (t.set (Value (std::numeric_limits<double>::quiet_NaN()), Value (1)), std::runtime_error);
    EXPECT_TRUE (t.get (Value()).is_nil());   // reading them is fine: there's nothing there
}

TEST (Table, StoringNilRemovesAKey) {
    StringTable strings;
    Heap heap;
    Table t { heap };
    t.set (key (strings, "x"), Value (1));
    t.set (key (strings, "x"), Value());
    EXPECT_TRUE (t.get (key (strings, "x")).is_nil());
    t.set (key (strings, "never there"), Value());   // removing a missing key does nothing
    EXPECT_EQ (t.hash_slots_used(), 1u);   // the removed key keeps its slot until a rehash
}

TEST (Table, StoringNilAtTheEndShrinksTheArrayPart) {
    Heap heap;
    Table t { heap };
    for (int64_t i = 0; i < 4; ++i)
        t.set (i, Value (i));
    t.set (int64_t { 1 }, Value());   // a hole in the middle stays
    EXPECT_EQ (t.array_size(), 4u);
    t.set (int64_t { 3 }, Value());
    t.set (int64_t { 2 }, Value());
    EXPECT_EQ (t.array_size(), 1u);   // 3 and 2 trimmed, and then the hole at 1
    EXPECT_EQ (t.get (int64_t { 0 }), Value (0));
}

TEST (Table, ManyKeysSurviveGrowing) {
    StringTable strings;
    Heap heap;
    Table t { heap };
    for (int i = 0; i < 10000; ++i)
        t.set (key (strings, "k" + std::to_string (i)), Value (i));
    for (int i = 0; i < 10000; ++i)
        ASSERT_EQ (t.get (key (strings, "k" + std::to_string (i))), Value (i)) << i;
    EXPECT_LE (t.hash_slots_used() * 4, t.hash_capacity() * 3);   // at most 3/4 full
}

TEST (Table, RemovedKeysAreReclaimed) {
    // Adding and removing different keys over and over doesn't grow the table forever
    StringTable strings;
    Heap heap;
    Table t { heap };
    for (int round = 0; round < 100; ++round) {
        for (int i = 0; i < 50; ++i)
            t.set (key (strings, "r" + std::to_string (round) + "_" + std::to_string (i)), Value (i));
        for (int i = 0; i < 50; ++i)
            t.set (key (strings, "r" + std::to_string (round) + "_" + std::to_string (i)), Value());
    }
    EXPECT_LE (t.hash_capacity(), 256u);
}

TEST (Table, ReserveAvoidsRehashing) {
    StringTable strings;
    Heap heap;
    Table t { heap };
    t.reserve (10, 100);
    const auto capacity = t.hash_capacity();
    for (int i = 0; i < 100; ++i)
        t.set (key (strings, std::to_string (i)), Value (i));
    EXPECT_EQ (t.hash_capacity(), capacity);
}

TEST (Table, SetPositionalKeepsNil) {
    Heap heap;
    Table t { heap };
    t.set_positional (0, Value (1));
    t.set_positional (1, Value());
    t.set_positional (2, Value (3));
    EXPECT_EQ (t.array_size(), 3u);
    EXPECT_TRUE (t.get (int64_t { 1 }).is_nil());
    t.set_positional (3, Value());
    t.trim();
    EXPECT_EQ (t.array_size(), 3u);
}
