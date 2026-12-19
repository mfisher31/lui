#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "compiler.hpp"
#include "stateimpl.hpp"

using namespace lui;
namespace fs = std::filesystem;

namespace {
    bool have_clang() {
        static const bool found = std::system ("clang++ --version > /dev/null 2>&1") == 0;
        return found;
    }

    // What the interpreter prints for `code`, with an error's message on a
    // line of its own at the end
    std::string interpreted (std::string_view code) {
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

    // What a binary compiled from `code` prints, errors included
    std::string compiled (std::string_view code) {
        State state;
        const std::string ir = compiler::llvm_ir (impl (state).load (code));
        const auto binary    = fs::temp_directory_path() / std::format ("lui-test-{:x}", std::random_device {}());
        compiler::build_binary (ir, binary);

        std::string printed;
        if (FILE* pipe = popen (("'" + binary.string() + "' 2>&1").c_str(), "r")) {
            char chunk[256];
            while (const auto n = std::fread (chunk, 1, sizeof chunk, pipe))
                printed.append (chunk, n);
            pclose (pipe);
        }
        fs::remove (binary);
        return printed;
    }

    // The message compiling `code` fails with
    std::string compile_error (std::string_view code) {
        State state;
        try {
            compiler::llvm_ir (impl (state).load (code));
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "";
    }
}

// A compiled program prints exactly what the interpreter does
#define EXPECT_SAME(code)                                  \
    do {                                                   \
        if (! have_clang())                                \
            GTEST_SKIP() << "clang++ isn't installed";     \
        EXPECT_EQ (compiled (code), interpreted (code));   \
    } while (false)

TEST (Compiler, Arithmetic) {
    EXPECT_SAME ("print (2 + 3 * 4, (2 + 3) * 4, -(1 + 1), 7 / 2, 6 / 2, 7 % 3, -7 % 3, 7.5 % 2, 1 + 0.5)");
}

TEST (Compiler, Doubles) {
    EXPECT_SAME ("var big = 100000000000000000000.0 print (1.0, 0.1, 0.1 + 0.2, big, big * big, 0.00000015, 1 / 0, -1 / 0, 0 / 0)");
}

TEST (Compiler, IntsWrapAround) {
    EXPECT_SAME ("var big = 9223372036854775807 print (big + 1, -(-big - 1), (-big - 1) % -1)");
}

TEST (Compiler, Bitwise) {
    EXPECT_SAME ("print (6 & 3, 6 | 3, 6 ^ 3, ~0, 1 << 4, -8 >> 1, 1 << 64, -1 >> 70, 5 >> 64)");
}

TEST (Compiler, Comparisons) {
    EXPECT_SAME ("print (1 < 2, 2 <= 1, 1 == 1.0, 2 > 1.5, 1.5 >= 2, true == false, true != false)");
    // An int and a double compare exactly
    EXPECT_SAME ("print (9007199254740993 == 9007199254740992.0, 9007199254740993 > 9007199254740992.0, 0.5 < 1)");
    // NaN is unequal to everything, itself included
    EXPECT_SAME ("var n = 0 / 0 print (n == n, n != n, n < 1, 1 >= n, 1 != n)");
}

TEST (Compiler, AndOrShortCircuit) {
    EXPECT_SAME ("print (true and false, false or true, not true, false and 1 % 0 == 0, true or 1 % 0 == 0)");
}

TEST (Compiler, RuntimeErrors) {
    EXPECT_SAME ("print (1) print (1 % 0) print (2)");
    EXPECT_SAME ("print (1 << -1)");
}

TEST (Compiler, IfAndWhile) {
    EXPECT_SAME (R"(
        var i = 0
        while i < 10 do
            i++
            if i % 2 == 0 then continue end
            if i > 7 then break
            elseif i == 5 then print (500)
            else print (i) end
        end
    )");
}

TEST (Compiler, Functions) {
    EXPECT_SAME (R"(
        function fact (n: int): int
            if n <= 1 then return 1 end
            return n * fact (n - 1)
        end
        function half (x: double): double return x / 2 end
        function show (a: int, b: bool) print (a, b) end
        print (fact (20), half (3), half (2.5))
        show (1, true)
    )");
}

TEST (Compiler, FunctionsCanUseLaterFunctionsAndGlobals) {
    EXPECT_SAME (R"(
        var count = 0
        function bump () count = count + 1 if count < 3 then again () end end
        function again () bump () end
        bump ()
        print (count)
    )");
}

TEST (Compiler, IntsBecomeDoubles) {
    EXPECT_SAME ("var g: double = 1 g = 2 print (g) function one (): double return 1 end print (one ())");
}

TEST (Compiler, Scopes) {
    EXPECT_SAME (R"(
        var shadowed = 1
        if true then
            var shadowed = 2.5
            print (shadowed)
        end
        print (shadowed)
    )");
}

TEST (Compiler, AnEndlessLoopInAFunction) {
    EXPECT_SAME ("function f (): int var i = 0 while true do i++ if i * i > 50 then return i end end end print (f ())");
}

TEST (Compiler, CodeAfterAReturn) {
    EXPECT_SAME ("function f (): int if true then return 1 end return 2 end print (f ()) if true then print (3) return end print (4)");
}

TEST (Compiler, NilAndBools) {
    EXPECT_SAME ("print (nil, true, false)");
}

TEST (Compiler, FunctionValues) {
    EXPECT_SAME (R"(
        function twice (f: (int) -> int, x: int): int return f (f (x)) end
        var square = function (n: int): int return n * n end
        print (twice (square, 3), twice (function (n: int): int return n + 1 end, 3))
        function make (): (int) -> int return function (x: int): int return x * 2 end end
        print (make () (4), make () == make (), square == square)
    )");
}

TEST (Compiler, ClosuresKeepTheirOwnState) {
    EXPECT_SAME (R"(
        function counter (): () -> int
            var count = 0
            return function (): int count = count + 1 return count end
        end
        var a = counter ()
        var b = counter ()
        a () a ()
        print (a (), b (), a == b)
    )");
}

TEST (Compiler, ClosuresCaptureParametersAndShareCells) {
    EXPECT_SAME (R"(
        function f (a: int, b: int): () -> int return function (): int b = b + 1 return a + b end end
        var g = f (10, 1)
        g ()
        print (g ())
        function shared ()
            var x = 1
            var get = function (): int return x end
            var set = function (v: int) x = v end
            x = 2
            print (get ())
            set (3)
            print (x)
        end
        shared ()
    )");
}

TEST (Compiler, ClosureInsideAClosure) {
    EXPECT_SAME (R"(
        function add (a: int): (int) -> (int) -> int
            return function (b: int): (int) -> int return function (c: int): int return a + b + c end end
        end
        print (add (1) (20) (300))
        function f (): int
            var n = 0
            var outer = function () var inner = function () n = n + 1 end inner () inner () end
            outer ()
            outer ()
            return n
        end
        print (f ())
    )");
}

TEST (Compiler, EachLoopPassHasItsOwnVariables) {
    EXPECT_SAME (R"(
        function f (): int
            var got = function (): int return -1 end
            var i = 0
            while true do
                var k = i * 10
                if i == 2 then got = function (): int return k end break end
                i++
            end
            return got ()
        end
        print (f ())
    )");
}

TEST (Compiler, LocalFunctions) {
    EXPECT_SAME (R"(
        function f (): (int) -> int
            function fact (n: int): int if n < 2 then return 1 end return n * fact (n - 1) end
            return fact
        end
        print (f () (10))
        function even_odd (n: int): bool
            var odd = function (n: int): bool return false end
            function even (n: int): bool if n == 0 then return true end return odd (n - 1) end
            odd = function (n: int): bool if n == 0 then return false end return even (n - 1) end
            return even (n)
        end
        print (even_odd (10), even_odd (7))
        function g ()
            function h (n: int): int if n == 0 then return 1 end return h (n - 1) end
            var first = h
            h = function (n: int): int return 2 end
            print (first (0), first (1))
        end
        g ()
    )");
}

TEST (Compiler, TopLevelBlockLocalsAreCaptured) {
    EXPECT_SAME (R"(
        var tick = function (): int return 0 end
        if true then
            var n = 0
            tick = function (): int n = n + 1 return n end
        end
        tick ()
        print (tick ())
    )");
}

TEST (Compiler, CapturedDoublesConvertInts) {
    EXPECT_SAME (R"(
        function f (): double
            var level: double = 1
            var set = function () level = 3 end
            set ()
            return level
        end
        print (f ())
    )");
}

TEST (Compiler, Strings) {
    EXPECT_SAME (R"(
        var s = "hello"
        var empty = ""
        print (s, empty, "tab\there", "quote \" and \\ backslash")
        print (len (s), len (empty), len ("a\nb"))
        print (s .. ", " .. "world", 1 .. 2, 1.5 .. "!", "x" .. 3.0, "" .. -7)
        print ("a" == "a", "a" != "a", "a" == "b", s == "hel" .. "lo")
    )");
}

TEST (Compiler, StringsCompareByteByByte) {
    EXPECT_SAME (R"(
        print ("a" < "b", "b" < "a", "a" < "ab", "ab" < "a", "" < "a", "a" <= "a", "a" >= "b", "B" < "a")
        print ("é" > "z", "z" < "é")
    )");
}

TEST (Compiler, StringsInFunctionsAndClosures) {
    EXPECT_SAME (R"(
        function greet (name: string): string
            return "hi " .. name
        end
        function joiner (sep: string): (string, string) -> string
            return function (a: string, b: string): string return a .. sep .. b end
        end
        var dash = joiner ("-")
        print (greet ("lui"), dash ("a", "b"), dash (greet ("x"), "y"))

        var log = ""
        function add (line: string) log = log .. line .. ";" end
        var i = 0
        while i < 3 do add ("line " .. i) i++ end
        print (log, len (log))
    )");
}

TEST (Compiler, Optionals) {
    EXPECT_SAME (R"(
        var a: int? = nil
        var b: double? = 2
        var c: bool? = false
        var d: string? = nil
        print (a, b, c, d)
        a = 5 d = "set"
        print (a, b, c, d)
        print (a == nil, a != nil, nil == a, d == nil, nil == nil, nil != nil)
        if a != nil then print (a + 1) end
        if d != nil then print (d .. "!", len (d)) end
        var e: string? = "x"
        e = nil
        if e == nil then print ("e is nil") else print (e) end
    )");
}

TEST (Compiler, OptionalsCompareByValue) {
    EXPECT_SAME (R"(
        var x: int? = 3
        var y: int? = 3
        var z: int? = nil
        var w: int? = nil
        var f: double? = 3.0
        print (x == y, x != y, x == z, z == w, z != w, x == 3, 3 == x, x == 4, z == 0, x == f, f == 3)
        var s: string? = "a"
        var t: string? = nil
        print (s == "a", s == t, t == "", t == nil, s != "b")
    )");
}

TEST (Compiler, OptionalsInFunctions) {
    EXPECT_SAME (R"(
        function find (n: int): int?
            if n > 2 then return n * 10 end
            return nil
        end
        function or_zero (v: int?): int
            if v == nil then return 0 end
            return v
        end
        function name (n: int): string?
            if n == 1 then return "one" end
            return nil
        end
        var i = 0
        while i < 5 do
            print (find (i), or_zero (find (i)), name (i))
            i++
        end
        function widen (v: int?): double? return v end
        print (widen (4), widen (nil))
    )");
}

TEST (Compiler, OptionalsNarrowWithAndOr) {
    EXPECT_SAME (R"(
        function check (x: int?)
            print (x != nil and x > 3, x == nil or x < 0)
        end
        check (nil) check (5) check (-1)
    )");
}

TEST (Compiler, OptionalsInClosures) {
    EXPECT_SAME (R"(
        function counter (): () -> int?
            var n = 0
            var last: int? = nil
            return function (): int?
                n++
                if n > 3 then last = nil else last = n end
                return last
            end
        end
        var next = counter ()
        print (next (), next (), next (), next (), next ())

        var label: string? = nil
        var big: double? = nil
        function set ()
            label = "done"
            big = 7
        end
        set ()
        print (label, big)

        function keep (v: int?): () -> int?
            return function (): int? return v end
        end
        print (keep (8) (), keep (nil) ())
    )");
}

TEST (Compiler, OptionalFunctions) {
    EXPECT_SAME (R"(
        var f: ((int) -> int)? = nil
        print (f == nil)
        f = function (x: int): int return x + 1 end
        if f != nil then print (f (1)) end
    )");
}

TEST (Compiler, WhatItCantCompileYet) {
    EXPECT_EQ (compile_error ("var f = print"), "error:1:1 the compiler can't compile a built-in function used as a value yet");
    EXPECT_EQ (compile_error ("var f = len"), "error:1:9 the compiler can't compile a built-in function used as a value yet");
}
