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

TEST (Compiler, WhatItCantCompileYet) {
    EXPECT_EQ (compile_error ("print (\"hi\")"), "error:1:8 the compiler can't compile a string yet");
    EXPECT_EQ (compile_error ("var f = function (x: int): int return x end"), "error:1:1 the compiler can't compile a value of type (int) -> int yet");
    EXPECT_EQ (compile_error ("var x: int? = nil"), "error:1:1 the compiler can't compile a value of type int? yet");
}
