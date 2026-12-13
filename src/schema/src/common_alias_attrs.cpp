// SPDX-License-Identifier: MIT

// The attribute rewrites shared by every lowercase alias (docs/specs/jsx-intrinsics-v1/
// html-aliases.md section 3.1), including the browser popover attribute family rejected at issue
// #1210. Split from common.cpp at #1210 so that file stays under the 500-line hard limit.

#include "tables.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace tessera::schema::internal {
namespace {

template<typename Row, std::size_t N> constexpr std::span<const Row> rows(const Row (&list)[N]) {
    return std::span<const Row>(list, N);
}

constexpr AliasAttr kCommonAliasAttrs[] = {
    {"class", AliasAttrKind::Reject, "", "write `className`", {}, ""},
    {"tabIndex", AliasAttrKind::Keep, "", "", {}, ""},
    {"accessKey", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"title",
     AliasAttrKind::Reject,
     "",
     "not a tooltip; use the overlay service or `aria-label`",
     {},
     ""},
    {"lang", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"dir", AliasAttrKind::Reject, "", "no V1 meaning; use the `direction` style", {}, ""},
    {"draggable", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"contentEditable", AliasAttrKind::Reject, "", "no V1 meaning; use `TextInput`", {}, ""},
    {"data-*", AliasAttrKind::Reject, "", "no V1 meaning", {}, ""},
    {"hidden",
     AliasAttrKind::Reject,
     "",
     "use `{cond && <X />}` or `style={{ display: \"none\" }}`",
     {},
     ""},
    // #1210: the browser popover attribute family. Enforced for every element (alias or
    // intrinsic) by the lowering with this suggestion; the rows here keep the typings and the
    // schema dump honest.
    {"popover",
     AliasAttrKind::Reject,
     "",
     "use the library `Popover` (or `Menu`) component over `<Overlay>`",
     {},
     ""},
    {"popovertarget",
     AliasAttrKind::Reject,
     "",
     "use the library `Popover` (or `Menu`) component over `<Overlay>`",
     {},
     ""},
    {"popovertargetaction",
     AliasAttrKind::Reject,
     "",
     "use the library `Popover` (or `Menu`) component over `<Overlay>`",
     {},
     ""},
    {"showPopover",
     AliasAttrKind::Reject,
     "",
     "use the library `Popover` (or `Menu`) component over `<Overlay>`",
     {},
     ""},
    {"hidePopover",
     AliasAttrKind::Reject,
     "",
     "use the library `Popover` (or `Menu`) component over `<Overlay>`",
     {},
     ""},
    {"togglePopover",
     AliasAttrKind::Reject,
     "",
     "use the library `Popover` (or `Menu`) component over `<Overlay>`",
     {},
     ""},
};

} // namespace

std::span<const AliasAttr> common_alias_attr_table() {
    return rows(kCommonAliasAttrs);
}

} // namespace tessera::schema::internal
