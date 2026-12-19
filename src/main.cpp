#include <filesystem>
#include <iostream>
#include <string>

#include <lui/state.hpp>

#include "parser.hpp"
#include "stateimpl.hpp"

namespace fs = std::filesystem;

namespace {
int run_file (const fs::path& path) {
    if (! fs::is_regular_file (path)) {
        std::cerr << "lui: cannot open " << path.string() << std::endl;
        return 1;
    }
    try {
        lui::State state;
        state.run_file (path);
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
    auto& contents = impl (state);
    std::string line;
    while (true) {
        std::cout << "> " << std::flush;
        if (! std::getline (std::cin, line))
            break;

        if (line == "quit()")
            break;

        // Only a parse failure falls through to statements; an error while
        // evaluating is reported like any other.
        lui::ExprPtr expr;
        try {
            expr = lui::Parser::parse_expression (line, contents.strings());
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
    if (argc > 2) {
        std::cerr << "usage: lui [script]" << std::endl;
        return 1;
    }
    return argc == 2 ? run_file (argv[1]) : repl();
}
