// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <span>

#include "builtins.hpp"
#include "stateimpl.hpp"

namespace lui {

// A built-in module for tests: overloads, conversions, constants and a
// function with no result
inline BuiltinModule test_builtin_module() {
    return {
        "testlib",
        {
            { "twice", "(int) -> int", +[] (State::Impl&, std::span<const Value> args) -> Value { return args[0].as_int() * 2; } },
            { "twice", "(double) -> double", +[] (State::Impl&, std::span<const Value> args) -> Value { return args[0].as_double() * 2; } },
            { "half", "(double) -> double", +[] (State::Impl&, std::span<const Value> args) -> Value { return args[0].as_double() / 2; } },
            { "pick", "(int, double) -> int", +[] (State::Impl&, std::span<const Value>) -> Value { return int64_t { 1 }; } },
            { "pick", "(double, int) -> int", +[] (State::Impl&, std::span<const Value>) -> Value { return int64_t { 2 }; } },
            { "floor", "(double) -> double", +[] (State::Impl&, std::span<const Value> args) -> Value { return std::floor (args[0].as_double()); } },
            { "note", "(int) -> ()", +[] (State::Impl& state, std::span<const Value> args) -> Value {
                 state.output.get() << args[0].as_int() << "\n";
                 return Value();
             } },
        },
        {
            { "size", Value (int64_t { 64 }) },
            { "rate", Value (48000.0) },
            { "on", Value (true) },
        },
    };
}

} // namespace lui
