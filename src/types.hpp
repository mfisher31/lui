// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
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
        none,      // what a call to a function that returns no value gives: not a value at all
        nil,       // the type of the literal `nil`, which only an optional can hold
        boolean,   // bool
        integer,   // int
        real,      // double
        string,    // string
        optional,  // T?: items[0] is T
        array,     // [T]: items[0] is T, and storage how its elements are stored
        fixed,     // [T, N]: the same, with length N, stored in its variable
        map,       // [K: V]: items[0] is K and items[1] is V
        record,    // { a: A, b: B }: fields sorted by name, with their types in items;
                   // with a name, a record type that names itself, which only it matches
        function,  // (A, B) -> R: the parameters in items, and the result
        builtin,   // a built-in function the checker knows by name, such as print
        opaque,    // a pointer from C that Lui code passes around but never looks inside, declared with `type` in an extern block;
                   // or with items[0] a struct, S*: a pointer to one, whose fields are read and written through it;
                   // or with a result, a C function's address: its parameters in items and how C takes each in c_fields,
                   // and how C gives its result in storage
        c_struct,  // a struct declared with `struct` in an extern block, stored in its variable: fields as for record,
                   // with how C stores each in c_fields and where in offsets
        object,    // an object of the class `name`: its fields in the order they're written, with their types in items,
                   // the class it extends's fields first
        interface_ // the interface `name`, which any object with its methods can be used as; named with a _, since
                   // `interface` is a macro in some of Windows' headers
    };

    Kind kind;
    std::vector<TypeRef> items {};
    std::vector<std::string> fields {}; // for record
    TypeRef result { nullptr };         // for function: the result, or the none type
    std::string name {};                // for builtin, opaque, c_struct, object and a named record: its global name, such as lilv.World in a module
    CType storage { CType::same };      // for array and fixed: one of C's types, as in [float], whose elements C can read,
                                        // with items[0] the int or double Lui code sees; or pointer, for elements of an
                                        // opaque type; for a C function's address, how C gives its result
    std::size_t length { 0 };           // for fixed: how many elements; for c_struct: its size in bytes
    std::size_t align { 0 };            // for c_struct: the boundary it starts on, its largest field's
    std::vector<CType> c_fields {};     // for c_struct
    std::vector<std::size_t> offsets {};
    bool complete { true };      // false for a named record, a struct or a class whose fields aren't filled in yet
    TypeRef extends { nullptr }; // for object: the class it extends, or null

    // For object: every method but init its objects have, in the order of
    // its method table; for interface_: its methods, sorted by name. Each
    // type is the method's as code calling it sees it, without self.
    std::vector<std::string> methods {};
    std::vector<TypeRef> method_types {};

    bool is_number() const noexcept { return kind == integer || kind == real; }

    /** For fixed and c_struct: how many bytes it takes. */
    std::size_t bytes() const noexcept { return kind == c_struct ? length : length * element_bytes(); }

    /** For array and fixed: how many bytes each element takes where C can
        read it, which for a struct is the struct's size. */
    std::size_t element_bytes() const noexcept { return items[0]->kind == c_struct ? items[0]->length : c_size (storage); }

    /** Whether a value of this type is stored in its variable: a fixed-size
        array or a struct. */
    bool in_place() const noexcept { return kind == fixed || kind == c_struct; }

    /** For a struct, or a pointer to one: the struct. Null for any other. */
    const Type* c_struct_type() const noexcept {
        if (kind == c_struct)
            return this;
        return kind == opaque && result == nullptr && ! items.empty() ? items[0] : nullptr;
    }

    /** Whether this is the address of a C function, which Lui code calls
        as C calls it. */
    bool c_function() const noexcept { return kind == opaque && result != nullptr; }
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

    /** [T]. An array of pointers, of an opaque type or optional, keeps them
        as C keeps an array of pointers, so C can read it. */
    TypeRef array (TypeRef element) {
        Type type { Type::array, { element } };
        type.storage = c_pointer (element) ? CType::pointer : CType::same;
        return make (std::move (type));
    }

    /** An array of one of C's types, such as [float]: Lui code sees each
        element as an int or a double, and it's stored as C stores it. */
    TypeRef array (CType storage) {
        Type type { Type::array, { c_is_int (storage) ? _integer : _real } };
        type.storage = storage;
        return make (std::move (type));
    }
    TypeRef map (TypeRef key, TypeRef value) { return make ({ Type::map, { key, value } }); }

    /** A fixed-size array, [T, N]: `length` elements of an int or a
        double, of one of C's number types when `storage` is one, of
        pointers, or of a struct. */
    TypeRef fixed (TypeRef element, CType storage, std::size_t length) {
        Type type { Type::fixed, { c_is_number (storage) ? (c_is_int (storage) ? _integer : _real) : element } };
        type.storage = c_pointer (element) ? CType::pointer : storage;
        type.length  = length;
        return make (std::move (type));
    }

    /** Whether a value of the type is an address C keeps as a pointer: of
        an opaque type, or an optional one, with NULL for nil. */
    static bool c_pointer (TypeRef type) noexcept {
        if (type == nullptr)
            return false;
        return (type->kind == Type::optional ? type->items[0] : type)->kind == Type::opaque;
    }

    /** A record with these fields, in any order: they're sorted by name, so
        the same fields always make the same type. */
    TypeRef record (std::vector<std::pair<std::string, TypeRef>> fields) {
        Type type { Type::record };
        set_fields (type, std::move (fields));
        return make (std::move (type));
    }

    /** The record type named `name`, which names itself, with no fields
        yet: its fields can then name it. define_record fills them in.
        Each name is one record type, which matches no other. */
    TypeRef declare_record (std::string name) {
        Type type { Type::record, {}, {}, nullptr, std::move (name) };
        type.complete = false;
        return make (std::move (type));
    }

    /** Fills in the fields of a record declare_record made. A program
        that declares one can stop at an error after its fields are filled
        in, but before its names are kept, so the next program to declare it
        fills them in again: only a record no kept name refers to is. */
    void define_record (TypeRef record, std::vector<std::pair<std::string, TypeRef>> fields) {
        Type& type = declared (record, Type::record, "record ");
        set_fields (type, std::move (fields));
        type.complete = true;
    }

    /** The class named `name`, with no fields yet: its fields can then
        name it. define_class fills them in. Each name is one class, which
        matches no other type. */
    TypeRef declare_class (std::string name) {
        Type type { Type::object, {}, {}, nullptr, std::move (name) };
        type.complete = false;
        return make (std::move (type));
    }

    /** Fills in the fields of a class declare_class made, in the order
        they're written. As for a record, a class no kept name refers to can
        be filled in again. */
    void define_class (TypeRef object, std::vector<std::pair<std::string, TypeRef>> fields, TypeRef extends = nullptr) {
        Type& type   = declared (object, Type::object, "class ");
        type.extends = extends;
        type.fields.clear();
        type.items.clear();
        for (auto& [name, field] : fields) {
            type.fields.push_back (std::move (name));
            type.items.push_back (field);
        }
        type.complete = true;
    }

    /** Sets the methods of a class define_class filled in: each one's name
        and its type without self, in the order of its method table. */
    void define_methods (TypeRef object, std::vector<std::pair<std::string, TypeRef>> methods) {
        Type& type = declared (object, Type::object, "class ");
        type.methods.clear();
        type.method_types.clear();
        for (auto& [name, method] : methods) {
            type.methods.push_back (std::move (name));
            type.method_types.push_back (method);
        }
    }

    /** The interface named `name`, with no methods yet: their signatures
        can then name it. define_interface fills them in. Each name is one
        type, but two interfaces with the same methods can each be used as
        the other. */
    TypeRef declare_interface (std::string name) {
        Type type { Type::interface_, {}, {}, nullptr, std::move (name) };
        type.complete = false;
        return make (std::move (type));
    }

    /** Fills in the methods of an interface declare_interface made, in
        any order: they're sorted by name. */
    void define_interface (TypeRef interface, std::vector<std::pair<std::string, TypeRef>> methods) {
        Type& type = declared (interface, Type::interface_, "interface ");
        std::ranges::sort (methods, {}, &std::pair<std::string, TypeRef>::first);
        type.methods.clear();
        type.method_types.clear();
        for (auto& [name, method] : methods) {
            type.methods.push_back (std::move (name));
            type.method_types.push_back (method);
        }
        type.complete = true;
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

    /** S*: a pointer to the struct S. */
    TypeRef pointer_to (TypeRef c_struct) {
        return make ({ Type::opaque, { c_struct }, {}, nullptr, c_struct->name + "*" });
    }

    /** The address of a C function that takes `params`, each converted
        for C as `c_params` says, and gives `result`, converted as
        `c_result` says. Its name is the type as it's written, with C's own
        types, so a function taking an int32 isn't the same type as one
        taking an int. */
    TypeRef c_function (std::vector<TypeRef> params, std::vector<CType> c_params, TypeRef result, CType c_result) {
        const auto shown = [] (TypeRef type, CType c) { return c != CType::same ? std::string (c_name (c)) : describe (type); };
        std::string name = "(";
        for (std::size_t i = 0; i < params.size(); ++i)
            name += (i > 0 ? ", " : "") + shown (params[i], c_params[i]);
        name += ") -> " + (result->kind == Type::none ? std::string ("()") : shown (result, c_result));
        Type type { Type::opaque, std::move (params), {}, result, std::move (name) };
        type.c_fields = std::move (c_params);
        type.storage  = c_result;
        return make (std::move (type));
    }

    /** The struct named `name`, with no fields yet: its fields can then
        point to it. define_c_struct fills them in. Each name is one struct. */
    TypeRef declare_c_struct (std::string name) {
        Type type { Type::c_struct, {}, {}, nullptr, std::move (name) };
        type.complete = false;
        return make (std::move (type));
    }

    /** Fills in a struct declare_c_struct made: `laid_out` holds its
        fields, items, c_fields, offsets, length and align. As for a
        record, a struct no kept name refers to can be filled in again. */
    void define_c_struct (TypeRef c_struct, Type laid_out) {
        Type& type    = declared (c_struct, Type::c_struct, "struct ");
        type.fields   = std::move (laid_out.fields);
        type.items    = std::move (laid_out.items);
        type.c_fields = std::move (laid_out.c_fields);
        type.offsets  = std::move (laid_out.offsets);
        type.length   = laid_out.length;
        type.align    = laid_out.align;
        type.complete = true;
    }

    /** The struct with this name, if one has been made. */
    TypeRef find_c_struct (const std::string& name) const {
        const auto it = _types.find ("struct " + name);
        return it != _types.end() ? it->second.get() : nullptr;
    }

    /** How a type is written: `int`, `string?`, `[int]`, `[string: int]`,
        `{ a: int, b: string }` or `(int, double) -> bool`. */
    /** How T? is written for a T that isn't optional. A function type is
        put in brackets, or the ? would be its result's. */
    static std::string describe_optional (TypeRef type) {
        const auto inner = describe (type);
        return type->kind == Type::function || type->c_function() ? "(" + inner + ")?" : inner + "?";
    }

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
            case Type::optional:
                return describe_optional (type->items[0]);
            case Type::array:
                return "[" + (c_is_number (type->storage) ? std::string (c_name (type->storage)) : describe (type->items[0])) + "]";
            case Type::fixed:
                return "[" + (c_is_number (type->storage) ? std::string (c_name (type->storage)) : describe (type->items[0])) + ", " + std::to_string (type->length) + "]";
            case Type::map:
                return "[" + describe (type->items[0]) + ": " + describe (type->items[1]) + "]";
            case Type::record: {
                if (! type->name.empty())
                    return type->name;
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
            case Type::c_struct:
            case Type::object:
            case Type::interface_:
                return type->name;
        }
        return {};
    }

private:
    TypeRef _none, _nil, _boolean, _integer, _real, _string;

    // Every type made, by its description, which is different for every
    // different type. A type is made from types already made, so describing
    // it only describes those. A named record and a struct are described by
    // their names, so a type that names itself is described without
    // describing its fields.
    std::unordered_map<std::string, std::unique_ptr<Type>> _types;

    TypeRef make (Type type) {
        auto key = describe (&type);
        if (type.kind == Type::builtin)
            key = "builtin " + type.name;
        else if (type.kind == Type::opaque)
            key = "opaque " + type.name;
        else if (type.kind == Type::c_struct)
            key = "struct " + type.name;
        else if (type.kind == Type::record && ! type.name.empty())
            key = "record " + type.name;
        else if (type.kind == Type::object)
            key = "class " + type.name;
        else if (type.kind == Type::interface_)
            key = "interface " + type.name;
        auto [it, added] = _types.try_emplace (std::move (key));
        if (added)
            it->second = std::make_unique<Type> (std::move (type));
        return it->second.get();
    }

    // A named record, a struct, a class or an interface a declare function
    // made. Filling in its fields or methods is the only change a type ever has, and it's done before any
    // kept name refers to the type.
    Type& declared (TypeRef type, Type::Kind kind, const char* prefix) {
        const auto it = _types.find (prefix + type->name);
        if (type->kind != kind || type->name.empty() || it == _types.end() || it->second.get() != type)
            throw std::logic_error (std::string ("filling in the fields of ") + prefix + type->name + ", which isn't a declared type");
        return *it->second;
    }

    static void set_fields (Type& type, std::vector<std::pair<std::string, TypeRef>> fields) {
        std::sort (fields.begin(), fields.end());
        type.fields.clear();
        type.items.clear();
        for (auto& [name, field] : fields) {
            type.fields.push_back (std::move (name));
            type.items.push_back (field);
        }
    }
};

} // namespace lui
