# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# Writes a C header that holds a file's bytes as an array, for fonts and
# images built into a library or program.
#
#   cmake -DINPUT=<file> -DOUTPUT=<header> -DNAME=<array> -P embed_binary.cmake
#
# The header defines `static const unsigned char NAME[]` and
# `static const size_t NAME_size`. It's only rewritten when it changes.

file(READ "${INPUT}" contents HEX)
file(SIZE "${INPUT}" size)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${contents}")
# Thirty-two bytes a line
string(REGEX REPLACE "((0x..,){32})" "\\1\n    " bytes "${bytes}")

file(WRITE "${OUTPUT}.new"
    "// Generated from ${INPUT} by cmake/embed_binary.cmake.\n"
    "#pragma once\n\n"
    "#include <stddef.h>\n\n"
    "static const unsigned char ${NAME}[] = {\n    ${bytes}\n};\n"
    "static const size_t ${NAME}_size = ${size};\n")
file(COPY_FILE "${OUTPUT}.new" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.new")
