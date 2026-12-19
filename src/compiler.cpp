#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "builtins.hpp"
#include "compiler.hpp"
#include "types.hpp"

namespace lui::compiler {

namespace {

// The runtime library: what compiled code calls for printing, for runtime
// errors, and for operations whose rules LLVM's own instructions don't
// follow, such as shifting by 64 or more. It's built along with each binary.
constexpr const char* runtime_source = R"runtime(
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

// A layout is an array of int64_t. The first says what kind of object it is.
constexpr int64_t fixed_layout = 0; // then a count, then the offset of each pointer
constexpr int64_t array_layout = 1; // then the element size, then whether elements are pointers
constexpr int64_t map_layout   = 2; // then whether keys are strings, then whether values are pointers

struct Frame {
    Frame* prev;
    int64_t count;
    void* slots[];
};

Frame* lui_gc_frames = nullptr; // the frame of the function running now
char lui_gc_wanted   = 0;       // set when a safe point should collect

static Header* objects = nullptr;
static size_t allocated = 0;              // bytes made since the last collection
static size_t threshold = 4 * 1024 * 1024; // collect after making this many
static bool stress      = false;          // collect at every safe point, for testing
static void* const* globals = nullptr;    // the addresses of globals that hold pointers
static int64_t global_count = 0;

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
void lui_gc_start (void* const* addresses, int64_t count) {
    globals      = addresses;
    global_count = count;
    stress       = std::getenv ("LUI_GC_STRESS") != nullptr;
    if (stress)
        lui_gc_wanted = 1;
}

// A string is a block holding its length in bytes as an int64_t, followed
// by the bytes. Strings never change once made.
static char* string_bytes (void* s) { return static_cast<char*> (s) + 8; }
static const char* string_bytes (const void* s) { return static_cast<const char*> (s) + 8; }
static int64_t string_length (const void* s) { return *static_cast<const int64_t*> (s); }

static void* new_string (const char* a, size_t a_size, const char* b, size_t b_size) {
    if (a_size + b_size > UINT32_MAX)
        lui_error ("string too long");
    void* s                       = lui_alloc (static_cast<int64_t> (8 + a_size + b_size), nullptr);
    *static_cast<int64_t*> (s)    = static_cast<int64_t> (a_size + b_size);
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
    const auto end             = std::to_chars (string_bytes (buffer), string_bytes (buffer) + 32, v).ptr;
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
    return a_size < b_size ? -1 : a_size > b_size ? 1 : 0;
}

// A runtime error whose message is a string
[[noreturn]] void lui_error_string (const void* message) {
    std::fflush (stdout);
    std::fwrite (string_bytes (message), 1, static_cast<size_t> (string_length (message)), stderr);
    std::fputc ('\n', stderr);
    std::exit (1);
}

void lui_print_table (const void* table) { std::printf ("table: %p", table); }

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

// Marks what an object points to
static void trace (Header* header) {
    const int64_t* layout = header->layout;
    const char* object    = reinterpret_cast<const char*> (header + 1);
    switch (layout[0]) {
        case fixed_layout:
            for (int64_t i = 0; i < layout[1]; ++i)
                mark_at (object + layout[2 + i]);
            break;
        case array_layout: {
            const auto* array = reinterpret_cast<const Array*> (object);
            if (layout[2] != 0) {
                for (int64_t i = 0; i < array->length; ++i)
                    mark_at (array->data + i * layout[1]);
            }
            break;
        }
        default: { // a map
            for (const auto& [key, slot] : *reinterpret_cast<const Map*> (object)) {
                if (layout[1] != 0)
                    mark (reinterpret_cast<const void*> (key));
                if (layout[2] != 0)
                    mark_at (slot.bytes);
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

// Marks everything the frames and the globals point to, and whatever that
// points to, then frees every object that wasn't marked
void lui_gc_collect() {
    for (const Frame* frame = lui_gc_frames; frame != nullptr; frame = frame->prev) {
        for (int64_t i = 0; i < frame->count; ++i)
            mark (frame->slots[i]);
    }
    for (int64_t i = 0; i < global_count; ++i)
        mark (*static_cast<void* const*> (globals[i]));
    while (! gray.empty()) {
        Header* header = gray.back();
        gray.pop_back();
        trace (header);
    }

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
    return rest > 0 ? -1 : rest < 0 ? 1 : 0;
}

}
)runtime";

// What the generated code calls in the runtime library
constexpr const char* runtime_declarations = R"(declare void @lui_print_int(i64)
declare void @lui_print_double(double)
declare void @lui_print_bool(i1)
declare void @lui_print_nil()
declare void @lui_print_tab()
declare void @lui_print_newline()
declare i64 @lui_remainder(i64, i64)
declare i64 @lui_shift_left(i64, i64)
declare i64 @lui_shift_right(i64, i64)
declare i32 @lui_compare_int_double(i64, double)
declare ptr @lui_alloc(i64, ptr)
declare void @lui_gc_start(ptr, i64)
declare void @lui_gc_collect()
declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)
@lui_gc_frames = external global ptr
@lui_gc_wanted = external global i8
declare void @lui_print_string(ptr)
declare ptr @lui_concat(ptr, ptr)
declare void @lui_int_string(ptr, i64)
declare void @lui_double_string(ptr, double)
declare i32 @lui_string_compare(ptr, ptr)
declare void @lui_error_string(ptr)
declare void @lui_print_table(ptr)
declare ptr @lui_array_new(i64, i64, ptr)
declare void @lui_index_error(i64, i64)
declare ptr @lui_array_store(ptr, i64, i64)
declare ptr @lui_map_new(ptr)
declare ptr @lui_map_find(ptr, i64)
declare ptr @lui_map_store(ptr, i64)

@lui.string.empty.object = private constant { { ptr, ptr, i64, i64 }, { i64, [0 x i8] } } { { ptr, ptr, i64, i64 } { ptr null, ptr null, i64 2, i64 0 }, { i64, [0 x i8] } zeroinitializer }, align 8
@lui.string.empty = private alias { i64, [0 x i8] }, getelementptr inbounds ({ { ptr, ptr, i64, i64 }, { i64, [0 x i8] } }, ptr @lui.string.empty.object, i32 0, i32 1)
@lui.layout.cell = private constant [3 x i64] [i64 0, i64 1, i64 0]
)";

// The header in front of a constant object, such as a string literal: one
// the garbage collector leaves alone
constexpr const char* permanent_header = "{ ptr, ptr, i64, i64 } { ptr null, ptr null, i64 2, i64 0 }";

[[noreturn]] void unsupported (const SourceLocation& where, const std::string& what) {
    throw std::runtime_error (std::format ("error:{}:{} the compiler can't compile {} yet", where.line, where.col, what));
}

// Whether code makes objects itself: strings, tables, closures or cells.
// Storing into a table doesn't: an array's elements, and a map's entries,
// are in memory of the table's own. Only code that makes objects needs a
// safe point. Code that makes none adds nothing
// for the collector to find, and a function it calls that makes some has a
// safe point of its own. That keeps safe points out of loops that only work
// on numbers, such as one that processes samples.
bool makes_objects (const Expr& expr);
bool makes_objects (const Block& block);

bool makes_objects (const ExprPtr& expr) { return expr != nullptr && makes_objects (*expr); }

bool makes_objects (const Expr& expr) {
    return std::visit (
        [] (const auto& node) -> bool {
            using Node = std::decay_t<decltype (node)>;
            if constexpr (std::is_same_v<Node, Binary>)
                return node.op == Token::concat || makes_objects (node.lhs) || makes_objects (node.rhs);
            else if constexpr (std::is_same_v<Node, Logical>)
                return makes_objects (node.lhs) || makes_objects (node.rhs);
            else if constexpr (std::is_same_v<Node, Conditional>)
                return makes_objects (node.condition) || makes_objects (node.then) || makes_objects (node.otherwise);
            else if constexpr (std::is_same_v<Node, Unary>)
                return makes_objects (node.operand);
            else if constexpr (std::is_same_v<Node, Function>)
                return ! node.captures.empty(); // a function that captures nothing is a constant
            else if constexpr (std::is_same_v<Node, TableConstructor>)
                return true;
            else if constexpr (std::is_same_v<Node, Call>)
                return makes_objects (node.callee) || std::ranges::any_of (node.args, [] (const ExprPtr& arg) { return makes_objects (arg); });
            else if constexpr (std::is_same_v<Node, Index>)
                return makes_objects (node.object) || makes_objects (node.key);
            else {
                static_assert (std::is_same_v<Node, Literal> || std::is_same_v<Node, Variable>);
                return false;
            }
        },
        expr.node);
}

bool makes_objects (const Block& block) {
    return std::ranges::any_of (block, [] (const StmtPtr& stmt) {
        return std::visit (
            [] (const auto& node) -> bool {
                using Node = std::decay_t<decltype (node)>;
                if constexpr (std::is_same_v<Node, VarAssign>)
                    return node.binding.kind == Binding::local_cell || makes_objects (node.init);
                else if constexpr (std::is_same_v<Node, Assign> || std::is_same_v<Node, ExprStmt>)
                    return makes_objects (node.expr);
                else if constexpr (std::is_same_v<Node, IndexAssign>)
                    return makes_objects (node.object) || makes_objects (node.key) || makes_objects (node.value);
                else if constexpr (std::is_same_v<Node, IndexUpdate>)
                    return node.op == Token::concat || makes_objects (node.object) || makes_objects (node.key) || makes_objects (node.value);
                else if constexpr (std::is_same_v<Node, Return>)
                    return makes_objects (node.value);
                else if constexpr (std::is_same_v<Node, While>)
                    return makes_objects (node.condition) || makes_objects (node.body);
                else if constexpr (std::is_same_v<Node, If>)
                    return makes_objects (node.otherwise) || std::ranges::any_of (node.branches, [] (const If::Branch& branch) { return makes_objects (branch.condition) || makes_objects (branch.body); });
                else
                    return false;
            },
            stmt->node);
    });
}

// Whether working out an expression calls a script function. A call is
// where a collection can happen, since a function can start with a safe
// point, so a pointer held while an expression like this is worked out has
// to be in the frame. The built-in functions never collect.
bool calls (const ExprPtr& expr);

bool calls (const Expr& expr) {
    return std::visit (
        [] (const auto& node) -> bool {
            using Node = std::decay_t<decltype (node)>;
            if constexpr (std::is_same_v<Node, Call>)
                // Built-in and C functions can't call Lui functions
                return (node.callee->type->kind != Type::builtin && node.external == nullptr) || std::ranges::any_of (node.args, [] (const ExprPtr& arg) { return calls (arg); });
            else if constexpr (std::is_same_v<Node, Binary> || std::is_same_v<Node, Logical>)
                return calls (node.lhs) || calls (node.rhs);
            else if constexpr (std::is_same_v<Node, Conditional>)
                return calls (node.condition) || calls (node.then) || calls (node.otherwise);
            else if constexpr (std::is_same_v<Node, Unary>)
                return calls (node.operand);
            else if constexpr (std::is_same_v<Node, Index>)
                return calls (node.object) || calls (node.key);
            else if constexpr (std::is_same_v<Node, TableConstructor>)
                return std::ranges::any_of (node.entries, [] (const TableConstructor::Entry& entry) { return calls (entry.key) || calls (entry.value); });
            else {
                // A function's body doesn't run until it's called
                static_assert (std::is_same_v<Node, Literal> || std::is_same_v<Node, Variable> || std::is_same_v<Node, Function>);
                return false;
            }
        },
        expr.node);
}

bool calls (const ExprPtr& expr) { return expr != nullptr && calls (*expr); }

bool calls (const Block& block) {
    return std::ranges::any_of (block, [] (const StmtPtr& stmt) {
        return std::visit (
            [] (const auto& node) -> bool {
                using Node = std::decay_t<decltype (node)>;
                if constexpr (std::is_same_v<Node, VarAssign>)
                    return calls (node.init);
                else if constexpr (std::is_same_v<Node, Assign> || std::is_same_v<Node, ExprStmt>)
                    return calls (node.expr);
                else if constexpr (std::is_same_v<Node, IndexAssign> || std::is_same_v<Node, IndexUpdate>)
                    return calls (node.object) || calls (node.key) || calls (node.value);
                else if constexpr (std::is_same_v<Node, Return>)
                    return calls (node.value);
                else if constexpr (std::is_same_v<Node, While>)
                    return calls (node.condition) || calls (node.body);
                else if constexpr (std::is_same_v<Node, If>)
                    return calls (node.otherwise) || std::ranges::any_of (node.branches, [] (const If::Branch& branch) { return calls (branch.condition) || calls (branch.body); });
                else
                    return false;
            },
            stmt->node);
    });
}

// The names of the globals that are assigned anywhere in a program, inside
// functions too
void assigned_globals (const Block& block, std::set<std::string>& names);

void assigned_globals (const ExprPtr& expr, std::set<std::string>& names) {
    if (expr == nullptr)
        return;
    std::visit (
        [&] (const auto& node) {
            using Node = std::decay_t<decltype (node)>;
            if constexpr (std::is_same_v<Node, Function>) {
                assigned_globals (node.body, names);
            } else if constexpr (std::is_same_v<Node, Call>) {
                assigned_globals (node.callee, names);
                for (const auto& arg : node.args)
                    assigned_globals (arg, names);
            } else if constexpr (std::is_same_v<Node, Binary> || std::is_same_v<Node, Logical>) {
                assigned_globals (node.lhs, names);
                assigned_globals (node.rhs, names);
            } else if constexpr (std::is_same_v<Node, Conditional>) {
                assigned_globals (node.condition, names);
                assigned_globals (node.then, names);
                assigned_globals (node.otherwise, names);
            } else if constexpr (std::is_same_v<Node, Unary>) {
                assigned_globals (node.operand, names);
            } else if constexpr (std::is_same_v<Node, Index>) {
                assigned_globals (node.object, names);
                assigned_globals (node.key, names);
            } else if constexpr (std::is_same_v<Node, TableConstructor>) {
                for (const auto& entry : node.entries) {
                    assigned_globals (entry.key, names);
                    assigned_globals (entry.value, names);
                }
            } else {
                static_assert (std::is_same_v<Node, Literal> || std::is_same_v<Node, Variable>);
            }
        },
        expr->node);
}

void assigned_globals (const Block& block, std::set<std::string>& names) {
    for (const auto& stmt : block) {
        std::visit (
            [&] (const auto& node) {
                using Node = std::decay_t<decltype (node)>;
                if constexpr (std::is_same_v<Node, Assign>) {
                    if (node.binding.kind == Binding::global)
                        names.insert (node.name);
                    assigned_globals (node.expr, names);
                } else if constexpr (std::is_same_v<Node, VarAssign>) {
                    assigned_globals (node.init, names);
                } else if constexpr (std::is_same_v<Node, ExprStmt>) {
                    assigned_globals (node.expr, names);
                } else if constexpr (std::is_same_v<Node, Return>) {
                    assigned_globals (node.value, names);
                } else if constexpr (std::is_same_v<Node, IndexAssign> || std::is_same_v<Node, IndexUpdate>) {
                    assigned_globals (node.object, names);
                    assigned_globals (node.key, names);
                    assigned_globals (node.value, names);
                } else if constexpr (std::is_same_v<Node, While>) {
                    assigned_globals (node.condition, names);
                    assigned_globals (node.body, names);
                } else if constexpr (std::is_same_v<Node, If>) {
                    for (const auto& branch : node.branches) {
                        assigned_globals (branch.condition, names);
                        assigned_globals (branch.body, names);
                    }
                    assigned_globals (node.otherwise, names);
                }
            },
            stmt->node);
    }
}

// A value in the generated code: an instruction's result such as %t3, or a
// constant such as 42, with its type
struct Operand {
    std::string text;
    TypeRef type;
};

class Compiler {
public:
    std::string program (std::span<const Program* const> programs) {
        // The top-level code of every program, as one: each module's before
        // the code that imports it
        std::vector<const Stmt*> program;
        for (const Program* part : programs) {
            for (const auto& stmt : *part)
                program.push_back (stmt.get());
        }

        // Every global's type is known before anything is compiled, since a
        // function can use globals declared after it
        std::map<std::string, int> declarations;
        for (const Stmt* stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node)) {
                ++declarations[node->name];
                _globals.emplace (node->name, node->var_type);
            }
        }

        // A top-level function's global starts out holding it, so a function
        // can call one declared after it. A global that's never assigned is
        // a constant to LLVM, which then calls the function directly.
        //
        // One declared once and never assigned is a constant: reading it
        // gives its closure itself, so calling it calls the function
        // directly. Its code's name is chosen before any function is
        // compiled, so a function can call one declared after it that way.
        std::set<std::string> assigned;
        for (const Program* part : programs)
            assigned_globals (*part, assigned);
        std::map<const VarAssign*, std::string> codes;
        for (const Stmt* stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node); node && node->is_function) {
                const auto code = std::format ("lui.f.{}.{}", _next_function++, node->name);
                codes.emplace (node, code);
                if (declarations[node->name] == 1 && ! assigned.contains (node->name))
                    _constant_globals.emplace (node->name, closure_constant (code));
            }
        }
        std::map<std::string, std::string> initial;
        for (const Stmt* stmt : program) {
            if (const auto* node = std::get_if<VarAssign> (&stmt->node); node && node->is_function) {
                const auto closure = function_value (std::get<Function> (node->init->node), *node->init, node->name, codes.at (node));
                _top_level.emplace (node, closure.text);
                initial.emplace (node->name, closure.text);
            }
        }
        for (const auto& [name, type] : _globals) {
            const auto it = initial.find (name);
            _module += std::format ("@{} = internal global {} {}\n", global_name (name), ir_type (type, {}), it != initial.end() ? it->second : zero (type));
        }
        _module += "\n";

        // The top-level code is main. It first tells the garbage collector
        // which globals hold pointers.
        _fn      = {};
        _fn.main = true;
        std::string addresses;
        std::size_t count = 0;
        for (const auto& [name, type] : _globals) {
            if (is_reference (type) && ! _constant_globals.contains (name)) {
                addresses += std::format ("{}ptr @{}", count > 0 ? ", " : "", global_name (name));
                ++count;
            }
        }
        _module += std::format ("@lui.gc.globals = private constant [{} x ptr] [{}]\n\n", count, addresses);
        emit (std::format ("call void @lui_gc_start(ptr @lui.gc.globals, i64 {})", count));
        safe_point();
        for (const Stmt* stmt : program) {
            const auto* node = std::get_if<VarAssign> (&stmt->node);
            if (node && node->is_function) {
                // Declared more than once: each declaration replaces the one before
                if (declarations[node->name] > 1)
                    emit (std::format ("store ptr {}, ptr @{}{}", _top_level.at (node), global_name (node->name), tbaa ("ptr")));
                continue;
            }
            statement (*stmt);
        }
        end_function ("define i32 @main() {\n");

        return std::string (runtime_declarations) + _extern_declarations + _constants + "\n" + _module + type_metadata;
    }

    // Type-based alias information. Memory that's only ever used as one
    // type is marked with it: global and local variables, and an array's
    // elements. LLVM then knows that storing a double, say, can't change a
    // pointer, so it can keep the pointer in a register instead of loading
    // it again. Without this it couldn't, since a global or local that's a
    // pointer has its address handed to the garbage collector.
    static constexpr const char* type_metadata = R"(
!0 = !{!"lui"}
!1 = !{!"int", !0, i64 0}
!2 = !{!"double", !0, i64 0}
!3 = !{!"bool", !0, i64 0}
!4 = !{!"pointer", !0, i64 0}
!5 = !{!1, !1, i64 0}
!6 = !{!2, !2, i64 0}
!7 = !{!3, !3, i64 0}
!8 = !{!4, !4, i64 0}
)";

    // The type marking for a load or store of IR type `ir`, or nothing for
    // a type made of parts, such as an optional
    static std::string tbaa (const std::string& ir) {
        if (ir == "i64")
            return ", !tbaa !5";
        if (ir == "double")
            return ", !tbaa !6";
        if (ir == "i1")
            return ", !tbaa !7";
        if (ir == "ptr")
            return ", !tbaa !8";
        return {};
    }

private:
    std::string _module;              // everything made so far
    std::string _constants;           // the string literals
    std::string _extern_declarations; // the C functions called
    std::set<std::string> _externs_declared;
    std::map<std::string, std::string> _strings;          // each string literal's constant
    std::map<std::string, TypeRef> _globals;              // each global variable's type
    std::map<const VarAssign*, std::string> _top_level;   // each top-level function statement's closure
    std::map<std::string, std::string> _layouts;          // each object layout's constant, by its contents
    std::map<std::string, std::string> _constant_globals; // top-level functions never assigned: each one's closure
    std::size_t _next_label { 0 };
    std::size_t _next_function { 0 };

    struct Local {
        std::string name;
        std::string storage; // an alloca holding its value, or its cell
        TypeRef type;
        uint32_t slot; // its slot in the frame, as the resolver numbered it
        bool in_cell;  // it's shared with closures, in a cell on the heap
    };

    struct Loop {
        std::string next;  // where `continue` goes: the condition
        std::string after; // where `break` goes
    };

    // The function being compiled. A function inside it is compiled with a
    // new one, and this one is put back after.
    struct FunctionState {
        std::string allocas;           // its local variables' storage, which goes at its start
        std::string body;              // its instructions
        std::string block { "entry" }; // the label of the block being added to
        bool ended { false };          // whether that block has ended with a branch or return
        bool main { false };           // whether it's main, which has no closure
        TypeRef result {};             // what it returns
        std::size_t next_tmp { 0 };
        std::vector<std::vector<Local>> scopes; // innermost last
        std::vector<Loop> loops;
        std::vector<TypeRef> captures;   // the type of each variable it captured
        std::vector<bool> capture_cells; // whether each capture holds a cell
        std::size_t roots { 0 };         // slots in its frame, for the pointers it holds
    };
    FunctionState _fn;

    // Names

    static std::string global_name (const std::string& name) { return "lui.g." + name; }

    std::string tmp() { return "%t" + std::to_string (_fn.next_tmp++); }
    std::string new_label (const char* kind) { return std::string (kind) + "." + std::to_string (_next_label++); }

    // Types

    static std::string ir_type (TypeRef type, const SourceLocation& where) {
        switch (type->kind) {
            case Type::integer:
                return "i64";
            case Type::real:
                return "double";
            case Type::boolean:
                return "i1";
            case Type::none:
                return "void";
            case Type::function:
                return "ptr"; // to its closure
            case Type::string:
                return "ptr"; // to its length and bytes
            case Type::array:
            case Type::map:
            case Type::record:
                return "ptr"; // to the table
            case Type::optional:
                if (! flagged (type))
                    return "ptr"; // null for nil
                return "{ i1, " + ir_type (type->items[0], where) + " }";
            case Type::builtin:
                unsupported (where, "a built-in function used as a value");
            default:
                unsupported (where, "a value of type " + TypeTable::describe (type));
        }
    }

    // Whether a value of this type is a pointer to an object the garbage
    // collector looks after
    static bool is_reference (TypeRef type) {
        switch (type->kind) {
            case Type::function:
            case Type::string:
            case Type::array:
            case Type::map:
            case Type::record:
                return true;
            case Type::optional:
                return ! flagged (type);
            default:
                return false;
        }
    }

    // Whether an optional keeps a flag saying it holds a value, next to the
    // value. An optional of a pointer type uses the null pointer for nil.
    static bool flagged (TypeRef optional) {
        const auto kind = optional->items[0]->kind;
        return kind == Type::integer || kind == Type::real || kind == Type::boolean;
    }

    static std::string zero (TypeRef type) {
        switch (type->kind) {
            case Type::real:
                return "0.0";
            case Type::boolean:
                return "false";
            case Type::function:
                return "null";
            case Type::string:
                return "@lui.string.empty";
            case Type::array:
            case Type::map:
            case Type::record:
                return "null";
            case Type::optional:
                return flagged (type) ? "zeroinitializer" : "null";
            default:
                return "0";
        }
    }

    // Instructions

    void emit (const std::string& instruction) {
        // Code after a return, break or continue is never reached, but it
        // still needs a block to be in
        if (_fn.ended)
            label (new_label ("dead"));
        _fn.body += "  " + instruction + "\n";
    }

    std::string emit_value (const std::string& instruction) {
        const auto result = tmp();
        emit (result + " = " + instruction);
        return result;
    }

    // Ends the block with a branch or return
    void end_block (const std::string& instruction) {
        emit (instruction);
        _fn.ended = true;
    }

    // Starts a new block, which the one before falls through into if it
    // hasn't ended
    void label (const std::string& name) {
        if (! _fn.ended)
            _fn.body += "  br label %" + name + "\n";
        _fn.body += name + ":\n";
        _fn.block = name;
        _fn.ended = false;
    }

    // Every capture, and every cell, has room for any value: 16 bytes, which
    // an optional int or double needs
    static constexpr int value_size = 16;

    // The address of a closure's capture
    std::string capture_address (const std::string& closure, uint32_t index) {
        return emit_value (std::format ("getelementptr i8, ptr {}, i64 {}", closure, 8 + value_size * index));
    }

    // The closure of a function that captures nothing: a constant
    static std::string closure_constant (const std::string& code) {
        return std::format ("getelementptr inbounds ({{ {{ ptr, ptr, i64, i64 }}, {{ ptr }} }}, ptr @{}.closure, i32 0, i32 1)", code);
    }

    // The garbage collector

    // A new slot in the function's frame, for a pointer the collector has to
    // know about: the address of the slot
    std::string root_slot() {
        const auto slot = std::format ("%gc.slot.{}", _fn.roots);
        _fn.allocas += std::format ("  {} = getelementptr ptr, ptr %gc.slots, i64 {}\n", slot, _fn.roots++);
        return slot;
    }

    // Keeps a pointer in the frame, so it's still there after a safe point.
    // Constants never need to be.
    const Operand& root (const Operand& value) {
        if (value.type != nullptr && is_reference (value.type) && value.text.starts_with ("%"))
            emit (std::format ("store ptr {}, ptr {}{}", value.text, root_slot(), tbaa ("ptr")));
        return value;
    }

    // Collects, if enough has been made since the last collection
    void safe_point() {
        const auto collect = new_label ("gc.collect");
        const auto go_on   = new_label ("gc.go");
        const auto wanted  = emit_value ("load i8, ptr @lui_gc_wanted");
        end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne i8 " + wanted + ", 0"), collect, go_on));
        label (collect);
        emit ("call void @lui_gc_collect()");
        label (go_on);
    }

    // An object's layout, for the collector: a constant made once for each
    // different layout. Each value is an i64 constant.
    std::string layout (const std::vector<std::string>& values) {
        std::string text;
        for (const auto& value : values)
            text += (text.empty() ? "i64 " : ", i64 ") + value;
        auto [it, added] = _layouts.try_emplace (text);
        if (added) {
            it->second = "@lui.layout." + std::to_string (_layouts.size() - 1);
            _constants += std::format ("{} = private constant [{} x i64] [{}]\n", it->second, values.size(), text);
        }
        return it->second;
    }

    // The size of an IR type, as a constant
    static std::string size_constant (const std::string& ir) {
        return std::format ("ptrtoint (ptr getelementptr ({}, ptr null, i64 1) to i64)", ir);
    }

    // Returns from the function, first taking its frame off the chain
    void emit_return (const std::string& instruction) {
        _fn.body += "  ;gc.leave\n";
        end_block (instruction);
    }

    // Functions

    void end_function (const std::string& header) {
        if (! _fn.ended) {
            if (_fn.main)
                emit_return ("ret i32 0");
            else if (_fn.result->kind == Type::none)
                emit_return ("ret void");
            else
                emit ("unreachable"); // the type checker has made sure every path returns
        }

        // A function that holds pointers has a frame: the frame before it,
        // how many slots it has, and the slots, which start out null
        std::string prologue;
        std::string leave;
        if (_fn.roots > 0) {
            prologue = std::format ("  %gc.frame = alloca {{ ptr, i64, [{} x ptr] }}, align 8\n"
                                    "  %gc.slots = getelementptr i8, ptr %gc.frame, i64 16\n"
                                    "  %gc.prev = load ptr, ptr @lui_gc_frames\n"
                                    "  store ptr %gc.prev, ptr %gc.frame\n"
                                    "  %gc.count = getelementptr i8, ptr %gc.frame, i64 8\n"
                                    "  store i64 {}, ptr %gc.count\n"
                                    "  call void @llvm.memset.p0.i64(ptr %gc.slots, i8 0, i64 {}, i1 false)\n"
                                    "  store ptr %gc.frame, ptr @lui_gc_frames\n",
                                    _fn.roots,
                                    _fn.roots,
                                    8 * _fn.roots);
            leave    = "  store ptr %gc.prev, ptr @lui_gc_frames\n";
        }
        std::string body;
        for (std::size_t at = 0, next; at < _fn.body.size(); at = next) {
            next = _fn.body.find ("  ;gc.leave\n", at);
            if (next == std::string::npos) {
                body += _fn.body.substr (at);
                break;
            }
            body += _fn.body.substr (at, next - at) + leave;
            next += std::string_view ("  ;gc.leave\n").size();
        }
        _module += header + "entry:\n" + prologue + _fn.allocas + body + "}\n\n";
    }

    // Compiles a function, and gives its value: a pointer to its closure.
    // A closure holds the function's code, then what it captured, 16 bytes
    // each. The code takes the closure as a first, hidden parameter, which
    // is how it finds its captures.
    Operand function_value (const Function& node, const Expr& expr, const std::string& name, std::string code = {}) {
        const TypeRef type = expr.type;
        if (code.empty())
            code = std::format ("lui.f.{}{}", _next_function++, name.empty() ? "" : "." + name);

        // The type of each captured variable, as it was declared: reading one
        // narrowed from an optional still finds the optional in the closure.
        // And whether it's captured as its cell.
        std::vector<TypeRef> captures;
        std::vector<bool> cells;
        for (const Capture& capture : node.captures) {
            switch (capture.from) {
                case Capture::local:
                    captures.push_back (find_slot (capture.slot)->type);
                    cells.push_back (find_slot (capture.slot)->in_cell);
                    break;
                case Capture::capture:
                    captures.push_back (_fn.captures.at (capture.slot));
                    cells.push_back (_fn.capture_cells.at (capture.slot));
                    break;
                case Capture::itself:
                    captures.push_back (type);
                    cells.push_back (false);
                    break;
            }
        }

        auto outer        = std::exchange (_fn, FunctionState {});
        _fn.result        = type->result;
        _fn.captures      = captures;
        _fn.capture_cells = cells;
        _fn.scopes.emplace_back();
        std::string params = "ptr %closure";
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const auto ir      = ir_type (type->items[i], expr.where);
            const bool in_cell = std::ranges::find (node.cell_params, static_cast<uint32_t> (i)) != node.cell_params.end();
            const Local& param = declare_local (node.args[i], type->items[i], static_cast<uint32_t> (i), in_cell, expr.where);
            params += std::format (", {} %p{}", ir, i);
            write_local (param, { "%p" + std::to_string (i), type->items[i] });
        }
        // The caller may hold this closure nowhere else, so while the body
        // can collect it keeps the closure, and so its captures, itself
        if (! node.captures.empty() && (! node.cell_params.empty() || makes_objects (node.body) || calls (node.body)))
            root ({ "%closure", expr.type });
        if (! node.cell_params.empty() || makes_objects (node.body))
            safe_point();
        block_statements (node.body);
        end_function (std::format ("define internal {} @{}({}) {{\n", ir_type (type->result, expr.where), code, params));
        _fn = std::move (outer);

        // A function that captures nothing is one fixed value
        if (node.captures.empty()) {
            // Written as the address inside the constant, not an alias of
            // it, so LLVM sees through it and calls the function directly
            _module += std::format ("@{0}.closure = internal constant {{ {{ ptr, ptr, i64, i64 }}, {{ ptr }} }} {{ {1}, {{ ptr }} {{ ptr @{0} }} }}, align 8\n\n", code, permanent_header);
            return { closure_constant (code), type };
        }

        // The collector follows the captures that are pointers: cells, and
        // values that are pointers
        std::vector<std::string> offsets;
        for (std::size_t i = 0; i < captures.size(); ++i) {
            if (cells[i] || is_reference (captures[i]))
                offsets.push_back (std::to_string (8 + value_size * i));
        }
        std::string closure_layout = "null";
        if (! offsets.empty()) {
            offsets.insert (offsets.begin(), { "0", std::to_string (offsets.size()) });
            closure_layout = layout (offsets);
        }
        const auto closure = emit_value (std::format ("call ptr @lui_alloc(i64 {}, ptr {})", 8 + value_size * node.captures.size(), closure_layout));
        emit (std::format ("store ptr @{}, ptr {}", code, closure));
        for (std::size_t i = 0; i < node.captures.size(); ++i) {
            const Capture& capture = node.captures[i];
            const auto address     = capture_address (closure, static_cast<uint32_t> (i));
            switch (capture.from) {
                case Capture::local: {
                    // A variable in a cell is captured as its cell, so both see changes
                    const Local& local = *find_slot (capture.slot);
                    if (local.in_cell)
                        emit (std::format ("store ptr {}, ptr {}", emit_value ("load ptr, ptr " + local.storage), address));
                    else
                        emit (std::format ("store {} {}, ptr {}", ir_type (local.type, expr.where), read_local (local).text, address));
                    break;
                }
                case Capture::capture: {
                    // Copied from this closure's own captures, whatever it holds
                    const auto from = capture_address ("%closure", capture.slot);
                    emit (std::format ("store {{ i64, i64 }} {}, ptr {}", emit_value ("load { i64, i64 }, ptr " + from), address));
                    break;
                }
                case Capture::itself:
                    emit (std::format ("store ptr {}, ptr {}", closure, address));
                    break;
            }
        }
        return { closure, type };
    }

    // Locals

    // Makes storage for a local variable, and declares it in the innermost
    // scope. One in a cell gets its cell too.
    const Local& declare_local (const std::string& name, TypeRef type, uint32_t slot, bool in_cell, const SourceLocation& where) {
        // A pointer, or a cell, is kept in the frame, where the collector
        // finds it
        std::string storage;
        if (in_cell || is_reference (type)) {
            storage = root_slot();
        } else {
            storage = "%v" + std::to_string (_fn.next_tmp++) + "." + name;
            _fn.allocas += std::format ("  {} = alloca {}\n", storage, ir_type (type, where));
        }
        if (in_cell) {
            const auto cell_layout = is_reference (type) ? "@lui.layout.cell" : "null";
            emit (std::format ("store ptr {}, ptr {}", emit_value (std::format ("call ptr @lui_alloc(i64 {}, ptr {})", value_size, cell_layout)), storage));
        }
        return _fn.scopes.back().emplace_back (Local { name, storage, type, slot, in_cell });
    }

    // Where a local's value is: its alloca, or its cell
    std::string value_address (const Local& local) {
        return local.in_cell ? emit_value ("load ptr, ptr " + local.storage) : local.storage;
    }

    // A cell is a heap object, and only variables and array elements are
    // marked with their type: see tbaa()
    Operand read_local (const Local& local) {
        const auto ir = ir_type (local.type, {});
        return { emit_value (std::format ("load {}, ptr {}{}", ir, value_address (local), local.in_cell ? "" : tbaa (ir))), local.type };
    }

    void write_local (const Local& local, const Operand& value) {
        const auto converted = convert (value, local.type);
        const auto ir        = ir_type (local.type, {});
        emit (std::format ("store {} {}, ptr {}{}", ir, converted.text, value_address (local), local.in_cell ? "" : tbaa (ir)));
    }

    const Local* find_local (const std::string& name) const {
        for (auto scope = _fn.scopes.rbegin(); scope != _fn.scopes.rend(); ++scope) {
            for (auto local = scope->rbegin(); local != scope->rend(); ++local) {
                if (local->name == name)
                    return &*local;
            }
        }
        return nullptr;
    }

    // The innermost local in a frame slot: the one visible here
    const Local* find_slot (uint32_t slot) const {
        for (auto scope = _fn.scopes.rbegin(); scope != _fn.scopes.rend(); ++scope) {
            for (auto local = scope->rbegin(); local != scope->rend(); ++local) {
                if (local->slot == slot)
                    return &*local;
            }
        }
        throw std::logic_error ("a capture's local isn't in scope");
    }

    // Statements

    void statement (const Stmt& stmt) {
        std::visit ([&] (const auto& node) { (*this) (node, stmt); }, stmt.node);
    }

    void block_statements (const Block& block) {
        for (const auto& stmt : block)
            statement (*stmt);
    }

    void block (const Block& block) {
        _fn.scopes.emplace_back();
        block_statements (block);
        _fn.scopes.pop_back();
    }

    void operator() (const VarAssign& node, const Stmt& stmt) {
        const bool in_cell = node.binding.kind == Binding::local_cell;
        if (_fn.scopes.empty()) {
            const auto value = convert (expression (*node.init), node.var_type);
            const auto ir    = ir_type (node.var_type, stmt.where);
            emit (std::format ("store {} {}, ptr @{}{}", ir, value.text, global_name (node.name), tbaa (ir)));
            return;
        }
        if (node.is_function) {
            // A function statement's name is visible inside it, so it can call itself
            const Local& local = declare_local (node.name, node.var_type, node.binding.slot, in_cell, stmt.where);
            write_local (local, function_value (std::get<Function> (node.init->node), *node.init, node.name));
            return;
        }
        // The initializer is worked out before the variable exists
        const auto value   = expression (*node.init);
        const Local& local = declare_local (node.name, node.var_type, node.binding.slot, in_cell, stmt.where);
        write_local (local, value);
    }

    void operator() (const Assign& node, const Stmt& stmt) {
        const auto value = expression (*node.expr);
        switch (node.binding.kind) {
            case Binding::local:
            case Binding::local_cell:
                write_local (*find_local (node.name), value);
                return;
            case Binding::capture_cell: {
                // A variable that changes after it's captured is in a cell
                const TypeRef type = _fn.captures.at (node.binding.slot);
                const auto target  = convert (value, type);
                const auto cell    = emit_value ("load ptr, ptr " + capture_address ("%closure", node.binding.slot));
                emit (std::format ("store {} {}, ptr {}", ir_type (type, stmt.where), target.text, cell));
                return;
            }
            case Binding::global: {
                const TypeRef type = _globals.at (node.name);
                const auto target  = convert (value, type);
                const auto ir      = ir_type (type, stmt.where);
                emit (std::format ("store {} {}, ptr @{}{}", ir, target.text, global_name (node.name), tbaa (ir)));
                return;
            }
            default:
                unsupported (stmt.where, "assigning a captured variable");
        }
    }

    void operator() (const ExprStmt& node, const Stmt&) { expression (*node.expr); }

    void operator() (const Return& node, const Stmt& stmt) {
        if (_fn.main) {
            if (node.value)
                expression (*node.value); // a script's result has nowhere to go in a binary
            emit_return ("ret i32 0");
            return;
        }
        if (! node.value) {
            emit_return ("ret void");
            return;
        }
        const auto value = convert (expression (*node.value), _fn.result);
        emit_return (std::format ("ret {} {}", ir_type (_fn.result, stmt.where), value.text));
    }

    void operator() (const If& node, const Stmt&) {
        const auto after = new_label ("if.end");
        for (const auto& branch : node.branches) {
            const auto then = new_label ("if.then");
            const auto next = new_label ("if.next");
            const auto test = expression (*branch.condition);
            end_block (std::format ("br i1 {}, label %{}, label %{}", test.text, then, next));
            label (then);
            block (branch.body);
            if (! _fn.ended)
                end_block ("br label %" + after);
            label (next);
        }
        block (node.otherwise);
        label (after);
    }

    void operator() (const While& node, const Stmt&) {
        const auto test  = new_label ("while.test");
        const auto body  = new_label ("while.body");
        const auto after = new_label ("while.end");
        label (test);
        if (makes_objects (node.condition) || makes_objects (node.body))
            safe_point();
        const auto condition = expression (*node.condition);
        end_block (std::format ("br i1 {}, label %{}, label %{}", condition.text, body, after));
        label (body);
        _fn.loops.push_back ({ test, after });
        block (node.body);
        _fn.loops.pop_back();
        if (! _fn.ended)
            end_block ("br label %" + test);
        label (after);
    }

    void operator() (const Break&, const Stmt&) { end_block ("br label %" + _fn.loops.back().after); }
    void operator() (const Continue&, const Stmt&) { end_block ("br label %" + _fn.loops.back().next); }
    void operator() (const TypeDecl&, const Stmt&) {}
    void operator() (const Import&, const Stmt&) {} // the module's code comes before the file's
    void operator() (const Extern&, const Stmt&) {} // each function is declared where it's first called
    void operator() (const For&, const Stmt& stmt) { unsupported (stmt.where, "a for loop"); }
    void operator() (const IndexAssign& node, const Stmt&) {
        const auto table = expression (*node.object);
        if (calls (node.key) || calls (node.value))
            root (table);
        const auto key = expression (*node.key);
        if (calls (node.value))
            root (key);
        const auto value = expression (*node.value);
        const auto type  = element_type (table.type, *node.key);
        const auto ir    = ir_type (type, node.value->where);
        emit (std::format ("store {} {}, ptr {}{}", ir, convert (value, type).text, element_address (table, key, *node.key, true), table.type->kind == Type::array ? tbaa (ir) : ""));
    }

    // `t[k] op= v`: the table and key are worked out once
    void operator() (const IndexUpdate& node, const Stmt& stmt) {
        const auto table = expression (*node.object);
        if (calls (node.key) || calls (node.value))
            root (table);
        const auto key = expression (*node.key);
        if (calls (node.value))
            root (key);
        const TypeRef type = element_type (table.type, *node.key);
        std::string address;
        if (table.type->kind == Type::map) {
            // A missing key gives nil, which the operator can't use
            address           = emit_value (std::format ("call ptr @lui_map_find(ptr {}, i64 {})", table.text, map_key (key)));
            const auto found  = new_label ("update.found");
            const auto absent = new_label ("update.absent");
            end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne ptr " + address + ", null"), found, absent));
            label (absent);
            emit ("call void @lui_error_string(ptr " + string_constant (nil_operand_message (node.op)) + ")");
            end_block ("unreachable");
            label (found);
        } else {
            address = element_address (table, key, *node.key, false);
        }
        // A call working out the new value can replace the old one in the
        // table, so the old one is kept in the frame
        const auto ir    = ir_type (type, stmt.where);
        const auto typed = table.type->kind == Type::array ? tbaa (ir) : "";
        const Operand old { emit_value (std::format ("load {}, ptr {}{}", ir, address, typed)), type };
        if (calls (node.value))
            root (old);
        const auto value  = expression (*node.value);
        const auto result = convert (arithmetic (node.op, old, value, node.result, stmt.where), type);
        emit (std::format ("store {} {}, ptr {}{}", ir, result.text, address, typed));
    }

    // The runtime error for an operator given nil
    static const char* nil_operand_message (Token::Type op) {
        switch (op) {
            case Token::concat:
                return "attempt to concatenate a nil value";
            case Token::bit_and:
            case Token::bit_or:
            case Token::bit_xor:
            case Token::shift_left:
            case Token::shift_right:
                return "attempt to perform bitwise operation on a nil value";
            default:
                return "attempt to perform arithmetic on a nil value";
        }
    }

    // Expressions

    // A pointer an expression gives is kept in the frame when a call comes
    // before it's used: see calls()
    Operand expression (const Expr& expr) {
        return std::visit ([&] (const auto& node) { return (*this) (node, expr); }, expr.node);
    }

    // A value made into the type it's stored as: an int where a double is
    // expected becomes one, a value or nil where an optional is expected
    // becomes the optional, and an optional the checker has narrowed
    // becomes the value it holds
    Operand convert (Operand value, TypeRef to) {
        if (value.type == to)
            return value;
        if (to->kind == Type::optional) {
            if (value.type->kind == Type::nil)
                return { zero (to), to };
            if (value.type->kind == Type::optional) { // an int? where a double? is expected
                const auto has   = has_value (value);
                const auto inner = convert (unwrap (value), to->items[0]);
                return make_optional (has, inner, to);
            }
            return make_optional ("true", convert (value, to->items[0]), to);
        }
        if (value.type->kind == Type::optional)
            return convert (unwrap (value), to);
        if (value.type->kind == Type::integer && to->kind == Type::real)
            return { emit_value ("sitofp i64 " + value.text + " to double"), to };
        return value;
    }

    // An optional from whether it has a value, and the value
    Operand make_optional (const std::string& has, const Operand& value, TypeRef to) {
        if (! flagged (to))
            return { value.text, to };
        const auto ir   = ir_type (to, {});
        const auto flag = emit_value (std::format ("insertvalue {} poison, i1 {}, 0", ir, has));
        return { emit_value (std::format ("insertvalue {} {}, {} {}, 1", ir, flag, ir_type (to->items[0], {}), value.text)), to };
    }

    // Whether an optional holds a value: an i1
    std::string has_value (const Operand& optional) {
        if (flagged (optional.type))
            return emit_value (std::format ("extractvalue {} {}, 0", ir_type (optional.type, {}), optional.text));
        return emit_value ("icmp ne ptr " + optional.text + ", null");
    }

    // The value an optional holds. When it holds nil, that's a zero, or the
    // null pointer.
    Operand unwrap (const Operand& optional) {
        const TypeRef inner = optional.type->items[0];
        if (flagged (optional.type))
            return { emit_value (std::format ("extractvalue {} {}, 1", ir_type (optional.type, {}), optional.text)), inner };
        return { optional.text, inner };
    }

    // A double constant, written as its exact bits
    static std::string double_constant (double d) {
        return std::format ("0x{:016X}", std::bit_cast<uint64_t> (d));
    }

    Operand operator() (const Literal& node, const Expr& expr) {
        return literal (node.value, expr.type);
    }

    Operand literal (const Value& v, TypeRef type) {
        if (v.is_int())
            return { std::to_string (v.as_int()), type };
        if (v.is_double())
            return { double_constant (v.as_double()), type };
        if (v.is_bool())
            return { v.as_bool() ? "true" : "false", type };
        if (v.is_nil())
            return { "", type };
        return { string_constant (v.as_string()->view()), type };
    }

    // A string literal, made once however many times it's written: a
    // constant holding its length and then its bytes
    std::string string_constant (std::string_view text) {
        auto [it, added] = _strings.try_emplace (std::string (text));
        if (! added)
            return it->second;
        it->second = "@lui.s." + std::to_string (_strings.size() - 1);
        std::string bytes;
        for (const unsigned char c : text) {
            if (c >= ' ' && c <= '~' && c != '"' && c != '\\')
                bytes += static_cast<char> (c);
            else
                bytes += std::format ("\\{:02X}", c);
        }
        const auto string_type = std::format ("{{ i64, [{} x i8] }}", text.size());
        const auto object_type = std::format ("{{ {{ ptr, ptr, i64, i64 }}, {} }}", string_type);
        _constants += std::format ("{0}.object = private constant {1} {{ {2}, {3} {{ i64 {4}, [{4} x i8] c\"{5}\" }} }}, align 8\n"
                                   "{0} = private alias {3}, getelementptr inbounds ({1}, ptr {0}.object, i32 0, i32 1)\n",
                                   it->second,
                                   object_type,
                                   permanent_header,
                                   string_type,
                                   text.size(),
                                   bytes);
        return it->second;
    }

    Operand operator() (const Variable& node, const Expr& expr) {
        if (node.constant != nullptr) // a built-in module's constant
            return literal (*node.constant, expr.type);
        switch (node.binding.kind) {
            case Binding::local:
            case Binding::local_cell:
                return convert (read_local (*find_local (node.name)), expr.type);
            case Binding::capture: {
                const TypeRef type = _fn.captures.at (node.binding.slot);
                const auto value   = emit_value (std::format ("load {}, ptr {}", ir_type (type, expr.where), capture_address ("%closure", node.binding.slot)));
                return convert ({ value, type }, expr.type);
            }
            case Binding::capture_cell: {
                const TypeRef type = _fn.captures.at (node.binding.slot);
                const auto cell    = emit_value ("load ptr, ptr " + capture_address ("%closure", node.binding.slot));
                return convert ({ emit_value (std::format ("load {}, ptr {}", ir_type (type, expr.where), cell)), type }, expr.type);
            }
            case Binding::global:
                break;
        }
        // A variable is read as the type it's stored as, then made into the
        // type the checker gave this read, which is narrower when it has
        // worked out that an optional isn't nil here
        if (const auto constant = _constant_globals.find (node.name); constant != _constant_globals.end())
            return { constant->second, expr.type };
        const auto it = _globals.find (node.name);
        if (it == _globals.end())
            unsupported (expr.where, "a built-in function used as a value");
        const auto ir    = ir_type (it->second, expr.where);
        const auto value = emit_value (std::format ("load {}, ptr @{}{}", ir, global_name (node.name), tbaa (ir)));
        return convert ({ value, it->second }, expr.type);
    }

    Operand operator() (const Unary& node, const Expr& expr) {
        const auto operand = expression (*node.operand);
        switch (node.op) {
            case Token::kw_not:
                return { emit_value ("xor i1 " + operand.text + ", true"), expr.type };
            case Token::bit_not:
                return { emit_value ("xor i64 " + operand.text + ", -1"), expr.type };
            default: // Token::subtract
                if (operand.type->kind == Type::real)
                    return { emit_value ("fneg double " + operand.text), expr.type };
                return { emit_value ("sub i64 0, " + operand.text), expr.type };
        }
    }

    Operand operator() (const Logical& node, const Expr& expr) {
        // The right side is only worked out when it decides the result
        const bool is_and   = node.op == Token::kw_and;
        const auto right    = new_label (is_and ? "and.right" : "or.right");
        const auto after    = new_label (is_and ? "and.end" : "or.end");
        const auto lhs      = expression (*node.lhs);
        const auto lhs_from = _fn.block;
        end_block (is_and ? std::format ("br i1 {}, label %{}, label %{}", lhs.text, right, after)
                          : std::format ("br i1 {}, label %{}, label %{}", lhs.text, after, right));
        label (right);
        const auto rhs      = expression (*node.rhs);
        const auto rhs_from = _fn.block;
        end_block ("br label %" + after);
        label (after);
        return { emit_value (std::format ("phi i1 [ {}, %{} ], [ {}, %{} ]", is_and ? "false" : "true", lhs_from, rhs.text, rhs_from)), expr.type };
    }

    // Only the chosen branch is worked out. Each gives its value as the
    // conditional's type: an int as a double, or a string as a string?.
    Operand operator() (const Conditional& node, const Expr& expr) {
        const auto then_label      = new_label ("if.then");
        const auto otherwise_label = new_label ("if.else");
        const auto after           = new_label ("if.end");
        const auto test            = expression (*node.condition);
        end_block (std::format ("br i1 {}, label %{}, label %{}", test.text, then_label, otherwise_label));
        label (then_label);
        const auto then      = convert (expression (*node.then), expr.type);
        const auto then_from = _fn.block;
        end_block ("br label %" + after);
        label (otherwise_label);
        const auto otherwise      = convert (expression (*node.otherwise), expr.type);
        const auto otherwise_from = _fn.block;
        end_block ("br label %" + after);
        label (after);
        return { emit_value (std::format ("phi {} [ {}, %{} ], [ {}, %{} ]", ir_type (expr.type, expr.where), then.text, then_from, otherwise.text, otherwise_from)), expr.type };
    }

    Operand operator() (const Binary& node, const Expr& expr) {
        auto lhs = expression (*node.lhs);
        if (calls (node.rhs))
            root (lhs);
        auto rhs = expression (*node.rhs);

        switch (node.op) {
            case Token::equal:
            case Token::not_equal:
            case Token::less:
            case Token::less_equal:
            case Token::greater:
            case Token::greater_equal:
                return comparison (node.op, lhs, rhs, expr);
            default:
                return arithmetic (node.op, lhs, rhs, expr.type, expr.where);
        }
    }

    // An operator other than a comparison, giving a `type`
    Operand arithmetic (Token::Type op, Operand lhs, Operand rhs, TypeRef type, const SourceLocation& where) {
        if (op == Token::concat)
            return { emit_value (std::format ("call ptr @lui_concat(ptr {}, ptr {})", as_string (lhs), as_string (rhs))), type };

        const bool real = type->kind == Type::real;
        if (real) {
            lhs = convert (lhs, type);
            rhs = convert (rhs, type);
        }
        const auto both = lhs.text + ", " + rhs.text;
        switch (op) {
            case Token::add:
                return { emit_value ((real ? "fadd double " : "add i64 ") + both), type };
            case Token::subtract:
                return { emit_value ((real ? "fsub double " : "sub i64 ") + both), type };
            case Token::multiply:
                return { emit_value ((real ? "fmul double " : "mul i64 ") + both), type };
            case Token::divide: // always a double
                return { emit_value ("fdiv double " + both), type };
            case Token::modulo:
                if (real)
                    return { emit_value ("frem double " + both), type };
                return { emit_value ("call i64 @lui_remainder(i64 " + lhs.text + ", i64 " + rhs.text + ")"), type };
            case Token::bit_and:
                return { emit_value ("and i64 " + both), type };
            case Token::bit_or:
                return { emit_value ("or i64 " + both), type };
            case Token::bit_xor:
                return { emit_value ("xor i64 " + both), type };
            case Token::shift_left:
                return { emit_value ("call i64 @lui_shift_left(i64 " + lhs.text + ", i64 " + rhs.text + ")"), type };
            case Token::shift_right:
                return { emit_value ("call i64 @lui_shift_right(i64 " + lhs.text + ", i64 " + rhs.text + ")"), type };
            default:
                unsupported (where, "this operator");
        }
    }

    // A string, or a number as text, for .. to join. A number's text goes
    // in a buffer on the stack, since it's only needed until it's joined.
    std::string as_string (const Operand& value) {
        if (value.type->kind != Type::integer && value.type->kind != Type::real)
            return value.text;
        const auto buffer = tmp();
        _fn.allocas += std::format ("  {} = alloca [48 x i8], align 8\n", buffer);
        if (value.type->kind == Type::integer)
            emit (std::format ("call void @lui_int_string(ptr {}, i64 {})", buffer, value.text));
        else
            emit (std::format ("call void @lui_double_string(ptr {}, double {})", buffer, value.text));
        return buffer;
    }

    // == or != where either side is an optional or nil. Two nils are equal,
    // nil and a value aren't, and two values compare as values do.
    Operand optional_equality (bool equal, const Operand& lhs, const Operand& rhs, const Expr& expr) {
        const bool l_nil = lhs.type->kind == Type::nil;
        const bool r_nil = rhs.type->kind == Type::nil;
        if (l_nil && r_nil)
            return { equal ? "true" : "false", expr.type };
        if (l_nil || r_nil) {
            const auto has = has_value (l_nil ? rhs : lhs);
            return { equal ? emit_value ("xor i1 " + has + ", true") : has, expr.type };
        }

        // Each side's flag, and its value. A string that's nil is compared as
        // an empty string, so the comparison has something to read; the flags
        // decide the result then anyway.
        const auto side = [&] (const Operand& v) -> std::pair<std::string, Operand> {
            if (v.type->kind != Type::optional)
                return { "true", v };
            const auto has = has_value (v);
            auto value     = unwrap (v);
            if (value.type->kind == Type::string)
                value.text = emit_value (std::format ("select i1 {}, ptr {}, ptr @lui.string.empty", has, value.text));
            return { has, value };
        };
        const auto [l_has, l_value] = side (lhs);
        const auto [r_has, r_value] = side (rhs);
        const auto values_equal     = comparison (Token::equal, l_value, r_value, expr).text;

        // Equal when both are nil, or both hold equal values
        const auto same_flag = emit_value (std::format ("icmp eq i1 {}, {}", l_has, r_has));
        const auto l_nil_now = emit_value ("xor i1 " + l_has + ", true");
        const auto either    = emit_value (std::format ("or i1 {}, {}", l_nil_now, values_equal));
        const auto result    = emit_value (std::format ("and i1 {}, {}", same_flag, either));
        return { equal ? result : emit_value ("xor i1 " + result + ", true"), expr.type };
    }

    Operand comparison (Token::Type op, Operand lhs, Operand rhs, const Expr& expr) {
        const auto lk = lhs.type->kind;
        const auto rk = rhs.type->kind;
        if (lk == Type::nil || rk == Type::nil || lk == Type::optional || rk == Type::optional)
            return optional_equality (op == Token::equal, lhs, rhs, expr);
        static const std::map<Token::Type, const char*> signed_predicates {
            { Token::equal, "eq" }, { Token::not_equal, "ne" }, { Token::less, "slt" }, { Token::less_equal, "sle" }, { Token::greater, "sgt" }, { Token::greater_equal, "sge" }
        };
        // Two strings, compared by the runtime: order is -1, 0 or 1
        if (lk == Type::string) {
            const auto order = emit_value (std::format ("call i32 @lui_string_compare(ptr {}, ptr {})", lhs.text, rhs.text));
            return { emit_value (std::format ("icmp {} i32 {}, 0", signed_predicates.at (op), order)), expr.type };
        }
        // Two functions are the same function value when they're the same
        // closure, and two tables are the same table when they're one object
        if (lk == Type::function || lk == Type::array || lk == Type::map || lk == Type::record)
            return { emit_value (std::format ("icmp {} ptr {}, {}", op == Token::equal ? "eq" : "ne", lhs.text, rhs.text)), expr.type };

        // Two ints, or two bools
        if (lk == rk && lk != Type::real)
            return { emit_value (std::format ("icmp {} {} {}, {}", signed_predicates.at (op), lk == Type::boolean ? "i1" : "i64", lhs.text, rhs.text)), expr.type };

        // Two doubles. A comparison with NaN is false, except !=.
        if (lk == Type::real && rk == Type::real) {
            static const std::map<Token::Type, const char*> predicates {
                { Token::equal, "oeq" }, { Token::not_equal, "une" }, { Token::less, "olt" }, { Token::less_equal, "ole" }, { Token::greater, "ogt" }, { Token::greater_equal, "oge" }
            };
            return { emit_value (std::format ("fcmp {} double {}, {}", predicates.at (op), lhs.text, rhs.text)), expr.type };
        }

        // An int and a double, compared exactly by the runtime. With the
        // double first, the comparison is turned around.
        if (lk == Type::real) {
            std::swap (lhs, rhs);
            switch (op) {
                case Token::less:
                    op = Token::greater;
                    break;
                case Token::less_equal:
                    op = Token::greater_equal;
                    break;
                case Token::greater:
                    op = Token::less;
                    break;
                case Token::greater_equal:
                    op = Token::less_equal;
                    break;
                default:
                    break;
            }
        }
        const auto order = emit_value (std::format ("call i32 @lui_compare_int_double(i64 {}, double {})", lhs.text, rhs.text));
        // order is -1, 0 or 1, or 2 when the double is NaN
        static const std::map<Token::Type, std::string> tests {
            { Token::equal, "icmp eq i32 {}, 0" }, { Token::not_equal, "icmp ne i32 {}, 0" }, { Token::less, "icmp eq i32 {}, -1" }, { Token::less_equal, "icmp sle i32 {}, 0" }, { Token::greater, "icmp eq i32 {}, 1" }, { Token::greater_equal, "icmp ule i32 {}, 1" }
        };
        return { emit_value (std::vformat (tests.at (op), std::make_format_args (order))), expr.type };
    }

    Operand operator() (const Call& node, const Expr& expr) {
        if (node.builtin != nullptr)
            unsupported (expr.where, "'" + node.builtin->name + "', a built-in module's function,");
        if (node.external != nullptr)
            return call_external (node, expr);
        if (node.callee->type->kind == Type::builtin) {
            if (node.callee->type->name == "print")
                return print (node);
            // len: a string's length, and an array's, is the first thing in it
            const auto value = expression (*node.args[0]);
            return { emit_value ("load i64, ptr " + value.text), expr.type };
        }

        // The function's code is the first thing in its closure, and takes
        // the closure first
        // The closure, and each argument, is kept in the frame while a later
        // argument calls a function
        const auto later_calls = [&] (std::size_t first) {
            return std::any_of (node.args.begin() + static_cast<std::ptrdiff_t> (first), node.args.end(), [] (const ExprPtr& arg) { return calls (arg); });
        };
        const TypeRef type = node.callee->type;
        const auto closure = expression (*node.callee);
        if (later_calls (0))
            root (closure);
        const auto code  = emit_value ("load ptr, ptr " + closure.text);
        std::string args = "ptr " + closure.text;
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const auto arg = convert (expression (*node.args[i]), type->items[i]);
            if (later_calls (i + 1))
                root (arg);
            args += std::format (", {} {}", ir_type (type->items[i], node.args[i]->where), arg.text);
        }
        const auto call = std::format ("call {} {}({})", ir_type (type->result, expr.where), code, args);
        if (type->result->kind == Type::none) {
            emit (call);
            return { "", type->result };
        }
        return { emit_value (call), type->result };
    }

    // A C function: a direct call, as C makes it. A bool is passed as an i1
    // that C sees as a byte holding 0 or 1, which zeroext says.
    Operand call_external (const Call& node, const Expr& expr) {
        const ExternFunction& function = *node.external;
        const TypeRef type             = function.type;
        const auto c_type              = [&] (TypeRef t) { return t->kind == Type::boolean ? std::string ("i1 zeroext") : ir_type (t, expr.where); };
        const auto result              = type->result->kind == Type::boolean ? std::string ("zeroext i1") : ir_type (type->result, expr.where);

        const auto symbol = std::format ("@\"{}\"", function.symbol);
        if (_externs_declared.insert (function.symbol).second) {
            std::string params;
            for (std::size_t i = 0; i < type->items.size(); ++i)
                params += (i > 0 ? ", " : "") + c_type (type->items[i]);
            _extern_declarations += std::format ("declare {} {}({})\n", result, symbol, params);
        }

        std::string args;
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            const auto arg = convert (expression (*node.args[i]), type->items[i]);
            args += std::format ("{}{} {}", i > 0 ? ", " : "", c_type (type->items[i]), arg.text);
        }
        const auto call = std::format ("call {} {}({})", result, symbol, args);
        if (type->result->kind == Type::none) {
            emit (call);
            return { "", type->result };
        }
        return { emit_value (call), type->result };
    }

    Operand print (const Call& node) {
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            if (i > 0)
                emit ("call void @lui_print_tab()");
            print_value (expression (*node.args[i]), node.args[i]->where);
        }
        emit ("call void @lui_print_newline()");
        return { "", nullptr };
    }

    // Prints one value as print shows it
    void print_value (const Operand& arg, const SourceLocation& where) {
        switch (arg.type->kind) {
            case Type::integer:
                emit ("call void @lui_print_int(i64 " + arg.text + ")");
                break;
            case Type::real:
                emit ("call void @lui_print_double(double " + arg.text + ")");
                break;
            case Type::boolean:
                emit ("call void @lui_print_bool(i1 " + arg.text + ")");
                break;
            case Type::nil:
                emit ("call void @lui_print_nil()");
                break;
            case Type::string:
                emit ("call void @lui_print_string(ptr " + arg.text + ")");
                break;
            case Type::array:
            case Type::map:
            case Type::record:
                emit ("call void @lui_print_table(ptr " + arg.text + ")");
                break;
            case Type::optional: {
                const auto some  = new_label ("print.some");
                const auto none  = new_label ("print.nil");
                const auto after = new_label ("print.end");
                end_block (std::format ("br i1 {}, label %{}, label %{}", has_value (arg), some, none));
                label (some);
                print_value (unwrap (arg), where);
                end_block ("br label %" + after);
                label (none);
                emit ("call void @lui_print_nil()");
                label (after);
                break;
            }
            default:
                unsupported (where, "printing a value of type " + TypeTable::describe (arg.type));
        }
    }

    Operand operator() (const Function& node, const Expr& expr) { return function_value (node, expr, ""); }
    // Tables

    // The size of a value of an IR type, as LLVM lays it out
    std::string size_of (const std::string& ir) {
        return emit_value (std::format ("ptrtoint ptr {} to i64", emit_value (std::format ("getelementptr {}, ptr null, i64 1", ir))));
    }

    // A record is its fields, in the order its type keeps them: by name
    static std::string record_ir (TypeRef record, const SourceLocation& where) {
        std::string ir = "{ ";
        for (std::size_t i = 0; i < record->items.size(); ++i)
            ir += (i > 0 ? ", " : "") + ir_type (record->items[i], where);
        return ir + " }";
    }

    static std::size_t field_index (TypeRef record, const Expr& key) {
        const std::string_view name = std::get<Literal> (key.node).value.as_string()->view();
        return static_cast<std::size_t> (std::ranges::find (record->fields, name) - record->fields.begin());
    }

    // A map's key as the i64 the runtime takes
    std::string map_key (const Operand& key) {
        switch (key.type->kind) {
            case Type::boolean:
                return emit_value ("zext i1 " + key.text + " to i64");
            case Type::string:
                return emit_value ("ptrtoint ptr " + key.text + " to i64");
            default:
                return key.text;
        }
    }

    // The type a table keeps for a key: the element type, the map's value
    // type, or the field's type
    static TypeRef element_type (TypeRef table, const Expr& key) {
        switch (table->kind) {
            case Type::array:
                return table->items[0];
            case Type::map:
                return table->items[1];
            default:
                return table->items[field_index (table, key)];
        }
    }

    // Where the value for a key is. For an array, the key is checked against
    // the length, and storing at the length adds an element. For a map,
    // storing makes the key's slot if it's missing.
    std::string element_address (const Operand& table, const Operand& key, const Expr& key_expr, bool storing) {
        const auto ir = ir_type (element_type (table.type, key_expr), key_expr.where);
        switch (table.type->kind) {
            case Type::array: {
                // Compared unsigned, so a negative index is out of range too
                const auto length = emit_value ("load i64, ptr " + table.text);
                const auto inside = new_label ("index.inside");
                const auto out    = new_label ("index.out");
                end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value (std::format ("icmp ult i64 {}, {}", key.text, length)), inside, out));

                // Outside the array: storing at the length adds an element,
                // which the runtime does, and anything else is an error
                label (out);
                std::string added;
                if (storing)
                    added = emit_value (std::format ("call ptr @lui_array_store(ptr {}, i64 {}, i64 {})", table.text, key.text, size_of (ir)));
                else
                    emit (std::format ("call void @lui_index_error(i64 {}, i64 {})", key.text, length));
                const auto out_end = _fn.block;
                const auto after   = new_label ("index.end");
                end_block (storing ? "br label %" + after : std::string ("unreachable"));

                // Inside it: the element's address, worked out here
                label (inside);
                const auto data    = emit_value ("load ptr, ptr " + emit_value ("getelementptr i8, ptr " + table.text + ", i64 16"));
                const auto address = emit_value (std::format ("getelementptr {}, ptr {}, i64 {}", ir, data, key.text));
                if (! storing)
                    return address;
                const auto inside_end = _fn.block;
                label (after);
                return emit_value (std::format ("phi ptr [ {}, %{} ], [ {}, %{} ]", address, inside_end, added, out_end));
            }
            case Type::map:
                return emit_value (std::format ("call ptr @lui_map_store(ptr {}, i64 {})", table.text, map_key (key)));
            default:
                return emit_value (std::format ("getelementptr {}, ptr {}, i32 0, i32 {}", record_ir (table.type, key_expr.where), table.text, field_index (table.type, key_expr)));
        }
    }

    Operand operator() (const TableConstructor& node, const Expr& expr) {
        const TypeRef type = expr.type;
        switch (type->kind) {
            case Type::array: {
                const TypeRef element = type->items[0];
                const auto ir         = ir_type (element, expr.where);
                const auto layout_of  = layout ({ "1", size_constant (ir), is_reference (element) ? "1" : "0" });
                const auto array      = emit_value (std::format ("call ptr @lui_array_new(i64 {}, i64 {}, ptr {})", node.entries.size(), size_of (ir), layout_of));
                // Kept in the frame if working out its elements calls a function
                if (calls (expr))
                    root ({ array, type });
                if (node.entries.empty())
                    return { array, type };
                const auto data = emit_value ("load ptr, ptr " + emit_value ("getelementptr i8, ptr " + array + ", i64 16"));
                for (std::size_t i = 0; i < node.entries.size(); ++i) {
                    const auto value = convert (expression (*node.entries[i].value), element);
                    emit (std::format ("store {} {}, ptr {}{}", ir, value.text, emit_value (std::format ("getelementptr {}, ptr {}, i64 {}", ir, data, i)), tbaa (ir)));
                }
                return { array, type };
            }
            case Type::map: {
                const auto layout_of = layout ({ "2", type->items[0]->kind == Type::string ? "1" : "0", is_reference (type->items[1]) ? "1" : "0" });
                const auto map       = emit_value (std::format ("call ptr @lui_map_new(ptr {})", layout_of));
                if (calls (expr))
                    root ({ map, type });
                for (const auto& entry : node.entries) {
                    const auto key = expression (*entry.key);
                    if (calls (entry.value))
                        root (key);
                    const auto value = convert (expression (*entry.value), type->items[1]);
                    const auto slot  = emit_value (std::format ("call ptr @lui_map_store(ptr {}, i64 {})", map, map_key (key)));
                    emit (std::format ("store {} {}, ptr {}", ir_type (type->items[1], expr.where), value.text, slot));
                }
                return { map, type };
            }
            default: { // a record, whose fields are worked out in the order they're written
                const auto ir = record_ir (type, expr.where);
                std::vector<std::string> offsets;
                for (std::size_t i = 0; i < type->items.size(); ++i) {
                    if (is_reference (type->items[i]))
                        offsets.push_back (std::format ("ptrtoint (ptr getelementptr ({}, ptr null, i32 0, i32 {}) to i64)", ir, i));
                }
                std::string layout_of = "null";
                if (! offsets.empty()) {
                    offsets.insert (offsets.begin(), { "0", std::to_string (offsets.size()) });
                    layout_of = layout (offsets);
                }
                const auto record = emit_value (std::format ("call ptr @lui_alloc(i64 {}, ptr {})", size_of (ir), layout_of));
                if (calls (expr))
                    root ({ record, type });
                for (const auto& entry : node.entries) {
                    const auto index = field_index (type, *entry.key);
                    const auto value = convert (expression (*entry.value), type->items[index]);
                    const auto field = emit_value (std::format ("getelementptr {}, ptr {}, i32 0, i32 {}", ir, record, index));
                    emit (std::format ("store {} {}, ptr {}", ir_type (type->items[index], expr.where), value.text, field));
                }
                return { record, type };
            }
        }
    }

    Operand operator() (const Index& node, const Expr& expr) {
        const auto table = expression (*node.object);
        if (calls (node.key))
            root (table);
        const auto key = expression (*node.key);
        if (table.type->kind != Type::map) {
            const TypeRef type = element_type (table.type, *node.key);
            const auto ir      = ir_type (type, expr.where);
            const auto address = element_address (table, key, *node.key, false);
            return { emit_value (std::format ("load {}, ptr {}{}", ir, address, table.type->kind == Type::array ? tbaa (ir) : "")), type };
        }

        // A map gives nil for a missing key, and otherwise its value as an optional
        const TypeRef value = table.type->items[1];
        const auto slot     = emit_value (std::format ("call ptr @lui_map_find(ptr {}, i64 {})", table.text, map_key (key)));
        const auto found    = new_label ("map.found");
        const auto absent   = new_label ("map.absent");
        const auto after    = new_label ("map.end");
        end_block (std::format ("br i1 {}, label %{}, label %{}", emit_value ("icmp ne ptr " + slot + ", null"), found, absent));
        label (found);
        const auto loaded     = convert ({ emit_value (std::format ("load {}, ptr {}", ir_type (value, expr.where), slot)), value }, expr.type);
        const auto found_from = _fn.block;
        end_block ("br label %" + after);
        label (absent);
        end_block ("br label %" + after);
        label (after);
        return { emit_value (std::format ("phi {} [ {}, %{} ], [ {}, %{} ]", ir_type (expr.type, expr.where), loaded.text, found_from, zero (expr.type), absent)), expr.type };
    }
};

// A path quoted for the shell
std::string quoted (const std::filesystem::path& path) {
    std::string text = "'";
    for (const char c : path.string())
        text += c == '\'' ? std::string ("'\\''") : std::string (1, c);
    return text + "'";
}

} // namespace

std::string llvm_ir (std::span<const Program* const> programs) {
    return Compiler {}.program (programs);
}

void build_binary (const std::string& ir, const std::filesystem::path& output) {
    namespace fs   = std::filesystem;
    const auto dir = fs::temp_directory_path() / std::format ("lui-{:x}", std::random_device {}());
    fs::create_directories (dir);
    const auto ir_file      = dir / "program.ll";
    const auto runtime_file = dir / "runtime.cpp";
    std::ofstream (ir_file) << ir;
    std::ofstream (runtime_file) << runtime_source;

    const auto command = std::format ("clang++ -std=c++20 -O2 -Wno-override-module -o {} {} {}",
                                      quoted (output),
                                      quoted (ir_file),
                                      quoted (runtime_file));
    const int status   = std::system (command.c_str());
    fs::remove_all (dir);
    if (status != 0)
        throw std::runtime_error ("clang++ couldn't build " + output.string());
}

} // namespace lui::compiler
