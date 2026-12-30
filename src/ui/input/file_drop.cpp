// SPDX-License-Identifier: MIT

#include "tessera/ui/file_drop.hpp"

#include <algorithm>
#include <cstddef>

namespace tessera::ui {
namespace {

char lower_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

bool is_drive(std::string_view path) {
    if (path.size() < 3 || path[1] != ':' || (path[2] != '\\' && path[2] != '/')) {
        return false;
    }
    const char letter = path[0];
    return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
}

bool is_absolute(std::string_view path) {
    return !path.empty() && (path[0] == '/' || path.starts_with("\\\\") || is_drive(path));
}

bool has_control(std::string_view path) {
    return std::any_of(path.begin(), path.end(), [](char c) {
        const auto byte = static_cast<unsigned char>(c);
        return byte < 0x20U || byte == 0x7FU;
    });
}

// The path of one `file:` URI, empty when the URI is not a usable local file.
std::string path_of_uri(std::string_view uri) {
    constexpr std::string_view kScheme = "file:";
    if (!uri.starts_with(kScheme)) {
        return {};
    }
    uri.remove_prefix(kScheme.size());
    if (uri.starts_with("//")) {
        uri.remove_prefix(2);
        const std::size_t slash = uri.find('/');
        const std::string_view host = uri.substr(0, slash);
        if (slash == std::string_view::npos || (!host.empty() && host != "localhost")) {
            return {};
        }
        uri.remove_prefix(slash);
    }
    std::string path;
    path.reserve(uri.size());
    for (std::size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] != '%') {
            path += uri[i];
            continue;
        }
        if (i + 2 >= uri.size()) {
            return {};
        }
        const int high = hex_value(uri[i + 1]);
        const int low = hex_value(uri[i + 2]);
        if (high < 0 || low < 0) {
            return {};
        }
        path += static_cast<char>(high * 16 + low);
        i += 2;
    }
    return path;
}

} // namespace

void add_dropped_path(FileList& list, std::string_view path) {
    if (list.paths.size() >= kMaxDropFiles || path.size() > kMaxDropPathBytes ||
        !is_absolute(path) || has_control(path)) {
        ++list.rejected;
        return;
    }
    list.paths.emplace_back(path);
}

FileList parse_uri_list(std::string_view text) {
    FileList list;
    if (text.size() > kMaxUriListBytes) {
        list.rejected = 1;
        return list;
    }
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        // Some sources terminate the payload with a NUL.
        while (!line.empty() && (line.back() == '\r' || line.back() == '\0')) {
            line.remove_suffix(1);
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        add_dropped_path(list, path_of_uri(line));
    }
    return list;
}

std::vector<std::string> accept_extensions(std::string_view accept) {
    std::vector<std::string> extensions;
    while (!accept.empty()) {
        const std::size_t comma = accept.find(',');
        std::string_view entry = accept.substr(0, comma);
        accept = comma == std::string_view::npos ? std::string_view() : accept.substr(comma + 1);
        while (!entry.empty() && (entry.front() == ' ' || entry.front() == '.')) {
            entry.remove_prefix(1);
        }
        while (!entry.empty() && entry.back() == ' ') {
            entry.remove_suffix(1);
        }
        if (entry.empty() || entry.find_first_of("/*") != std::string_view::npos) {
            continue;
        }
        std::string extension = ".";
        for (const char c : entry) {
            extension.push_back(lower_ascii(c));
        }
        extensions.push_back(std::move(extension));
    }
    return extensions;
}

void filter_by_accept(FileList& list, std::string_view accept) {
    const std::vector<std::string> extensions = accept_extensions(accept);
    if (extensions.empty()) {
        return;
    }
    const std::size_t before = list.paths.size();
    std::erase_if(list.paths, [&](const std::string& path) {
        const std::string_view name = dropped_file_name(path);
        return std::none_of(extensions.begin(), extensions.end(), [&](const std::string& ext) {
            return name.size() > ext.size() &&
                   std::equal(ext.begin(), ext.end(),
                              name.end() - static_cast<std::ptrdiff_t>(ext.size()),
                              [](char want, char have) { return want == lower_ascii(have); });
        });
    });
    list.rejected += static_cast<std::uint32_t>(before - list.paths.size());
}

std::string_view dropped_file_name(std::string_view path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

} // namespace tessera::ui
