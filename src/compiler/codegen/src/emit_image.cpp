// SPDX-License-Identifier: MIT

// `Image` -> `PaintKind::Image` (docs/specs/jsx-intrinsics-v1/elements-other.md section 1,
// docs/design/resources.md section 2.2). The intrinsic carries a project-relative literal `src`
// and/or a `srcSet` candidate list. Each asset name is that project path with backslashes
// normalized to '/', so codegen names the assets directly and emits no new file. The existing
// asset -> decode -> texture chain in `Batched2DSink::draw_image` paints it, selecting a `srcSet`
// candidate by device scale and falling back through the list on a failed load (#1299).

#include "emit_image.hpp"
#include "value_ops.hpp"

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

// The candidate cap of `paint::ResponseSources` (include/tessera/ui/paint/image_source.hpp, which
// codegen must not include: it links only tessera_ir). Kept in sync by the name and the test that
// rejects one candidate too many.
constexpr std::size_t kMaxImageSources = 8;

// Locale-independent C++ `float` literal text (`1.0f`), so the generated initializer of a float
// field cannot narrow from a double.
std::string float_text(float value) {
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, value);
    std::string out(buffer, result.ptr);
    if (out.find_first_of(".eE") == std::string::npos) {
        out += ".0";
    }
    out += 'f';
    return out;
}

const ir::Expr* prop_of(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::optional<std::string_view> literal_text_of(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return std::string_view(*text);
    }
    return std::nullopt;
}

// A literal `src` is a project-relative path or an `https://` URL (#1300 decision 1: the scheme
// decides). A path has Windows style backslashes normalized to the '/' the bundle name rule
// requires, the optional leading '/' dropped, and the segment/charset rule checked. A URL is kept
// verbatim for the runtime's network source; any other scheme (`http:`, `file:`, `data:`, a
// protocol-relative `//host`) is rejected here.
bool normalize_src(std::string_view src, std::string& out, std::string& error) {
    switch (classify_image_src_literal(src)) {
    case ImageSrcClass::network:
        out = std::string(src);
        return true;
    case ImageSrcClass::rejected:
        return fail(error, "`Image` node `src` `" + std::string(src) +
                               "` names a scheme V1 does not load; use an `https://` URL or a "
                               "project-relative asset path (http, file and data are rejected)");
    case ImageSrcClass::asset:
        break;
    }
    std::string path(src);
    for (char& c : path) {
        if (c == '\\') {
            c = '/';
        }
    }
    if (!path.empty() && path.front() == '/') {
        path.erase(path.begin());
    }
    std::string reason;
    if (!asset_name_ok(path, reason)) {
        return fail(error, "`Image` node `src` `" + std::string(src) +
                               "` is not a normalized project-relative asset path: " + reason);
    }
    out = std::move(path);
    return true;
}

// One `srcSet` candidate after parsing: a normalized asset name and its descriptor (x when
// `x_value` is true, else w). The spec splits on commas; each entry is `url [descriptor]`.
struct SrcSetEntry {
    std::string asset;
    float x = 0.0f;
    std::uint32_t w = 0;
    bool uses_density = false;
};

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' ||
                             text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' ||
                             text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

// Parses a `srcSet` value (`url 1x, url2 2x` or `url 400w, url2 800w`). Every entry must name a
// project asset and carry at most one descriptor; the descriptors must all be `x` or all `w` (the
// HTML rule the selector's density comparison also relies on). A malformed entry is a codegen error
// naming the node, so a typo cannot silently drop a candidate.
bool parse_srcset(const ir::Node& node, std::string_view text, std::vector<SrcSetEntry>& out,
                  std::string& error) {
    bool saw_density = false;
    bool saw_width = false;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t comma = text.find(',', begin);
        const std::size_t end = comma == std::string_view::npos ? text.size() : comma;
        const std::string_view entry = trim(text.substr(begin, end - begin));
        begin = end + 1;
        if (entry.empty()) {
            if (comma == std::string_view::npos) {
                break;
            }
            continue; // tolerate a trailing/doubled comma
        }
        const std::size_t space = entry.find_first_of(" \t");
        const std::string_view url = trim(entry.substr(0, space));
        const std::string_view descriptor =
            space == std::string_view::npos ? std::string_view{} : trim(entry.substr(space + 1));
        SrcSetEntry parsed;
        if (!normalize_src(url, parsed.asset, error)) {
            return false;
        }
        if (!descriptor.empty()) {
            const char unit = descriptor.back();
            const std::string_view number = descriptor.substr(0, descriptor.size() - 1);
            if (unit == 'x') {
                char* stop = nullptr;
                const std::string buffer(number);
                const float value = std::strtof(buffer.c_str(), &stop);
                if (stop == nullptr || *stop != '\0' || !(value > 0.0f)) {
                    return fail(error, "`Image` node `" + node.id + "` has `srcSet` descriptor `" +
                                           std::string(descriptor) + "`; expected `<n>x>`");
                }
                parsed.x = value;
                parsed.uses_density = true;
                saw_density = true;
            } else if (unit == 'w') {
                char* stop = nullptr;
                const std::string buffer(number);
                const long value = std::strtol(buffer.c_str(), &stop, 10);
                if (stop == nullptr || *stop != '\0' || value <= 0) {
                    return fail(error, "`Image` node `" + node.id + "` has `srcSet` descriptor `" +
                                           std::string(descriptor) + "`; expected `<n>w`");
                }
                parsed.w = static_cast<std::uint32_t>(value);
                saw_width = true;
            } else {
                return fail(error, "`Image` node `" + node.id + "` has `srcSet` descriptor `" +
                                       std::string(descriptor) + "`; expected `<n>x` or `<n>w`");
            }
        }
        out.push_back(std::move(parsed));
    }
    if (saw_density && saw_width) {
        return fail(error, "`Image` node `" + node.id +
                               "` mixes `x` and `w` in `srcSet`; use one descriptor kind");
    }
    return true;
}

} // namespace

// The normalized-asset-name rule of include/tessera/ui/assets/asset_bundle.hpp (codegen must not
// link the UI, so the lines are mirrored here; the normative statement is `assets.images` in
// docs/specs/project-config-v1.md). '/' is the only separator, one optional leading '/' is stripped
// by the caller, no empty/"."/".." segments, no trailing '/', and only
// A-Z a-z 0-9 '.' '_' '-' '+' '@' '~' '(' ')' '[' ']' '/'. Lookup is case-sensitive. On failure the
// reason names the offending character or segment (#1727): a file renamed by an export tool must
// not need a hex dump to find the one byte the charset refuses. Declared in emit_image.hpp (not
// the anonymous namespace) because emit_image_remote.cpp's placeholder path shares it.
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

// A structured `sources` list (ADR-092, #1299) lowers to one `ResponseSources`: each group's
// candidates carry the group index, and the group's `sizes` becomes `group_sizes[group]`. The
// runtime selects the first matching group (#1347), so no `src`/`srcSet` is read here.
bool emit_structured_sources(CppWriter& writer, const ir::Node& node, const std::string& paint,
                             std::string& error) {
    std::size_t total = 0;
    for (const ir::ImageSourceGroup& group : node.image_sources) {
        total += group.candidates.size();
    }
    if (total > kMaxImageSources) {
        return fail(error, "`Image` node `" + node.id + "` has " + std::to_string(total) +
                               " structured source candidates; at most " +
                               std::to_string(kMaxImageSources) + " are supported");
    }
    writer.line("{");
    writer.line("    tessera::ui::paint::ResponseSources " + paint + "_sources;");
    std::size_t slot = 0;
    for (std::size_t group = 0; group < node.image_sources.size(); ++group) {
        const ir::ImageSourceGroup& entry = node.image_sources[group];
        for (const ir::ImageSourceFile& file : entry.candidates) {
            std::string normalized;
            if (!normalize_src(file.src, normalized, error)) {
                return false;
            }
            std::string text = paint + "_sources.candidates[" + std::to_string(slot) + "] = ";
            text += "tessera::ui::paint::ImageSourceCandidate{.src = " + escape_string(normalized);
            text += file.x > 0.0f ? ", .x = " + float_text(file.x) : ", .x = 0.0f";
            text += file.w != 0 ? ", .w = " + std::to_string(file.w) : ", .w = 0";
            // The group's `media` is resolved at run time against the host's snapshot; an empty
            // query always matches. `type` never reaches the runtime (a build-time filter, later).
            text += ", .media = " + escape_string(entry.media) + ", .media_matches = true";
            text += ", .group = " + std::to_string(group) + "};";
            writer.line("    " + text);
            ++slot;
        }
        if (!entry.sizes.empty()) {
            writer.line("    " + paint + "_sources.group_sizes[" + std::to_string(group) +
                        "] = " + escape_string(entry.sizes) + ";");
        }
    }
    writer.line("    " + paint + "_sources.count = " + std::to_string(total) + ";");
    writer.line("    " + paint + ".image_mut().sources = " + paint + "_sources;");
    writer.line("}");
    return true;
}

bool emit_image_paint(CppWriter& writer, const ir::Node& node, std::string_view variable,
                      std::string& error, unsigned image_load_ordinal) {
    const bool structured = !node.image_sources.empty();
    // The literal `src` (when present) is the last fallback; a `srcSet` alone is valid. A
    // structured `sources` list supplies the whole payload instead.
    const std::optional<std::string_view> src = literal_text_of(prop_of(node, "src"));
    std::string asset;
    if (src) {
        if (!normalize_src(*src, asset, error)) {
            return false;
        }
    } else if (!structured && !literal_text_of(prop_of(node, "srcSet")) &&
               !image_src_is_dynamic(node)) {
        return fail(error, "`Image` node `" + node.id + "` needs a `src` or a literal `srcSet`");
    }
    // A dynamic `src` (#1300 decision 4) is validated and applied at run time by apply_state
    // (`apply_image_src`); a literal `https://` one binds here. Both need the node binding.
    const bool remote_src =
        image_src_is_dynamic(node) ||
        (src.has_value() && classify_image_src_literal(*src) == ImageSrcClass::network);
    // `fit` maps to the draw's `ImageFit` (issue #1311): `contain` (the CSS default for `img`), and
    // `cover`/`fill`/`none` now that the draw carries a fit mode the sink resolves against the
    // decoded extent (`image_fit.hpp`). The schema validator has already narrowed the value; a
    // spelling reaching here outside that set is a codegen error rather than a silent `contain`.
    // A local mirror of `paint::ImageFit` (codegen links only `tessera_ir` and must not include a
    // paint header); the emitted enumerator names match the runtime enum.
    enum class FitMode : std::uint8_t { Contain, Cover, Fill, None };
    FitMode fit_mode = FitMode::Contain;
    if (const std::optional<std::string_view> fit = literal_text_of(prop_of(node, "fit"));
        fit && !fit->empty()) {
        if (*fit == "cover") {
            fit_mode = FitMode::Cover;
        } else if (*fit == "fill") {
            fit_mode = FitMode::Fill;
        } else if (*fit == "none") {
            fit_mode = FitMode::None;
        } else if (*fit != "contain") {
            return fail(error, "`Image` node `" + node.id + "` has `fit=\"" + std::string(*fit) +
                                   "\"`; expected contain, cover, fill or none");
        }
    }
    const bool decode_original =
        literal_text_of(prop_of(node, "decodeSize")).value_or("display") == "original";

    // A `srcSet` lowers to the responsive candidate list (#1299 decision 4): every candidate is
    // emitted into a `ResponseSources`, and the runtime selects by device scale. `src` (if present)
    // is the last fallback, after the candidates. Without `srcSet` the single `src` is the payload.
    const std::optional<std::string_view> src_set = literal_text_of(prop_of(node, "srcSet"));
    std::vector<SrcSetEntry> candidates;
    if (src_set && !trim(*src_set).empty()) {
        if (!parse_srcset(node, *src_set, candidates, error)) {
            return false;
        }
        if (candidates.empty()) {
            return fail(error, "`Image` node `" + node.id + "` has an empty `srcSet`");
        }
        if (candidates.size() > kMaxImageSources) {
            return fail(error, "`Image` node `" + node.id + "` has " +
                                   std::to_string(candidates.size()) +
                                   " `srcSet` candidates; at most " +
                                   std::to_string(kMaxImageSources) + " are supported");
        }
    }

    // `sizes` (#1299) names the layout width a `w` descriptor is measured against; it has no
    // meaning on an `x` list, where the descriptor is the density directly, so a `sizes` there is a
    // build error rather than a silently ignored prop. It also needs a `srcSet` to apply to.
    const std::optional<std::string_view> sizes_text = literal_text_of(prop_of(node, "sizes"));
    bool uses_width = false;
    bool uses_density = false;
    for (const SrcSetEntry& entry : candidates) {
        uses_width = uses_width || entry.w != 0;
        uses_density = uses_density || entry.uses_density;
    }
    if (sizes_text && !trim(*sizes_text).empty()) {
        if (candidates.empty()) {
            return fail(error, "`Image` node `" + node.id +
                                   "` has `sizes` without a `srcSet`; `sizes` describes a `w` "
                                   "descriptor list");
        }
        if (!uses_width) {
            return fail(error, "`Image` node `" + node.id +
                                   "` has `sizes` with an `x` (density) `srcSet`; `sizes` applies "
                                   "to `w` descriptors only");
        }
    }

    const std::string paint = "paint_" + std::string(variable);
    writer.line("tessera::ui::PaintData " + paint + ";");
    writer.line(paint + ".kind = tessera::ui::PaintKind::Image;");
    if (structured) {
        if (!emit_structured_sources(writer, node, paint, error)) {
            return false;
        }
    } else if (!candidates.empty()) {
        writer.line("{");
        writer.line("    tessera::ui::paint::ResponseSources " + paint + "_sources;");
        for (std::size_t index = 0; index < candidates.size(); ++index) {
            const SrcSetEntry& entry = candidates[index];
            std::string slot = paint + "_sources.candidates[" + std::to_string(index) + "] = ";
            // Designated initialization (ADR-051 section 5), the convention record emission uses:
            // the member names are compiler-checked against `ImageSourceCandidate`, so a field
            // added to it cannot silently shift a positional initializer. Every member is named
            // because GCC's `-Wmissing-field-initializers` (on under `-Werror`) rejects a partial
            // designated initializer. A `srcSet` entry carries no `media` query (the
            // `<source media>` form is the other half of #1299), and an empty query always matches.
            slot += "tessera::ui::paint::ImageSourceCandidate{.src = " + escape_string(entry.asset);
            slot += entry.uses_density ? ", .x = " + float_text(entry.x) : ", .x = 0.0f";
            slot += entry.w != 0 ? ", .w = " + std::to_string(entry.w) : ", .w = 0";
            slot += ", .media = \"\", .media_matches = true, .group = 0};";
            writer.line(slot);
        }
        writer.line("    " + paint + "_sources.count = " + std::to_string(candidates.size()) + ";");
        // `sizes` gives the layout width a `w` descriptor is measured against (#1299); it has no
        // meaning for an `x` list, so it is emitted only with `w` candidates and rejected on an `x`
        // list above. The authored text is copied verbatim: the runtime resolves `vw`/`px` and the
        // media conditions against the same snapshot a `<source media>` uses. A plain `srcSet` is
        // one priority group (`group = 0` above), so its `sizes` is `group_sizes[0]`.
        if (uses_width && sizes_text) {
            writer.line("    " + paint + "_sources.group_sizes[0] = " + escape_string(*sizes_text) +
                        ";");
        }
        writer.line("    " + paint + ".image_mut().sources = " + paint + "_sources;");
        writer.line("}");
        if (const std::optional<std::string_view> fallback_src =
                literal_text_of(prop_of(node, "src"));
            fallback_src && !fallback_src->empty()) {
            std::string normalized;
            if (!normalize_src(*fallback_src, normalized, error)) {
                return false;
            }
            writer.line(paint + ".image_mut().asset = " + escape_string(normalized) + ";");
        }
    } else {
        writer.line(paint + ".image_mut().asset = " + escape_string(asset) + ";");
    }
    if (decode_original) {
        writer.line(paint + ".image_mut().decode_original = true;");
    }
    if (fit_mode != FitMode::Contain) {
        const char* name = fit_mode == FitMode::Cover  ? "Cover"
                           : fit_mode == FitMode::Fill ? "Fill"
                                                       : "None";
        writer.line(paint + ".image_mut().fit = tessera::ui::paint::ImageFit::" + name + ";");
    }
    if (!emit_image_remote_options(writer, node, paint, variable, remote_src, error)) {
        return false;
    }
    if (image_load_ordinal != 0) {
        // The sink reports the load outcome through this borrowed tracker (#1358, ADR-098). The
        // tracker OUTLIVES the node (it is a member of the component, built in place and never
        // moved while mounted), so its address is stable. `emplace()` runs once: re-emplacing would
        // reset the dedup chain and re-fire an outcome the host already saw. The handlers only
        // record the report and schedule a flush; the handler itself runs in
        // dispatch_image_loads() at the top of the next flush, never inside the paint pass.
        const std::string suffix = std::to_string(image_load_ordinal);
        const std::string tracker = "tessera_tracker_" + suffix;
        writer.line("auto& " + tracker + " = this->image_load_tracker_" + suffix + "_;");
        writer.line("if (!" + tracker + ") { " + tracker + ".emplace(); }");
        writer.line(tracker + "->set_handlers(");
        writer.line("    [this](std::size_t index) { this->image_load_pending_" + suffix +
                    "_ = true; this->image_load_index_" + suffix +
                    "_ = index; this->schedule_update(); },");
        writer.line("    [this]() { this->image_error_pending_" + suffix +
                    "_ = true; this->schedule_update(); });");
        writer.line(paint + ".image_mut().extras_mut().load_observer = &*" + tracker + ";");
    }
    writer.line(std::string(variable) + "->set_paint_data(std::move(" + paint + "));");
    return true;
}

void emit_image_alt(CppWriter& writer, const ir::Node& node, std::string_view variable) {
    const ir::Expr* alt = prop_of(node, "alt");
    if (alt == nullptr) {
        return; // the schema's TESSERA_JSX_IMAGE_ALT case; nothing to map
    }
    // An explicit aria-label or aria-labelledby wins the name precedence, so `alt` must not
    // overwrite it (accessibility-v1 section 2).
    if (prop_of(node, "aria-label") != nullptr || prop_of(node, "aria-labelledby") != nullptr) {
        return;
    }
    const std::optional<std::string_view> text = literal_text_of(alt);
    if (!text) {
        return; // a dynamic alt is applied by the dynamic-metadata path when it exists
    }
    if (text->empty()) {
        // `alt=""`: decorative. `role="presentation"` drops the node and its subtree from the
        // accessibility tree (a11y_tree.cpp), the documented meaning of an empty alt.
        writer.line(std::string(variable) + "->set_role(\"presentation\");");
        return;
    }
    writer.line(std::string(variable) + "->set_aria(\"aria-label\", " + escape_string(*text) +
                ");");
}

} // namespace tessera::compiler::codegen::internal
