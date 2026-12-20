// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

// A shared library for the tests' scripts to load with extern "library".
// Its functions are only in this library, not in the test program, so
// dlsym can only find them once it's loaded.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#if defined(_WIN32)
#    define LUI_TEST_EXPORT __declspec(dllexport)
#else
#    define LUI_TEST_EXPORT __attribute__ ((visibility ("default")))
#endif

namespace {
// What scripts see as an opaque type: they pass it around, but never look inside
struct Counter {
    std::string name;
    int64_t total { 0 };
};
} // namespace

extern "C" {
LUI_TEST_EXPORT int64_t lui_library_add (int64_t a, int64_t b) { return a + b; }
LUI_TEST_EXPORT double lui_library_scale (double x, int64_t times) { return x * static_cast<double> (times); }

LUI_TEST_EXPORT Counter* lui_library_counter_new (const char* name) { return new Counter { name }; }
LUI_TEST_EXPORT void lui_library_counter_add (Counter* counter, int64_t n) { counter->total += n; }
LUI_TEST_EXPORT int64_t lui_library_counter_total (const Counter* counter) { return counter->total; }
LUI_TEST_EXPORT const char* lui_library_counter_name (const Counter* counter) { return counter->name.c_str(); }
LUI_TEST_EXPORT void lui_library_counter_free (Counter* counter) { delete counter; }

// NULL, where a script expects a value or nil
LUI_TEST_EXPORT Counter* lui_library_no_counter() { return nullptr; }
LUI_TEST_EXPORT const char* lui_library_maybe (bool give) { return give ? "given" : nullptr; }

// A thing to give gc, whose free function prints which thing it frees, so
// a test can see when it's freed
LUI_TEST_EXPORT int64_t* lui_library_thing (int64_t n) { return new int64_t { n }; }
LUI_TEST_EXPORT void lui_library_free_thing (int64_t* thing) {
    std::printf ("freed %lld\n", static_cast<long long> (*thing));
    delete thing;
}

// A string's length in bytes, or -1 for NULL
LUI_TEST_EXPORT int64_t lui_library_length (const char* text) { return text != nullptr ? static_cast<int64_t> (std::strlen (text)) : -1; }
}
