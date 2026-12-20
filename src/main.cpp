// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(__APPLE__)
#    include <mach-o/dyld.h>
#elif defined(_WIN32)
#    include <windows.h>
#endif

#include <lui/state.hpp>
#include <lui/version.h>

#include "compiler.hpp"
#include "parser.hpp"
#include "stateimpl.hpp"

namespace fs = std::filesystem;

namespace {
constexpr std::string_view author = "Michael Fisher";
constexpr std::string_view years  = "2026";

std::string_view trim (std::string_view str) {
    constexpr std::string_view whitespace = " \t\r\n\v\f";

    const auto b = str.find_first_not_of (whitespace);
    if (b == std::string_view::npos)
        return {};
    const auto e = str.find_last_not_of (whitespace);

    return str.substr (b, (e - b) + 1);
}

// The folder lui is in, or an empty path if it can't be found
fs::path executable_directory() {
#if defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath (nullptr, &size);
    std::string path (size, '\0');
    if (_NSGetExecutablePath (path.data(), &size) != 0)
        return {};
    path.resize (std::strlen (path.c_str()));
    std::error_code error;
    const auto canonical = fs::canonical (path, error);
    return error ? fs::path {} : canonical.parent_path();
#elif defined(_WIN32)
    std::wstring path (32768, L'\0');
    const auto length = GetModuleFileNameW (nullptr, path.data(), static_cast<DWORD> (path.size()));
    if (length == 0)
        return {};
    path.resize (length);
    return fs::path (path).parent_path();
#else
    std::error_code error;
    const auto path = fs::read_symlink ("/proc/self/exe", error);
    return error ? fs::path {} : path.parent_path();
#endif
}

// Where modules are found after the script's own folder: each folder in
// LUI_PATH, in order, then the modules that come with lui
std::vector<fs::path> module_paths() {
#if defined(_WIN32)
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    std::vector<fs::path> paths;
    if (const char* variable = std::getenv ("LUI_PATH")) {
        std::string_view list = variable;
        while (true) {
            const auto end = list.find (separator);
            if (const auto folder = list.substr (0, end); ! folder.empty())
                paths.emplace_back (folder);
            if (end == std::string_view::npos)
                break;
            list.remove_prefix (end + 1);
        }
    }
    if (const auto directory = executable_directory(); ! directory.empty())
        paths.push_back ((directory / LUI_BIN_TO_MODULES).lexically_normal());
    return paths;
}

void print_heading (std::ostream& out) {
    out << std::format ("Lui {}  Copyright (C) {} {}\n", LUI_VERSION, years, author);
}

void print_help (std::ostream& out) {
    out << "usage: lui [script]\n"
           "       lui --version\n"
           "       lui --emit-llvm script\n"
           "       lui --compile script [-o binary]"
        << std::endl;
}

int run_file (const fs::path& path) {
    if (! fs::is_regular_file (path)) {
        std::cerr << "lui: cannot open " << path.string() << std::endl;
        return 1;
    }
    try {
        lui::State state;
        impl (state).module_paths = module_paths();
        state.run_file (path);
    } catch (const std::exception& e) {
        std::cerr << path.string() << ": " << e.what() << std::endl;
        return 1;
    }
    return 0;
}

// Type checks a script and translates it to LLVM IR. With an output path,
// builds a binary there; without one, prints the IR.
int compile_file (const fs::path& path, const fs::path* output) {
    std::ifstream input { path };
    if (! fs::is_regular_file (path) || ! input) {
        std::cerr << "lui: cannot open " << path.string() << std::endl;
        return 1;
    }
    std::ostringstream code;
    code << input.rdbuf();
    try {
        lui::State state;
        auto& contents             = impl (state);
        contents.module_directory  = path.parent_path();
        contents.module_paths      = module_paths();
        const lui::Program& script = contents.load (code.str());
        auto programs              = contents.module_programs;
        programs.push_back (&script);
        const std::string ir = lui::compiler::llvm_ir (programs);
        if (output == nullptr)
            std::cout << ir;
        else
            lui::compiler::build_binary (ir, *output, lui::compiler::libraries (programs));
    } catch (const std::exception& e) {
        std::cerr << path.string() << ": " << e.what() << std::endl;
        return 1;
    }
    return 0;
}

// Reads one line at a time and runs it. Variables carry over between lines.
// A line that is a single expression has its value printed.
int repl() {
    lui::State state;
    auto& contents        = impl (state);
    contents.module_paths = module_paths();
    std::string line;
    print_heading (std::cout);
    while (true) {
        std::cout << "> " << std::flush;
        if (! std::getline (std::cin, line))
            break;

        if (trim (line) == "exit()")
            break;

        // Only a parse failure falls through to statements; an error while
        // evaluating is reported like any other.
        lui::ExprPtr expr;
        try {
            expr = lui::Parser::expression_syntax (line, contents.strings());
        } catch (const std::exception&) {
        }

        try {
            // A call that gives no value, such as print (1), prints nothing more
            if (expr) {
                if (const auto value = contents.evaluate (std::move (expr)))
                    std::cout << *value << std::endl;
                continue;
            }
            state.run (line);
        } catch (const std::exception& e) {
            std::cerr << e.what() << std::endl;
        }
    }
    std::cout << std::endl;
    return 0;
}
} // namespace

int main (int argc, char* argv[]) {
    const std::string_view option = argc > 1 ? argv[1] : "";
    if (option == "--version" && argc == 2) {
        std::cout << "lui " << LUI_VERSION << std::endl;
        return 0;
    }
    if (option == "--emit-llvm" && argc == 3)
        return compile_file (argv[2], nullptr);
    if (option == "--compile" && (argc == 3 || (argc == 5 && std::string_view (argv[3]) == "-o"))) {
        // The binary is named after the script, without .lui, unless -o names it
        const fs::path output = argc == 5 ? fs::path (argv[4]) : fs::path (argv[2]).replace_extension();
        return compile_file (argv[2], &output);
    }
    if (argc > 2 || option.starts_with ("--")) {
        print_help (std::cerr);
        return 1;
    }

    return argc == 2 ? run_file (argv[1]) : repl();
}
