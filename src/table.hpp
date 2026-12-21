// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "ctype.hpp"
#include "heap.hpp"
#include "value.hpp"

namespace lui {

/** A table: maps any key to any value. Tables are mutable and shared, not
    copied: every Value holding a table points to the same object.

    A table has two parts:
    - the array part holds the values for keys 0 .. n-1 in a plain array,
      so integer keys counting up from 0 cost an index, not a hash lookup
    - the hash part holds every other key, in an open-addressing hash table
      with linear probing: one contiguous block of key/value pairs

    Keys are normalized before use: a double holding a whole number, such as
    1.0, is the int key 1, since 1 == 1.0. nil and NaN can't be keys.

    Reading a key that isn't there gives nil. Storing nil removes a key: in
    the hash part the key stays in its slot holding nil, so removing keys while
    iterating is safe, and the slot is reclaimed when the hash part is rebuilt.

    An array of one of C's types, such as [float], keeps its elements as C
    does, one after another in C's own size, so a C function can be given
    their address. Lui code still sees each one as an int or a double.

    A table is a GcObject: the garbage collector frees it once nothing can
    reach it. Its array and hash part are allocated from its heap. */
class Table : public GcObject {
public:
    explicit Table (Heap& heap) noexcept
        : GcObject (GcObject::table), _heap (heap), _array (HeapAllocator<Value> (heap)), _c_elements (HeapAllocator<std::byte> (heap)) {}

    ~Table() { free_nodes(); }

    Table (const Table&)            = delete;
    Table& operator= (const Table&) = delete;

    /** Calls `visit` with every value the table holds: the array part's
        values, an array of pointers' elements, and the hash part's keys and
        values, including keys that were removed but still hold their slot. */
    template <class Visit>
    void for_each_value (Visit&& visit) const {
        for (const Value& v : _array)
            visit (v);
        if (_storage == CType::pointer) {
            for (std::size_t i = 0; i < array_size(); ++i)
                visit (element (i));
        }
        for (std::size_t i = 0; i < _capacity; ++i) {
            visit (_nodes[i].key);
            visit (_nodes[i].value);
        }
    }

    /** The value for `key`, or nil if there isn't one. */
    Value get (const Value& key) const {
        if (key.is_int())
            return get (key.as_int());
        if (key.is_double()) {
            const double d = key.as_double();
            if (const auto i = whole (d))
                return get (*i);
        }
        return hash_get (key);
    }

    /** The value for an int key, or nil. The fast path for array indexing. */
    Value get (int64_t index) const {
        if (static_cast<uint64_t> (index) < _array.size()) // also rejects negatives
            return _array[static_cast<std::size_t> (index)];
        return _count == 0 ? Value() : hash_get (Value (index));
    }

    /** Stores `value` for `key`; storing nil removes the key. Throws
        std::runtime_error if the key is nil or NaN. */
    void set (const Value& key, const Value& value) {
        if (key.is_int())
            return set (key.as_int(), value);
        if (key.is_double()) {
            const double d = key.as_double();
            if (std::isnan (d))
                throw std::runtime_error ("table key is NaN");
            if (const auto i = whole (d))
                return set (*i, value);
        }
        if (key.is_nil())
            throw std::runtime_error ("table key is nil");
        hash_set (key, value);
    }

    /** Stores a value for an int key. The fast path for array indexing. */
    void set (int64_t index, const Value& value) {
        const auto size = _array.size();
        if (static_cast<uint64_t> (index) < size) {
            _array[static_cast<std::size_t> (index)] = value;
            if (value.is_nil() && static_cast<std::size_t> (index) == size - 1)
                trim();
            return;
        }
        if (static_cast<uint64_t> (index) == size && ! value.is_nil()) {
            _array.push_back (value);
            migrate();
            return;
        }
        hash_set (Value (index), value);
    }

    /** Stores the value for one positional entry of a table constructor,
        { a, b, c }: like set(), except that nil is kept in the array part, so
        { 1, nil, 3 } puts 3 at key 2 in the array part. Call trim() after the
        last entry. */
    void set_positional (int64_t index, const Value& value) {
        if (_storage != CType::same)
            return set_c_element (static_cast<std::size_t> (index), value);
        if (static_cast<uint64_t> (index) == _array.size()) {
            _array.push_back (value);
            migrate();
        } else {
            set (index, value);
        }
    }

    /** Makes this table, which must be empty, an array of one of C's
        types, which keeps its elements as C does. */
    void store_as (CType storage) noexcept { _storage = storage; }

    /** The C type this array keeps its elements as, or CType::same. */
    CType storage() const noexcept { return _storage; }

    /** For an array of one of C's types: the address of its first element,
        which is null while it has none. It moves when the array grows. */
    void* c_data() noexcept { return _c_elements.data(); }

    /** For a table the type checker has made an array: the element at
        `index`, which must be less than array_size(). */
    Value element (std::size_t index) const noexcept {
        if (_storage == CType::same)
            return _array[index];
        const std::byte* at = _c_elements.data() + index * c_size (_storage);
        if (_storage == CType::pointer) {
            void* address;
            std::memcpy (&address, at, sizeof address);
            return address != nullptr ? Value (Pointer { address }) : Value();
        }
        if (_storage == CType::float32) {
            float f;
            std::memcpy (&f, at, sizeof f);
            return static_cast<double> (f);
        }
        return c_load_int (_storage, at);
    }

    /** For a table the type checker has made an array: stores the element
        at `index`, which must be at most array_size(). At array_size() it's
        added to the end. Unlike set(), nil is kept as an element. */
    void set_element (std::size_t index, const Value& value) {
        if (_storage != CType::same)
            return set_c_element (index, value);
        if (index == _array.size())
            _array.push_back (value);
        else
            _array[index] = value;
    }

    /** Drops nils from the end of the array part. */
    void trim() noexcept {
        while (! _array.empty() && _array.back().is_nil())
            _array.pop_back();
    }

    /** Makes room ahead of time for `array` keys in the array part and `hash`
        keys in the hash part, so filling them doesn't allocate again. */
    void reserve (std::size_t array, std::size_t hash) {
        if (_storage != CType::same)
            _c_elements.reserve (array * c_size (_storage));
        else
            _array.reserve (array);
        if (hash > 0 && capacity_for (hash) > _capacity)
            rehash (capacity_for (hash));
    }

    /** The number of keys in the array part, holes included. */
    std::size_t array_size() const noexcept {
        return _storage == CType::same ? _array.size() : _c_elements.size() / c_size (_storage);
    }

    /** The number of slots in use in the hash part, including removed keys
        that still hold their slot. */
    std::size_t hash_slots_used() const noexcept { return _count; }

    /** The number of slots in the hash part: 0 or a power of two. */
    std::size_t hash_capacity() const noexcept { return _capacity; }

private:
    struct Node {
        Value key;   // nil: the slot is empty
        Value value; // nil: the key was removed
    };

    Heap& _heap;
    std::vector<Value, HeapAllocator<Value>> _array;
    std::vector<std::byte, HeapAllocator<std::byte>> _c_elements; // an array of one of C's types keeps its elements here
    CType _storage { CType::same };
    Node* _nodes { nullptr };    // _capacity of them
    std::size_t _capacity { 0 }; // 0 or a power of two
    std::size_t _count { 0 };    // slots holding a key, removed keys included

    // Stores an element of an array of one of C's types, cut to its size: an
    // int to its bits, and a double rounded to a float
    void set_c_element (std::size_t index, const Value& value) {
        const std::size_t size = c_size (_storage);
        if (index * size == _c_elements.size())
            _c_elements.resize (_c_elements.size() + size);
        std::byte* at = _c_elements.data() + index * size;
        if (_storage == CType::pointer) {
            void* const address = value.is_pointer() ? value.as_pointer() : nullptr;
            std::memcpy (at, &address, sizeof address);
        } else if (_storage == CType::float32) {
            const auto f = static_cast<float> (value.is_int() ? static_cast<double> (value.as_int()) : value.as_double());
            std::memcpy (at, &f, sizeof f);
        } else {
            c_store_int (_storage, at, value.as_int());
        }
    }

    // The int a whole-number double stands for, if it's in range
    static std::optional<int64_t> whole (double d) noexcept {
        constexpr double two_63 = 9223372036854775808.0;
        if (d >= -two_63 && d < two_63 && std::trunc (d) == d)
            return static_cast<int64_t> (d);
        return std::nullopt;
    }

    // Smallest power-of-two capacity keeping `n` keys at most 3/4 full
    static std::size_t capacity_for (std::size_t n) noexcept {
        return std::bit_ceil (std::max<std::size_t> (4, n + n / 3 + 1));
    }

    // The slot holding `key`, or the empty slot where it would go.
    // Needs a capacity above 0; the load limit guarantees an empty slot.
    std::size_t find_slot (const Value& key) const noexcept {
        const std::size_t mask = _capacity - 1;
        std::size_t i          = static_cast<std::size_t> (key.hash()) & mask;
        while (! _nodes[i].key.is_nil() && ! _nodes[i].key.identical (key))
            i = (i + 1) & mask;
        return i;
    }

    Value hash_get (const Value& key) const noexcept {
        if (_count == 0)
            return Value();
        return _nodes[find_slot (key)].value; // an empty slot holds nil
    }

    void hash_set (const Value& key, const Value& value) {
        if (_capacity > 0) {
            Node& node = _nodes[find_slot (key)];
            if (! node.key.is_nil()) { // already there: replace, or remove with nil
                node.value = value;
                return;
            }
        }
        if (value.is_nil()) // removing a key that isn't there
            return;

        if ((_count + 1) * 4 > _capacity * 3)
            rehash (capacity_for (live_count() + 1));

        Node& node = _nodes[find_slot (key)];
        node.key   = key;
        node.value = value;
        ++_count;
    }

    // Keys in the hash part that still hold a value
    std::size_t live_count() const noexcept {
        std::size_t n = 0;
        for (std::size_t i = 0; i < _capacity; ++i)
            n += ! _nodes[i].value.is_nil();
        return n;
    }

    // Rebuilds the hash part with `capacity` slots, dropping removed keys
    void rehash (std::size_t capacity) {
        Node* const old         = _nodes;
        const auto old_capacity = _capacity;

        _nodes = static_cast<Node*> (_heap.allocate (capacity * sizeof (Node)));
        std::uninitialized_default_construct_n (_nodes, capacity);
        _capacity = capacity;
        _count    = 0;

        for (std::size_t i = 0; i < old_capacity; ++i) {
            if (old[i].value.is_nil())
                continue;
            Node& node = _nodes[find_slot (old[i].key)];
            node       = old[i];
            ++_count;
        }
        if (old != nullptr)
            _heap.free (old, old_capacity * sizeof (Node)); // Values have no destructor to run
    }

    void free_nodes() noexcept {
        if (_nodes != nullptr)
            _heap.free (std::exchange (_nodes, nullptr), _capacity * sizeof (Node));
        _capacity = 0;
        _count    = 0;
    }

    // After the array part grows by one, moves the keys that now continue it
    // out of the hash part: { [1] = b } then t[0] = a puts both in the array.
    void migrate() {
        if (_count == 0)
            return;
        while (true) {
            Node& node = _nodes[find_slot (Value (static_cast<int64_t> (_array.size())))];
            if (node.key.is_nil() || node.value.is_nil())
                return;
            _array.push_back (node.value);
            node.value = Value(); // removed: its slot is reclaimed on the next rehash
        }
    }
};

} // namespace lui
