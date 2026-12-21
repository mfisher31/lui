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

// C's 32-bit types
LUI_TEST_EXPORT int32_t lui_library_negate32 (int32_t x) { return -x; }
LUI_TEST_EXPORT uint32_t lui_library_uint32_max() { return UINT32_MAX; }
LUI_TEST_EXPORT int64_t lui_library_widen32 (int32_t x) { return x; }
LUI_TEST_EXPORT int64_t lui_library_widen_u32 (uint32_t x) { return x; }
LUI_TEST_EXPORT float lui_library_halve (float x) { return x / 2; }
LUI_TEST_EXPORT double lui_library_floats (float a, double b, float c) { return a * 100 + b * 10 + c; }
LUI_TEST_EXPORT int8_t lui_library_negate8 (int8_t x) { return static_cast<int8_t> (-x); }
LUI_TEST_EXPORT uint16_t lui_library_uint16_max() { return UINT16_MAX; }
LUI_TEST_EXPORT int64_t lui_library_widen8 (int8_t x) { return x; }
LUI_TEST_EXPORT int64_t lui_library_widen_u16 (uint16_t x) { return x; }

// Arrays: C reads and writes the elements where Lui keeps them
LUI_TEST_EXPORT double lui_library_sum_floats (const float* values, int64_t count) {
    double sum = 0;
    for (int64_t i = 0; i < count; ++i)
        sum += values[i];
    return sum;
}
LUI_TEST_EXPORT void lui_library_ramp (float* out, int64_t count) {
    for (int64_t i = 0; i < count; ++i)
        out[i] = static_cast<float> (i) * 0.5f;
}
LUI_TEST_EXPORT double lui_library_sum_doubles (const double* values, int64_t count) {
    double sum = 0;
    for (int64_t i = 0; i < count; ++i)
        sum += values[i];
    return sum;
}
LUI_TEST_EXPORT int64_t lui_library_sum_int16 (const int16_t* values, int64_t count) {
    int64_t sum = 0;
    for (int64_t i = 0; i < count; ++i)
        sum += values[i];
    return sum;
}
LUI_TEST_EXPORT void lui_library_fill_bytes (uint8_t* out, int64_t count, uint8_t value) {
    for (int64_t i = 0; i < count; ++i)
        out[i] = value;
}

// Structs: C's layout, which Lui works out for itself
struct lui_library_point {
    int32_t x;
    double y;
    uint8_t flag;
    const char* name;
};
struct lui_library_box {
    lui_library_point corner;
    float size[3];
    bool visible;
};
static lui_library_point the_point { 7, 1.5, 1, "origin" };

LUI_TEST_EXPORT int64_t lui_library_point_size() { return sizeof (lui_library_point); }
LUI_TEST_EXPORT int64_t lui_library_box_size() { return sizeof (lui_library_box); }
LUI_TEST_EXPORT double lui_library_point_sum (const lui_library_point* p) { return p->x + p->y + p->flag + (p->name != nullptr ? static_cast<double> (std::strlen (p->name)) : 0); }
LUI_TEST_EXPORT void lui_library_point_move (lui_library_point* p, int32_t dx) {
    p->x += dx;
    p->y += 0.5;
    p->name = "moved";
}
LUI_TEST_EXPORT lui_library_point* lui_library_the_point() { return &the_point; }
LUI_TEST_EXPORT double lui_library_box_sum (const lui_library_box* b) {
    return b->corner.x + b->corner.y + b->size[0] + b->size[1] + b->size[2] + (b->visible ? 100 : 0);
}

// Arrays of structs and of pointers
LUI_TEST_EXPORT double lui_library_points_sum (const lui_library_point* points, int64_t count) {
    double sum = 0;
    for (int64_t i = 0; i < count; ++i)
        sum += lui_library_point_sum (&points[i]);
    return sum;
}
LUI_TEST_EXPORT void lui_library_points_number (lui_library_point* points, int64_t count) {
    for (int64_t i = 0; i < count; ++i)
        points[i].x = static_cast<int32_t> (i * 10);
}
// The x of each point up to the NULL that ends the list
LUI_TEST_EXPORT int64_t lui_library_list_sum (const lui_library_point* const* list) {
    int64_t sum = 0;
    for (; *list != nullptr; ++list)
        sum += (*list)->x;
    return sum;
}
// Fills a list with the one point it has and a NULL after it
LUI_TEST_EXPORT void lui_library_list_fill (const lui_library_point** list) {
    list[0] = &the_point;
    list[1] = nullptr;
}

// C functions' addresses, in a struct the way a plugin's descriptor holds them
static int64_t ops_add (int64_t a, int64_t b) { return a + b; }
static float ops_half (float x) { return x / 2; }
static double ops_scale (double x, int32_t times) { return x * times; }
static void ops_touch (lui_library_point* p) { p->x += 1; }
static const char* ops_name (bool upper) { return upper ? "OPS" : nullptr; }
struct lui_library_ops {
    const char* name;
    int64_t (*add) (int64_t, int64_t);
    float (*half) (float);
    double (*scale) (double, int32_t);
    void (*touch) (lui_library_point*);
    const char* (*label) (bool);
    void (*missing) ();
};
static lui_library_ops the_ops { "ops", ops_add, ops_half, ops_scale, ops_touch, ops_name, nullptr };

LUI_TEST_EXPORT lui_library_ops* lui_library_the_ops() { return &the_ops; }
LUI_TEST_EXPORT int64_t (*lui_library_adder()) (int64_t, int64_t) { return ops_add; }
// Calls `f` with 20 and 22, to check an address Lui stored
LUI_TEST_EXPORT int64_t lui_library_apply (const lui_library_ops* ops) { return ops->add (20, 22); }

// Callbacks: Lui functions C calls, each given its user data first
LUI_TEST_EXPORT int64_t lui_library_call_twice (int64_t (*f) (void*, int64_t), void* data, int64_t x) { return f (data, f (data, x)); }
LUI_TEST_EXPORT double lui_library_halve_with (float (*f) (void*, float), void* data, float x) { return f (data, x); }
LUI_TEST_EXPORT bool lui_library_test_point (bool (*f) (void*, lui_library_point*), void* data) { return f (data, &the_point); }
LUI_TEST_EXPORT int64_t lui_library_name_length (const char* (*f) (void*, int64_t), void* data) {
    const char* name = f (data, 3);
    return name != nullptr ? static_cast<int64_t> (std::strlen (name)) : -1;
}
// Calls `f`, then reads `text`, which has to have outlived anything f did
LUI_TEST_EXPORT int64_t lui_library_length_after (const char* text, void (*f) (void*), void* data) {
    f (data);
    return static_cast<int64_t> (std::strlen (text));
}
LUI_TEST_EXPORT bool lui_library_given (void (*f) (void*), void*) { return f != nullptr; }

// One callback kept to be called later, as a GUI keeps a click handler
static void (*kept) (void*, int32_t, double, const char*) = nullptr;
static void* kept_data                                    = nullptr;
LUI_TEST_EXPORT void lui_library_keep (void (*f) (void*, int32_t, double, const char*), void* data) {
    kept      = f;
    kept_data = data;
}
LUI_TEST_EXPORT int64_t lui_library_fire (int32_t n) {
    if (kept == nullptr)
        return 0;
    kept (kept_data, n, n * 0.5, n % 2 == 0 ? "even" : nullptr);
    return 1;
}

// A plugin shaped like an LV2 one: a descriptor of function pointers, a
// NULL-terminated list of features given when it's made, and ports
// connected to buffers of floats. It multiplies its input by a gain, and
// by 2 more if it was given the "urn:test:boost" feature.
struct lui_library_feature {
    const char* uri;
    void* data;
};
struct lui_library_amp {
    const float* gain   = nullptr;
    const float* input  = nullptr;
    float* output       = nullptr;
    float boost         = 1;
    bool active         = false;
};
struct lui_library_descriptor {
    const char* uri;
    void* (*instantiate) (const lui_library_descriptor*, double rate, const char* bundle, const lui_library_feature* const* features);
    void (*connect_port) (void* handle, uint32_t port, void* data);
    void (*activate) (void* handle);
    void (*run) (void* handle, uint32_t frames);
    void (*deactivate) (void* handle);
    void (*cleanup) (void* handle);
    const void* (*extension_data) (const char* uri);
};
static lui_library_descriptor amp_descriptor {
    "urn:test:amp",
    [] (const lui_library_descriptor*, double rate, const char*, const lui_library_feature* const* features) -> void* {
        if (rate <= 0)
            return nullptr;
        auto* amp = new lui_library_amp();
        for (; features != nullptr && *features != nullptr; ++features) {
            if (std::strcmp ((*features)->uri, "urn:test:boost") == 0)
                amp->boost = 2;
        }
        return amp;
    },
    [] (void* handle, uint32_t port, void* data) {
        auto* amp = static_cast<lui_library_amp*> (handle);
        if (port == 0)
            amp->gain = static_cast<const float*> (data);
        else if (port == 1)
            amp->input = static_cast<const float*> (data);
        else if (port == 2)
            amp->output = static_cast<float*> (data);
    },
    [] (void* handle) { static_cast<lui_library_amp*> (handle)->active = true; },
    [] (void* handle, uint32_t frames) {
        auto* amp = static_cast<lui_library_amp*> (handle);
        if (! amp->active)
            return;
        for (uint32_t i = 0; i < frames; ++i)
            amp->output[i] = amp->input[i] * *amp->gain * amp->boost;
    },
    [] (void* handle) { static_cast<lui_library_amp*> (handle)->active = false; },
    [] (void* handle) { delete static_cast<lui_library_amp*> (handle); },
    nullptr,
};
static lui_library_feature boost_feature { "urn:test:boost", nullptr };
static lui_library_feature other_feature { "urn:test:other", nullptr };

// The plugin at index, as lv2_descriptor gives them, and NULL past the last
LUI_TEST_EXPORT const lui_library_descriptor* lui_library_descriptor (uint32_t index) { return index == 0 ? &amp_descriptor : nullptr; }
// Features, as a host would have them
LUI_TEST_EXPORT lui_library_feature* lui_library_feature_named (const char* uri) {
    return std::strcmp (uri, boost_feature.uri) == 0 ? &boost_feature : &other_feature;
}

// A string's length in bytes, or -1 for NULL
LUI_TEST_EXPORT int64_t lui_library_length (const char* text) { return text != nullptr ? static_cast<int64_t> (std::strlen (text)) : -1; }
}
