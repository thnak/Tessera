// SPDX-License-Identifier: MIT
//
// The text seam of the `tessera` CLI. The entry points in `cli.hpp` used to take `std::ostream&`,
// which forced every in-process caller (and its tests) to construct an `std::ostringstream` - a
// heavy <iostream>/<sstream> dependency for what is only "append these already-formatted bytes".
// `TextSink` is that smaller contract, modelled on `ArtifactSink` (`artifact_sink.hpp`): one
// virtual append of formatted text, no stream state, nothing to flush or fail the way an
// `std::ostream` with exceptions enabled could. Production code wraps the process streams in a
// `StreamSink`; tests and embedders pass a `StringSink` or a `NullSink` and never touch <iostream>.
//
// Formatting lives in `SinkWriter`, which renders each `operator<<` operand to text and appends it
// to the sink, so call sites read exactly like the `std::ostream` statements they replace and the
// bytes are unchanged: the rules below mirror the iostream defaults (and therefore
// `tessera/testing/err_stream.hpp`'s `TextBuilder`, the test-side twin of this writer - keep the
// two in step if a rule ever changes). Integers print in decimal, bool as 1/0, floating point via
// the "%g" conversion (iostream's default floatfield at precision 6), a null `const char*` as
// "(null)" and an enum as its underlying integer. There are deliberately no manipulators, no
// width/precision state and no `std::endl`: a statement that needs them keeps using <iostream>.

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdio>
#include <streambuf>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace tessera::harness {

// Where already-formatted CLI text goes. Implementations must not throw: the CLI runs on the
// caller's thread and a throw crossing this boundary would terminate like any other uncaught
// exception, so `append` is noexcept to make the contract visible at the call site.
class TextSink {
public:
    TextSink() = default;
    TextSink(const TextSink&) = delete;
    TextSink& operator=(const TextSink&) = delete;
    virtual ~TextSink() = default;

    virtual void append(std::string_view text) noexcept = 0;
};

// Accumulates everything into a `std::string` for later inspection (the in-process test capture).
class StringSink final : public TextSink {
public:
    void append(std::string_view text) noexcept override {
        text_.append(text);
    }

    [[nodiscard]] const std::string& str() const noexcept {
        return text_;
    }
    [[nodiscard]] std::string_view view() const noexcept {
        return text_;
    }
    [[nodiscard]] bool empty() const noexcept {
        return text_.empty();
    }
    void clear() noexcept {
        text_.clear();
    }

private:
    std::string text_;
};

// Discards everything, for callers that run the CLI but never read its text (a probe, say).
class NullSink final : public TextSink {
public:
    void append(std::string_view) noexcept override {}
};

// Adapts an `std::ostream` (the process `std::cout`/`std::cerr` in `cli_main.cpp`) to a
// `TextSink`. The bytes go straight to the stream's buffer with one `sputn` per append and the
// sink never touches stream state (flags, width, exceptions), so the observable output is exactly
// what the `std::ostream` statements used to write. The stream is borrowed and must outlive the
// sink; a null stream appends nothing rather than dereferencing a null buffer.
class StreamSink final : public TextSink {
public:
    explicit StreamSink(std::streambuf* buffer) noexcept
        : buffer_(buffer) {}

    void append(std::string_view text) noexcept override {
        if (buffer_ != nullptr) {
            (void)buffer_->sputn(text.data(), static_cast<std::streamsize>(text.size()));
        }
    }

private:
    std::streambuf* buffer_ = nullptr;
};

namespace detail {

template<typename T>
concept SinkChar =
    std::same_as<T, char> || std::same_as<T, signed char> || std::same_as<T, unsigned char>;

template<typename T>
concept SinkInteger =
    std::integral<T> && !std::same_as<T, bool> && !SinkChar<T> && !std::same_as<T, wchar_t> &&
    !std::same_as<T, char8_t> && !std::same_as<T, char16_t> && !std::same_as<T, char32_t>;

} // namespace detail

// Formats operands onto a `TextSink` with the iostream defaults (see the header comment). Each
// operand is appended as its own chunk; a whole statement is not atomic, unlike
// `tessera::testing::err()`'s one-write line, because the CLI is single-threaded.
class SinkWriter {
public:
    explicit SinkWriter(TextSink& sink) noexcept
        : sink_(&sink) {}

    SinkWriter& operator<<(std::string_view text) noexcept {
        sink_->append(text);
        return *this;
    }
    SinkWriter& operator<<(const std::string& text) noexcept {
        sink_->append(text);
        return *this;
    }
    SinkWriter& operator<<(const char* text) noexcept {
        sink_->append(text != nullptr ? std::string_view(text) : std::string_view("(null)"));
        return *this;
    }
    SinkWriter& operator<<(std::nullptr_t) noexcept {
        sink_->append("nullptr");
        return *this;
    }
    SinkWriter& operator<<(bool value) noexcept {
        sink_->append(value ? std::string_view("1") : std::string_view("0"));
        return *this;
    }
    template<detail::SinkChar C> SinkWriter& operator<<(C value) noexcept {
        const char character = static_cast<char>(value);
        sink_->append(std::string_view(&character, 1));
        return *this;
    }
    template<detail::SinkInteger I> SinkWriter& operator<<(I value) noexcept {
        if constexpr (std::is_signed_v<I>) {
            append_number(std::to_string(static_cast<long long>(value)));
        } else {
            append_number(std::to_string(static_cast<unsigned long long>(value)));
        }
        return *this;
    }
    template<std::floating_point F> SinkWriter& operator<<(F value) noexcept {
        char buffer[64];
        const int written =
            std::is_same_v<F, long double>
                ? std::snprintf(buffer, sizeof buffer, "%Lg", static_cast<long double>(value))
                : std::snprintf(buffer, sizeof buffer, "%g", static_cast<double>(value));
        if (written > 0) {
            sink_->append(std::string_view(buffer, static_cast<std::size_t>(written) < sizeof buffer
                                                       ? static_cast<std::size_t>(written)
                                                       : sizeof buffer - 1));
        }
        return *this;
    }
    template<typename E>
        requires(std::is_enum_v<E>)
    SinkWriter& operator<<(E value) noexcept {
        return *this << static_cast<std::underlying_type_t<E>>(value);
    }
    SinkWriter& operator<<(std::streambuf* buffer) noexcept {
        if (buffer != nullptr) {
            char chunk[4096];
            while (std::streamsize got = buffer->sgetn(chunk, sizeof chunk)) {
                sink_->append(std::string_view(chunk, static_cast<std::size_t>(got)));
            }
        }
        return *this;
    }

private:
    void append_number(const std::string& text) noexcept {
        sink_->append(text);
    }

    TextSink* sink_ = nullptr;
};

} // namespace tessera::harness
