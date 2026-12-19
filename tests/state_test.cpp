// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

// Uses only the public API: this file is built with include/ and not src/ on
// its include path, so it can't reach anything a host can't.

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <lui/allocator.hpp>
#include <lui/state.hpp>

namespace {
    // A state whose `print` output is kept
    struct Printing {
        Printing() { state.set_output (out); }
        std::ostringstream out;
        lui::State state;
    };

    // An allocator that counts the bytes it hands out
    class Counting final : public lui::Allocator {
    public:
        void* allocate (std::size_t size) override {
            in_use += size;
            return ::operator new (size, std::align_val_t { alignment });
        }
        void free (void* block, std::size_t size) noexcept override {
            in_use -= size;
            ::operator delete (block, std::align_val_t { alignment });
        }
        std::size_t in_use = 0;
    };
}

TEST (State, Runs) {
    Printing p;
    p.state.run ("print (1 + 2)");
    EXPECT_EQ (p.out.str(), "3\n");
}

TEST (State, VariablesCarryOverBetweenRuns) {
    Printing p;
    p.state.run ("var x = 5");
    p.state.run ("x = x + 1");
    p.state.run ("print (x)");
    EXPECT_EQ (p.out.str(), "6\n");
}

// The state keeps each program: a function points into the code it was
// written in, which the caller doesn't keep
TEST (State, FunctionsOutliveTheCodeThatDefinedThem) {
    Printing p;
    p.state.run (std::string ("function greet (name: string): string return \"hi \" .. name end"));
    p.state.run ("var make = function (n: int): () -> int return function(): int return n * 2 end end var twice = make (21)");
    p.state.run ("print (greet (\"lui\"), twice())");
    EXPECT_EQ (p.out.str(), "hi lui\t42\n");
}

TEST (State, FunctionsOutliveARunThatFailed) {
    Printing p;
    EXPECT_THROW (p.state.run ("function f(): int return 7 end print (1 % 0)"), std::runtime_error);
    p.state.run ("print (f())");
    EXPECT_EQ (p.out.str(), "7\n");
}

TEST (State, SyntaxErrorsThrow) {
    lui::State state;
    EXPECT_THROW (state.run ("var = 1"), std::runtime_error);
}

TEST (State, OutputCanBeChangedBetweenRuns) {
    lui::State state;
    std::ostringstream first, second;
    state.set_output (first);
    state.run ("print (\"a\")");
    state.set_output (second);
    state.run ("print (\"b\")");
    EXPECT_EQ (first.str(), "a\n");
    EXPECT_EQ (second.str(), "b\n");
}

TEST (State, StatesShareNothing) {
    Printing a, b;
    a.state.run ("var only_in_a = 1");
    EXPECT_THROW (b.state.run ("print (only_in_a)"), std::runtime_error);
    a.state.run ("print (only_in_a)");
    EXPECT_EQ (a.out.str(), "1\n");
}

TEST (State, RunsFiles) {
    const auto path = std::filesystem::temp_directory_path() / "lui_state_test.lui";
    {
        std::ofstream file { path };
        file << "var y = 2\nprint (y * 21)\n";
    }
    Printing p;
    p.state.run_file (path);
    std::filesystem::remove (path);
    EXPECT_EQ (p.out.str(), "42\n");
}

TEST (State, AMissingFileThrows) {
    lui::State state;
    try {
        state.run_file ("no such file.lui");
        FAIL() << "expected an error";
    } catch (const std::runtime_error& e) {
        EXPECT_EQ (std::string (e.what()), "cannot open no such file.lui");
    }
}

TEST (State, TakesMemoryFromItsAllocator) {
    Counting allocator;
    {
        lui::State state { allocator };
        state.set_automatic_collection (false);
        state.run ("var keep = \"k\" .. 1 var i = 0 while i < 1000 do var t = \"t\" .. i i++ end");
        EXPECT_EQ (state.memory_in_use(), allocator.in_use);
        const auto before = state.memory_in_use();
        state.collect();
        EXPECT_LT (state.memory_in_use(), before);
        EXPECT_EQ (state.memory_in_use(), allocator.in_use);
    }
    EXPECT_EQ (allocator.in_use, 0u);
}

TEST (State, CanBeMoved) {
    Printing p;
    p.state.run ("var x = 3");
    lui::State moved = std::move (p.state);
    moved.set_output (p.out);
    moved.run ("print (x)");
    EXPECT_EQ (p.out.str(), "3\n");
}
