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
//     here, whose operator<< set above matches the iostream defaults for the supported types;
//   * the stateful manipulators a test actually reaches for also exist, in the same spelling:
//     `tessera::testing::hex`/`dec` (integers from that point in the chain onward, in the type's
//     own width, lowercase, no prefix; char and bool unchanged), `fixed`/`setprecision(n)`
//     (floatfield and precision, defaults 6), and `setw(n)`/`left`/`right` (width and alignment).
//     They are state on the builder, like iostream's, and reset with every statement. printf
//     renders fixed notation identically on MSVC and libstdc++ for the values tests print;
//     exact-half rounding may differ from iostream's last digit, and no test asserts on printed
//     doubles. `setw` pads the next item only (the width resets after that item, while a
//     manipulator or a streambuf drain in between does not consume it) with spaces -- the fill
//     character is fixed, so `setfill` stays absent, as do scientific/internal/uppercase/...:
//     such a statement keeps using <iostream>.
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
#include <limits>
#include <streambuf>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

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

// The integer rendered in hex mode at the type's own width, as iostream does: -1 as an int is
// "ffffffff", as an int64 "ffffffffffffffff", as an int8 a single raw byte (a char). Masking to
// the type width makes a 32-bit negative print 8 digits instead of the 16 a widened conversion
// would give. Unsigned types mask to themselves.
template<typename I> [[nodiscard]] constexpr std::make_unsigned_t<I> hex_bits(I value) noexcept {
    using U = std::make_unsigned_t<I>;
    constexpr U mask = static_cast<U>(std::numeric_limits<U>::max());
    return static_cast<U>(static_cast<U>(value) & mask);
}

} // namespace detail

// Stateful formatting tags, the spelling of the iostream manipulators they stand in for. Each is
// consumed by one operator<< on a TextBuilder and changes the formatting from that point in the
// chain onward, exactly like iostream's; the state lives on the builder (a Line dies with the
// statement, a TextBuilder keeps it to the end of its scope, as an ostringstream would).
struct HexTag {};
struct DecTag {};
struct FixedTag {};
struct SetPrecisionTag {
    int value;

    // iostream ignores a negative precision (the stream keeps its current one); mirror that here
    // rather than letting a negative reach printf, where a negative precision is UB-adjacent.
    [[nodiscard]] constexpr int checked() const noexcept {
        return value < 0 ? 6 : value;
    }
};
struct SetWidthTag {
    int value;

    // A non-positive width pads nothing, exactly as iostream treats a negative setw; the converter
    // only rewrites non-negative literals, so this is the hand-written-chain spelling's guard.
    [[nodiscard]] constexpr std::size_t checked() const noexcept {
        return value > 0 ? static_cast<std::size_t>(value) : 0U;
    }
};
struct LeftTag {};
struct RightTag {};

inline constexpr HexTag hex{};
inline constexpr DecTag dec{};
inline constexpr FixedTag fixed{};
inline constexpr LeftTag left{};
inline constexpr RightTag right{};

[[nodiscard]] constexpr SetPrecisionTag setprecision(int value) noexcept {
    return SetPrecisionTag{value};
}

[[nodiscard]] constexpr SetWidthTag setw(int value) noexcept {
    return SetWidthTag{value};
}

// Accumulates text; the formatting rules above live here so expect.hpp's print_value can reuse them
// on a string it owns.
class TextBuilder {
public:
    TextBuilder& operator<<(std::string_view text) {
        append_padded(text);
        return *this;
    }
    TextBuilder& operator<<(const std::string& text) {
        append_padded(text);
        return *this;
    }
    TextBuilder& operator<<(const char* text) {
        append_padded(text != nullptr ? std::string_view(text) : std::string_view("(null)"));
        return *this;
    }
    TextBuilder& operator<<(std::nullptr_t) {
        append_padded(std::string_view("nullptr"));
        return *this;
    }
    TextBuilder& operator<<(bool value) {
        append_padded(value ? std::string_view("1") : std::string_view("0"));
        return *this;
    }
    template<detail::TextChar C> TextBuilder& operator<<(C value) {
        append_padded(std::string_view(reinterpret_cast<const char*>(&value), 1));
        return *this;
    }
    template<detail::TextInteger I> TextBuilder& operator<<(I value) {
        if (hex_) {
            char buffer[32];
            // "llx" at the type's own width (hex_bits) is iostream's rendering: no prefix, and a
            // negative value shows its two's-complement bits rather than a minus sign.
            const int written =
                std::snprintf(buffer, sizeof buffer, "%llx",
                              static_cast<unsigned long long>(detail::hex_bits(value)));
            if (written > 0) {
                append_padded(std::string_view(buffer, static_cast<std::size_t>(written)));
            }
            return *this;
        }
        if constexpr (std::is_signed_v<I>) {
            append_padded(std::to_string(static_cast<long long>(value)));
        } else {
            append_padded(std::to_string(static_cast<unsigned long long>(value)));
        }
        return *this;
    }
    template<std::floating_point F> TextBuilder& operator<<(F value) {
        // fixed means digits-after-the-point at the set precision (default 6), defaultfloat means
        // significant digits; both are printf's %f/%g at the same precision, so the defaults
        // (untouched state) keep spelling exactly what the header always did. The buffer is sized
        // lazily: fixed notation of a huge magnitude at high precision is genuinely long.
        char stack_buffer[64];
        const bool wide = fixed_ && precision_ > 20;
        char* heap_buffer = nullptr;
        char* buffer = stack_buffer;
        std::size_t capacity = sizeof stack_buffer;
        if (wide) {
            capacity = static_cast<std::size_t>(precision_) + 64;
            heap_buffer = new char[capacity];
            buffer = heap_buffer;
        }
        // Two separate calls, not a ternary picking the format string: clang's -Wformat rejects a
        // format variable whose type depends on a runtime branch when the argument is long double,
        // because it cannot prove the selected literal matches the argument at every call site.
        int written = 0;
        if constexpr (std::is_same_v<F, long double>) {
            written = fixed_ ? std::snprintf(buffer, capacity, "%.*Lf", precision_,
                                             static_cast<long double>(value))
                             : std::snprintf(buffer, capacity, "%.*Lg", precision_,
                                             static_cast<long double>(value));
        } else {
            written = fixed_ ? std::snprintf(buffer, capacity, "%.*f", precision_,
                                             static_cast<double>(value))
                             : std::snprintf(buffer, capacity, "%.*g", precision_,
                                             static_cast<double>(value));
        }
        if (written > 0) {
            // append_padded copies before heap_buffer dies; a truncated (written >= capacity)
            // render keeps the width rule over the bytes actually produced.
            append_padded(std::string_view(buffer, static_cast<std::size_t>(written) < capacity
                                                       ? static_cast<std::size_t>(written)
                                                       : capacity - 1));
        }
        delete[] heap_buffer;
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
        append_padded(std::string_view(tessera_test_name(value)));
        return *this;
    }
    template<typename E>
        requires(std::is_enum_v<E> && !detail::NamedEnum<E>)
    TextBuilder& operator<<(E value) {
        return *this << static_cast<std::underlying_type_t<E>>(value);
    }

    // The std::ostringstream read-a-file idiom: drain a streambuf into the accumulator.
    // Reading stops at the buffer's end (sbumpc() == EOF); a short final chunk is appended as-is.
    // Like iostream (measured against libstdc++), a pending setw neither pads the drained bytes
    // nor is consumed by this insertion: it stays pending for the next item.
    TextBuilder& operator<<(std::streambuf* buffer) {
        if (buffer != nullptr) {
            char chunk[4096];
            while (std::streamsize got = buffer->sgetn(chunk, sizeof chunk)) {
                text_.append(chunk, static_cast<std::size_t>(got));
            }
        }
        return *this;
    }

    // The stateful manipulators, in the iostream spelling: each one changes the formatting from
    // this point in the chain onward and returns the builder to keep chaining.
    TextBuilder& operator<<(HexTag) {
        hex_ = true;
        return *this;
    }
    TextBuilder& operator<<(DecTag) {
        hex_ = false;
        return *this;
    }
    TextBuilder& operator<<(FixedTag) {
        fixed_ = true;
        return *this;
    }
    TextBuilder& operator<<(SetPrecisionTag tag) {
        precision_ = tag.checked();
        return *this;
    }
    TextBuilder& operator<<(SetWidthTag tag) {
        width_ = tag.checked();
        return *this;
    }
    TextBuilder& operator<<(LeftTag) {
        left_ = true;
        return *this;
    }
    TextBuilder& operator<<(RightTag) {
        left_ = false;
        return *this;
    }

    [[nodiscard]] const std::string& str() const noexcept {
        return text_;
    }

protected:
    std::string text_;
    // iostream's formatting state, scoped to the builder: hex base off, defaultfloat, precision 6,
    // right alignment, no pending width. The fill character is always a space (no setfill).
    bool hex_ = false;
    bool fixed_ = false;
    int precision_ = 6;
    std::size_t width_ = 0;
    bool left_ = false;

private:
    // Appends one item under the pending setw, exactly as iostream's formatted insertions do:
    // pad with spaces to the width when the rendered text is shorter (right-aligned by default,
    // trailing after left), never truncate, and consume the width so the following item is
    // unpadded. Every item overload funnels here on its fully rendered text, so hex/fixed/
    // precision compose: setw pads the formatted digits, not the raw value. Manipulator
    // insertions never reach here, so a pending width survives hex/fixed/left/... between setw
    // and its item, as it does under iostream.
    void append_padded(std::string_view rendered) {
        const std::size_t width = width_;
        width_ = 0;
        if (width <= rendered.size()) {
            text_.append(rendered);
            return;
        }
        const std::size_t pad = width - rendered.size();
        if (!left_) {
            text_.append(pad, ' ');
        }
        text_.append(rendered);
        if (left_) {
            text_.append(pad, ' ');
        }
    }

    TextBuilder& append_pointer(const volatile void* pointer) {
        if (pointer == nullptr) {
            append_padded(std::string_view("0"));
            return *this;
        }
        char buffer[32];
        const int written = std::snprintf(
            buffer, sizeof buffer, "0x%llx",
            static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(pointer)));
        if (written > 0) {
            append_padded(std::string_view(buffer, static_cast<std::size_t>(written)));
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
