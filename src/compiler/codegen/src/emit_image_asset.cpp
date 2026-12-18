// SPDX-License-Identifier: MIT

// The normalized-asset-name rule codegen mirrors from include/tessera/ui/assets/asset_bundle.hpp
// (#1727), split out of emit_image.cpp so both the `Image` src path and the remote placeholder path
// share one validator.

#include "emit_image.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// The normalized-asset-name rule of include/tessera/ui/assets/asset_bundle.hpp (codegen must not
// link the UI, so the lines are mirrored here; the normative statement is `assets.images` in
// docs/specs/project-config-v1.md). '/' is the only separator, one optional leading '/' is stripped
// by the caller, no empty/"."/".." segments, no trailing '/', and only
// A-Z a-z 0-9 '.' '_' '-' '+' '@' '~' '(' ')' '[' ']' '/'. Lookup is case-sensitive. On failure the
// reason names the offending character or segment (#1727): a file renamed by an export tool must
// not need a hex dump to find the one byte the charset refuses.
bool asset_name_ok(std::string_view name, std::string& reason) {
    if (name.empty()) {
        reason = "the path is empty";
        return false;
    }
    std::size_t segment_start = 0;
    for (std::size_t index = 0; index <= name.size(); ++index) {
        if (index == name.size() || name[index] == '/') {
            const std::string_view segment = name.substr(segment_start, index - segment_start);
            if (segment.empty()) {
                reason = "an empty path segment";
                return false;
            }
            if (segment == "." || segment == "..") {
                reason = "the segment `" + std::string(segment) + "` is not allowed";
                return false;
            }
            segment_start = index + 1;
            continue;
        }
        const char c = name[index];
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                             (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ||
                             c == '+' || c == '@' || c == '~' || c == '(' || c == ')' || c == '[' ||
                             c == ']';
        if (!allowed) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte < 0x20 || byte == 0x7F) {
                constexpr char kHex[] = "0123456789abcdef";
                reason = "the control character U+00";
                reason += kHex[(byte >> 4) & 0xF];
                reason += kHex[byte & 0xF];
            } else {
                reason = "the character `" + std::string(1, c) + "`";
            }
            reason += " is not allowed in an asset name ([A-Za-z0-9._/+@~()\\[\\]/] and `/` "
                      "separators only)";
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
