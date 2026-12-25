// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: 0BSD
//
// The runtime library for programs `lui --compile` builds: what compiled code
// calls for printing, for runtime errors, for collecting garbage, and for
// operations whose rules LLVM's own instructions don't follow, such as
// shifting by 64 or more. Its source is built into lui, and built along with
// each program, so it's part of every compiled program. That's why its
// license, 0BSD, asks nothing of anyone who distributes one.
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string_view>
#include <unordered_map>
#include <vector>

extern "C" {

[[noreturn]] void lui_error (const char* message) {
    std::fflush (stdout);
    std::fprintf (stderr, "%s\n", message);
    std::exit (1);
}

void lui_print_int (int64_t v) {
    char text[32];
    const auto end = std::to_chars (text, text + sizeof text, v).ptr;
    std::fwrite (text, 1, static_cast<size_t> (end - text), stdout);
}

// Writes a double into text, which has room for 40 bytes, and returns its
// length: the shortest text that reads back as the same double, with ".0"
// added if it would otherwise look like an int
static size_t double_text (double d, char* text) {
    if (std::isnan (d)) {
        std::memcpy (text, "nan", 3);
        return 3;
    }
    if (std::isinf (d)) {
        std::memcpy (text, d < 0 ? "-inf" : "inf", d < 0 ? 4 : 3);
        return d < 0 ? 4 : 3;
    }
    char* end        = std::to_chars (text, text + 32, d).ptr;
    const size_t len = static_cast<size_t> (end - text);
    if (std::memchr (text, '.', len) == nullptr && std::memchr (text, 'e', len) == nullptr) {
        *end++ = '.';
        *end++ = '0';
    }
    return static_cast<size_t> (end - text);
}

void lui_print_double (double d) {
    char text[40];
    std::fwrite (text, 1, double_text (d, text), stdout);
}

void lui_print_bool (bool b) { std::fputs (b ? "true" : "false", stdout); }
void lui_print_nil() { std::fputs ("nil", stdout); }
void lui_print_tab() { std::fputc ('\t', stdout); }
void lui_print_newline() { std::fputc ('\n', stdout); }

// The garbage collector
//
// Every object the program makes, such as a string, a closure or a table,
// starts with a header, which links it into a list of all objects and says
// where in the object there are pointers to other objects. Compiled code
// points just past the header.
//
// Collection runs only at safe points: where a function starts, and at each
// pass of a loop. Every pointer a function holds there is in its frame: an
// array of slots on its stack that's linked into a chain, which the
// collector walks to find what's in use. Making an object never collects,
// so code between two safe points doesn't need its pointers in the frame.
struct Header {
    Header* next;
    const int64_t* layout; // where the object's pointers are, or null if it has none
    int64_t flags;
    int64_t size; // the bytes after the header
};

constexpr int64_t marked    = 1;
constexpr int64_t permanent = 2; // a constant in the binary, which is never collected or written to

// A layout is an array of int64_t. The first says what kind of object it
// is. A pointer from C, of an opaque type, is never an object: the
// collector only notes that something still refers to it.
constexpr int64_t fixed_layout = 0; // then a count, the offset of each pointer to an object, a count, and the offset of each pointer from C
constexpr int64_t array_layout = 1; // then the element size, then what the elements are (see below)
constexpr int64_t map_layout   = 2; // then whether keys are strings, then what the values are

// What an array's elements or a map's values are
constexpr int64_t no_pointers = 0;
constexpr int64_t objects_in  = 1;
constexpr int64_t c_pointers  = 2;

// A function's slots: first the pointers to objects, then the pointers from C
struct Frame {
    Frame* prev;
    int64_t count;
    int64_t c_count;
    void* slots[];
};

Frame* lui_gc_frames = nullptr; // the frame of the function running now
char lui_gc_wanted   = 0;       // set when a safe point should collect

static Header* objects        = nullptr;
static size_t allocated       = 0;               // bytes made since the last collection
static size_t threshold       = 4 * 1024 * 1024; // collect after making this many
static bool stress            = false;           // collect at every safe point, for testing
static void* const* globals   = nullptr;         // the addresses of globals that hold pointers
static int64_t global_count   = 0;
static void* const* c_globals = nullptr; // and of globals that hold pointers from C
static int64_t c_global_count = 0;

// Pointers from C that gc gave the collector, by address, with the C
// function that frees each one. A collection frees the ones nothing refers
// to; the rest are freed when the program exits. A free function is called
// as one taking a pointer and giving nothing, which is how a function
// taking one pointer is called whatever it gives back.
struct Finalizer {
    void (*free) (void*);
    bool reached;
};
static std::unordered_map<void*, Finalizer>* finalizers = nullptr; // made by the first gc, and never destroyed, so it's there at exit

static void free_all() {
    if (finalizers == nullptr)
        return;
    for (const auto& [address, finalizer] : *finalizers)
        finalizer.free (address);
    finalizers->clear();
}

// gc (value, free), or gc (value, nil) with a null free
void lui_gc_finalize (void* address, void* free) {
    if (address == nullptr)
        return;
    if (free == nullptr) {
        if (finalizers != nullptr)
            finalizers->erase (address);
        return;
    }
    if (finalizers == nullptr)
        finalizers = new std::unordered_map<void*, Finalizer>();
    (*finalizers)[address] = { reinterpret_cast<void (*) (void*)> (free), false };
}

static Header* header_of (const void* object) { return reinterpret_cast<Header*> (const_cast<char*> (static_cast<const char*> (object)) - sizeof (Header)); }

static void owe (size_t bytes) {
    allocated += bytes;
    if (allocated >= threshold)
        lui_gc_wanted = 1;
}

// Memory for an object, filled with zeros, so its pointers are null until
// they're set
void* lui_alloc (int64_t size, const int64_t* layout) {
    auto* header = static_cast<Header*> (std::calloc (1, sizeof (Header) + static_cast<size_t> (size)));
    if (header == nullptr)
        lui_error ("out of memory");
    header->next   = objects;
    header->layout = layout;
    header->size   = size;
    objects        = header;
    owe (sizeof (Header) + static_cast<size_t> (size));
    return header + 1;
}

// Called once by main, before anything else
void lui_gc_start (void* const* addresses, int64_t count, void* const* c_addresses, int64_t c_count) {
    globals        = addresses;
    global_count   = count;
    c_globals      = c_addresses;
    c_global_count = c_count;
    // When main returns, and when an error ends the program
    std::atexit (free_all);
    stress = std::getenv ("LUI_GC_STRESS") != nullptr;
    if (stress)
        lui_gc_wanted = 1;
}

// A string is a block holding its length in bytes as an int64_t, followed
// by the bytes, and a '\0' the length doesn't count, so C can read it.
// Strings never change once made.
static char* string_bytes (void* s) { return static_cast<char*> (s) + 8; }
static const char* string_bytes (const void* s) { return static_cast<const char*> (s) + 8; }
static int64_t string_length (const void* s) { return *static_cast<const int64_t*> (s); }

static void* new_string (const char* a, size_t a_size, const char* b, size_t b_size) {
    if (a_size + b_size > UINT32_MAX)
        lui_error ("string too long");
    void* s                    = lui_alloc (static_cast<int64_t> (8 + a_size + b_size + 1), nullptr); // filled with zeros, so it ends with '\0'
    *static_cast<int64_t*> (s) = static_cast<int64_t> (a_size + b_size);
    std::memcpy (string_bytes (s), a, a_size);
    std::memcpy (string_bytes (s) + a_size, b, b_size);
    return s;
}

void lui_print_string (const void* s) {
    std::fwrite (string_bytes (s), 1, static_cast<size_t> (string_length (s)), stdout);
}

// a .. b
void* lui_concat (const void* a, const void* b) {
    return new_string (string_bytes (a), static_cast<size_t> (string_length (a)), string_bytes (b), static_cast<size_t> (string_length (b)));
}

// A number as text, the way print shows it, for .. to join. It's written
// as a string into buffer, 48 bytes on the caller's stack, so it needs no
// memory of its own.
void lui_int_string (void* buffer, int64_t v) {
    const auto end                  = std::to_chars (string_bytes (buffer), string_bytes (buffer) + 32, v).ptr;
    *static_cast<int64_t*> (buffer) = end - string_bytes (buffer);
}

void lui_double_string (void* buffer, double d) {
    *static_cast<int64_t*> (buffer) = static_cast<int64_t> (double_text (d, string_bytes (buffer)));
}

// -1, 0 or 1 as a is less, equal or greater than b, byte by byte with each
// byte unsigned. A string that another starts with is the lesser.
int32_t lui_string_compare (const void* a, const void* b) {
    if (a == b)
        return 0;
    const auto a_size = string_length (a);
    const auto b_size = string_length (b);
    const int order   = std::memcmp (string_bytes (a), string_bytes (b), static_cast<size_t> (a_size < b_size ? a_size : b_size));
    if (order != 0)
        return order < 0 ? -1 : 1;
    return a_size < b_size ? -1 : a_size > b_size ? 1
                                                  : 0;
}

// The string functions. src/state.cpp has the same functions for the
// interpreter, with the same rules and messages.

[[noreturn]] static void range_error (const char* function, int64_t from, int64_t to, int64_t length) {
    char message[160];
    if (function == nullptr)
        std::snprintf (message, sizeof (message), "index %lld is out of range for a string of length %lld", (long long) from, (long long) length);
    else if (to < 0)
        std::snprintf (message, sizeof (message), "%s from %lld is out of range for a string of length %lld", function, (long long) from, (long long) length);
    else
        std::snprintf (message, sizeof (message), "%s from %lld to %lld is out of range for a string of length %lld", function, (long long) from, (long long) to, (long long) length);
    lui_error (message);
}

// substr (s, from, to): the bytes from `from` up to `to`, not including it
void* lui_substr (const void* s, int64_t from, int64_t to) {
    if (from < 0 || from > to || to > string_length (s))
        range_error ("substr", from, to, string_length (s));
    return new_string (string_bytes (s) + from, static_cast<size_t> (to - from), "", 0);
}

// find (s, part, from): where part first starts at or after from, or -1
int64_t lui_find (const void* s, const void* part, int64_t from) {
    if (from < 0 || from > string_length (s))
        range_error ("find", from, -1, string_length (s));
    const std::string_view text (string_bytes (s), static_cast<size_t> (string_length (s)));
    const auto at = text.find (std::string_view (string_bytes (part), static_cast<size_t> (string_length (part))), static_cast<size_t> (from));
    return at == std::string_view::npos ? -1 : static_cast<int64_t> (at);
}

// byte (s, i): the byte at i, from 0 to 255
int64_t lui_byte (const void* s, int64_t i) {
    if (i < 0 || i >= string_length (s))
        range_error (nullptr, i, -1, string_length (s));
    return static_cast<unsigned char> (string_bytes (s)[i]);
}

// char (code): the character with that code, as UTF-8
void* lui_char (int64_t code) {
    if (code < 0 || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
        char message[64];
        std::snprintf (message, sizeof (message), "%lld isn't a character's code", (long long) code);
        lui_error (message);
    }
    char bytes[4];
    size_t size = 0;
    if (code < 0x80) {
        bytes[size++] = static_cast<char> (code);
    } else if (code < 0x800) {
        bytes[size++] = static_cast<char> (0xC0 | (code >> 6));
        bytes[size++] = static_cast<char> (0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        bytes[size++] = static_cast<char> (0xE0 | (code >> 12));
        bytes[size++] = static_cast<char> (0x80 | ((code >> 6) & 0x3F));
        bytes[size++] = static_cast<char> (0x80 | (code & 0x3F));
    } else {
        bytes[size++] = static_cast<char> (0xF0 | (code >> 18));
        bytes[size++] = static_cast<char> (0x80 | ((code >> 12) & 0x3F));
        bytes[size++] = static_cast<char> (0x80 | ((code >> 6) & 0x3F));
        bytes[size++] = static_cast<char> (0x80 | (code & 0x3F));
    }
    return new_string (bytes, size, "", 0);
}

// Whether a byte continues a UTF-8 character, rather than starting one
static bool continues (char byte) { return (static_cast<unsigned char> (byte) & 0xC0) == 0x80; }

// next_char (s, i): where the character after the one at i starts, or the
// string's length after the last
int64_t lui_next_char (const void* s, int64_t i) {
    const auto length = string_length (s);
    if (i < 0 || i >= length)
        range_error ("next_char", i, -1, length);
    ++i;
    while (i < length && continues (string_bytes (s)[i]))
        ++i;
    return i;
}

// prev_char (s, i): where the character before i starts
int64_t lui_prev_char (const void* s, int64_t i) {
    if (i <= 0 || i > string_length (s))
        range_error ("prev_char", i, -1, string_length (s));
    --i;
    while (i > 0 && continues (string_bytes (s)[i]))
        --i;
    return i;
}

// A runtime error whose message is a string
[[noreturn]] void lui_error_string (const void* message) {
    std::fflush (stdout);
    std::fwrite (string_bytes (message), 1, static_cast<size_t> (string_length (message)), stderr);
    std::fputc ('\n', stderr);
    std::exit (1);
}

void lui_print_table (const void* table) { std::printf ("table: %p", table); }

void lui_print_pointer (const void* pointer) { std::printf ("pointer: %p", pointer); }

// A copy of a string a C function gave, or null for NULL
void* lui_c_string (const char* text) {
    if (text == nullptr)
        return nullptr;
    return new_string (text, std::strlen (text), "", 0);
}

// An array: its length, how many elements there's room for, and the
// elements, one after another. Each element's size is known to the code
// that uses it, and is passed in.
struct Array {
    int64_t length;
    int64_t capacity;
    char* data;
};

// The elements are in memory of their own, which grows, and is freed along
// with the array
void* lui_array_new (int64_t length, int64_t size, const int64_t* layout) {
    auto* array     = static_cast<Array*> (lui_alloc (sizeof (Array), layout));
    array->length   = length;
    array->capacity = length;
    array->data     = static_cast<char*> (std::calloc (length > 0 ? static_cast<size_t> (length * size) : 1, 1));
    if (array->data == nullptr)
        lui_error ("out of memory");
    owe (static_cast<size_t> (length * size));
    return array;
}

[[noreturn]] void lui_index_error (int64_t index, int64_t length) {
    char message[100];
    std::snprintf (message, sizeof message, "index %lld is out of range for an array of length %lld", static_cast<long long> (index), static_cast<long long> (length));
    lui_error (message);
}

// Where to store the element at index, when it isn't inside the array:
// compiled code stores inside the array itself. At the length, the array
// grows by one, with room for more made ahead of time.
void* lui_array_store (void* a, int64_t index, int64_t size) {
    auto* array = static_cast<Array*> (a);
    if (static_cast<uint64_t> (index) < static_cast<uint64_t> (array->length))
        return array->data + index * size;
    if (index != array->length)
        lui_index_error (index, array->length);
    if (array->length == array->capacity) {
        const auto old  = array->capacity;
        array->capacity = array->capacity < 4 ? 4 : array->capacity * 2;
        array->data     = static_cast<char*> (std::realloc (array->data, static_cast<size_t> (array->capacity * size)));
        if (array->data == nullptr)
            lui_error ("out of memory");
        owe (static_cast<size_t> ((array->capacity - old) * size));
    }
    return array->data + array->length++ * size;
}

// A map from keys to 16-byte slots, which hold any value. A key is an int
// or a bool as its bits, or a string as its pointer, which is hashed and
// compared by its bytes.
struct Slot {
    alignas (8) char bytes[16];
};

struct KeyHash {
    bool strings;
    size_t operator() (int64_t key) const {
        if (! strings)
            return std::hash<int64_t> {}(key);
        const void* s = reinterpret_cast<const void*> (key);
        return std::hash<std::string_view> {}(std::string_view (string_bytes (s), static_cast<size_t> (string_length (s))));
    }
};

struct KeyEqual {
    bool strings;
    bool operator() (int64_t a, int64_t b) const {
        return strings ? lui_string_compare (reinterpret_cast<const void*> (a), reinterpret_cast<const void*> (b)) == 0 : a == b;
    }
};

using Map = std::unordered_map<int64_t, Slot, KeyHash, KeyEqual>;

// The map is made inside an object, and destroyed when the object is collected
void* lui_map_new (const int64_t* layout) {
    const bool strings = layout[1] != 0;
    return new (lui_alloc (sizeof (Map), layout)) Map (8, KeyHash { strings }, KeyEqual { strings });
}

// The slot for key, or null when there isn't one
void* lui_map_find (void* map, int64_t key) {
    auto& m       = *static_cast<Map*> (map);
    const auto it = m.find (key);
    return it == m.end() ? nullptr : it->second.bytes;
}

// The slot for key, made if there isn't one
void* lui_map_store (void* map, int64_t key) {
    const auto [it, added] = static_cast<Map*> (map)->try_emplace (key);
    if (added)
        owe (64); // about what a map entry takes
    return it->second.bytes;
}

static std::vector<Header*> gray; // objects marked, whose pointers haven't been followed yet

static void mark (const void* object) {
    if (object == nullptr)
        return;
    Header* header = header_of (object);
    if ((header->flags & (marked | permanent)) != 0)
        return;
    header->flags |= marked;
    if (header->layout != nullptr)
        gray.push_back (header);
}

static void mark_at (const char* address) { mark (*reinterpret_cast<void* const*> (address)); }

// Notes that something still refers to a pointer from C
static void reach (const void* pointer) {
    if (pointer == nullptr || finalizers == nullptr || finalizers->empty())
        return;
    if (const auto it = finalizers->find (const_cast<void*> (pointer)); it != finalizers->end())
        it->second.reached = true;
}

static void reach_at (const char* address) { reach (*reinterpret_cast<void* const*> (address)); }

// Marks what an object points to
static void trace (Header* header) {
    const int64_t* layout = header->layout;
    const char* object    = reinterpret_cast<const char*> (header + 1);
    switch (layout[0]) {
        case fixed_layout: {
            const int64_t count = layout[1];
            for (int64_t i = 0; i < count; ++i)
                mark_at (object + layout[2 + i]);
            const int64_t* c_offsets = layout + 3 + count;
            for (int64_t i = 0; i < c_offsets[-1]; ++i)
                reach_at (object + c_offsets[i]);
            break;
        }
        case array_layout: {
            const auto* array = reinterpret_cast<const Array*> (object);
            if (layout[2] == objects_in) {
                for (int64_t i = 0; i < array->length; ++i)
                    mark_at (array->data + i * layout[1]);
            } else if (layout[2] == c_pointers) {
                for (int64_t i = 0; i < array->length; ++i)
                    reach_at (array->data + i * layout[1]);
            }
            break;
        }
        default: { // a map
            for (const auto& [key, slot] : *reinterpret_cast<const Map*> (object)) {
                if (layout[1] != 0)
                    mark (reinterpret_cast<const void*> (key));
                if (layout[2] == objects_in)
                    mark_at (slot.bytes);
                else if (layout[2] == c_pointers)
                    reach_at (slot.bytes);
            }
            break;
        }
    }
}

static void destroy (Header* header) {
    if (header->layout != nullptr) {
        if (header->layout[0] == array_layout)
            std::free (reinterpret_cast<Array*> (header + 1)->data);
        else if (header->layout[0] == map_layout)
            reinterpret_cast<Map*> (header + 1)->~Map();
    }
    std::free (header);
}

// Lui functions given to C to call. C is given a handle as user data,
// which the function compiled for the call reads the closure from. A
// handle refers to its closure weakly: a collection that frees the
// closure clears it, and a call from C after that does nothing. Since C
// can still hold a handle, each lasts until the program exits.
struct Callback {
    void* closure;
};
static std::unordered_map<void*, Callback*>* callbacks = nullptr; // by closure; made by the first, and never destroyed

// The handle for a closure: the same one each time, and null for null
void* lui_callback (void* closure) {
    if (closure == nullptr)
        return nullptr;
    if (callbacks == nullptr)
        callbacks = new std::unordered_map<void*, Callback*>();
    auto& handle = (*callbacks)[closure];
    if (handle == nullptr)
        handle = new Callback { closure };
    return handle;
}

// Clears the handles of the closures this collection frees
static void clear_callbacks() {
    if (callbacks == nullptr)
        return;
    for (auto it = callbacks->begin(); it != callbacks->end();) {
        if ((header_of (it->first)->flags & (marked | permanent)) == 0) {
            it->second->closure = nullptr;
            it                  = callbacks->erase (it);
        } else {
            ++it;
        }
    }
}

// Marks everything the frames and the globals point to, and whatever that
// points to, then frees every object that wasn't marked
void lui_gc_collect() {
    for (const Frame* frame = lui_gc_frames; frame != nullptr; frame = frame->prev) {
        for (int64_t i = 0; i < frame->count; ++i)
            mark (frame->slots[i]);
        for (int64_t i = 0; i < frame->c_count; ++i)
            reach (frame->slots[frame->count + i]);
    }
    for (int64_t i = 0; i < global_count; ++i)
        mark (*static_cast<void* const*> (globals[i]));
    for (int64_t i = 0; i < c_global_count; ++i)
        reach (*static_cast<void* const*> (c_globals[i]));
    while (! gray.empty()) {
        Header* header = gray.back();
        gray.pop_back();
        trace (header);
    }

    // Frees the pointers from C nothing refers to. Each is taken out of the
    // table first, so it's never freed twice.
    if (finalizers != nullptr) {
        for (auto it = finalizers->begin(); it != finalizers->end();) {
            if (it->second.reached) {
                it->second.reached = false;
                ++it;
                continue;
            }
            const auto [address, finalizer] = *it;
            it                              = finalizers->erase (it);
            finalizer.free (address);
        }
    }

    clear_callbacks();

    size_t live   = 0;
    Header** link = &objects;
    while (Header* header = *link) {
        if ((header->flags & marked) != 0) {
            header->flags &= ~marked;
            live += sizeof (Header) + static_cast<size_t> (header->size);
            if (header->layout != nullptr && header->layout[0] == array_layout)
                live += static_cast<size_t> (reinterpret_cast<Array*> (header + 1)->capacity * header->layout[1]);
            link = &header->next;
        } else {
            *link = header->next;
            destroy (header);
        }
    }

    // Collect again once as much again has been made as is in use now
    allocated     = 0;
    threshold     = live * 2 > 4 * 1024 * 1024 ? live * 2 : 4 * 1024 * 1024;
    lui_gc_wanted = stress ? 1 : 0;
}

// a % b with the sign of a. The smallest int % -1 is 0.
int64_t lui_remainder (int64_t a, int64_t b) {
    if (b == 0)
        lui_error ("integer remainder by zero");
    return b == -1 ? 0 : a % b;
}

int64_t lui_shift_left (int64_t a, int64_t n) {
    if (n < 0)
        lui_error ("negative shift amount");
    return n >= 64 ? 0 : static_cast<int64_t> (static_cast<uint64_t> (a) << n);
}

// Copies the sign bit, so shifting a negative number 64 or more gives -1
int64_t lui_shift_right (int64_t a, int64_t n) {
    if (n < 0)
        lui_error ("negative shift amount");
    return n >= 64 ? (a < 0 ? -1 : 0) : a >> n;
}

// Compares an int with a double exactly, without rounding the int to a
// double first: -1, 0 or 1 as i is less, equal or greater, and 2 if d is NaN
int32_t lui_compare_int_double (int64_t i, double d) {
    if (std::isnan (d))
        return 2;
    if (d >= 9223372036854775808.0)
        return -1;
    if (d < -9223372036854775808.0)
        return 1;
    const auto whole = static_cast<int64_t> (d); // d with its fraction dropped, which is exact
    if (i != whole)
        return i < whole ? -1 : 1;
    const double rest = d - static_cast<double> (whole);
    return rest > 0 ? -1 : rest < 0 ? 1
                                    : 0;
}
}
