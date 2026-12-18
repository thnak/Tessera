// SPDX-License-Identifier: MIT
//
// SVG reject/limit evidence split out of svg_loader_tests.cpp so each file stays under the
// source-size limit (iostream batch 7, #1583). The checks share the harness declared in
// svg_loader_checks.hpp; this file owns the unsupported/malformed rejection cases.

#include "svg_loader_checks.hpp"

namespace svg_loader_checks {

bool reject_unsupported() {
    const auto text = load_fixture("unsupported_text.svg");
    bool ok = expect(!text.has_value() && text.error() == path::SvgError::unsupported,
                     "text element is rejected as unsupported");

    constexpr std::string_view kConic =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<defs><conicGradient id=\"c\"><stop offset=\"0\" stop-color=\"#ff0000\"/>"
        "</conicGradient></defs><rect width=\"8\" height=\"8\" fill=\"url(#c)\"/></svg>";
    const auto conic = path::load_svg(std::span<const char>(kConic));
    ok = expect(!conic.has_value() && conic.error() == path::SvgError::unsupported,
                "a conic gradient paint server stays unsupported") &&
         ok;

    constexpr std::string_view kExternalReference =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<defs><linearGradient id=\"g\" href=\"other.svg#t\"><stop offset=\"0\" "
        "stop-color=\"#ff0000\"/></linearGradient></defs>"
        "<rect width=\"8\" height=\"8\" fill=\"url(#g)\"/></svg>";
    const auto external = path::load_svg(std::span<const char>(kExternalReference));
    ok = expect(!external.has_value() && external.error() == path::SvgError::unsupported,
                "an external gradient href is rejected as unsupported") &&
         ok;

    constexpr std::string_view kExternalPaintUrl =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<rect width=\"8\" height=\"8\" fill=\"url(other.svg#g)\"/></svg>";
    const auto external_url = path::load_svg(std::span<const char>(kExternalPaintUrl));
    ok = expect(!external_url.has_value() && external_url.error() == path::SvgError::unsupported,
                "an external fill url is rejected as unsupported") &&
         ok;

    constexpr std::string_view kImage =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<image href=\"pixels.png\" width=\"8\" height=\"8\"/></svg>";
    const auto image = path::load_svg(std::span<const char>(kImage));
    ok = expect(!image.has_value() && image.error() == path::SvgError::unsupported,
                "external image reference is rejected as unsupported") &&
         ok;

    constexpr std::string_view kDoctype =
        "<!DOCTYPE svg SYSTEM \"http://example.invalid/svg.dtd\">"
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\"/>";
    const auto doctype = path::load_svg(std::span<const char>(kDoctype));
    ok = expect(!doctype.has_value() && doctype.error() == path::SvgError::unsupported,
                "DOCTYPE/external entity declaration is rejected") &&
         ok;

    // Regression (#1496): a `<style>` body is raw CSS, so the tag walk alone never examined it. A
    // `url(#...)` paint-server reference, an `@import`, or an `href` inside it must reach the same
    // reject rule as the equivalent attribute.
    constexpr std::string_view kStyleUrl =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<style>.a { fill: url(#grad); }</style>"
        "<rect class=\"a\" width=\"8\" height=\"8\"/></svg>";
    const auto style_url = path::load_svg(std::span<const char>(kStyleUrl));
    ok = expect(!style_url.has_value() && style_url.error() == path::SvgError::unsupported,
                "a url(...) inside <style> is rejected as unsupported") &&
         ok;

    constexpr std::string_view kStyleImport =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<style>@import 'other.css';</style>"
        "<rect width=\"8\" height=\"8\"/></svg>";
    const auto style_import = path::load_svg(std::span<const char>(kStyleImport));
    ok = expect(!style_import.has_value() && style_import.error() == path::SvgError::unsupported,
                "an @import inside <style> is rejected as unsupported") &&
         ok;

    // A `<style>` that references nothing is still scanned and still loads: the gate rejects
    // references, it does not reject author CSS wholesale.
    constexpr std::string_view kStyleBenign =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<style>.a { fill: #010203; }</style>"
        "<rect class=\"a\" width=\"4\" height=\"4\"/></svg>";
    const auto style_benign = path::load_svg(std::span<const char>(kStyleBenign));
    ok = expect(style_benign.has_value(), "a <style> without a reference is not rejected") && ok;

    constexpr std::string_view kIgnored =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">"
        "<title>ignored</title><desc>ignored</desc><metadata>ignored</metadata>"
        "<rect width=\"4\" height=\"4\" fill=\"#010203\"/></svg>";
    const auto ignored = path::load_svg(std::span<const char>(kIgnored));
    ok = expect(ignored.has_value() && ignored->shapes.size() == 1,
                "title/desc/metadata are ignored, not rejected") &&
         ok;
    return ok;
}

bool reject_malformed() {
    const auto malformed = load_fixture("malformed.svg");
    bool ok = expect(!malformed.has_value() && malformed.error() == path::SvgError::malformed,
                     "truncated SVG reports malformed");
    const auto empty = path::load_svg(std::span<const char>());
    ok = expect(!empty.has_value() && empty.error() == path::SvgError::invalid_argument,
                "empty input reports invalid_argument") &&
         ok;
    return ok;
}

// A `<rect>` under `groups` nested `<g>` elements, in the 8x8 document the icon fixtures use.
[[nodiscard]] std::string nested_groups(std::size_t groups) {
    std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">";
    for (std::size_t i = 0; i < groups; ++i) {
        doc += "<g>";
    }
    doc += "<rect width=\"4\" height=\"4\" fill=\"#010203\"/>";
    for (std::size_t i = 0; i < groups; ++i) {
        doc += "</g>";
    }
    return doc + "</svg>";
}

// #1511: ThorVG's loader and accessor recurse once per level before the decode walk applies
// max_depth, so a deeply nested document must be rejected by Tessera's pre-scan (a value) instead
// of overflowing the stack inside ThorVG. The nesting is as deep as the 1 MiB input cap allows.
bool pre_scan_depth_budget() {
    constexpr std::size_t kNested = 149000; // 7 bytes per level, so ~1.04 MB: under the 1 MiB cap
    const std::string deep = nested_groups(kNested);
    const auto nested = path::load_svg(std::span<const char>(deep.data(), deep.size()));
    bool ok = expect(deep.size() < path::SvgLimits{}.max_input_bytes,
                     "the deep document is under the 1 MiB input cap") &&
              expect(!nested.has_value() && nested.error() == path::SvgError::limit_exceeded,
                     "deeply nested <g> is limit_exceeded, not a stack overflow");

    // The pre-scan uses the caller's budget: 64 nested groups pass 128 and fail the default.
    const std::string groups = nested_groups(64);
    const auto flat = path::load_svg(std::span<const char>(groups.data(), groups.size()));
    ok = expect(!flat.has_value() && flat.error() == path::SvgError::limit_exceeded,
                "64 nested groups exceed the default depth budget") &&
         ok;
    path::SvgLimits roomy;
    roomy.max_depth = 128;
    const auto accepted =
        path::load_svg(std::span<const char>(groups.data(), groups.size()), roomy);
    ok = expect(accepted.has_value() && accepted->shapes.size() == 1,
                "the same document decodes under a larger depth budget") &&
         ok;

    // The body skip of a `<style>` must close its scope: siblings do not nest, so a column of them
    // must not accumulate depth and trip a budget the real tree never reaches.
    std::string styles = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"8\" height=\"8\">";
    for (std::size_t i = 0; i < 40; ++i) {
        styles += "<style>.a{fill:#010203}</style>";
    }
    styles += "<rect width=\"4\" height=\"4\" fill=\"#010203\"/></svg>";
    path::SvgLimits tight;
    tight.max_depth = 4; // root + rect + headroom; 40 leaked styles would exceed it
    const auto siblings =
        path::load_svg(std::span<const char>(styles.data(), styles.size()), tight);
    ok = expect(siblings.has_value(), "sibling <style> elements do not accumulate nesting depth") &&
         ok;
    return ok;
}

} // namespace svg_loader_checks
