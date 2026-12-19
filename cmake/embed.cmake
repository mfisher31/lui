# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# Writes a C++ header that holds a file's contents as a string constant in
# namespace lui::compiler.
#
#   cmake -DINPUT=<file> -DOUTPUT=<header> -DNAME=<constant> -P embed.cmake
#
# The header is only rewritten when it changes, so what includes it isn't
# rebuilt for nothing.

file(READ "${INPUT}" contents)
set(delimiter "lui_embed")
string(FIND "${contents}" ")${delimiter}\"" found)
if(NOT found EQUAL -1)
    message(FATAL_ERROR "${INPUT} contains )${delimiter}\", which would end the string early")
endif()

file(WRITE "${OUTPUT}.new"
    "// Generated from ${INPUT} by cmake/embed.cmake: edit that file instead.\n"
    "#pragma once\n\n"
    "namespace lui::compiler {\n"
    "inline constexpr const char* ${NAME} = R\"${delimiter}(${contents})${delimiter}\";\n"
    "}\n")
file(COPY_FILE "${OUTPUT}.new" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.new")
