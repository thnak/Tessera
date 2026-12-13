// SPDX-License-Identifier: MIT
//
// err_stream.hpp: the light replacement for std::cerr in tests. The reference output is a real
// std::ostringstream, so this test (and only this one) includes <sstream> on purpose: each case
// streams the same values to both and compares the bytes.

#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

namespace {

int g_failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAIL: " << what << "\n";
        ++g_failures;
    }
}

enum class Mode { Fast = 3 };
enum Plain { PlainSeven = 7 };
enum class Named { A, B };

std::string_view tessera_test_name(Named value) {
    return value == Named::A ? "Named::A" : "Named::B";
}

// MSVC deprecates tmpfile (C4996, an error under /WX); tmpfile_s is its replacement.
std::FILE* temp_file() {
#if defined(_WIN32)
    std::FILE* file = nullptr;
    return tmpfile_s(&file) == 0 ? file : nullptr;
#else
    return std::tmpfile();
#endif
}

// Runs `emit` with err() pointed at a temporary file and returns what was written.
template<typename Fn> std::string capture_err(Fn&& emit) {
    std::FILE* file = temp_file();
    tessera::testing::detail::g_err_file = file;
    emit();
    tessera::testing::detail::g_err_file = nullptr;
    std::fflush(file);
    std::rewind(file);
    std::string text;
    char buffer[256];
    std::size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof buffer, file)) > 0) {
        text.append(buffer, got);
    }
    std::fclose(file);
    return text;
}

template<typename... Args> void same_as_iostream(const char* what, const Args&... args) {
    std::ostringstream reference;
    ((reference << args), ...);
    const std::string light = capture_err([&] {
        auto line = tessera::testing::err();
        ((line << args), ...);
    });
    if (light != reference.str()) {
        std::cerr << "FAIL: " << what << ": iostream '" << reference.str() << "' vs light '"
                  << light << "'\n";
        ++g_failures;
    }
}

void test_matches_iostream() {
    same_as_iostream("int", 0, -1, 42, std::int64_t{-9000000000});
    same_as_iostream("unsigned", 7u, std::uint64_t{18446744073709551615ULL}, std::uint8_t{200});
    same_as_iostream("short", static_cast<short>(-5), static_cast<unsigned short>(65535));
    same_as_iostream("char", 'x', '\n', static_cast<signed char>('a'),
                     static_cast<unsigned char>('b'));
    same_as_iostream("bool", true, false);
    same_as_iostream("strings", std::string("abc"), std::string_view("def"), "ghi", "");
    same_as_iostream("double", 0.1, 1.0, 100.0, 1e10, -2.5, 3.14159265358979, 1e-7, 123456.0,
                     1234567.0);
    same_as_iostream("float", 0.5f, 1.1f, 16777216.0f);
    same_as_iostream("long double", 2.5L);
    same_as_iostream("plain enum", PlainSeven);
    same_as_iostream("mixed", "FAIL: ", "x", " = ", 5, " ratio ", 0.25, "\n");
}

void test_formatting_manipulators() {
    // hex/dec: the base applies from that point in the chain onward, an integer renders in its own
    // type width with no prefix (a negative shows its two's-complement bits, as iostream does:
    // -1 as an int is eight digits, as an int64 sixteen), and char/bool are untouched by it.
    check(capture_err([] {
              tessera::testing::err() << "0x" << tessera::testing::hex << 255
                                      << tessera::testing::dec << " " << 255 << "\n";
          }) == "0xff 255\n",
          "hex then dec inside one chain");
    check(capture_err([] { tessera::testing::err() << tessera::testing::hex << -1; }) == "ffffffff",
          "hex of -1 (int) is the 32-bit two's complement");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::hex << std::int64_t{-1};
          }) == "ffffffffffffffff",
          "hex of -1 (int64) is the 64-bit two's complement");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::hex << std::uint64_t{0xcbf29ce484222325ULL};
          }) == "cbf29ce484222325",
          "hex of a uint64 hash, no prefix");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::hex << 'A' << std::uint16_t{65535} << true;
          }) == "Affff1",
          "hex leaves char and bool alone");
    // fixed/setprecision: fixed alone means six digits after the point (the iostream precision
    // default); setprecision(n) sets digits-after-the-point in fixed mode and significant digits
    // in the default floatfield; a negative precision is ignored, like iostream.
    check(capture_err([] { tessera::testing::err() << tessera::testing::fixed << 1.5; }) ==
              "1.500000",
          "fixed without setprecision keeps precision 6");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::fixed << tessera::testing::setprecision(3) << 0.12345;
          }) == "0.123",
          "fixed setprecision(3)");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::fixed << tessera::testing::setprecision(2) << 3.14159;
          }) == "3.14",
          "fixed setprecision(2)");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::setprecision(2) << 3.14159;
          }) == "3.1",
          "setprecision(2) in the default floatfield is significant digits");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::setprecision(-1) << 1.5;
          }) == "1.5",
          "a negative setprecision is ignored, like iostream");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::fixed << tessera::testing::setprecision(3) << 1e20;
          }) == "100000000000000000000.000",
          "fixed notation never switches to an exponent");
    // The state belongs to the builder: a TextBuilder keeps it across statements (like the
    // ostringstream it stands in for) and a fresh statement starts from the defaults again. The
    // reference is again a real ostringstream, streamed identically.
    {
        std::ostringstream reference;
        reference << std::hex << 255 << ' ' << 255;
        tessera::testing::TextBuilder builder;
        builder << tessera::testing::hex << 255 << ' ' << 255;
        check(builder.str() == reference.str(), "TextBuilder keeps hex across statements");
    }
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::fixed << tessera::testing::setprecision(2) << 1.5;
              tessera::testing::err() << 1.5;
          }) == "1.501.5",
          "a new statement starts from the default formatting again");
}

void test_width_alignment() {
    // setw pads the NEXT item only (right-aligned by default), with spaces; the text is never
    // truncated when it is already at least the width, and setw(0) pads nothing. left/right set
    // the alignment until changed; it persists across insertions of the same chain.
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::setw(6) << 42 << "|" << 7 << "\n";
          }) == "    42|7\n",
          "setw(6) pads the int, the following item is unpadded");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::setw(6) << "hi" << "\n";
          }) == "    hi\n",
          "setw(6) pads a string");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::setw(6) << 'x' << "\n";
          }) == "     x\n",
          "setw(6) pads a char");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::setw(7) << 1.5 << "\n";
          }) == "    1.5\n",
          "setw(7) pads a double's default rendering");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::setw(2) << 4200 << "\n";
          }) == "4200\n",
          "a width smaller than the text never truncates");
    check(capture_err([] { tessera::testing::err() << tessera::testing::setw(0) << 42 << "\n"; }) ==
              "42\n",
          "setw(0) pads nothing");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::left << tessera::testing::setw(6) << "hi" << "\n";
          }) == "hi    \n",
          "left pads after the string");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::left << tessera::testing::setw(6) << 'x'
                                      << tessera::testing::setw(4) << 22 << "\n";
          }) == "x     22  \n",
          "left persists across insertions of the chain");
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::left << tessera::testing::setw(4) << 1
                                      << tessera::testing::right << tessera::testing::setw(4) << 2
                                      << tessera::testing::setw(4) << 3 << "\n";
          }) == "1      2   3\n",
          "right restores right alignment mid-chain");
    check(capture_err([] { tessera::testing::err() << tessera::testing::setw(4) << true; }) ==
              "   1",
          "setw pads a bool's 1/0 rendering");
    // Composition: setw pads the FORMATTED text of the next item (here the hex digits and the
    // fixed-point rendering), and a manipulator between setw and its item does not consume the
    // width -- measured against libstdc++ (`<< setw(6) << hex << 255` pads "ff" to width 6).
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::hex << tessera::testing::setw(6) << 255
                                      << tessera::testing::dec << "\n";
          }) == "    ff\n",
          "hex + setw pads the hex digits");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::setw(6) << tessera::testing::hex << 255 << "\n";
          }) == "    ff\n",
          "a manipulator between setw and its item does not consume the width");
    check(capture_err([] {
              tessera::testing::err()
                  << tessera::testing::fixed << tessera::testing::setprecision(2)
                  << tessera::testing::setw(8) << 1.5 << "\n";
          }) == "    1.50\n",
          "fixed + setw pads the %f output");
    // The width/alignment state, like the rest of the formatting state, belongs to the builder:
    // a TextBuilder keeps alignment across statements and resets the width after one item, and a
    // fresh Line statement starts from the defaults again. Reference: a real ostringstream.
    {
        std::ostringstream reference;
        reference << std::left << std::setw(6) << "hi" << '|' << std::setw(4) << 7;
        tessera::testing::TextBuilder builder;
        builder << tessera::testing::left << tessera::testing::setw(6) << "hi" << '|'
                << tessera::testing::setw(4) << 7;
        check(builder.str() == reference.str(), "TextBuilder keeps left across statements");
    }
    check(capture_err([] {
              tessera::testing::err() << tessera::testing::left << tessera::testing::setw(4) << 7;
              tessera::testing::err() << tessera::testing::setw(4) << 7;
          }) == "7      7",
          "a new statement starts right-aligned with no pending width");
}

void test_pointers() {
    int object = 0;
    const int* p = &object;
    std::ostringstream reference;
    reference << p;
    const std::string light = capture_err([&] { tessera::testing::err() << p; });
#if defined(_MSC_VER)
    // MSVC's iostream prints an address as zero-padded upper-case digits without "0x"; the light
    // writer keeps its one "0x<hex>" format on every platform.
    (void)reference;
    char expected[32];
    std::snprintf(expected, sizeof expected, "0x%llx",
                  static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(p)));
    check(light == expected, "pointer prints as 0x<hex> (MSVC)");
#else
    check(light == reference.str(), "pointer matches iostream (libstdc++ and libc++ format)");
#endif
    check(capture_err([] { tessera::testing::err() << static_cast<const int*>(nullptr); }) == "0",
          "null pointer prints 0");
    check(capture_err([] { tessera::testing::err() << nullptr; }) == "nullptr", "nullptr");
    char text[] = "mutable";
    check(capture_err([&] { tessera::testing::err() << static_cast<char*>(text); }) == "mutable",
          "char* is text, not an address");
}

void test_enums() {
    check(capture_err([] { tessera::testing::err() << Mode::Fast; }) == "3",
          "scoped enum prints its integer");
    check(capture_err([] { tessera::testing::err() << Named::B; }) == "Named::B",
          "ADL tessera_test_name hook names an enum");
}

void test_line_flushing() {
    std::FILE* file = temp_file();
    tessera::testing::detail::g_err_file = file;
    {
        auto line = tessera::testing::err();
        line << "pending";
        std::fflush(file);
        check(std::ftell(file) == 0, "nothing is written before the statement ends");
    }
    std::fflush(file);
    check(std::ftell(file) == 7, "the text is written when the temporary dies");
    tessera::testing::err() << "";
    std::fflush(file);
    check(std::ftell(file) == 7, "an empty statement writes nothing");
    tessera::testing::err() << "a" << 1 << "\n";
    std::fflush(file);
    check(std::ftell(file) == 7 + 3, "one statement is one write");
    tessera::testing::detail::g_err_file = nullptr;
    std::fclose(file);
}

void test_streambuf_drain() {
    // The read-a-file idiom the ostringstream drop-in exists for: a real std::ifstream's rdbuf()
    // streamed into a TextBuilder must give the same bytes as an std::ostringstream did.
    const std::string content = "first line\nsecond \x00 byte\n"; // NUL included: binary-safe
    const char* path = "err_stream_rdbuf_fixture.txt";
    {
        std::ofstream out(path, std::ios::binary);
        out << content;
    }
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder builder;
    builder << in.rdbuf();
    check(builder.str() == content, "TextBuilder drains an ifstream rdbuf byte for byte");
    std::ifstream again(path, std::ios::binary);
    std::ostringstream reference;
    reference << again.rdbuf();
    check(reference.str() == builder.str(), "drained bytes match the ostringstream reference");
    // The same overload behind the Line temporary, and a null buffer appends nothing.
    check(capture_err([&] {
              std::ifstream third(path, std::ios::binary);
              tessera::testing::err() << third.rdbuf();
          }) == content,
          "err() drains a streambuf too");
    tessera::testing::TextBuilder empty;
    empty << "a" << static_cast<std::streambuf*>(nullptr) << "b";
    check(empty.str() == "ab", "a null streambuf appends nothing");
    std::remove(path);
}

void test_out_stream() {
    std::FILE* file = temp_file();
    tessera::testing::detail::g_out_file = file;
    tessera::testing::out() << "to stdout " << 5 << "\n";
    tessera::testing::detail::g_out_file = nullptr;
    std::fflush(file);
    std::rewind(file);
    char buffer[64] = {};
    const std::size_t got = std::fread(buffer, 1, sizeof buffer - 1, file);
    std::fclose(file);
    check(std::string(buffer, got) == "to stdout 5\n", "out() writes to its own stream");
}

} // namespace

int main() {
    test_matches_iostream();
    test_formatting_manipulators();
    test_width_alignment();
    test_pointers();
    test_enums();
    test_line_flushing();
    test_streambuf_drain();
    test_out_stream();
    return g_failures == 0 ? 0 : 1;
}
