// SPDX-License-Identifier: MIT
//
// A light replacement for `std::cerr << ...` in tests. Including <iostream> costs about
// 0.68 s of CPU per translation unit (gcc 15, -O0), and a test binary only ever needs "print a line
// to stderr", so this header is built from <string>, <string_view>, <streambuf> and <cstdio>
// alone: it measures
// within noise of <string> by itself (docs/design/testing.md, section 12.2).
//
//   tessera::testing::err() << "FAIL: " << name << " = " << value << "\n";
//
// The temporary appends to a std::string and writes it with one fwrite when it dies at the end of
// the full expression, so the bytes are what the iostream statement wrote and a line is never split
// by another thread's statement. `out()` is the same for stdout. Nothing is buffered across
// statements: a statement without a newline writes its text as it is, exactly as cerr does.
//
// Formatting matches the iostream defaults:
//   * integers, char, signed/unsigned char, std::string, string_view, const char*: identical;
//   * bool prints 1/0 (no boolalpha), like iostream's default;
//   * float/double/long double use the "%g" conversion, which is what iostream's default
//     floatfield and precision 6 mean, so 0.1 prints 0.1 and 1e10 prints 1e+10;
//   * pointers print as "0x" plus lowercase hex ("0" for a null pointer), which is libstdc++'s
//     output; MSVC's iostream pads to 16 upper-case digits, a difference no test may depend on;
//   * an enum prints its integer value, unless an ADL function `tessera_test_name(E)`
//     returning something convertible to std::string_view is visible, which is the hook for a
//     readable name (a scoped enum does not compile with iostream at all);
//   * std::endl and std::flush do not exist here: write "\n" (stderr is unbuffered, stdout is
//     flushed by the C runtime);
//   * a std::streambuf* appends the buffer's bytes until it is exhausted (a null buffer appends
//     nothing), which is the `text << in.rdbuf()` read-a-file idiom an std::ostringstream was used
//     for; the bare `std::ostringstream <var>;` accumulator behind that idiom is a TextBuilder
//     here, whose operator<< set above matches the iostream defaults for the supported types.
// Anything else (a user type with an iostream operator, std::hex, std::setw, an std::istringstream,
// ...) is a compile error on purpose: such a statement keeps using <iostream>.
//
// The production twin of the formatting rules here is `SinkWriter` in
// `tessera/harness/text_sink.hpp` (the CLI's text seam, which production code may use but tests
// must not depend on for stdout/stderr): keep the two operator<< sets in step if a rule changes.
//
// This header deliberately has no library dependency: the 1000+ tests that print a failure link
// nothing but the code they test. The structured-record path (tessera::diagnostics, and the opt-in
// telemetry of `telemetry.hpp`) hangs off `expect.hpp`, which already links tessera_testing.

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <streambuf>
#include <string>
#include <string_view>
#include <type_traits>

namespace tessera::testing {

namespace detail {

// Redirection points for the header's own unit test; null means the process stream.
inline std::FILE* g_err_file = nullptr;
inline std::FILE* g_out_file = nullptr;

template<typename T>
concept TextChar =
    std::same_as<T, char> || std::same_as<T, signed char> || std::same_as<T, unsigned char>;

template<typename T>
concept TextInteger =
    std::integral<T> && !std::same_as<T, bool> && !TextChar<T> && !std::same_as<T, wchar_t> &&
    !std::same_as<T, char8_t> && !std::same_as<T, char16_t> && !std::same_as<T, char32_t>;

template<typename E>
concept NamedEnum = std::is_enum_v<E> && requires(E value) {
    { tessera_test_name(value) } -> std::convertible_to<std::string_view>;
};

} // namespace detail

// Accumulates text; the formatting rules above live here so expect.hpp's print_value can reuse them
// on a string it owns.
class TextBuilder {
public:
    TextBuilder& operator<<(std::string_view text) {
        text_.append(text);
        return *this;
    }
    TextBuilder& operator<<(const std::string& text) {
        text_.append(text);
        return *this;
    }
    TextBuilder& operator<<(const char* text) {
        text_.append(text != nullptr ? text : "(null)");
        return *this;
    }
    TextBuilder& operator<<(std::nullptr_t) {
        text_.append("nullptr");
        return *this;
    }
    TextBuilder& operator<<(bool value) {
        text_.push_back(value ? '1' : '0');
        return *this;
    }
    template<detail::TextChar C> TextBuilder& operator<<(C value) {
        text_.push_back(static_cast<char>(value));
        return *this;
    }
    template<detail::TextInteger I> TextBuilder& operator<<(I value) {
        if constexpr (std::is_signed_v<I>) {
            text_.append(std::to_string(static_cast<long long>(value)));
        } else {
            text_.append(std::to_string(static_cast<unsigned long long>(value)));
        }
        return *this;
    }
    template<std::floating_point F> TextBuilder& operator<<(F value) {
        char buffer[64];
        const int written =
            std::is_same_v<F, long double>
                ? std::snprintf(buffer, sizeof buffer, "%Lg", static_cast<long double>(value))
                : std::snprintf(buffer, sizeof buffer, "%g", static_cast<double>(value));
        if (written > 0) {
            text_.append(buffer, static_cast<std::size_t>(written) < sizeof buffer
                                     ? static_cast<std::size_t>(written)
                                     : sizeof buffer - 1);
        }
        return *this;
    }
    // A streambuf-derived pointer (std::filebuf* from `in.rdbuf()`) is excluded here so it drains
    // into the accumulator through the std::streambuf* overload below instead of printing its
    // address: an exact T* match would otherwise beat the base-class conversion. iostream gets
    // this for free because its streambuf overload is non-template.
    template<typename T>
        requires(!detail::TextChar<std::remove_cv_t<T>> &&
                 !std::is_base_of_v<std::streambuf, std::remove_cv_t<T>>)
    TextBuilder& operator<<(const T* pointer) {
        return append_pointer(static_cast<const void*>(pointer));
    }
    template<typename T>
        requires(!detail::TextChar<std::remove_cv_t<T>> &&
                 !std::is_base_of_v<std::streambuf, std::remove_cv_t<T>>)
    TextBuilder& operator<<(T* pointer) {
        return append_pointer(static_cast<const volatile void*>(pointer));
    }
    template<detail::NamedEnum E> TextBuilder& operator<<(E value) {
        text_.append(std::string_view(tessera_test_name(value)));
        return *this;
    }
    template<typename E>
        requires(std::is_enum_v<E> && !detail::NamedEnum<E>)
    TextBuilder& operator<<(E value) {
        return *this << static_cast<std::underlying_type_t<E>>(value);
    }

    // The std::ostringstream read-a-file idiom: drain a streambuf into the accumulator.
    // Reading stops at the buffer's end (sbumpc() == EOF); a short final chunk is appended as-is.
    TextBuilder& operator<<(std::streambuf* buffer) {
        if (buffer != nullptr) {
            char chunk[4096];
            while (std::streamsize got = buffer->sgetn(chunk, sizeof chunk)) {
                text_.append(chunk, static_cast<std::size_t>(got));
            }
        }
        return *this;
    }

    [[nodiscard]] const std::string& str() const noexcept {
        return text_;
    }

protected:
    std::string text_;

private:
    TextBuilder& append_pointer(const volatile void* pointer) {
        if (pointer == nullptr) {
            text_.push_back('0');
            return *this;
        }
        char buffer[32];
        const int written = std::snprintf(
            buffer, sizeof buffer, "0x%llx",
            static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(pointer)));
        if (written > 0) {
            text_.append(buffer, static_cast<std::size_t>(written));
        }
        return *this;
    }
};

// One output statement. Writes its text to the stream when it dies.
class Line final : public TextBuilder {
public:
    explicit Line(bool to_stderr) noexcept
        : to_stderr_(to_stderr) {}
    Line(const Line&) = delete;
    Line& operator=(const Line&) = delete;

    ~Line() {
        if (text_.empty()) {
            return;
        }
        std::FILE* file = to_stderr_
                              ? (detail::g_err_file != nullptr ? detail::g_err_file : stderr)
                              : (detail::g_out_file != nullptr ? detail::g_out_file : stdout);
        std::fwrite(text_.data(), 1, text_.size(), file);
    }

private:
    bool to_stderr_ = true;
};

[[nodiscard]] inline Line err() noexcept {
    return Line(true);
}

[[nodiscard]] inline Line out() noexcept {
    return Line(false);
}

} // namespace tessera::testing
