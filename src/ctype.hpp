// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lui {

/** How a value is stored for C, or given to C and taken from it: one of
    C's types that Lui code sees as an int or a double, or a pointer, which
    is how an array of pointers, such as [World], stores its elements. */
enum class CType : uint8_t {
    same, // C's type is the Lui type's own
    int8,
    uint8,
    int16,
    uint16,
    int32,
    uint32,
    float32, // C's float
    pointer  // an address: an array's element of an opaque type, with NULL for nil
};

/** How the type is written in Lui code. */
constexpr const char* c_name (CType type) noexcept {
    switch (type) {
        case CType::int8:
            return "int8";
        case CType::uint8:
            return "uint8";
        case CType::int16:
            return "int16";
        case CType::uint16:
            return "uint16";
        case CType::int32:
            return "int32";
        case CType::uint32:
            return "uint32";
        case CType::float32:
            return "float";
        case CType::same:
        case CType::pointer:
            break;
    }
    return "";
}

/** How many bytes one value of the type takes in C. */
constexpr std::size_t c_size (CType type) noexcept {
    switch (type) {
        case CType::int8:
        case CType::uint8:
            return 1;
        case CType::int16:
        case CType::uint16:
            return 2;
        case CType::int32:
        case CType::uint32:
        case CType::float32:
            return 4;
        case CType::same:
        case CType::pointer:
            break;
    }
    return 8;
}

/** Whether Lui code sees the type as an int: one of C's integer types. */
constexpr bool c_is_int (CType type) noexcept {
    return type != CType::same && type != CType::float32 && type != CType::pointer;
}

/** Whether the type is one of C's number types. */
constexpr bool c_is_number (CType type) noexcept {
    return type != CType::same && type != CType::pointer;
}

/** An int cut to the type's bits, as C cuts it, and widened back to 64:
    300 as a uint8 is 44, and 255 as an int8 is -1. */
constexpr int64_t c_cut (CType type, int64_t value) noexcept {
    switch (type) {
        case CType::int8:
            return static_cast<int8_t> (value);
        case CType::uint8:
            return static_cast<uint8_t> (value);
        case CType::int16:
            return static_cast<int16_t> (value);
        case CType::uint16:
            return static_cast<uint16_t> (value);
        case CType::int32:
            return static_cast<int32_t> (value);
        case CType::uint32:
            return static_cast<uint32_t> (value);
        default:
            return value;
    }
}

/** Stores an int as the type at `to`, cut to its bits. */
inline void c_store_int (CType type, void* to, int64_t value) noexcept {
    switch (type) {
        case CType::int8:
        case CType::uint8: {
            const auto v = static_cast<uint8_t> (value);
            std::memcpy (to, &v, 1);
            break;
        }
        case CType::int16:
        case CType::uint16: {
            const auto v = static_cast<uint16_t> (value);
            std::memcpy (to, &v, 2);
            break;
        }
        default: {
            const auto v = static_cast<uint32_t> (value);
            std::memcpy (to, &v, 4);
            break;
        }
    }
}

/** The int the type holds at `from`. */
inline int64_t c_load_int (CType type, const void* from) noexcept {
    switch (type) {
        case CType::int8:
        case CType::uint8: {
            uint8_t v;
            std::memcpy (&v, from, 1);
            return c_cut (type, v);
        }
        case CType::int16:
        case CType::uint16: {
            uint16_t v;
            std::memcpy (&v, from, 2);
            return c_cut (type, v);
        }
        default: {
            uint32_t v;
            std::memcpy (&v, from, 4);
            return c_cut (type, v);
        }
    }
}

} // namespace lui
