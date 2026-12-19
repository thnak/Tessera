// SPDX-License-Identifier: MIT
//
// libFuzzer harness for the CSS tokenizer (docs/guides/testing.md section 8). The tokenizer is the
// cleanest public seam for untrusted input: it is scene-free (`tessera_css_tokenizer` links nothing
// else), takes a `string_view`, and is the first component every stylesheet passes through. The
// harness asserts only the invariant "bounded work, no crash": it caps the token count, so a
// tokenizer that failed to advance would be a fuzz failure (timeout) rather than a hang.
//
// Built only with `-DTESSERA_BUILD_FUZZ=ON`; `tests/fuzz/CMakeLists.txt` links it against
// tessera_css_tokenizer with `-fsanitize=fuzzer,address` (clang). With libFuzzer absent the same
// source builds as a standalone runner that reads one file argument, so the harness can be run
// locally without the sanitizer runtime.

#include "tessera/ui/style/syntax/tokenizer.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

// A stylesheet larger than this is rejected by the parser long before tokenization; the cap also
// bounds one fuzz iteration's runtime.
constexpr std::size_t kMaxInputBytes = 1U << 20U;
// A token stream this long means the tokenizer is not making progress (the parser's own caps sit
// far lower). Treating it as a hard stop keeps the harness from hanging on a regression.
constexpr std::size_t kMaxTokens = 1U << 20U;

} // namespace

int fuzz_tokenizer(const std::uint8_t* data, std::size_t size) {
    if (size > kMaxInputBytes) {
        return 0;
    }
    const auto* text = reinterpret_cast<const char*>(data);
    const std::string_view source(text, size);

    tessera::ui::style::Tokenizer tokenizer(source);
    std::size_t count = 0;
    for (tessera::ui::style::Token token = tokenizer.next();
         token.type != tessera::ui::style::TokenType::Eof; token = tokenizer.next()) {
        // Every token must be a view inside the input, and its offset is monotonic enough that a
        // stream cannot exceed one token per byte plus the EOF token.
        if (token.offset > source.size()) {
            std::abort();
        }
        if (++count > kMaxTokens) {
            std::abort();
        }
    }
    return 0;
}

#if defined(TESSERA_FUZZ_STANDALONE)
int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <file>\n", argv[0]);
        return 2;
    }
    std::FILE* file = std::fopen(argv[1], "rb");
    if (file == nullptr) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    std::string input;
    char buffer[4096];
    std::size_t read = 0;
    while ((read = std::fread(buffer, 1, sizeof(buffer), file)) != 0) {
        input.append(buffer, read);
    }
    std::fclose(file);
    return fuzz_tokenizer(reinterpret_cast<const std::uint8_t*>(input.data()), input.size());
}
#else
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    return fuzz_tokenizer(data, size);
}
#endif
