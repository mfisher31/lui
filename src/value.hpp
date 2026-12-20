// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <compare>
#include <ostream>
#include <span>
#include <string_view>
#include <type_traits>
#include <variant>

#include <lui/state.hpp>

#include "stringtable.hpp"

namespace lui {

class Table;
struct Cell;
struct Closure;
struct Function;
struct NativeFunction;

// A Pointer is an address a C function gave, of an opaque type
struct Pointer {
    void* address;
    bool operator== (const Pointer&) const noexcept = default;
};

// Cell* is internal: it only ever appears in a frame's slot or a closure's
// capture, and never reaches a script
using Variant = std::variant<std::monostate, int64_t, double, bool, Pointer, const String*, const NativeFunction*, const Closure*, Table*, Cell*>;

// The position of T in Variant
template <class T, std::size_t I = 0>
constexpr std::size_t variant_index_of() noexcept {
    if constexpr (std::is_same_v<std::variant_alternative_t<I, Variant>, T>)
        return I;
    else
        return variant_index_of<T, I + 1>();
}
template <class T>
inline constexpr std::size_t variant_index = variant_index_of<T>();

class Value {
public:
    Value() = default;
    // No copy/move constructors or operator= are declared: the compiler
    // generates them (rule of zero). Assigning a plain value, as in `v = 5`,
    // goes through the matching constructor below.

    Value (int64_t val) : _value (val) {}
    Value (int val) : _value (static_cast<int64_t> (val)) {}
    Value (uint32_t val) : _value (static_cast<int64_t> (val)) {}
    Value (uint64_t val) : _value (static_cast<int64_t> (val)) {}
    Value (float val) : _value (static_cast<double> (val)) {}
    Value (double val) : _value (val) {}
    Value (bool val) : _value (val) {}

    // Any other pointer would silently convert to bool above: refuse it.
    template <class T>
        requires (! std::is_convertible_v<T*, const String*>
                  && ! std::is_convertible_v<T*, const NativeFunction*>
                  && ! std::is_convertible_v<T*, const Closure*>
                  && ! std::is_convertible_v<T*, Table*>
                  && ! std::is_convertible_v<T*, Cell*>)
    Value (T*) = delete;

    /** An address a C function gave, of an opaque type. Never null: C's
        NULL is nil. The garbage collector doesn't look after it. */
    Value (Pointer p) : _value (p) {}

    /** A string, which must come from a StringTable that outlives this Value. */
    Value (const String* s) : _value (s) {}

    /** A function written in C++, which must outlive this Value. */
    Value (const NativeFunction* f) : _value (f) {}

    /** A function written in the language, with the variables it captured.
        The closure must outlive this Value, and so must the syntax tree, which
        the closure points into. */
    Value (const Closure* c) : _value (c) {}

    /** A table. Not const: tables can be changed through any Value holding them. */
    Value (Table* t) : _value (t) {}

    /** The cell of a captured variable. Internal to the interpreter: a script
        never sees a Value holding one. */
    Value (Cell* c) : _value (c) {}

    // Without these, "text" and nullptr would silently convert to bool
    Value (const char*)    = delete;
    Value (std::nullptr_t) = delete;

    constexpr bool is_nil() const noexcept { return std::holds_alternative<std::monostate> (_value); }
    constexpr bool is_int() const noexcept { return std::holds_alternative<int64_t> (_value); }
    constexpr bool is_double() const noexcept { return std::holds_alternative<double> (_value); }
    constexpr bool is_bool() const noexcept { return std::holds_alternative<bool> (_value); }
    constexpr bool is_string() const noexcept { return std::holds_alternative<const String*> (_value); }
    constexpr bool is_pointer() const noexcept { return std::holds_alternative<Pointer> (_value); }

    /** True for int or double, as in Lua where both are "numbers". */
    constexpr bool is_number() const noexcept { return is_int() || is_double(); }

    /** True for either kind of function: scripts see both as "function". */
    constexpr bool is_function() const noexcept { return is_native_function() || is_script_function(); }
    constexpr bool is_native_function() const noexcept { return std::holds_alternative<const NativeFunction*> (_value); }
    constexpr bool is_script_function() const noexcept { return std::holds_alternative<const Closure*> (_value); }

    constexpr bool is_table() const noexcept { return std::holds_alternative<Table*> (_value); }
    constexpr bool is_cell() const noexcept { return std::holds_alternative<Cell*> (_value); }

    /** True for a value that refers to memory the garbage collector manages:
        a string, a script function, a table or a cell. */
    constexpr bool is_object() const noexcept {
        // One read of the variant's index: it's checked on every binary operator
        constexpr auto string = variant_index<const String*>, closure = variant_index<const Closure*>;
        static_assert (variant_index<Table*> == closure + 1 && variant_index<Cell*> == closure + 2
                           && closure + 3 == std::variant_size_v<Variant>,
                       "the object types after Closure* must be last in the Variant");
        const auto i = _value.index();
        return i == string || i >= closure;
    }

    /** The type's name as scripts see it, for error messages. */
    const char* type_name() const noexcept {
        if (is_nil())
            return "nil";
        if (is_bool())
            return "bool";
        if (is_int())
            return "int";
        if (is_string())
            return "string";
        if (is_function())
            return "function";
        if (is_table())
            return "table";
        if (is_pointer())
            return "pointer";
        return "double";
    }

    /** The string this holds. Check is_string() first: throws std::bad_variant_access otherwise. */
    const String* as_string() const { return std::get<const String*> (_value); }

    /** The int this holds. Check is_int() first: throws std::bad_variant_access otherwise. */
    int64_t as_int() const { return std::get<int64_t> (_value); }

    /** The double this holds. Check is_double() first: throws std::bad_variant_access otherwise. */
    double as_double() const { return std::get<double> (_value); }

    /** The bool this holds. Check is_bool() first: throws std::bad_variant_access otherwise. */
    bool as_bool() const { return std::get<bool> (_value); }

    /** The address this holds. Check is_pointer() first: throws std::bad_variant_access otherwise. */
    void* as_pointer() const { return std::get<Pointer> (_value).address; }

    /** The C++ function this holds. Check is_native_function() first: throws std::bad_variant_access otherwise. */
    const NativeFunction* as_native_function() const { return std::get<const NativeFunction*> (_value); }

    /** The script function this holds. Check is_script_function() first: throws std::bad_variant_access otherwise. */
    const Closure* as_script_function() const { return std::get<const Closure*> (_value); }

    /** The table this holds. Check is_table() first: throws std::bad_variant_access otherwise. */
    Table* as_table() const { return std::get<Table*> (_value); }

    /** The cell this holds. Not checked: only for slots and captures that the
        resolver marked as holding a cell. */
    Cell* as_cell() const noexcept { return *std::get_if<Cell*> (&_value); }

    /** True if both hold the same type with the same contents: no conversion
        between int and double, so 1 and 1.0 aren't identical. Strings,
        functions and tables are identical when they're the same object. */
    bool identical (const Value& o) const noexcept { return _value == o._value; }

    /** A hash of the type and contents, consistent with identical(). */
    uint64_t hash() const noexcept {
        uint64_t bits = 0;
        if (auto i = std::get_if<int64_t> (&_value))
            bits = static_cast<uint64_t> (*i);
        else if (auto d = std::get_if<double> (&_value))
            bits = std::bit_cast<uint64_t> (*d) ^ 0x5bd1e9955bd1e995ull;
        else if (auto b = std::get_if<bool> (&_value))
            bits = *b ? 0x9e3779b97f4a7c15ull : 0x7f4a7c159e3779b9ull;
        else if (auto s = std::get_if<const String*> (&_value))
            bits = (*s)->hash(); // calculated once, when the string was made
        else if (auto p = std::get_if<Pointer> (&_value))
            bits = reinterpret_cast<std::uintptr_t> (p->address);
        else
            bits = std::visit ([] (auto p) -> uint64_t {
                if constexpr (std::is_pointer_v<decltype (p)>)
                    return reinterpret_cast<std::uintptr_t> (p);
                else
                    return 0;
            },
                               _value);
        return mix (bits ^ (static_cast<uint64_t> (_value.index()) << 56));
    }

    /** Any number as a double: an int is converted, a double is returned as is.
        Check is_number() first: throws std::bad_variant_access otherwise. */
    double to_double() const {
        if (auto i = std::get_if<int64_t> (&_value))
            return static_cast<double> (*i);
        return std::get<double> (_value);
    }

    /** Buffer for number_text(): big enough for any int or double. */
    using NumberBuffer = std::array<char, 32>;

    /** A number as text, the way `print` shows it: 42, or a double that always
        shows it's a double (3.0, not 3). Written into `buf`, which the returned
        view points into. Doesn't allocate. Check is_number() first. */
    std::string_view number_text (NumberBuffer& buf) const {
        char* const first = buf.data();
        char* const last  = first + buf.size();

        if (is_int())
            return { first, static_cast<std::size_t> (std::to_chars (first, last, as_int()).ptr - first) };

        const double d = std::get<double> (_value);
        if (std::isnan (d))
            return "nan";
        if (std::isinf (d))
            return d < 0 ? "-inf" : "inf";

        // Shortest text that reads back as exactly the same double
        char* end = std::to_chars (first, last, d).ptr;

        // A '.' or an exponent ("1e+300") already shows it isn't an int
        const auto len = static_cast<std::size_t> (end - first);
        if (std::memchr (first, '.', len) == nullptr && std::memchr (first, 'e', len) == nullptr) {
            *end++ = '.';
            *end++ = '0';
        }
        return { first, static_cast<std::size_t> (end - first) };
    }

    /** Writes the value as `print` shows it: nil, true, false, a number as
        number_text() writes it, a string's bytes, or "function: " and the
        function's name, or "function: " and an address for a script
        function, which has no name, or "pointer: " and a C pointer's
        address. Doesn't allocate. Defined after NativeFunction. */
    friend std::ostream& operator<< (std::ostream& out, const Value& v);

    explicit constexpr operator bool() const noexcept {
        if (is_nil())
            return false;
        if (auto b = std::get_if<bool> (&_value))
            return *b;
        return true;
    }

    /** Equality, as in Lua: numbers compare by value across int and double
        (1 == 1.0), nil equals nil, bools compare by value, and values of
        different types are never equal. Strings are interned, so two strings
        are equal exactly when they're the same String: comparing the pointers
        is enough. Both must come from the same StringTable. */
    bool operator== (const Value& o) const noexcept {
        if (is_number() && o.is_number())
            return (*this <=> o) == 0;
        return _value == o._value;
    }

    /** Ordering. Numbers are ordered by value, and strings byte by byte
        (each byte compared as unsigned). Anything else gives `unordered`,
        which makes <, <=, > and >= all false. The interpreter should check
        for that and report "attempt to compare" as a runtime error. */
    std::partial_ordering operator<=> (const Value& o) const noexcept {
        if (is_int() && o.is_int())
            return std::get<int64_t> (_value) <=> std::get<int64_t> (o._value);
        if (is_double() && o.is_double())
            return std::get<double> (_value) <=> std::get<double> (o._value);
        if (is_int() && o.is_double())
            return compare (std::get<int64_t> (_value), std::get<double> (o._value));
        if (is_double() && o.is_int())
            return 0 <=> compare (std::get<int64_t> (o._value), std::get<double> (_value));
        if (is_string() && o.is_string())
            return as_string()->view() <=> o.as_string()->view();
        return std::partial_ordering::unordered;
    }

private:
    // Spreads every input bit across the result (the finalizer of MurmurHash3),
    // so nearby keys, such as 1, 2, 3 or neighbouring pointers, land far apart
    static constexpr uint64_t mix (uint64_t x) noexcept {
        x ^= x >> 33;
        x *= 0xff51afd7ed558ccdull;
        x ^= x >> 33;
        x *= 0xc4ceb9fe1a85ec53ull;
        x ^= x >> 33;
        return x;
    }

    /** Exact comparison of an int with a double.

        Converting the int to double would be wrong: doubles only hold whole
        numbers exactly up to 2^53, so large ints would round and compare
        equal to doubles they aren't equal to. Instead, split the double into
        its whole part (compared as an int) and its fractional part. */
    static std::partial_ordering compare (int64_t i, double d) noexcept {
        constexpr double two_63 = 9223372036854775808.0; // 2^63, exact as a double

        if (std::isnan (d))
            return std::partial_ordering::unordered;
        if (d >= two_63) // bigger than every int64
            return std::partial_ordering::less;
        if (d < -two_63) // smaller than every int64
            return std::partial_ordering::greater;

        double whole = std::trunc (d);
        auto whole_i = static_cast<int64_t> (whole); // in range, so exact
        if (i != whole_i)
            return i <=> whole_i;

        double fraction = d - whole; // exact
        return 0.0 <=> fraction;
    }

    Variant _value;
};

/** A function written in C++. Built-ins are constant objects, so a Value
    can point to one without owning it. It's given the state calling it. */
struct NativeFunction {
    const char* name; // for printing and error messages
    Value (*fn) (State::Impl&, std::span<const Value> args);
};

inline std::ostream& operator<< (std::ostream& out, const Value& v) {
    if (v.is_nil())
        return out << "nil";
    if (v.is_bool())
        return out << (v.as_bool() ? "true" : "false");
    if (v.is_native_function())
        return out << "function: " << v.as_native_function()->name;
    if (v.is_script_function())
        return out << "function: " << static_cast<const void*> (v.as_script_function());
    if (v.is_table())
        return out << "table: " << static_cast<const void*> (v.as_table());
    if (v.is_pointer())
        return out << "pointer: " << v.as_pointer();
    Value::NumberBuffer buf;
    const auto text = v.is_string() ? v.as_string()->view() : v.number_text (buf);
    return out.write (text.data(), static_cast<std::streamsize> (text.size()));
}

} // namespace lui
