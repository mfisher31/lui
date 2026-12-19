// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include "builtins.hpp"

namespace lui {

// The built-in modules every state has. A module goes in a file of its own
// and adds a function that makes it, which is listed here.
std::vector<BuiltinModule> standard_library() {
    return {};
}

} // namespace lui
