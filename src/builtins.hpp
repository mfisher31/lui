// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <span>
#include <string>
#include <vector>

#include "value.hpp"

namespace lui {

/** A function in a built-in module, written in C++. Scripts call it like
    any other function, after importing its module.

    A module can list the same name more than once, each time with a
    different type, to overload it: the type checker picks the one whose
    parameters the arguments fit, preferring one they fit exactly to one
    they fit after an int becomes a double. A built-in function can only
    be called: it isn't a value, so it can't be stored or passed.

    Compiled programs can't call built-in functions yet: they'll call a C
    symbol for each one, once the compiler's runtime is a library that
    programs link. */
struct BuiltinFunction {
    /** Its name in its module, such as floor for math.floor. */
    std::string name;

    /** Its type, written as in Lui: "(double) -> double". */
    std::string type;

    /** Runs it in the interpreter. The arguments have the types `type`
        gives, with every int already converted where a double is expected. */
    Value (*call) (State::Impl&, std::span<const Value> args);
};

/** A value in a built-in module that never changes, such as math.pi. It
    has to be a bool, an int or a double. */
struct BuiltinConstant {
    std::string name;
    Value value;
};

/** A module written in C++. Code imports it by name, as it does a module
    written in Lui, and no file can have its name. */
struct BuiltinModule {
    std::string name; // such as math
    std::vector<BuiltinFunction> functions;
    std::vector<BuiltinConstant> constants;
};

/** The built-in modules every state has. Defined in library.cpp. */
std::vector<BuiltinModule> standard_library();

} // namespace lui
