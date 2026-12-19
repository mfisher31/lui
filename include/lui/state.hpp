// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <cstddef>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <string_view>

namespace lui {

class Allocator;

/** Everything one running copy of Lui owns: its global variables, memory,
    garbage collector and the programs it has run. States share nothing, so
    any number can exist in one process, each used by one thread at a time.

    A moved-from state can only be destroyed or assigned to. */
class State {
public:
    /** A state taking memory from the C library. `print` writes to std::cout. */
    State();

    /** A state taking memory from `allocator`, which must outlive it. */
    explicit State (Allocator& allocator);

    ~State();

    State (State&&) noexcept;
    State& operator= (State&&) noexcept;

    State (const State&)            = delete;
    State& operator= (const State&) = delete;

    /** Where `print` writes. The stream must outlive the state, or stay until
        another one is set. */
    void set_output (std::ostream& out);

    /** Runs Lui code. Its top-level variables and functions stay defined for
        later runs. A module it imports, such as `import filters.biquad`, is
        read from filters/biquad.lui in the current directory, or in the
        directory of the last file run_file() ran. Each module runs once, the
        first time code imports it. Throws std::runtime_error for a syntax
        error, or an error while running. */
    void run (std::string_view code);

    /** Runs the Lui code in a file, as run() does. A module it imports is read
        from the file's directory. Throws std::runtime_error if the file can't
        be read, or as run() does. */
    void run_file (const std::filesystem::path& path);

    /** Frees every string, table and function that can't be reached any more. */
    void collect();

    /** Whether collections start on their own, once enough memory is in use.
        On by default. A host can turn it off, for example on an audio thread,
        and call collect() at times it chooses. */
    void set_automatic_collection (bool on);

    /** Bytes of memory in use for strings, tables, functions and their contents. */
    std::size_t memory_in_use() const;

    struct Impl; // internal

private:
    std::unique_ptr<Impl> _impl;
    friend Impl& impl (State&) noexcept;
};

} // namespace lui
