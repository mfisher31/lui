// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "stringtable.hpp"

using namespace lui;

using namespace std::string_view_literals;

TEST (StringTable, StartsEmpty) {
    StringTable table;
    EXPECT_EQ (table.size(), 0u);
}

TEST (StringTable, InternKeepsTheText) {
    StringTable table;
    const String* s = table.intern ("hello");
    EXPECT_EQ (s->view(), "hello");
    EXPECT_EQ (s->length(), 5u);
}

TEST (StringTable, SameTextGivesSameString) {
    StringTable table;
    const String* a = table.intern ("freq");
    const String* b = table.intern ("freq");
    EXPECT_EQ (a, b);
    EXPECT_EQ (table.size(), 1u);
}

TEST (StringTable, SameTextFromDifferentStorage) {
    // Interning compares content, not where the text came from
    StringTable table;
    std::string built = "fr";
    built += "eq";
    EXPECT_EQ (table.intern ("freq"), table.intern (built));
}

TEST (StringTable, DifferentTextGivesDifferentStrings) {
    StringTable table;
    EXPECT_NE (table.intern ("a"), table.intern ("b"));
    EXPECT_NE (table.intern ("a"), table.intern ("aa"));
    EXPECT_EQ (table.size(), 3u);
}

TEST (StringTable, EmptyString) {
    StringTable table;
    const String* s = table.intern ("");
    EXPECT_EQ (s->length(), 0u);
    EXPECT_EQ (s->view(), "");
    EXPECT_EQ (table.intern (""), s);
}

TEST (StringTable, DataIsNulTerminated) {
    StringTable table;
    const String* s = table.intern ("abc");
    EXPECT_EQ (s->data()[3], '\0');
}

TEST (StringTable, EmbeddedNulIsKept) {
    StringTable table;
    const String* s = table.intern ("a\0b"sv);
    EXPECT_EQ (s->length(), 3u);
    EXPECT_EQ (s->view(), "a\0b"sv);
    EXPECT_NE (s, table.intern ("a"));
}

TEST (StringTable, HashIsStoredAndMatchesTheText) {
    StringTable table;
    const String* s = table.intern ("gain");
    EXPECT_EQ (s->hash(), String::hash_of ("gain"));
}

TEST (StringTable, StringsStayValidAsTheTableGrows) {
    // The table rehashes as it grows, but the strings themselves never move
    StringTable table;
    const String* first = table.intern ("first");
    for (int i = 0; i < 10000; ++i)
        table.intern (std::to_string (i));
    EXPECT_EQ (first->view(), "first");
    EXPECT_EQ (table.intern ("first"), first);
    EXPECT_EQ (table.size(), 10001u);
}

TEST (StringTable, TablesAreIndependent) {
    StringTable a;
    StringTable b;
    EXPECT_NE (a.intern ("x"), b.intern ("x"));
}
