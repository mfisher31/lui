// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "builtins.hpp"
#include "syntaxtree.hpp"
#include "types.hpp"

namespace lui {

/** Works out the type of every expression in a program before it runs, and
    reports the first place where types don't fit together, as an error
    std::runtime_error whose message starts with its line and column.

    It runs after the resolver, and only reads the syntax tree, apart from
    recording types and marking what the engines need while running: where
    an int has to become a double, and which tables are arrays. */
namespace checker {

/** What a state knows about types between programs: the type of every
    global variable, and the types declared with `type`. Checking a program
    adds to it only if the whole program checks without errors. */
struct Globals {
    std::unordered_map<std::string, TypeRef> variables;
    std::unordered_map<std::string, TypeRef> names;

    // Built-in modules' functions and constants, by global name, such as
    // math.floor. A function has one overload for each type it's listed
    // with, and its variable's type is Type::builtin.
    struct Overload {
        const BuiltinFunction* function;
        TypeRef type;
    };
    std::unordered_map<std::string, std::vector<Overload>> functions;
    std::unordered_map<std::string, const Value*> constants;

    // Functions written in C, declared with `extern`, by global name
    std::unordered_map<std::string, const ExternFunction*> externs;

    // Classes, by global name: each one's declaration, the types of its
    // methods, in the order the declaration lists them, each with self as
    // its first parameter, and its method table
    struct Class {
        // A method an object of the class has: which class's method it is,
        // which of that class's methods, and its type
        struct Slot {
            const ClassDecl* owner;
            std::size_t method;
            TypeRef type;
        };
        const ClassDecl* node;
        std::vector<TypeRef> methods;
        // Every method but init that an object of the class has: the ones
        // the class it extends has, at the same positions, each replaced by
        // the class's own override, then the class's new ones
        std::vector<Slot> table {};
    };
    std::unordered_map<std::string, Class> classes;
};

/** Checks a whole program. */
void check (const Program& program, TypeTable& types, Globals& globals);

/** Checks an expression run on its own, at the top level, and returns its
    type: TypeTable::none() if it's a call that gives no value. */
TypeRef check (const Expr& expr, TypeTable& types, const Globals& globals);

/** The type a written type means, with the type names in `globals`. */
TypeRef resolve_type (const TypeExpr& written, TypeTable& types, const Globals& globals);

} // namespace checker

} // namespace lui
