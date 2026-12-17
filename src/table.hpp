#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "value.hpp"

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

    For now, the interpreter that made a table owns it until the interpreter
    is destroyed. */
class Table {
public:
    Table() = default;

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
        if (static_cast<uint64_t> (index) == _array.size()) {
            _array.push_back (value);
            migrate();
        } else {
            set (index, value);
        }
    }

    /** Drops nils from the end of the array part. */
    void trim() noexcept {
        while (! _array.empty() && _array.back().is_nil())
            _array.pop_back();
    }

    /** Makes room ahead of time for `array` keys in the array part and `hash`
        keys in the hash part, so filling them doesn't allocate again. */
    void reserve (std::size_t array, std::size_t hash) {
        _array.reserve (array);
        if (hash > 0 && capacity_for (hash) > _capacity)
            rehash (capacity_for (hash));
    }

    /** The number of keys in the array part, holes included. */
    std::size_t array_size() const noexcept { return _array.size(); }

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

    std::vector<Value> _array;
    std::unique_ptr<Node[]> _nodes;
    std::size_t _capacity { 0 }; // 0 or a power of two
    std::size_t _count { 0 };    // slots holding a key, removed keys included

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
        auto old                = std::move (_nodes);
        const auto old_capacity = _capacity;

        _nodes    = std::make_unique<Node[]> (capacity);
        _capacity = capacity;
        _count    = 0;

        for (std::size_t i = 0; i < old_capacity; ++i) {
            if (old[i].value.is_nil())
                continue;
            Node& node = _nodes[find_slot (old[i].key)];
            node       = old[i];
            ++_count;
        }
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
