# SPDX-License-Identifier: MIT

# Embeds one binary file (a DXIL shader) as a C++ byte array, at build time.
#
# Invoked as: cmake -DBIN_SOURCE=<file> -DBIN_OUTPUT=<file.inc> -DBIN_SYMBOL=<name> -P embed_bytes.cmake

if (NOT DEFINED BIN_SOURCE OR NOT DEFINED BIN_OUTPUT OR NOT DEFINED BIN_SYMBOL)
    message(FATAL_ERROR "embed_bytes.cmake needs BIN_SOURCE, BIN_OUTPUT and BIN_SYMBOL")
endif()
if (NOT EXISTS "${BIN_SOURCE}")
    message(FATAL_ERROR "embed_bytes: ${BIN_SOURCE} is missing")
endif()

file(READ "${BIN_SOURCE}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${BIN_OUTPUT}" "const unsigned char ${BIN_SYMBOL}[] = {${bytes}};\n")
