#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include "parser.hpp"
#include "interpreter.hpp"

namespace fs = std::filesystem;

namespace {
    std::string read_file (const fs::path& path) {
        if (! fs::is_regular_file (path))
            return {};
        std::ifstream input { path };
        std::ostringstream out;
        out << input.rdbuf();
        return out.str();
    }
}

int main(int argc, char* argv[]) {
    std::string code { "print 2.0 * 4.1" };

    if (argc >= 2) {
        code = read_file(argv[1]);
    }

    try {
        auto program = Parser::parse (code);
        Interpreter i;
        i.run (program);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
