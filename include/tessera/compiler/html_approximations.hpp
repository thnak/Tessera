// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <string_view>

// The `partial` (approximated) HTML tag rows and what each one does differently from a browser
// (ADR-059 section 1, issue #1212). Header-only and std-only: the front end warns with the text
// (`TESSERA_JSX_HTML_APPROX`) and links no schema library, and the schema tests hold these tags
// against the rows marked `partial`.
namespace tessera::compiler {

struct HtmlApproximation {
    std::string_view tag;
    std::string_view deviation;
};

// `<source>` is read only by its `<picture>`, which reports both once.
inline constexpr std::string_view kPictureDeviation =
    "it adds no node of its own, so only its `<img>` can be styled, and a `<source type>` is "
    "judged at build time against the target's decoders";

inline constexpr std::array<HtmlApproximation, 2> kHtmlApproximations{{
    {"picture", kPictureDeviation},
    {"source", kPictureDeviation},
}};

} // namespace tessera::compiler
