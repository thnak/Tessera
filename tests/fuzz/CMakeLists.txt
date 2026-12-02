# SPDX-License-Identifier: MIT
#
# Fuzz targets (docs/guides/testing.md section 8). Opt-in: `TESSERA_BUILD_FUZZ=OFF` by default, so
# no existing lane is affected and no ordinary build links a sanitizer runtime. The nightly
# `.github/workflows/fuzz.yml` configures with `-DTESSERA_BUILD_FUZZ=ON` under clang and runs each
# target for a bounded time. Targets link only the component under test, never the scene graph.

# The CSS tokenizer is its own small target (`src/ui/style/CMakeLists.txt`), so a fuzz build does
# not pull the whole style engine.
add_executable(tokenizer_fuzz tokenizer_fuzz.cpp)
target_link_libraries(tokenizer_fuzz PRIVATE tessera_css_tokenizer)
target_compile_features(tokenizer_fuzz PRIVATE cxx_std_23)

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # libFuzzer supplies main() and the mutation loop. AddressSanitizer catches the memory-safety
    # bugs a tokenizer can have (out-of-bounds reads on escapes and number scans).
    target_compile_options(tokenizer_fuzz PRIVATE -fsanitize=fuzzer,address -fno-omit-frame-pointer)
    target_link_options(tokenizer_fuzz PRIVATE -fsanitize=fuzzer,address)
else()
    # Without clang/libFuzzer the same source is a one-shot runner over a file argument, so a
    # developer on MSVC or a plain GCC box can still exercise it; it is not a fuzz run.
    target_compile_definitions(tokenizer_fuzz PRIVATE TESSERA_FUZZ_STANDALONE=1)
    message(STATUS "Tessera fuzz: non-clang compiler, tokenizer_fuzz builds as a standalone runner")
endif()
