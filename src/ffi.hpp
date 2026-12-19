// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <cstdint>

namespace lui {

/** Calls C functions whose types are only known while Lui runs.

    On arm64, and on x86-64 outside Windows, a C function takes its ints,
    bools and pointers in one set of registers, in order, and its doubles
    in another. A function taking (double, int) has its double in the first
    double register and its int in the first int register, the same as one
    taking (int, double). So one function pointer type that fills 8 int
    registers and 8 double registers calls any C function with up to 8 of
    each: it reads the ones it uses and ignores the rest.

    The address has to come from looking the function up while running,
    with dlsym. Calling through a pointer of a different type than the
    function's is undefined behaviour in C++, and it only works because the
    compiler building this can't see the real function, so it follows the
    rules for calling it exactly. That's why this is in a file of its own. */
namespace ffi {

/** Whether calling C functions works on this platform. */
#if (defined(__aarch64__) || defined(__x86_64__)) && ! defined(_WIN32)
inline constexpr bool supported = true;
#else
inline constexpr bool supported = false;
#endif

/** The address of the C function named `symbol` among those already in
    the program, such as the C library's, or null if there's none. */
void* find (const char* symbol);

/** How many ints and how many doubles a call can pass. */
inline constexpr std::size_t max_ints    = 8;
inline constexpr std::size_t max_doubles = 8;

/** Calls `function` with `ints` and `doubles`, each holding max_ints or
    max_doubles values, and gives its result. call_int is also for a
    function that returns a bool, in the lowest byte, or nothing. */
int64_t call_int (void* function, const int64_t* ints, const double* doubles);
double call_double (void* function, const int64_t* ints, const double* doubles);

} // namespace ffi

} // namespace lui
