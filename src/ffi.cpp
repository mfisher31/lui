// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include "ffi.hpp"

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

} // namespace lui::ffi
