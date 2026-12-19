// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

// Not named string.hpp: with src/ on the include path, that name would hide <string>.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string_view>
#include <unordered_set>

#include "heap.hpp"

namespace lui {

/** An immutable string: one heap block holding a header (length, hash and
    flags for the garbage collector) followed directly by the bytes. Only a
    StringTable creates and frees them. */
class String {
public:
    String (const String&)            = delete;
    String& operator= (const String&) = delete;

    uint32_t length() const noexcept { return _length; }
    uint32_t hash() const noexcept { return _hash; }

    /** The bytes, followed by a '\0' that isn't counted in length(). The bytes
        themselves may also contain '\0'. */
    const char* data() const noexcept { return reinterpret_cast<const char*> (this + 1); }

    std::string_view view() const noexcept { return { data(), _length }; }

    /** Marks the string as reachable, while collecting. */
    void mark() const noexcept { _marked = true; }

    /** True for a string that's never collected, such as one in a program's
        syntax tree. */
    bool is_fixed() const noexcept { return _fixed; }

    /** FNV-1a: simple and fast for short strings. Hashing `a` and then `b`
        gives the same hash as hashing them joined. */
    static uint32_t hash_of (std::string_view a, std::string_view b = {}) noexcept {
        uint32_t h = 2166136261u;
        for (std::string_view text : { a, b }) {
            for (char c : text) {
                h ^= static_cast<unsigned char> (c);
                h *= 16777619u;
            }
        }
        return h;
    }

private:
    friend class StringTable;

    String (uint32_t length, uint32_t hash) noexcept
        : _length (length), _hash (hash) {}

    uint32_t _length;
    uint32_t _hash;
    mutable bool _marked { false };
    mutable bool _fixed { false };
};

/** Creates, interns and frees strings. There is only ever one String for each
    distinct text, so two strings are equal exactly when their pointers are.

    Strings and the table's index are allocated from a Heap: the interpreter's,
    or the table's own when it's made without one, for parsing on its own.
    The garbage collector marks the strings that can still be reached, and
    sweep() frees the rest, except fixed strings, which live as long as the
    table. Each interpreter has its own table: there is no global table. */
class StringTable {
public:
    /** A table with a heap of its own. */
    StringTable()
        : _own_heap (std::make_unique<Heap>()), _heap (*_own_heap), _strings (0, Hash {}, Equal {}, HeapAllocator<const String*> (_heap)) {}

    /** A table whose strings and index come from `heap`, which must outlive it. */
    explicit StringTable (Heap& heap)
        : _heap (heap), _strings (0, Hash {}, Equal {}, HeapAllocator<const String*> (_heap)) {}

    StringTable (const StringTable&)            = delete;
    StringTable& operator= (const StringTable&) = delete;

    ~StringTable() {
        for (const String* s : _strings)
            free (s);
        _strings.clear();
    }

    /** The one String with this text, created if it doesn't exist yet. */
    const String* intern (std::string_view text) { return intern (text, {}); }

    /** The one String with the text of `a` followed by `b`. The joined text
        is written straight into a new string, if one is needed. */
    const String* intern (std::string_view a, std::string_view b) {
        const Parts parts { a, b };
        if (auto it = _strings.find (parts); it != _strings.end())
            return *it;

        // Header, bytes and a terminating '\0' in a single allocation
        const std::size_t length = a.size() + b.size();
        void* block              = _heap.allocate (size_of (length));
        auto* s                  = new (block) String (static_cast<uint32_t> (length), String::hash_of (a, b));
        char* bytes              = reinterpret_cast<char*> (s + 1);
        if (! a.empty())
            std::memcpy (bytes, a.data(), a.size());
        if (! b.empty())
            std::memcpy (bytes + a.size(), b.data(), b.size());
        bytes[length] = '\0';

        try {
            _strings.insert (s);
        } catch (...) {
            free (s);
            throw;
        }
        return s;
    }

    /** Like intern(), but the string is fixed: never collected. For strings a
        program's syntax tree holds, since the tree isn't something the
        collector looks through. */
    const String* intern_fixed (std::string_view text) {
        const String* s = intern (text);
        s->_fixed       = true;
        return s;
    }

    /** The String with this text, or null if there isn't one. Never creates one. */
    const String* find (std::string_view text) const {
        const auto it = _strings.find (Parts { text, {} });
        return it == _strings.end() ? nullptr : *it;
    }

    /** Frees every string that wasn't marked and isn't fixed, and clears the
        marks of the rest. */
    void sweep() noexcept {
        for (auto it = _strings.begin(); it != _strings.end();) {
            const String* s = *it;
            if (s->_marked || s->_fixed) {
                s->_marked = false;
                ++it;
            } else {
                it = _strings.erase (it);
                free (s);
            }
        }
    }

    /** Number of distinct strings. */
    std::size_t size() const noexcept { return _strings.size(); }

private:
    // A text in two parts, for finding a joined string without joining it first
    struct Parts {
        std::string_view a, b;
    };

    // Transparent hash and equality, so find() can look up by text without
    // creating a String. A String's hash is stored, so it's never recalculated.
    struct Hash {
        using is_transparent = void;
        std::size_t operator() (const String* s) const noexcept { return s->hash(); }
        std::size_t operator() (const Parts& p) const noexcept { return String::hash_of (p.a, p.b); }
    };

    struct Equal {
        using is_transparent = void;
        bool operator() (const String* a, const String* b) const noexcept { return a == b; }
        bool operator() (const String* s, const Parts& p) const noexcept { return matches (s, p); }
        bool operator() (const Parts& p, const String* s) const noexcept { return matches (s, p); }

        static bool matches (const String* s, const Parts& p) noexcept {
            const std::string_view text = s->view();
            return text.size() == p.a.size() + p.b.size()
                   && text.substr (0, p.a.size()) == p.a
                   && text.substr (p.a.size()) == p.b;
        }
    };

    static std::size_t size_of (std::size_t length) noexcept { return sizeof (String) + length + 1; }

    void free (const String* s) noexcept {
        _heap.free (const_cast<String*> (s), size_of (s->length()));
    }

    std::unique_ptr<Heap> _own_heap; // only when made without a heap; declared first, so it's destroyed last
    Heap& _heap;
    std::unordered_set<const String*, Hash, Equal, HeapAllocator<const String*>> _strings;
};

} // namespace lui
