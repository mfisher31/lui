#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "interpreter.hpp"
#include "parser.hpp"

namespace fs = std::filesystem;

namespace {
int run_file (const fs::path& path) {
    std::ifstream input { path };
    if (! fs::is_regular_file (path) || ! input) {
        std::cerr << "lang: cannot open " << path.string() << std::endl;
        return 1;
    }
    std::ostringstream code;
    code << input.rdbuf();

    try {
        Interpreter interp;
        auto program = Parser::parse (code.str(), interp.strings());
        interp.run (program);
    } catch (const std::exception& e) {
        std::cerr << path.string() << ": " << e.what() << std::endl;
        return 1;
    }
    return 0;
}

// Reads one line at a time and runs it. Variables carry over between lines.
// A line that is a single expression has its value printed.
int repl() {
    Interpreter interp;
    // Every line's syntax tree is kept until the REPL exits: a function defined
    // on one line points into that line's tree and may be called on any later line.
    std::vector<Program> programs;
    std::vector<ExprPtr> expressions;
    std::string line;
    while (true) {
        std::cout << "> " << std::flush;
        if (! std::getline (std::cin, line))
            break;

        if (line == "quit()")
            break;

        // Only a parse failure falls through to statements; an error while
        // evaluating is reported like any other.
        ExprPtr expr;
        try {
            expr = Parser::parse_expression (line, interp.strings());
        } catch (const std::exception&) {
        }

        try {
            if (expr) {
                const auto& kept = expressions.emplace_back (std::move (expr));
                std::cout << interp.evaluate (*kept) << std::endl;
                continue;
            }
            const auto& program = programs.emplace_back (Parser::parse (line, interp.strings()));
            interp.run (program);
        } catch (const std::exception& e) {
            std::cerr << e.what() << std::endl;
        }
    }
    std::cout << std::endl;
    return 0;
}
} // namespace

int main (int argc, char* argv[]) {
    if (argc > 2) {
        std::cerr << "usage: lang [script]" << std::endl;
        return 1;
    }
    return argc == 2 ? run_file (argv[1]) : repl();
}
