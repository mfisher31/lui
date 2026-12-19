# SPDX-FileCopyrightText: 2026 Michael Fisher
# SPDX-License-Identifier: ISC

# Runs an example and checks it prints what its expected.txt says.
#
#   cmake -DLUI=<lui> -DEXAMPLE=<folder> [-DBINARY=<path>] -P run_example.cmake
#
# With BINARY, the example is compiled there with lui --compile and the binary
# is run instead.

set(script "${EXAMPLE}/main.lui")
if(BINARY)
    execute_process(COMMAND "${LUI}" --compile "${script}" -o "${BINARY}"
        RESULT_VARIABLE failed ERROR_VARIABLE error)
    if(failed)
        message(FATAL_ERROR "compiling ${script} failed:\n${error}")
    endif()
    set(command "${BINARY}")
else()
    set(command "${LUI}" "${script}")
endif()

execute_process(COMMAND ${command} OUTPUT_VARIABLE printed ERROR_VARIABLE error RESULT_VARIABLE failed)
if(failed)
    message(FATAL_ERROR "${script} failed:\n${printed}${error}")
endif()
file(READ "${EXAMPLE}/expected.txt" expected)
if(NOT printed STREQUAL expected)
    message(FATAL_ERROR "${script} printed:\n${printed}\nbut expected.txt says:\n${expected}")
endif()
