// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include "ffi.hpp"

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
