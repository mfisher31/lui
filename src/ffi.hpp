// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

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

/** Whether a library's name is a path to its file, which is used as it is,
    rather than a name such as "lilv-0". */
bool is_path (std::string_view library);

/** The file a library is loaded from: "lilv-0" is liblilv-0.dylib on
    macOS, liblilv-0.so on other Unix systems and lilv-0.dll on Windows. A
    path is its own file. */
std::string library_file (std::string_view library);

/** A shared library, open while this exists. */
class Library {
public:
    /** Opens the library named `name`, such as "lilv-0" or a path to its
        file. The system's own folders for libraries are searched for a file
        that isn't a path. Throws std::runtime_error, with the system's
        reason, if it can't be opened. */
    explicit Library (std::string_view name);
    ~Library();
    Library (Library&& other) noexcept;
    Library& operator= (Library&& other) noexcept;
    Library (const Library&)            = delete;
    Library& operator= (const Library&) = delete;

    /** The address of the C function named `symbol` in this library, or
        null if it has none. */
    void* find (const char* symbol) const;

private:
    void* _handle { nullptr };
};

/** How many ints and how many doubles a call can pass. */
inline constexpr std::size_t max_ints    = 8;
inline constexpr std::size_t max_doubles = 8;

/** Calls `function` with `ints` and `doubles`, each holding max_ints or
    max_doubles values, and gives its result. call_int is also for a
    function that returns a bool, in the lowest byte, or nothing. */
int64_t call_int (void* function, const int64_t* ints, const double* doubles);
double call_double (void* function, const int64_t* ints, const double* doubles);

/** A Lui function that C calls, through callback_int() or
    callback_double(). C gives the address of one of these as its user
    data, the first argument of every call, which is in ints[0]. */
class Callback {
public:
    virtual ~Callback() = default;

    /** Runs the function with the registers C filled, `ints` and
        `doubles`, each holding max_ints or max_doubles values, and sets
        `int_result` or `double_result` to what goes back to C. It never
        throws, since an exception can't pass through C's frames. */
    virtual void run (const int64_t* ints, const double* doubles, int64_t& int_result, double& double_result) noexcept = 0;
};

/** The C functions that run a Callback, given as its user data first: one
    for a function that returns an int, a bool, a pointer or nothing, and
    one for a function that returns a double or a float. Like call_int,
    each reads every register a call could fill, and uses the ones C did. */
void* callback_int();
void* callback_double();

} // namespace ffi

} // namespace lui
