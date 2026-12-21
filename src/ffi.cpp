// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include "ffi.hpp"

#include <cstdint>
#include <stdexcept>
#include <utility>

#if ! defined(_WIN32)
#    include <dlfcn.h>
#endif

namespace lui::ffi {

void* find (const char* symbol) {
#if defined(_WIN32)
    (void) symbol;
    return nullptr;
#else
    return dlsym (RTLD_DEFAULT, symbol);
#endif
}

bool is_path (std::string_view library) {
    return library.find ('/') != std::string_view::npos || library.find ('\\') != std::string_view::npos;
}

std::string library_file (std::string_view library) {
    if (is_path (library))
        return std::string (library);
#if defined(__APPLE__)
    return "lib" + std::string (library) + ".dylib";
#elif defined(_WIN32)
    return std::string (library) + ".dll";
#else
    return "lib" + std::string (library) + ".so";
#endif
}

Library::Library (std::string_view name) {
#if defined(_WIN32)
    throw std::runtime_error ("loading a library isn't supported on Windows yet");
#else
    const std::string file = library_file (name);
    _handle                = dlopen (file.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (_handle == nullptr)
        throw std::runtime_error (dlerror());
#endif
}

Library::~Library() {
#if ! defined(_WIN32)
    if (_handle != nullptr)
        dlclose (_handle);
#endif
}

Library::Library (Library&& other) noexcept
    : _handle (std::exchange (other._handle, nullptr)) {}

Library& Library::operator= (Library&& other) noexcept {
    std::swap (_handle, other._handle);
    return *this;
}

void* Library::find (const char* symbol) const {
#if defined(_WIN32)
    (void) symbol;
    return nullptr;
#else
    return dlsym (_handle, symbol);
#endif
}

namespace {
using I          = int64_t;
using D          = double;
using CallInt    = I (*) (I, I, I, I, I, I, I, I, D, D, D, D, D, D, D, D);
using CallDouble = D (*) (I, I, I, I, I, I, I, I, D, D, D, D, D, D, D, D);
} // namespace

int64_t call_int (void* function, const int64_t* i, const double* d) {
    return reinterpret_cast<CallInt> (function) (i[0], i[1], i[2], i[3], i[4], i[5], i[6], i[7], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
}

double call_double (void* function, const int64_t* i, const double* d) {
    return reinterpret_cast<CallDouble> (function) (i[0], i[1], i[2], i[3], i[4], i[5], i[6], i[7], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
}

namespace {
int64_t run_int (I i0, I i1, I i2, I i3, I i4, I i5, I i6, I i7, D d0, D d1, D d2, D d3, D d4, D d5, D d6, D d7) {
    const int64_t ints[max_ints] { i0, i1, i2, i3, i4, i5, i6, i7 };
    const double doubles[max_doubles] { d0, d1, d2, d3, d4, d5, d6, d7 };
    int64_t int_result   = 0;
    double double_result = 0;
    reinterpret_cast<Callback*> (static_cast<std::intptr_t> (i0))->run (ints, doubles, int_result, double_result);
    return int_result;
}

double run_double (I i0, I i1, I i2, I i3, I i4, I i5, I i6, I i7, D d0, D d1, D d2, D d3, D d4, D d5, D d6, D d7) {
    const int64_t ints[max_ints] { i0, i1, i2, i3, i4, i5, i6, i7 };
    const double doubles[max_doubles] { d0, d1, d2, d3, d4, d5, d6, d7 };
    int64_t int_result   = 0;
    double double_result = 0;
    reinterpret_cast<Callback*> (static_cast<std::intptr_t> (i0))->run (ints, doubles, int_result, double_result);
    return double_result;
}
} // namespace

void* callback_int() { return reinterpret_cast<void*> (&run_int); }
void* callback_double() { return reinterpret_cast<void*> (&run_double); }

} // namespace lui::ffi
