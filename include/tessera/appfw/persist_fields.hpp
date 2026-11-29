// SPDX-License-Identifier: MIT
//
// The field format a generated zustand store persists itself in (issue #1227,
// docs/design/storage-module.md): one `name<TAB>value` line per scalar member, with
// \\ \t \n \r escapes in the value. It is a tolerant format on purpose:
//
//   * a field the reader does not know is ignored, so a newer build's extra member does not stop an
//     older build from loading what it understands;
//   * a field the data does not have keeps the value the caller started from (the store's initial
//     state), so adding a member needs no migration;
//   * a field whose text does not parse keeps that default too.
//
// A rename or a change of meaning is what the `migrate` hook of `Persist` is for.
//
// Header-only and free of any other appfw header, so a generated store header can include it
// without linking the storage module. Doubles use the shortest round-trip form (`std::to_chars`).

#pragma once

#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::appfw {

class PersistWriter {
public:
    // Overloads, not a template, so a string literal is a string and never a `bool`: pass
    // `std::string_view` or `std::string` values (a generated store does).
    void field(std::string_view name, std::string_view value) {
        begin(name);
        for (const char c : value) {
            switch (c) {
            case '\\':
                out_ += "\\\\";
                break;
            case '\t':
                out_ += "\\t";
                break;
            case '\n':
                out_ += "\\n";
                break;
            case '\r':
                out_ += "\\r";
                break;
            default:
                out_ += c;
            }
        }
        out_ += '\n';
    }
    void field(std::string_view name, bool value) {
        begin(name);
        out_ += value ? "1\n" : "0\n";
    }
    void field(std::string_view name, int value) {
        begin(name);
        out_ += std::to_string(value);
        out_ += '\n';
    }
    void field(std::string_view name, double value) {
        begin(name);
        char buffer[64];
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
        out_.append(buffer, result.ec == std::errc{} ? result.ptr : buffer);
        out_ += '\n';
    }

    [[nodiscard]] const std::string& text() const noexcept {
        return out_;
    }
    [[nodiscard]] std::string take() noexcept {
        return std::move(out_);
    }

private:
    void begin(std::string_view name) {
        out_ += name;
        out_ += '\t';
    }

    std::string out_;
};

class PersistReader {
public:
    // Views `body`, which must outlive the reader. Lines without a tab are ignored.
    explicit PersistReader(std::string_view body) {
        std::size_t start = 0;
        while (start < body.size()) {
            std::size_t end = body.find('\n', start);
            if (end == std::string_view::npos) {
                end = body.size();
            }
            const std::string_view line = body.substr(start, end - start);
            const std::size_t tab = line.find('\t');
            if (tab != std::string_view::npos) {
                fields_.push_back({line.substr(0, tab), line.substr(tab + 1)});
            }
            start = end + 1;
        }
    }

    // Each returns false and leaves `out` untouched when the field is absent or malformed. When a
    // name repeats the last occurrence wins.
    bool read(std::string_view name, std::string& out) const {
        const std::string_view* raw = find(name);
        if (raw == nullptr) {
            return false;
        }
        std::string value;
        for (std::size_t i = 0; i < raw->size(); ++i) {
            const char c = (*raw)[i];
            if (c == '\\' && i + 1 < raw->size()) {
                const char next = (*raw)[++i];
                value += next == 't' ? '\t' : next == 'n' ? '\n' : next == 'r' ? '\r' : next;
            } else {
                value += c;
            }
        }
        out = std::move(value);
        return true;
    }
    bool read(std::string_view name, bool& out) const {
        const std::string_view* raw = find(name);
        if (raw == nullptr || (*raw != "0" && *raw != "1")) {
            return false;
        }
        out = *raw == "1";
        return true;
    }
    bool read(std::string_view name, int& out) const {
        const std::string_view* raw = find(name);
        int value = 0;
        if (raw == nullptr || !parse(*raw, value)) {
            return false;
        }
        out = value;
        return true;
    }
    bool read(std::string_view name, double& out) const {
        const std::string_view* raw = find(name);
        double value = 0;
        if (raw == nullptr || !parse(*raw, value)) {
            return false;
        }
        out = value;
        return true;
    }

private:
    struct Field {
        std::string_view name;
        std::string_view raw;
    };

    template<typename T> static bool parse(std::string_view raw, T& out) {
        const auto result = std::from_chars(raw.data(), raw.data() + raw.size(), out);
        return result.ec == std::errc{} && result.ptr == raw.data() + raw.size();
    }

    [[nodiscard]] const std::string_view* find(std::string_view name) const noexcept {
        for (std::size_t i = fields_.size(); i > 0; --i) {
            if (fields_[i - 1].name == name) {
                return &fields_[i - 1].raw;
            }
        }
        return nullptr;
    }

    std::vector<Field> fields_;
};

} // namespace tessera::appfw
