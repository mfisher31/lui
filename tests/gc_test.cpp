// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "heap.hpp"
#include "stateimpl.hpp"
#include "parser.hpp"

using namespace lui;

// Counts calls to the global operator new while `counting` is on, to check
// that running a script takes all its memory from the interpreter's heap
namespace {
    bool counting               = false;
    std::size_t global_new_calls = 0;
}

void* operator new (std::size_t size) {
    if (counting)
        ++global_new_calls;
    if (void* block = std::malloc (size == 0 ? 1 : size))
        return block;
    throw std::bad_alloc();
}

void operator delete (void* block) noexcept { std::free (block); }
void operator delete (void* block, std::size_t) noexcept { std::free (block); }

namespace {
    // Passes blocks to the default allocator, and keeps count of them
    class CountingAllocator final : public Allocator {
    public:
        std::size_t in_use { 0 };    // bytes allocated and not yet freed
        std::size_t peak { 0 };      // the most bytes in use at once
        std::size_t total { 0 };     // bytes ever allocated
        bool misaligned { false };   // set if a block wasn't aligned

        void* allocate (std::size_t size) override {
            void* block = default_allocator().allocate (size);
            misaligned |= reinterpret_cast<std::uintptr_t> (block) % Allocator::alignment != 0;
            in_use += size;
            total += size;
            peak = std::max (peak, in_use);
            return block;
        }

        void free (void* block, std::size_t size) noexcept override {
            in_use -= size;
            default_allocator().free (block, size);
        }
    };

    // A state that returns what each run printed. Its programs aren't type
    // checked, because they use tables, which the type checker doesn't
    // cover yet.
    class Session {
    public:
        explicit Session (Allocator& allocator = default_allocator())
            : state (allocator), interpreter (impl (state)) {
            state.set_output (out);
        }

        std::string run (std::string_view code) {
            out.str ("");
            interpreter.run_unchecked (code);
            return out.str();
        }

        std::ostringstream out;
        State state;
        State::Impl& interpreter;
    };
}

// ---------------------------------------------------------------------------
// What's freed

TEST (Gc, UnreachableObjectsAreFreed) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    s.run ("function garbage() var t = { 1, 2, 3, name = \"t\" .. 1 } var f = function() return t end end");
    s.interpreter.collect();
    const auto before = s.interpreter.memory_in_use();

    s.run ("var i = 0 while i < 1000 do garbage() i++ end");
    const auto grown = s.interpreter.memory_in_use();
    EXPECT_GT (grown, before + 100000);

    s.interpreter.collect();
    // What's left is the new program's own globals and fixed strings
    EXPECT_LT (s.interpreter.memory_in_use(), before + 4096);
}

TEST (Gc, CyclesAreFreed) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    s.run ("function cycle() var a = {} var b = { a } a.b = b a.me = a end");
    s.interpreter.collect();
    const auto before = s.interpreter.memory_in_use();

    s.run ("var i = 0 while i < 1000 do cycle() i++ end");
    EXPECT_GT (s.interpreter.memory_in_use(), before + 100000);
    s.interpreter.collect();
    EXPECT_LT (s.interpreter.memory_in_use(), before + 4096);
}

TEST (Gc, CyclesOfRecordsThatNameThemselvesAreFreed) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    s.interpreter.run ("type Link = { name: string, next: Link? } "
                       "function cycle() var a: Link = { name = \"a\" .. 1, next = nil } var b: Link = { name = \"b\", next = a } a.next = b end");
    s.interpreter.collect();
    const auto before = s.interpreter.memory_in_use();

    s.interpreter.run ("var i = 0 while i < 1000 do cycle() i += 1 end");
    EXPECT_GT (s.interpreter.memory_in_use(), before + 50000);
    s.interpreter.collect();
    EXPECT_LT (s.interpreter.memory_in_use(), before + 4096);
}

TEST (Gc, ObjectsAreFreed) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    s.interpreter.run (R"(
        class Node
            name: string = "n" .. 1
            children: [Node] = {}
            parent: Node? = nil
            function add (child: Node) child.parent = self self.children[len (self.children)] = child end
        end
        function tree() var root = Node() root.add (Node()) root.add (Node()) end
    )");
    s.interpreter.collect();
    const auto before = s.interpreter.memory_in_use();

    s.interpreter.run ("var i = 0 while i < 1000 do tree() i += 1 end");
    EXPECT_GT (s.interpreter.memory_in_use(), before + 100000);
    s.interpreter.collect();
    EXPECT_LT (s.interpreter.memory_in_use(), before + 4096);
}

// A subclass's objects keep their class, which isn't the collector's to
// free, and are freed like any other
TEST (Gc, SubclassObjectsAreFreed) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    s.interpreter.run (R"(
        class Node
            children: [Node] = {}
            parent: Node? = nil
            function add (child: Node) child.parent = self self.children[len (self.children)] = child end
        end
        class Named : Node
            name: string = "n" .. 1
            override function add (child: Node) super.add (child) self.name ..= "+" end
        end
        function tree() var root = Named() root.add (Named()) root.add (Node()) end
    )");
    s.interpreter.collect();
    const auto before = s.interpreter.memory_in_use();

    s.interpreter.run ("var i = 0 while i < 1000 do tree() i += 1 end");
    EXPECT_GT (s.interpreter.memory_in_use(), before + 100000);
    s.interpreter.collect();
    EXPECT_LT (s.interpreter.memory_in_use(), before + 4096);
}

TEST (Gc, StringsMadeWhileRunningAreFreed) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    const auto strings = s.interpreter.strings().size();
    s.run ("var i = 0 while i < 100 do var t = \"text \" .. i i++ end");
    EXPECT_GE (s.interpreter.strings().size(), strings + 100);
    s.interpreter.collect();
    EXPECT_LT (s.interpreter.strings().size(), strings + 10); // only the program's own names and literals
}

// ---------------------------------------------------------------------------
// What survives

TEST (Gc, GlobalsAndWhatTheyHoldSurvive) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    s.run ("var t = { inner = { \"a\" .. 1, \"b\" .. 2 }, [\"k\" .. 3] = 4 } "
           "var n = 0 var count = function() n++ return n end");
    s.interpreter.collect();
    EXPECT_EQ (s.run ("print (t.inner[0], t.inner[1], t.k3, count(), count())"), "a1\tb2\t4\t1\t2\n");
}

TEST (Gc, LocalsOfCallsInProgressSurvive) {
    Session s;
    // A loop deep in a call makes enough garbage for several automatic
    // collections, while the call's own table and string must survive them
    EXPECT_EQ (s.run ("function work() "
                      "    var keep = { \"kept\" .. 1, { 2 } } "
                      "    var i = 0 "
                      "    while i < 50000 do var junk = { i, \"j\" .. i } i++ end "
                      "    return keep[0] .. keep[1][0] "
                      "end "
                      "function outer() var mine = { \"outer\" .. 1 } return work() .. mine[0] end "
                      "print (outer())"),
               "kept12outer1\n");
}

TEST (Gc, CapturedVariablesSurvive) {
    Session s;
    EXPECT_EQ (s.run ("function counter() var n = 0 return function() n++ return \"n\" .. n end end "
                      "var c = counter() "
                      "var i = 0 while i < 50000 do var junk = { i } c() i++ end "
                      "print (c())"),
               "n50001\n");
}

TEST (Gc, TemporariesInExpressionsSurvive) {
    Session s;
    // Each right side makes enough garbage to collect while the left side,
    // or the table and key, is still in use
    s.run ("function churn() var i = 0 while i < 30000 do var junk = { i } i++ end return \"r\" end");
    EXPECT_EQ (s.run ("print ((\"l\" .. 1) .. churn())"), "l1r\n");
    EXPECT_EQ (s.run ("var t = { [\"a\" .. 1] = churn(), churn() } print (t.a1, t[0])"), "r\tr\n");
    EXPECT_EQ (s.run ("var u = {} u[\"k\" .. 1] = churn() print (u.k1)"), "r\n");
    EXPECT_EQ (s.run ("var v = { x = \"x\" } v[\"x\"] ..= churn() print (v.x)"), "xr\n");
    EXPECT_EQ (s.run ("print ({ \"e\" .. 1 }[len (churn()) - 1])"), "e1\n");
    EXPECT_EQ (s.run ("print ((function (a) return a end) (churn()))"), "r\n");

    // The right side removes the old value from the table before collecting
    s.run ("var w = { x = \"w\" .. 1 } function swap() w.x = nil return churn() end");
    EXPECT_EQ (s.run ("w.x ..= swap() print (w.x)"), "w1r\n");
}

TEST (Gc, TheLastResultSurvivesUntilTheNextRun) {
    State state;
    auto& interpreter = impl (state);
    const auto program = Parser::parse ("return { \"made\" .. 1 }", interpreter.strings());
    const Value result = interpreter.run_unchecked (program);
    interpreter.collect();
    ASSERT_TRUE (result.is_table());
    EXPECT_EQ (result.as_table()->get (int64_t { 0 }).as_string()->view(), "made1");
}

TEST (Gc, StringsInTheProgramSurvive) {
    Session s;
    s.interpreter.set_automatic_collection (false);
    s.run ("function literal() return \"only in the syntax tree\" end function field() return { name = 1 } end");
    s.interpreter.collect();
    EXPECT_EQ (s.run ("print (literal(), field().name)"), "only in the syntax tree\t1\n");
}

// ---------------------------------------------------------------------------
// When collection runs

TEST (Gc, AutomaticCollectionKeepsMemoryBounded) {
    CountingAllocator allocator;
    {
        Session s { allocator };
        s.run ("var i = 0 while i < 200000 do var t = { i, i, i } i++ end");
    }
    EXPECT_GT (allocator.total, 20u * 1024 * 1024);
    EXPECT_LT (allocator.peak, 2u * 1024 * 1024);
}

TEST (Gc, WithoutAutomaticCollectionMemoryShrinksOnlyOnCollect) {
    CountingAllocator allocator;
    {
        Session s { allocator };
        s.interpreter.set_automatic_collection (false);
        s.run ("var i = 0 while i < 50000 do var t = { i, i, i } i++ end");
        EXPECT_GT (allocator.in_use, 4u * 1024 * 1024);
        s.interpreter.collect();
        EXPECT_LT (allocator.in_use, 64u * 1024);
    }
}

TEST (Gc, CodeThatDoesntAllocateNeverCollects) {
    CountingAllocator allocator;
    {
        Session s { allocator };
        s.run ("var i = 0 var sum = 0");
        const auto loop  = Parser::parse ("while i < 100000 do sum += i i++ end", s.interpreter.strings());
        const auto total = allocator.total;
        s.interpreter.run_unchecked (loop);
        EXPECT_EQ (allocator.total, total); // nothing allocated, so no collection was due
    }
}

// ---------------------------------------------------------------------------
// Where the memory comes from

TEST (Gc, RunningAScriptTakesNoMemoryOutsideTheHeap) {
    CountingAllocator allocator;
    Session s { allocator };
    s.interpreter.set_automatic_collection (false); // the collector's own list can grow on its first use
    const auto program = Parser::parse ("var t = { 1, \"a\" .. 2, k = {} } "
                                        "var n = 0 var f = function() n++ return n end "
                                        "var i = 0 while i < 1000 do t[i] = { i, \"s\" .. i } f() i++ end "
                                        "var newname = len (t)",
                                        s.interpreter.strings());
    counting         = true;
    global_new_calls = 0;
    s.interpreter.run_unchecked (program);
    counting = false;
    EXPECT_EQ (global_new_calls, 0u);
}

TEST (Gc, BlocksAreAlignedAndAllFreed) {
    CountingAllocator allocator;
    {
        Session s { allocator };
        s.run ("var t = {} var i = 0 while i < 5000 do t[\"k\" .. i] = { i } i++ end "
               "var f = function() return t end");
    }
    EXPECT_FALSE (allocator.misaligned);
    EXPECT_EQ (allocator.in_use, 0u);
}
