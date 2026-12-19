#pragma once

#include <string>
#include <unordered_map>

#include "syntaxtree.hpp"
#include "types.hpp"

namespace lui {

/** Works out the type of every expression in a program before it runs, and
    reports the first place where types don't fit together, as an error
    std::runtime_error whose message starts with its line and column.

    It runs after the resolver, and only reads the syntax tree, apart from
    marking where an int has to become a double while running.

    Tables aren't checked yet: code that makes or uses one is an error. */
namespace checker {

/** What a state knows about types between programs: the type of every
    global variable, and the types declared with `type`. Checking a program
    adds to it only if the whole program checks without errors. */
struct Globals {
    std::unordered_map<std::string, TypeRef> variables;
    std::unordered_map<std::string, TypeRef> names;
};

/** Checks a whole program. */
void check (const Program& program, TypeTable& types, Globals& globals);

/** Checks an expression run on its own, at the top level, and returns its
    type: TypeTable::none() if it's a call that gives no value. */
TypeRef check (const Expr& expr, TypeTable& types, const Globals& globals);

} // namespace checker

} // namespace lui
