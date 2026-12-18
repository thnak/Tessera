// SPDX-License-Identifier: MIT

// Table data of the Markdown intrinsic element (docs/specs/components/Markdown.md; issue #1615).
// Included by elements_data.hpp beside the other per-spec data headers.

#pragma once

#include "data_helpers.hpp"

namespace tessera::schema::internal::data {
inline constexpr EventRow kMarkdownEvents[] = {
    {"onLink", "string", "a link press; called with the destination URL (issue #1615)"},
};

inline constexpr PropRow kMarkdownProps[] = {
    {"source",
     "string",
     ValueKind::Expression,
     true,
     "",
     "props.source",
     {},
     {},
     "Markdown text; parsed once when the value changes (docs/specs/components/Markdown.md)"},
    {"label",
     "string",
     ValueKind::Expression,
     false,
     "Document",
     "props.label",
     {},
     {},
     "accessible region name; default \"Document\""},
};

inline constexpr std::string_view kMarkdownSource[] = {"source"};
inline constexpr ConstraintRow kMarkdownConstraints[] = {
    {ConstraintKind::Requires, tags(kMarkdownSource), false, "TESSERA_JSX_PROP_REQUIRED",
     "a Markdown source is required"},
};

} // namespace tessera::schema::internal::data
