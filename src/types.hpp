// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ctype.hpp"

namespace lui {

struct Type;

/** A type, as the type checker sees it. Each one is made by a TypeTable,
    which makes only one of each, so two types are the same exactly when
    they're the same pointer. */
using TypeRef = const Type*;

struct Type {
    enum Kind : uint8_t {
        none,     // what a call to a function that returns no value gives: not a value at all
        nil,      // the type of the literal `nil`, which only an optional can hold
        boolean,  // bool
        integer,  // int
        real,     // double
        string,   // string
        optional, // T?: items[0] is T
        array,    // [T]: items[0] is T, and storage how its elements are stored
        fixed,    // [T, N]: the same, with length N, stored in its variable
        map,      // [K: V]: items[0] is K and items[1] is V
        record,   // { a: A, b: B }: fields sorted by name, with their types in items
        function, // (A, B) -> R: the parameters in items, and the result
        builtin,  // a built-in function the checker knows by name, such as print
        opaque    // a pointer from C that Lui code passes around but never looks inside, declared with `type` in an extern block
    };

    Kind kind;
    std::vector<TypeRef> items {};
    std::vector<std::string> fields {}; // for record
    TypeRef result { nullptr };         // for function: the result, or the none type
    std::string name {};                // for builtin, and for opaque: its global name, such as lilv.World in a module
    CType storage { CType::same };      // for array and fixed: one of C's types, as in [float], whose elements C can read;
                                        // items[0] is then the int or double Lui code sees
    std::size_t length { 0 };           // for fixed: how many elements

    bool is_number() const noexcept { return kind == integer || kind == real; }

    /** For fixed: how many bytes its elements take, together. */
    std::size_t bytes() const noexcept { return length * c_size (storage); }
};

/** Makes types, one of each. A state keeps one for as long as it exists,
    since the types of its globals live in it. */
class TypeTable {
public:
    TypeTable() {
        _none    = make ({ Type::none });
        _nil     = make ({ Type::nil });
        _boolean = make ({ Type::boolean });
        _integer = make ({ Type::integer });
        _real    = make ({ Type::real });
        _string  = make ({ Type::string });
    }

    TypeTable (const TypeTable&)            = delete;
    TypeTable& operator= (const TypeTable&) = delete;

    TypeRef none() const noexcept { return _none; }
    TypeRef nil() const noexcept { return _nil; }
    TypeRef boolean() const noexcept { return _boolean; }
    TypeRef integer() const noexcept { return _integer; }
    TypeRef real() const noexcept { return _real; }
    TypeRef string() const noexcept { return _string; }

    /** T?. An optional of an optional is the same optional: T?? is T?. */
    TypeRef optional (TypeRef type) {
        if (type->kind == Type::optional)
            return type;
        return make ({ Type::optional, { type } });
    }

    TypeRef array (TypeRef element) { return make ({ Type::array, { element } }); }

    /** An array of one of C's types, such as [float]: Lui code sees each
        element as an int or a double, and it's stored as C stores it. */
    TypeRef array (CType storage) {
        Type type { Type::array, { c_is_int (storage) ? _integer : _real } };
        type.storage = storage;
        return make (std::move (type));
    }
    TypeRef map (TypeRef key, TypeRef value) { return make ({ Type::map, { key, value } }); }

    /** A fixed-size array, [T, N]: `length` elements of an int or a double,
        or of one of C's number types when `storage` isn't CType::same. */
    TypeRef fixed (TypeRef element, CType storage, std::size_t length) {
        Type type { Type::fixed, { storage == CType::same ? element : c_is_int (storage) ? _integer
                                                                                         : _real } };
        type.storage = storage;
        type.length  = length;
        return make (std::move (type));
    }

    /** A record with these fields, in any order: they're sorted by name, so
        the same fields always make the same type. */
    TypeRef record (std::vector<std::pair<std::string, TypeRef>> fields) {
        std::sort (fields.begin(), fields.end());
        Type type { Type::record };
        for (auto& [name, field] : fields) {
            type.fields.push_back (std::move (name));
            type.items.push_back (field);
        }
        return make (std::move (type));
    }

    /** A function type. `result` is none() for a function that returns no value. */
    TypeRef function (std::vector<TypeRef> params, TypeRef result) {
        return make ({ Type::function, std::move (params), {}, result });
    }

    TypeRef builtin (std::string name) {
        return make ({ Type::builtin, {}, {}, nullptr, std::move (name) });
    }

    /** The opaque type with this global name. Each name is a different
        type, so a World can't be given where a Plugin is expected, even
        though both are pointers. */
    TypeRef opaque (std::string name) {
        return make ({ Type::opaque, {}, {}, nullptr, std::move (name) });
    }

    /** How a type is written: `int`, `string?`, `[int]`, `[string: int]`,
        `{ a: int, b: string }` or `(int, double) -> bool`. */
    static std::string describe (TypeRef type) {
        switch (type->kind) {
            case Type::none:
                return "no value";
            case Type::nil:
                return "nil";
            case Type::boolean:
                return "bool";
            case Type::integer:
                return "int";
            case Type::real:
                return "double";
            case Type::string:
                return "string";
            case Type::optional: {
                // A function type is put in brackets, or the ? would be its result's
                const auto inner = describe (type->items[0]);
                return type->items[0]->kind == Type::function ? "(" + inner + ")?" : inner + "?";
            }
            case Type::array:
                return "[" + (type->storage != CType::same ? std::string (c_name (type->storage)) : describe (type->items[0])) + "]";
            case Type::fixed:
                return "[" + (type->storage != CType::same ? std::string (c_name (type->storage)) : describe (type->items[0])) + ", " + std::to_string (type->length) + "]";
            case Type::map:
                return "[" + describe (type->items[0]) + ": " + describe (type->items[1]) + "]";
            case Type::record: {
                std::string text = "{ ";
                for (std::size_t i = 0; i < type->fields.size(); ++i)
                    text += (i > 0 ? ", " : "") + type->fields[i] + ": " + describe (type->items[i]);
                return text + " }";
            }
            case Type::function: {
                std::string text = "(";
                for (std::size_t i = 0; i < type->items.size(); ++i)
                    text += (i > 0 ? ", " : "") + describe (type->items[i]);
                return text + ") -> " + (type->result->kind == Type::none ? "()" : describe (type->result));
            }
            case Type::builtin:
                return "the built-in function " + type->name;
            case Type::opaque:
                return type->name;
        }
        return {};
    }

private:
    TypeRef _none, _nil, _boolean, _integer, _real, _string;

    // Every type made, by its description, which is different for every
    // different type. A type is made from types already made, so describing
    // it only describes those.
    std::unordered_map<std::string, std::unique_ptr<const Type>> _types;

    TypeRef make (Type type) {
        auto key = describe (&type);
        if (type.kind == Type::builtin)
            key = "builtin " + type.name;
        else if (type.kind == Type::opaque)
            key = "opaque " + type.name;
        auto [it, added] = _types.try_emplace (std::move (key));
        if (added)
            it->second = std::make_unique<const Type> (std::move (type));
        return it->second.get();
    }
};

} // namespace lui
