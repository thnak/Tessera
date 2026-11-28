// SPDX-License-Identifier: MIT
//
// RFC 3986 section 5 reference resolution for the `net` module (docs/specs/networking-v1.md
// section 3 item 2; issue #197). It exists so a redirect `Location` of `/next`, `../x` or `?page=2`
// is followed on the fake path exactly as every real back end follows it, instead of being refused.

#include "tessera/appfw/net_url.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

namespace {

// RFC 3986 section 5.2.4: removes "." and ".." segments. A ".." that would climb above the root
// is dropped, so a hostile `Location` cannot name a path outside the origin's root.
[[nodiscard]] std::string remove_dot_segments(std::string_view path) {
    std::vector<std::string_view> output;
    std::size_t index = 0;
    bool trailing_slash = false;
    while (index <= path.size()) {
        const std::size_t slash = path.find('/', index);
        const std::string_view segment = path.substr(
            index, slash == std::string_view::npos ? std::string_view::npos : slash - index);
        const bool last = slash == std::string_view::npos;
        if (segment == "..") {
            if (!output.empty()) {
                output.pop_back();
            }
            trailing_slash = last;
        } else if (segment == ".") {
            trailing_slash = last;
        } else if (!segment.empty() || !last) {
            // The leading empty segment (before the first '/') is skipped; every other segment,
            // including an empty one from "//", is kept as written.
            if (!(index == 0 && segment.empty())) {
                output.push_back(segment);
            }
            trailing_slash = last && segment.empty();
        } else {
            trailing_slash = true;
        }
        if (last) {
            break;
        }
        index = slash + 1;
    }
    std::string result;
    for (const std::string_view segment : output) {
        result += '/';
        result += segment;
    }
    if (result.empty() || trailing_slash) {
        if (result.empty() || result.back() != '/') {
            result += '/';
        }
    }
    return result;
}

// RFC 3986 section 5.2.3: the base's directory plus the reference path.
[[nodiscard]] std::string merge_paths(const NetUrl& base, std::string_view reference_path) {
    const std::size_t slash = base.path.rfind('/');
    std::string merged = base.path.substr(0, slash == std::string::npos ? 0 : slash + 1);
    merged += reference_path;
    return merged;
}

} // namespace

std::expected<NetUrl, NetError> resolve_reference(const NetUrl& base, std::string_view reference) {
    if (reference.size() > kMaxUrlLength) {
        return std::unexpected(NetError{NetErrorKind::BadUrl, "a URL longer than the limit", 0});
    }
    // A scheme is letters before a ':' that precedes any '/', '?' or '#'. Anything with a scheme is
    // absolute; parse_url decides whether it is one this module speaks.
    const std::size_t scheme_end = reference.find_first_of(":/?#");
    if (scheme_end != std::string_view::npos && scheme_end > 0 && reference[scheme_end] == ':') {
        if (reference.substr(scheme_end).starts_with("://")) {
            return parse_url(reference);
        }
        return std::unexpected(
            NetError{NetErrorKind::Unsupported, "scheme is not http or https", 0});
    }
    if (reference.starts_with("//")) {
        std::string absolute = base.scheme;
        absolute += ':';
        absolute += reference;
        return parse_url(absolute);
    }

    // Everything below keeps the base's authority; the fragment is dropped (it is never sent).
    if (const std::size_t fragment = reference.find('#'); fragment != std::string_view::npos) {
        reference = reference.substr(0, fragment);
    }
    NetUrl result = base;
    std::string_view path = reference;
    std::string_view query;
    bool has_query = false;
    if (const std::size_t mark = reference.find('?'); mark != std::string_view::npos) {
        path = reference.substr(0, mark);
        query = reference.substr(mark + 1);
        has_query = true;
    }
    if (path.empty()) {
        // "?q" keeps the base path and replaces the query; "" keeps both.
        if (has_query) {
            result.query = std::string(query);
        }
        return result;
    }
    result.path =
        remove_dot_segments(path.front() == '/' ? std::string(path) : merge_paths(base, path));
    result.query = std::string(query);
    return result;
}

} // namespace tessera::appfw
