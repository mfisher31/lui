// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <format>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "compiler.hpp"
#include "ffi.hpp"
#include "stateimpl.hpp"
#include "testlib.hpp"

using namespace lui;
namespace fs = std::filesystem;

namespace {
    bool have_clang() {
        static const bool found = std::system ("clang++ --version > /dev/null 2>&1") == 0;
        return found;
    }

    // Modules a test's code can import: each one's source, by name
    using Modules = std::map<std::string, std::string>;

    // Gives a state the modules, and the test-only built-in module testlib
    void give_modules (State& state, const Modules& modules) {
        impl (state).add_builtin_module (test_builtin_module());
        impl (state).find_module = [modules] (const std::string& name) -> std::optional<std::string> {
            const auto it = modules.find (name);
            if (it == modules.end())
                return std::nullopt;
            return it->second;
        };
    }

    // The LLVM IR for `code` and the modules it imports
    std::string ir_of (State& state, std::string_view code) {
        auto& contents        = impl (state);
        const Program& script = contents.load (code);
        auto programs         = contents.module_programs;
        programs.push_back (&script);
        return compiler::llvm_ir (programs);
    }

    // What the interpreter prints for `code`, with an error's message on a
    // line of its own at the end
    std::string interpreted (std::string_view code, const Modules& modules = {}) {
        std::ostringstream out;
        State state;
        state.set_output (out);
        give_modules (state, modules);
        try {
            impl (state).run (code);
        } catch (const std::runtime_error& e) {
            out << e.what() << "\n";
        }
        return out.str();
    }

    // What running a program prints, errors included
    std::string output_of (const std::string& command) {
        std::string printed;
        if (FILE* pipe = popen ((command + " 2>&1").c_str(), "r")) {
            char chunk[256];
            while (const auto n = std::fread (chunk, 1, sizeof chunk, pipe))
                printed.append (chunk, n);
            pclose (pipe);
        }
        return printed;
    }

    // What a binary compiled from `code` prints. It's run twice: normally,
    // and collecting garbage at every safe point, which frees anything the
    // compiled code didn't keep in its frame. Both have to print the same.
    std::string compiled (std::string_view code, const Modules& modules = {}) {
        State state;
        give_modules (state, modules);
        const std::string ir = ir_of (state, code);
        auto programs        = impl (state).module_programs;
        programs.push_back (impl (state).programs.back().get());
        const auto binary = fs::temp_directory_path() / std::format ("lui-test-{:x}", std::random_device {}());
        compiler::build_binary (ir, binary, compiler::libraries (programs));
        const auto printed  = output_of ("'" + binary.string() + "'");
        const auto stressed = output_of ("LUI_GC_STRESS=1 '" + binary.string() + "'");
        fs::remove (binary);
        EXPECT_EQ (stressed, printed) << "collecting at every safe point changed what it printed";
        return printed;
    }

    // The message compiling `code` fails with
    std::string compile_error (std::string_view code) {
        State state;
        give_modules (state, {});
        try {
            ir_of (state, code);
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "";
    }
}

// A compiled program prints exactly what the interpreter does. The code can
// be followed by the Modules it imports.
#define EXPECT_SAME(...)                                             \
    do {                                                             \
        if (! have_clang())                                          \
            GTEST_SKIP() << "clang++ isn't installed";               \
        EXPECT_EQ (compiled (__VA_ARGS__), interpreted (__VA_ARGS__)); \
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

TEST (Compiler, Conditionals) {
    EXPECT_SAME (R"(
        var muted = false
        var level = 0.75
        print (if muted then 0.0 else level)
        function sign (x: int): int
            return if x < 0 then -1 elseif x > 0 then 1 else 0
        end
        print (sign (-5), sign (0), sign (9))
        print (if true then 1 else 1 % 0, if false then 1 % 0 else 2)
        var g: double = if muted then 0 else 0.5
        print (g)
        var name: string? = nil
        print (if name != nil then name else "none")
        name = "lui"
        var shown: string? = if muted then nil else name
        print (shown)
        function parity (n: int): string
            return "n is " .. if n % 2 == 0 then "even" else "odd"
        end
        print (parity (3), parity (4))
        var t: [int] = if muted then {} else { 1, 2, 3 }
        print (len (t))
    )");
}

TEST (Compiler, Modules) {
    const Modules modules {
        { "filters.biquad", R"(
            export type Coeffs = { b0: double, a1: double }
            var made = 0
            export function lowpass (cutoff: double): Coeffs
                made++
                return { b0 = cutoff, a1 = 0.5 }
            end
            export function count(): int return made end
            export var name = "biquad"
            print ("biquad runs first")
        )" },
        { "gain", R"(
            from filters.biquad import lowpass
            export function scaled (x: double): double return lowpass (x).b0 * 2 end
        )" },
    };
    EXPECT_SAME (R"(
        import filters.biquad
        import filters.biquad as bq
        from filters.biquad import Coeffs as C
        from gain import scaled
        var c: C = biquad.lowpass (0.25)
        var d: bq.Coeffs = bq.lowpass (0.5)
        print (c.b0, d.a1, bq.count(), biquad.name, scaled (0.5), bq.count())
    )",
                 modules);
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
        function bump() count = count + 1 if count < 3 then again() end end
        function again() bump() end
        bump()
        print (count)
    )");
}

TEST (Compiler, IntsBecomeDoubles) {
    EXPECT_SAME ("var g: double = 1 g = 2 print (g) function one(): double return 1 end print (one())");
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
    EXPECT_SAME ("function f(): int var i = 0 while true do i++ if i * i > 50 then return i end end end print (f())");
}

TEST (Compiler, CodeAfterAReturn) {
    EXPECT_SAME ("function f(): int if true then return 1 end return 2 end print (f()) if true then print (3) return end print (4)");
}

TEST (Compiler, NilAndBools) {
    EXPECT_SAME ("print (nil, true, false)");
}

TEST (Compiler, FunctionValues) {
    EXPECT_SAME (R"(
        function twice (f: (int) -> int, x: int): int return f (f (x)) end
        var square = function (n: int): int return n * n end
        print (twice (square, 3), twice (function (n: int): int return n + 1 end, 3))
        function make(): (int) -> int return function (x: int): int return x * 2 end end
        print (make() (4), make() == make(), square == square)
    )");
}

TEST (Compiler, ClosuresKeepTheirOwnState) {
    EXPECT_SAME (R"(
        function counter(): () -> int
            var count = 0
            return function(): int count = count + 1 return count end
        end
        var a = counter()
        var b = counter()
        a() a()
        print (a(), b(), a == b)
    )");
}

TEST (Compiler, ClosuresCaptureParametersAndShareCells) {
    EXPECT_SAME (R"(
        function f (a: int, b: int): () -> int return function(): int b = b + 1 return a + b end end
        var g = f (10, 1)
        g()
        print (g())
        function shared()
            var x = 1
            var get = function(): int return x end
            var set = function (v: int) x = v end
            x = 2
            print (get())
            set (3)
            print (x)
        end
        shared()
    )");
}

TEST (Compiler, ClosureInsideAClosure) {
    EXPECT_SAME (R"(
        function add (a: int): (int) -> (int) -> int
            return function (b: int): (int) -> int return function (c: int): int return a + b + c end end
        end
        print (add (1) (20) (300))
        function f(): int
            var n = 0
            var outer = function() var inner = function() n = n + 1 end inner() inner() end
            outer()
            outer()
            return n
        end
        print (f())
    )");
}

TEST (Compiler, EachLoopPassHasItsOwnVariables) {
    EXPECT_SAME (R"(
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
    )");
}

TEST (Compiler, LocalFunctions) {
    EXPECT_SAME (R"(
        function f(): (int) -> int
            function fact (n: int): int if n < 2 then return 1 end return n * fact (n - 1) end
            return fact
        end
        print (f() (10))
        function even_odd (n: int): bool
            var odd = function (n: int): bool return false end
            function even (n: int): bool if n == 0 then return true end return odd (n - 1) end
            odd = function (n: int): bool if n == 0 then return false end return even (n - 1) end
            return even (n)
        end
        print (even_odd (10), even_odd (7))
        function g()
            function h (n: int): int if n == 0 then return 1 end return h (n - 1) end
            var first = h
            h = function (n: int): int return 2 end
            print (first (0), first (1))
        end
        g()
    )");
}

TEST (Compiler, TopLevelBlockLocalsAreCaptured) {
    EXPECT_SAME (R"(
        var tick = function(): int return 0 end
        if true then
            var n = 0
            tick = function(): int n = n + 1 return n end
        end
        tick()
        print (tick())
    )");
}

TEST (Compiler, CapturedDoublesConvertInts) {
    EXPECT_SAME (R"(
        function f(): double
            var level: double = 1
            var set = function() level = 3 end
            set()
            return level
        end
        print (f())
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

TEST (Compiler, StringFunctions) {
    EXPECT_SAME (R"(
        var s = "héllo"
        print (substr (s, 0, 1), substr (s, 1, 3), substr (s, 3, len (s)), substr (s, 2, 2) == "", substr (s, 0, len (s)) == s)
        print (find (s, "l", 0), find (s, "l", 4), find (s, "l", 5), find (s, "z", 0), find (s, "", 6))
        print (byte (s, 0), byte (s, 1), byte (s, 2))
        print (char (104), char (233), char (8364), char (128512), char (233) == substr (s, 1, 3), len (char (128512)))
        print (next_char (s, 0), next_char (s, 1), next_char (s, 5), prev_char (s, 3), prev_char (s, 1), prev_char (s, 6))
    )");
}

TEST (Compiler, StringFunctionsCheckTheirRange) {
    EXPECT_SAME ("print (substr (\"abc\", 0, 2)) print (substr (\"abc\", 2, 1))");
    EXPECT_SAME ("print (substr (\"abc\", 0, 4))");
    EXPECT_SAME ("print (find (\"abc\", \"a\", 4))");
    EXPECT_SAME ("print (byte (\"abc\", 3))");
    EXPECT_SAME ("print (char (55296))");
    EXPECT_SAME ("print (next_char (\"abc\", 3))");
    EXPECT_SAME ("print (prev_char (\"abc\", 0))");
}

// Strings made one piece at a time, with a function called for an argument,
// so each string made has to be kept while the next is
TEST (Compiler, StringFunctionsBuildStrings) {
    EXPECT_SAME (R"(
        function at (i: int): int return i end
        var s = ""
        var i = 0
        while i < 200 do
            s = substr (s .. char (65 + i % 26), 0, at (len (s) + 1))
            i += 1
        end
        var reversed = ""
        var at_end = len (s)
        while at_end > 0 do
            var start = prev_char (s, at_end)
            reversed = reversed .. substr (s, start, at_end)
            at_end = start
        end
        print (len (s), substr (s, 0, 30), substr (reversed, 0, 30), find (s, "XYZ", at (50)))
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
        function lookup (n: int): int?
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
            print (lookup (i), or_zero (lookup (i)), name (i))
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
        function counter(): () -> int?
            var n = 0
            var last: int? = nil
            return function(): int?
                n++
                if n > 3 then last = nil else last = n end
                return last
            end
        end
        var next = counter()
        print (next(), next(), next(), next(), next())

        var label: string? = nil
        var big: double? = nil
        function set()
            label = "done"
            big = 7
        end
        set()
        print (label, big)

        function keep (v: int?): () -> int?
            return function(): int? return v end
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

TEST (Compiler, Arrays) {
    EXPECT_SAME (R"(
        var notes = { 60, 64, 67 }
        notes[0] = 62
        notes[len (notes)] = 72
        notes[1] += 1
        notes[2]++
        print (notes[0], notes[1], notes[2], notes[3], len (notes))
        var gains: [double] = { 1, 0.5 }
        gains[0] = 2
        print (gains[0], gains[1])
        var names = { "a", "b" }
        names[1] ..= "!"
        print (names[0], names[1])
        var flags = { true, false }
        print (flags[0], flags[1], flags[0] == flags[1])
        var empty: [int] = {}
        var i = 0
        while i < 100 do empty[len (empty)] = i * i i++ end
        print (len (empty), empty[0], empty[50], empty[99])
    )");
}

TEST (Compiler, ArraysOfOptionalsKeepNil) {
    EXPECT_SAME (R"(
        var a = { 1, nil, 3 }
        print (len (a), a[0], a[1], a[2])
        a[0] = nil
        a[len (a)] = nil
        print (len (a), a[0], a[3])
        var s: [string?] = { nil, "x" }
        print (s[0], s[1])
    )");
}

TEST (Compiler, IndexOutOfRange) {
    EXPECT_SAME ("var a = { 1, 2, 3 } print (a[2]) print (a[3])");
    EXPECT_SAME ("var a = { 1, 2, 3 } print (a[-1])");
    EXPECT_SAME ("var a = { 1, 2, 3 } a[4] = 0");
    EXPECT_SAME ("var a: [int] = {} a[0] += 1");
}

TEST (Compiler, NestedArrays) {
    EXPECT_SAME (R"(
        var grid = { { 1, 2 }, { 3, 4, 5 } }
        grid[1][2] = 50
        grid[0][len (grid[0])] = 9
        print (len (grid), len (grid[0]), len (grid[1]), grid[0][2], grid[1][2])
        var rows: [[double]] = { {}, { 1 } }
        rows[0][0] = 0.5
        print (rows[0][0], rows[1][0])
    )");
}

TEST (Compiler, Maps) {
    EXPECT_SAME (R"(
        var gains = { ["osc"] = 0.5, ["env"] = 1 }
        print (gains["osc"], gains["env"], gains["lfo"])
        gains["lfo"] = 2
        gains["osc"] += 1
        var key = "en" .. "v"
        print (gains["lfo"], gains["osc"], gains[key])
        var g = gains["none"]
        if g == nil then print ("no none") end
        var g2 = gains["lfo"]
        if g2 != nil then print (g2 * 2) end

        var squares = { [1] = 1, [2] = 4, [-3] = 9 }
        squares[100] = 10000
        print (squares[1], squares[2], squares[-3], squares[100], squares[0])
        var on = { [true] = "yes", [false] = "no" }
        print (on[true], on[false], on[1 < 2])
        var maybe: [string: int?] = { ["a"] = nil, ["b"] = 2 }
        print (maybe["a"], maybe["b"], maybe["c"])
        var empty: [string: [int]] = {}
        empty["x"] = { 1, 2 }
        var xs = empty["x"]
        if xs != nil then print (len (xs), xs[1]) end
    )");
}

TEST (Compiler, UpdatingAMissingKey) {
    EXPECT_SAME ("var m = { [\"a\"] = 1 } m[\"a\"] += 1 print (m[\"a\"]) m[\"b\"] += 1");
    EXPECT_SAME ("var m = { [1] = \"x\" } m[2] ..= \"y\"");
    EXPECT_SAME ("var m = { [1] = 1 } m[2] |= 1");
}

TEST (Compiler, RecordsThatNameThemselves) {
    EXPECT_SAME (R"(
        type Node = { value: int, children: [Node] }
        function sum (n: Node): int
            var total = n.value
            var i = 0
            while i < len (n.children) do
                total += sum (n.children[i])
                i += 1
            end
            return total
        end
        var root: Node = { value = 1, children = {} }
        var i = 0
        while i < 100 do
            root.children[len (root.children)] = { value = i, children = { { value = 1, children = {} } } }
            i += 1
        end
        print (sum (root), len (root.children))

        type Link = { name: string, next: Link? }
        var a: Link = { name = "a", next = nil }
        var b: Link = { name = "b", next = a }
        a.next = b
        var at: Link? = a
        var names = ""
        i = 0
        while i < 5 do
            var here = at
            if here != nil then
                names ..= here.name
                at = here.next
            end
            i += 1
        end
        print (names)
    )");
}

// Each place the compiler works from a type, with a record type that names
// itself, which it has to treat as a pointer without looking inside it
TEST (Compiler, RecordsThatNameThemselvesAreReferences) {
    EXPECT_SAME (R"(
        type Button = { label: string, clicks: int, on_click: ((Button) -> ())?, parent: Button? }
        function count (b: Button) b.clicks += 1 end
        var ok: Button = { label = "ok", clicks = 0, on_click = count, parent = nil }
        var cancel: Button = { label = "cancel", clicks = 0, on_click = nil, parent = ok }
        var click = ok.on_click
        if click != nil then
            click (ok)
        end
        print (ok.clicks, ok == cancel, ok == ok, cancel.parent == ok, ok.parent == nil)

        var by_name: [string: Button] = { ["ok"] = ok, ["cancel"] = cancel }
        var found = by_name["cancel"]
        if found != nil then
            print (found.label)
        end
        var maybe: Button? = nil
        print (maybe == nil)
        maybe = ok
        print (maybe == ok)
        function make (label: string, parent: Button?): Button
            return { label = label, clicks = 0, on_click = nil, parent = parent }
        end
        var row: [Button] = { make ("a", ok), make ("b", nil) }
        var p = row[0].parent
        if p != nil then
            print (p.label, len (row))
        end
    )");
}

// An object's fields are a record's, at fixed places, and each method is
// called directly
TEST (Compiler, Objects) {
    EXPECT_SAME (R"(
        class Voice
            freq: double = 440
            gain: double = 0.5
            notes: [int] = {}
            count: int = 0

            function init (freq: double, name: string)
                self.freq = freq
                self.notes[len (self.notes)] = len (name)
            end

            function play (n: int): Voice
                self.notes[len (self.notes)] = n
                self.count += 1
                return self
            end

            function total(): int
                var t = 0
                var i = 0
                while i < len (self.notes) do
                    t += self.notes[i]
                    i += 1
                end
                return t
            end
        end

        var v = Voice (220, "abc")
        v.play (4).play (5)
        v.gain *= 2
        print (v.freq, v.gain, v.count, v.total())
        var w = Voice (110, "")
        print (w.total(), len (w.notes), v == w, v == v)
        var maybe: Voice? = nil
        print (maybe)
        maybe = w
        if maybe != nil then
            print (maybe.freq)
        end
    )");
}

// A starting value runs for each object, in the order the fields are
// written, before init; a class without init is made with no arguments
TEST (Compiler, StartingValuesRunForEachObject) {
    EXPECT_SAME (R"(
        var made = 0
        function next (s: string): int
            made += 1
            print (s, made)
            return made
        end
        class Plain
            b: int = next ("b")
            a: int = next ("a")
            label: string = "plain " .. "one"
        end
        class Counted
            n: int = next ("n")
            function init()
                print ("init", self.n)
            end
        end
        var p = Plain()
        var q = Plain()
        print (p.a, p.b, q.a, q.b, p.label)
        var c = Counted()
        print (c.n, made)
    )");
}

// Objects that hold each other, a closure a method makes that keeps self,
// a field that holds a function, and a global only a method assigns
TEST (Compiler, ObjectsHoldObjects) {
    EXPECT_SAME (R"(
        var visits = 0
        class Node
            value: int = 0
            children: [Node] = {}
            parent: Node? = nil
            on_visit: (int) -> int = function (n: int): int return n end

            function add (child: Node)
                child.parent = self
                self.children[len (self.children)] = child
            end

            function sum(): int
                visits += 1
                var t = self.on_visit (self.value)
                var i = 0
                while i < len (self.children) do
                    t += self.children[i].sum()
                    i += 1
                end
                return t
            end

            function adder(): (int) -> ()
                return function (n: int) self.value += n end
            end
        end

        var root = Node()
        var i = 0
        while i < 100 do
            var c = Node()
            c.value = i
            root.add (c)
            i += 1
        end
        root.children[5].on_visit = function (n: int): int return n * 100 end
        print (root.sum(), visits, root.children[3].parent == root, root.parent == nil)
        var bump = root.adder()
        bump (7)
        bump (8)
        print (root.value)
    )");
}

TEST (Compiler, AClassFromAModule) {
    EXPECT_SAME (R"(
        import counters
        from counters import Counter
        var a = counters.Counter (5)
        var b = Counter (1)
        a.bump().bump()
        print (a.count, b.bump().count)
    )",
                 Modules { { "counters", R"(
        export class Counter
            count: int = 0
            function init (start: int) self.count = start end
            function bump(): Counter
                self.count += 1
                return self
            end
        end
    )" } });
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
            parts: [string] = {}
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
        class Dot : Shape
            r: double = 0.1
        end
    )";
}

// A subclass's object has its base's fields first, and each call runs the
// method the object's own class has
TEST (Compiler, Subclasses) {
    EXPECT_SAME (shapes + R"(
        var all: [Shape] = { Shape (1), Circle (2, 1), Ring (3, 2), Dot (4) }
        var i = 0
        while i < len (all) do
            print (all[i].describe(), all[i].x)
            i += 1
        end
        print (log)
        var r = Ring (5, 1)
        r.parts[0] = "a"
        r.inner += 0.25
        var s: Shape = r
        print (s.area(), s == r, s == all[0], r.inner, len (r.parts), r.x)
    )");
}

// A call is through the method table only where a class that extends the
// object's class overrides the method
TEST (Compiler, OnlyOverriddenMethodsAreCalledThroughATable) {
    State state;
    give_modules (state, {});
    const std::string ir = ir_of (state, shapes + R"(
        function f (s: Shape, r: Ring, d: Dot): string
            return s.describe() .. s.area() .. r.area() .. d.describe()
        end
    )");
    // Each table has the class's bases, nearest first, then its depth, then
    // its methods, which its objects point at
    EXPECT_NE (ir.find ("@lui.table.Ring = internal constant [6 x ptr] [ptr @lui.table.Ring, ptr @lui.table.Circle, ptr @lui.table.Shape, ptr inttoptr (i64 2 to ptr), ptr @lui.m.Ring.area, ptr @lui.m.Shape.describe]"), std::string::npos);
    EXPECT_NE (ir.find ("@lui.table.Dot = internal constant [5 x ptr] [ptr @lui.table.Dot, ptr @lui.table.Shape, ptr inttoptr (i64 1 to ptr), ptr @lui.m.Shape.area, ptr @lui.m.Shape.describe]"), std::string::npos);
    EXPECT_NE (ir.find ("store ptr getelementptr (ptr, ptr @lui.table.Ring, i64 4)"), std::string::npos);
    // s.describe() and d.describe() are direct, since nothing overrides
    // describe; s.area() goes through the table, and so does r.area(), but
    // super.area() in Ring's area is direct
    EXPECT_NE (ir.find ("call ptr @lui.m.Shape.describe("), std::string::npos);
    EXPECT_EQ (ir.find ("call ptr %"), std::string::npos);
    EXPECT_NE (ir.find ("call double @lui.m.Circle.area("), std::string::npos);
    EXPECT_NE (ir.find ("call double %"), std::string::npos);
}

// A class without subclasses or a base has no method table
TEST (Compiler, AClassOnItsOwnHasNoMethodTable) {
    State state;
    give_modules (state, {});
    const std::string ir = ir_of (state, "class Counter count: int = 0 function bump() self.count += 1 end end var c = Counter() c.bump()");
    EXPECT_EQ (ir.find ("lui.table"), std::string::npos);
}

TEST (Compiler, AClassExtendsAModulesClass) {
    EXPECT_SAME (R"(
        import geometry
        class Square : geometry.Shape
            side: double = 3
            override function area(): double return self.side * self.x end
        end
        print (geometry.doubled (Square()), geometry.doubled (geometry.Shape()))
    )",
                 Modules { { "geometry", R"(
        export class Shape
            x: double = 1
            function area(): double return 0 end
        end
        export function doubled (s: Shape): double return s.area() * 2 end
    )" } });
}

// `as` reads the object's method table: its depth first, so an object of a
// class higher up than the one named is never read past its bases
TEST (Compiler, AsConvertsToASubclass) {
    EXPECT_SAME (shapes + R"(
        function radius (s: Shape?): double
            var c = s as Circle
            if c != nil then return c.radius end
            return -1
        end
        var all: [Shape] = { Shape (1), Circle (2, 1), Ring (3, 2), Dot (4) }
        var i = 0
        while i < len (all) do
            print (radius (all[i]), all[i] as Ring != nil, all[i] as Dot != nil, all[i] as Circle == all[i])
            i += 1
        end
        print (radius (nil))
        var c: Circle = Ring (1, 4)
        var r = c as Ring
        if r != nil then print (r.inner) end

        # The value is worked out once
        var picked = 0
        function pick (n: int): Shape picked += 1 return all[n] end
        print (pick (2) as Ring != nil, picked)
    )");
}

TEST (Compiler, AsConvertsToAModulesClass) {
    EXPECT_SAME (R"(
        import geometry
        class Square : geometry.Shape
            side: double = 3
        end
        var shapes: [geometry.Shape] = { Square(), geometry.Shape(), geometry.Circle() }
        var i = 0
        while i < len (shapes) do
            print (geometry.round (shapes[i]), shapes[i] as Square != nil)
            i += 1
        end
    )",
                 Modules { { "geometry", R"(
        export class Shape
            x: double = 1
        end
        export class Circle : Shape
            r: double = 1
        end
        export function round (s: Shape): bool return s as Circle != nil end
    )" } });
}

// A field without a starting value is zero until init sets it, which it
// does before anything reads it
TEST (Compiler, InitSetsFieldsWithoutStartingValues) {
    EXPECT_SAME (R"(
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
            count: int
            function init (name: string, parent: Node, weight: int)
                super.init (name, parent)
                self.weight = weight
                self.count = 7
            end
        end
        var root = Node ("root", nil)
        var i = 0
        while i < 50 do
            var leaf = Leaf ("leaf" .. i, root, i)
            i += 1
        end
        var last = root.children[49] as Leaf
        if last != nil then print (last.name, last.weight, last.count, last.parent == root) end
        print (root.name, len (root.children))
    )");
}

namespace {
    const std::string clocks = R"(
        interface Clock
            function now(): double
            function at (beats: int): double
        end
        interface Timer
            function at (beats: int): double
            function now(): double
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
        class Wall
            hour: int = 3
        end
    )";
}

// An interface's value is the object, and a call through it runs the
// method of the object's own class
TEST (Compiler, Interfaces) {
    EXPECT_SAME (clocks + R"(
        class Metronome
            clock: Clock
            last: double = 0
            function init (clock: Clock) self.clock = clock end
            function due (interval: double): bool return self.clock.now() - self.last >= interval end
        end
        var all: [Clock] = { Steady(), Faster(), Fake (0.5), Steady() }
        var total = 0.0
        var i = 0
        while i < len (all) do
            total += all[i].at (4)
            print (all[i].now(), all[i] as Fake != nil, all[i] as Faster != nil, all[i] as Wall != nil, all[i] == all[0])
            i += 1
        end
        var named: [string: Clock] = { ["fake"] = Fake (2) }
        var found = named["fake"]
        if found != nil then print (found.now()) end
        var maybe: Clock? = nil
        print (maybe == nil, maybe as Fake)
        maybe = Faster()
        var timer: Timer = all[2]
        print (total, timer.at (1), Metronome (Fake (2)).due (1), Metronome (Steady()).due (2), maybe != nil)
        print (all[2] == all[2] as Fake, all[1] == all[2] as Fake, timer == all[2])
    )");
}

TEST (Compiler, AModulesInterface) {
    EXPECT_SAME (R"(
        import timing
        class Fake function now(): double return 0.5 end end
        var c: timing.Clock = Fake()
        print (timing.twice (c), timing.twice (timing.system()), c.now())
    )",
                 Modules { { "timing", R"(
        export interface Clock
            function now(): double
        end
        export function twice (c: Clock): double return c.now() * 2 end
        class System
            function now(): double return 10 end
        end
        export function system(): Clock return System() end
    )" } });
}

// The methods interfaces list come first in each method table, in the same
// places in every class's, and a call through an interface is direct when
// only one method can run
TEST (Compiler, InterfaceCallsAreDirectWhenOnlyOneMethodCanRun) {
    State state;
    give_modules (state, {});
    const std::string ir = ir_of (state, clocks + "function f (c: Clock): double return c.now() + c.at (1) end");
    EXPECT_NE (ir.find ("@lui.table.Steady = internal constant [6 x ptr] [ptr @lui.table.Steady, ptr inttoptr (i64 0 to ptr), ptr @lui.m.Steady.at, ptr @lui.m.Steady.now, ptr @lui.m.Steady.now, ptr @lui.m.Steady.at]"), std::string::npos);
    EXPECT_EQ (ir.find ("@lui.table.Wall"), std::string::npos);
    // Three classes run their own at, so it's found in the table; now is
    // Steady's or Fake's
    EXPECT_NE (ir.find ("call double %"), std::string::npos);

    State one;
    give_modules (one, {});
    const std::string direct = ir_of (one, "interface Clock function now(): double end class Steady function now(): double return 1 end end function f (c: Clock): double return c.now() end");
    EXPECT_NE (direct.find ("call double @lui.m.Steady.now("), std::string::npos);
    EXPECT_EQ (direct.find ("call double %"), std::string::npos);
}

TEST (Compiler, Records) {
    EXPECT_SAME (R"(
        type Voice = { freq: double, gain: double, name: string, on: bool, pan: double? }
        var v: Voice = { name = "lead", gain = 1, freq = 440, on = true, pan = nil }
        print (v.freq, v.gain, v.name, v.on, v.pan)
        v.freq = 220
        v.gain *= 2
        v.name ..= "!"
        v.pan = -1
        print (v.freq, v.gain, v.name, v.on, v.pan)
        var point = { x = 1, y = 2 }
        point.x += 10
        print (point.x, point["y"])
        var nested = { items = { 1, 2 }, inner = { depth = 3 } }
        nested.items[1] = 20
        print (nested.items[1], nested.inner.depth)
    )");
}

TEST (Compiler, RecordFieldsAreWorkedOutInOrder) {
    EXPECT_SAME (R"(
        function note (s: string): int print (s) return 0 end
        var r = { b = note ("b"), a = note ("a"), c = note ("c") }
        print (r.a, r.b, r.c)
    )");
}

TEST (Compiler, TablesInFunctionsAndClosures) {
    EXPECT_SAME (R"(
        type Voice = { freq: double, gain: double }
        function louder (v: Voice): Voice
            return { freq = v.freq, gain = v.gain * 2 }
        end
        var v = louder ({ freq = 440, gain = 0.5 })
        print (v.freq, v.gain)

        function sum (xs: [double]): double
            var total = 0.0
            var i = 0
            while i < len (xs) do total += xs[i] i++ end
            return total
        end
        print (sum ({ 1, 2, 3.5 }), sum ({}))

        function make(): () -> int
            var counts = { 0 }
            return function(): int counts[0]++ return counts[0] end
        end
        var next = make()
        print (next(), next(), next())

        var shared = { log = "" }
        function add (s: string) shared.log ..= s end
        add ("a") add ("b")
        print (shared.log)
    )");
}

TEST (Compiler, TablesCompareAsTheSameObject) {
    EXPECT_SAME (R"(
        var a = { 1 }
        var b = a
        var c = { 1 }
        print (a == b, a == c, a != c)
        var m: [string: int]? = nil
        print (m == nil)
        m = { ["k"] = 1 }
        if m != nil then print (m["k"]) end
    )");
}

// Each of these would read freed memory if a pointer the compiled code still
// needs weren't in its frame when a call collects
TEST (Compiler, PointersSurviveCalls) {
    EXPECT_SAME (R"(
        function make (s: string): string return s .. "!" end
        print ("left " .. make ("right"))
        print (make ("a") .. make ("b") .. make ("c"))
        var t = { make ("x"), make ("y") }
        var m = { [make ("k")] = make ("v") }
        var r = { a = make ("1"), b = make ("2") }
        print (t[0], t[1], m["k!"], r.a, r.b)
    )");
}

TEST (Compiler, AnElementReplacedWhileItsUpdated) {
    EXPECT_SAME (R"(
        var names = { "old" }
        function replace (): string
            names[0] = "new"
            return "!"
        end
        names[0] ..= replace ()
        print (names[0])
    )");
}

TEST (Compiler, GarbageIsCollectedAndCyclesAreFreed) {
    EXPECT_SAME (R"(
        function rows (n: int): [[int]]
            var all: [[int]] = {}
            var shared = { 0 }
            var i = 0
            while i < n do
                all[len (all)] = { i, i * i }
                all[len (all)] = shared
                i++
            end
            shared[0] = n
            return all
        end
        var total = 0
        var pass = 0
        while pass < 50 do
            var r = rows (20)
            total += r[39][0] + r[38][1]
            pass++
        end
        print (total)

        function looping (): () -> int
            var count = 0
            function again (): int
                count++
                if count < 5 then return again () end
                return count
            end
            return again
        end
        var f = looping ()
        print (f ())
    )");
}

TEST (Compiler, CapturedPointersAndCellsSurvive) {
    EXPECT_SAME (R"(
        function make (): (string) -> string
            var log = ""
            var tags = { "a" }
            return function (s: string): string
                log = log .. s .. tags[0]
                tags[len (tags)] = s
                return log
            end
        end
        var add = make ()
        var i = 0
        while i < 20 do add ("x" .. i) i++ end
        print (add ("end"))
    )");
}

TEST (Compiler, WhatItCantCompileYet) {
    EXPECT_EQ (compile_error ("from testlib import half print (half (1.0))"), "error:1:38 the compiler can't compile 'half', a built-in module's function, yet");
}

TEST (Compiler, CFunctions) {
    constexpr std::string_view libm = R"(
        extern
            function floor (x: double): double
            function pow (x: double, y: double): double
            function ldexp (x: double, e: int): double
            function llabs (x: int): int
            function fmax (a: double, b: double): double
        end
    )";
    EXPECT_SAME (std::string (libm) + "print (floor (2.75), pow (2, 10), ldexp (1.5, 4), llabs (-42), fmax (1, 2.5))");
    EXPECT_SAME (std::string (libm) + R"(
        var total = 0.0
        var i = 0
        while i < 1000 do
            total += floor (i * 0.5)
            i++
        end
        print (total)
    )");
    EXPECT_SAME ("extern export function floor (x: double): double end import m print (m.f (2.5), floor (3.5))", Modules { { "m", "extern export function floor (x: double): double end export function f (x: double): double return floor (x) end" } });
}

TEST (Compiler, CFunctionsInALibrary) {
    // Linked by its path, so the binary finds it in its folder when it runs
    const std::string block = "extern \"" LUI_TEST_LIBRARY "\" function add (a: int, b: int): int = \"lui_library_add\" function lui_library_scale (x: double, times: int): double end ";
    EXPECT_SAME (block + "print (add (2, 3), lui_library_scale (1.5, 4))");
    EXPECT_SAME ("import m print (m.add (1, 2))", Modules { { "m", "extern \"" LUI_TEST_LIBRARY "\" export function add (a: int, b: int): int = \"lui_library_add\" end" } });
}

TEST (Compiler, OpaqueTypesAndStrings) {
    const std::string block = "extern \"" LUI_TEST_LIBRARY "\" " R"(
        type Counter
        function counter_new (name: string): Counter = "lui_library_counter_new"
        function counter_add (counter: Counter, n: int) = "lui_library_counter_add"
        function counter_total (counter: Counter): int = "lui_library_counter_total"
        function counter_name (counter: Counter): string = "lui_library_counter_name"
        function counter_free (counter: Counter) = "lui_library_counter_free"
        function no_counter(): Counter? = "lui_library_no_counter"
        function maybe (give: bool): string? = "lui_library_maybe"
        function length (text: string?): int = "lui_library_length"
    end
    extern
        function strlen (text: string): int
    end
    )";
    EXPECT_SAME (block + R"(
        var c = counter_new ("beats")
        counter_add (c, 3)
        counter_add (c, 4)
        var same = c
        var other = counter_new ("other")
        print (counter_name (c), counter_total (c), c == same, c == other, c != other)
        counter_free (c)
        counter_free (other)
    )");
    EXPECT_SAME (block + "print (no_counter(), maybe (true), maybe (false), length (nil), length (\"four\"))");
    EXPECT_SAME (block + "var c = no_counter() if c == nil then print (\"none\") end");
    // A literal, the empty string, and strings made while running all end with '\0'
    EXPECT_SAME (block + "var a = \"ab\" var n = 12 print (strlen (\"hello\"), strlen (\"\"), strlen (a .. \"cd\"), strlen (a .. n), length (a .. \"!\"))");
    // Kept in tables and closures, which the collector looks inside, but not inside a pointer
    EXPECT_SAME (block + R"(
        var counters: [Counter] = { counter_new ("a"), counter_new ("b") }
        var first = counters[0]
        var total = function(): int return counter_total (first) end
        counter_add (first, 5)
        print (total(), counter_name (counters[1]))
    )");
}

TEST (Compiler, NullWhereTheResultIsntOptional) {
    EXPECT_SAME ("extern \"" LUI_TEST_LIBRARY "\" type Counter function lui_library_no_counter(): Counter end print (1) lui_library_no_counter()");
}

namespace {
// The test library's things: freeing one prints "freed" and its number
const std::string things = "extern \"" LUI_TEST_LIBRARY "\" type Thing "
                           "function thing (n: int): Thing = \"lui_library_thing\" "
                           "function free_thing (t: Thing) = \"lui_library_free_thing\" end "
                           "function tick() var s = \"a\" .. 1 end ";

// What a compiled program prints when the collector collects at every safe
// point, so it frees a thing as soon as nothing refers to it
std::string collecting_always (const std::string& code) {
    State state;
    const std::string ir = ir_of (state, code);
    auto programs        = impl (state).module_programs;
    programs.push_back (impl (state).programs.back().get());
    const auto binary = fs::temp_directory_path() / std::format ("lui-test-{:x}", std::random_device {}());
    compiler::build_binary (ir, binary, compiler::libraries (programs));
    const auto printed = output_of ("LUI_GC_STRESS=1 '" + binary.string() + "'");
    fs::remove (binary);
    return printed;
}
} // namespace

TEST (Compiler, GcFreesWhatsLeftWhenTheProgramEnds) {
    if (! have_clang())
        GTEST_SKIP() << "clang++ isn't installed";
    EXPECT_EQ (compiled (things + "var t = gc (thing (1), free_thing) print (\"end\")"), "end\nfreed 1\n");
}

TEST (Compiler, GcWithNilTakesItBack) {
    if (! have_clang())
        GTEST_SKIP() << "clang++ isn't installed";
    EXPECT_EQ (compiled (things + "var t = gc (thing (2), free_thing) free_thing (gc (t, nil)) print (\"end\")"), "freed 2\nend\n");
    EXPECT_EQ (compiled (things + "var t: Thing? = nil print (gc (t, free_thing))"), "nil\n");
}

TEST (Compiler, GcFreesAPointerNothingRefersTo) {
    if (! have_clang())
        GTEST_SKIP() << "clang++ isn't installed";
    // A loop that makes a string, where each call to tick is a safe point
    const std::string loop = " var i = 0 while i < 3 do tick() i++ end print (\"end\")";
    EXPECT_EQ (collecting_always (things + "gc (thing (3), free_thing)" + loop), "freed 3\nend\n");
    // Kept by a global, a local, an array, a map, a record, a closure and a cell
    EXPECT_EQ (collecting_always (things + "var t = gc (thing (4), free_thing)" + loop), "end\nfreed 4\n");
    EXPECT_EQ (collecting_always (things + "function f() var t = gc (thing (5), free_thing)" + loop + " end f()"), "end\nfreed 5\n");
    EXPECT_EQ (collecting_always (things + "function f() var a: [Thing] = { gc (thing (6), free_thing) }" + loop + " end f()"), "end\nfreed 6\n");
    EXPECT_EQ (collecting_always (things + "function f() var m: [string: Thing] = { [\"a\"] = gc (thing (7), free_thing) }" + loop + " end f()"), "end\nfreed 7\n");
    EXPECT_EQ (collecting_always (things + "function f() var r = { t = gc (thing (8), free_thing) }" + loop + " end f()"), "end\nfreed 8\n");
    EXPECT_EQ (collecting_always (things + "function f(): () -> Thing var t = gc (thing (9), free_thing) return function(): Thing return t end end "
                                           "function g() var h = f()" + loop + " end g()"),
               "end\nfreed 9\n");
    EXPECT_EQ (collecting_always (things + "function f() var t = gc (thing (10), free_thing) var keep = function() t = t end" + loop + " end f()"), "end\nfreed 10\n");
    // Once the function that held it returns, nothing does
    EXPECT_EQ (collecting_always (things + "function f() var t = gc (thing (11), free_thing) end f()" + loop), "freed 11\nend\n");
}

TEST (Compiler, CTypes) {
    const std::string block = "extern \"" LUI_TEST_LIBRARY "\" " R"(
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
    end
    extern
        function strcmp (a: string, b: string): int32
        function sinf (x: float): float
        type Text
        function strdup (text: string): Text?
        function free (p: pointer?)
    end
    )";
    EXPECT_SAME (block + "print (lui_library_negate32 (5), lui_library_negate32 (-7), lui_library_uint32_max())");
    EXPECT_SAME (block + "var big = 4294967296 print (lui_library_widen32 (big + 5), lui_library_widen32 (2147483648), lui_library_widen_u32 (-1))");
    EXPECT_SAME (block + "var x = 5 print (lui_library_halve (3.0), lui_library_halve (x), lui_library_floats (1.5, 2.0, 3.25), lui_library_halve (0.2) == 0.1)");
    EXPECT_SAME (block + "print (strcmp (\"a\", \"b\") < 0, strcmp (\"same\", \"same\"), sinf (0.0))");
    EXPECT_SAME (block + "var t = strdup (\"x\") free (t) var kept = gc (strdup (\"y\"), free) print (\"freed\")");
    EXPECT_SAME (block + "var n = 255 print (lui_library_negate8 (5), lui_library_negate8 (-128), lui_library_uint16_max(), lui_library_widen8 (n), lui_library_widen8 (n + 8), lui_library_widen_u16 (-1))");
    EXPECT_SAME (block + R"(
        var samples: [float] = { 0.5, 1, 2.25 }
        print (lui_library_sum_floats (samples, len (samples)))
        lui_library_ramp (samples, 3)
        print (samples[0], samples[1], samples[2])
        var shorts: [int16] = { 1000, -2000, 30000 }
        print (lui_library_sum_int16 (shorts, len (shorts)))
        var bytes: [uint8] = { 0, 0, 0, 0 }
        lui_library_fill_bytes (bytes, 3, 255)
        print (bytes[0], bytes[2], bytes[3])
    )");
    EXPECT_SAME (block + R"(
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
    )");
}

TEST (Compiler, FixedArrays) {
    EXPECT_SAME (R"(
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
)");
    EXPECT_SAME ("var a: [int, 2] print (a[2])");
}

TEST (Compiler, Structs) {
    const std::string block = "extern \"" LUI_TEST_LIBRARY "\" " R"(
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
    end
    )";
    EXPECT_SAME (block + R"(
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
)");
    EXPECT_SAME ("extern struct S name: string end end var s: S print (s.name)");
    EXPECT_SAME ("extern type T struct S t: T? u: pointer? end end var s: S print (s.t, s.u)");
}

TEST (Compiler, ArraysOfStructsAndPointers) {
    EXPECT_SAME ("extern \"" LUI_TEST_LIBRARY "\" " R"(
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
    end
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
)");
    EXPECT_SAME ("extern struct P x: int32 end end var held: [P*, 2] print (held[1])");
}

TEST (Compiler, CFunctionAddresses) {
    EXPECT_SAME ("extern \"" LUI_TEST_LIBRARY "\" " R"(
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
    end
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
)");
    EXPECT_SAME ("extern struct S f: (int) -> int end end var s: S print (s.f (1))");
}

TEST (Compiler, PluginThroughItsDescriptor) {
    EXPECT_SAME ("extern \"" LUI_TEST_LIBRARY "\" " R"(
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
    end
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
)");
}

TEST (Compiler, Callbacks) {
    const std::string block = "extern \"" LUI_TEST_LIBRARY "\" " R"(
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
    end
)";
    EXPECT_SAME (block + R"(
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
)");
    if (! have_clang())
        GTEST_SKIP() << "clang++ isn't installed";
    // Collecting at every safe point, inside callbacks too
    EXPECT_EQ (collecting_always (block + R"(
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
)"), "300\t2\n2.5\ntrue\n5\n-1\nfalse\ttrue\n1:0.5:none 2:1.0:even \n4\n13\n");
    // C refers to a function weakly: once nothing in Lui does, a collection
    // frees it, and C calling it does nothing
    const std::string adders = R"(
        function tick() var s = "a" .. 1 end
        function keep_adder (k: int)
            lui_library_keep (function (n: int, half: double, name: string?) print (k + n) end)
        end
        function adder (k: int): (int, double, string?) -> ()
            return function (n: int, half: double, name: string?) print (k + n) end
        end
    )";
    EXPECT_EQ (collecting_always (block + adders + "keep_adder (10) lui_library_fire (1) tick() lui_library_fire (2) var held = adder (100) lui_library_keep (held) tick() lui_library_fire (3)"), "11\n103\n");
}

TEST (Compiler, CArrays) {
    EXPECT_SAME ("var f: [float] = { 0.1 } print (f[0] == 0.1, f[0])");
    EXPECT_SAME ("var b: [uint8] = { 300, -1 } var c: [int8] = { 255 } print (b[0], b[1], c[0])");
    EXPECT_SAME ("var s: [int16] = { 32767 } s[0] += 1 var u: [uint32] = { -1 } print (s[0], u[0])");
    EXPECT_SAME ("var f: [float] = {} f[0] = 3 f[1] = 1.5 var i = 0 while i < 100 do f[len (f)] = i i += 1 end print (len (f), f[0], f[1], f[101])");
}

TEST (Compiler, LibrariesAreEachNamedOnce) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    State state;
    const Program& program = impl (state).load ("extern \"" LUI_TEST_LIBRARY "\" function lui_library_add (a: int, b: int): int end "
                                                "extern function floor (x: double): double end "
                                                "extern \"" LUI_TEST_LIBRARY "\" function lui_library_scale (x: double, times: int): double end");
    EXPECT_EQ (compiler::libraries (std::vector<const Program*> { &program }), std::vector<std::string> { LUI_TEST_LIBRARY });
}

TEST (Compiler, ACFunctionIsDeclaredOnceWhereItsCalled) {
    State state;
    // lui_test_and is in ffi_test.cpp, so it's found while compiling
    const std::string ir = ir_of (state, "extern function floor (x: double): double function lui_test_and (a: bool, b: bool): bool function llabs (x: int): int end "
                                         "print (floor (1.0), floor (2.0), lui_test_and (true, false))");
    const auto count = [&] (std::string_view text) {
        std::size_t n = 0;
        for (auto at = ir.find (text); at != std::string::npos; at = ir.find (text, at + 1))
            ++n;
        return n;
    };
    EXPECT_EQ (count ("declare double @\"floor\"(double)\n"), 1u);
    // C sees a bool as a byte holding 0 or 1
    EXPECT_EQ (count ("declare zeroext i1 @\"lui_test_and\"(i1 zeroext, i1 zeroext)\n"), 1u);
    EXPECT_EQ (count ("llabs"), 0u);
}

TEST (Compiler, BuiltInModuleConstants) {
    EXPECT_SAME ("import testlib print (testlib.size, testlib.rate, testlib.on, testlib.size * 2)");
    EXPECT_SAME ("from testlib import rate var r: double = rate / 2 print (r)");
}

TEST (Compiler, MathModule) {
    std::ifstream file { fs::path (LUI_MODULES_DIR) / "math.lui" };
    std::ostringstream source;
    source << file.rdbuf();
    EXPECT_SAME (R"(import math
print (math.sin (math.pi / 2), math.cos (0.0), math.atan2 (1.0, 1.0) * 4)
print (math.pow (2, 10), math.sqrt (2.0), math.cbrt (27.0), math.hypot (3.0, 4.0))
print (math.exp (0.0), math.exp2 (10.0), math.log (math.e), math.log2 (8.0), math.log10 (1000.0))
print (math.floor (-2.5), math.ceil (-2.5), math.round (-2.5), math.trunc (-2.5))
print (math.round_int (2.5), math.round_int (-2.5), math.floor_int (-2.5), math.ceil_int (-2.5), math.trunc_int (-2.7))
print (math.abs (-3.5), math.abs_int (-7), math.min (1.5, 2.0), math.max (1.5, 2.0), math.min_int (3, -4), math.max_int (3, -4))
print (math.clamp (5.0, 0.0, 1.0), math.clamp (-1.0, 0.0, 1.0), math.lerp (10.0, 20.0, 0.25), math.tau / math.pi)
print (math.asin (1.0) * 2, math.acos (-1.0), math.atan (1.0) * 4, math.tan (0.0), math.sinh (0.0), math.cosh (0.0), math.tanh (0.0))
)", Modules { { "math", source.str() } });
}
