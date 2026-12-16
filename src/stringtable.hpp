#pragma once

// Not named string.hpp: with src/ on the include path, that name would hide <string>.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string_view>
#include <unordered_set>

/** An immutable string: one heap block holding a header (length and hash)
    followed directly by the bytes. Only a StringTable creates and frees them. */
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

    /** FNV-1a: simple and fast for short strings. */
    static uint32_t hash_of (std::string_view text) noexcept {
        uint32_t h = 2166136261u;
        for (char c : text) {
            h ^= static_cast<unsigned char> (c);
            h *= 16777619u;
        }
        return h;
    }

private:
    friend class StringTable;

    String (uint32_t length, uint32_t hash) noexcept
        : _length (length), _hash (hash) {}

    uint32_t _length;
    uint32_t _hash;
};

/** Creates, interns and owns strings. There is only ever one String for each
    distinct text, so two strings are equal exactly when their pointers are.

    Every String lives until the table is destroyed. Until the language has a
    garbage collector, nothing frees an unused string sooner. Each interpreter
    owns its own table: there is no global table. */
class StringTable {
public:
    StringTable()                               = default;
    StringTable (const StringTable&)            = delete;
    StringTable& operator= (const StringTable&) = delete;

    ~StringTable() {
        for (const String* s : _strings)
            ::operator delete (const_cast<String*> (s));
    }

    /** The one String with this text, created if it doesn't exist yet. */
    const String* intern (std::string_view text) {
        if (auto it = _strings.find (text); it != _strings.end())
            return *it;

        // Header, bytes and a terminating '\0' in a single allocation
        void* block = ::operator new (sizeof (String) + text.size() + 1);
        auto* s     = new (block) String (static_cast<uint32_t> (text.size()), String::hash_of (text));
        char* bytes = reinterpret_cast<char*> (s + 1);
        if (! text.empty())
            std::memcpy (bytes, text.data(), text.size());
        bytes[text.size()] = '\0';

        _strings.insert (s);
        return s;
    }

    /** Number of distinct strings. */
    std::size_t size() const noexcept { return _strings.size(); }

private:
    // Transparent hash and equality, so find() can look up by string_view
    // without creating a String. A String's hash is stored, so it's never
    // recalculated.
    struct Hash {
        using is_transparent = void;
        std::size_t operator() (const String* s) const noexcept { return s->hash(); }
        std::size_t operator() (std::string_view text) const noexcept { return String::hash_of (text); }
    };

    struct Equal {
        using is_transparent = void;
        bool operator() (const String* a, const String* b) const noexcept { return a == b; }
        bool operator() (const String* a, std::string_view b) const noexcept { return a->view() == b; }
        bool operator() (std::string_view a, const String* b) const noexcept { return a == b->view(); }
    };

    std::unordered_set<const String*, Hash, Equal> _strings;
};
