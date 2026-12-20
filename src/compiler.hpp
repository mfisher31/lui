// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "syntaxtree.hpp"

namespace lui::compiler {

/** Translates type-checked programs into LLVM IR, the text form of the code
    LLVM optimizes and turns into machine code. The programs are the modules
    a script imports, in the order they run, and then the script. Their
    top-level code becomes `main`, so the result is a whole program, ready to
    be built into a binary with build_binary(). Throws std::runtime_error,
    with a location, for anything the compiler doesn't support yet. */
std::string llvm_ir (std::span<const Program* const> programs);

/** The libraries the programs' `extern "library"` blocks name, each once,
    in the order they're first named. */
std::vector<std::string> libraries (std::span<const Program* const> programs);

/** Builds a binary at `output` from LLVM IR, together with the small runtime
    library compiled code calls, such as for printing, and linked with
    `libraries`. Runs clang++, which has to be installed. A library's name
    is given to pkg-config, which says how to link it wherever it's
    installed; one pkg-config doesn't know is linked with -l. A path to a
    library's file is linked as it is, and the binary looks for it in its
    folder when it runs. Throws std::runtime_error if it fails. */
void build_binary (const std::string& ir, const std::filesystem::path& output, std::span<const std::string> libraries = {});

} // namespace lui::compiler
