// SPDX-License-Identifier: MIT

// `Image` -> `PaintKind::Image` (V1-M2 slice 1; docs/specs/jsx-intrinsics-v1/elements-other.md
// section 1, docs/design/resources.md section 2.2). Codegen names the literal `src` as the
// embedded-asset path the sink looks up, maps `decodeSize="original"` to `decode_original`, and
// maps `alt` to the accessible name (`alt=""` -> role=presentation). This test pins: the emitted
// payload lines, the `alt` mapping and its precedence against an explicit `aria-label`, the
// `decode_original` flag, the `fit` -> `ImageFit` mapping (contain default, cover/fill/none
// emitted), and the loud rejection of a missing/non-literal `src`, a URL `src` and a malformed
// path.

#include "codegen_image_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

using tessera::test::codegen_image::make_image_module;
using tessera::test::codegen_image::make_sources_module;
using tessera::test::codegen_image::make_srcset_module;
using tessera::test::codegen_image::text;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::string concatenated(const std::vector<codegen::GeneratedFile>& files) {
    std::string out;
    for (const codegen::GeneratedFile& file : files) {
        out += file.path + "\n" + file.text;
    }
    return out;
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

// The root's child with the given id (the fixture's Image nodes are direct children of the root).
ir::Node& child(ir::IrModule& module, std::size_t index) {
    return module.components[0].root.children.at(index);
}

void test_payload() {
    const ir::IrModule module = make_image_module();
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "the image module generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string source = concatenated(*result);
    check(contains(source, "paint_node_2.kind = tessera::ui::PaintKind::Image;"),
          "the payload kind is Image");
    check(contains(source, "paint_node_2.image_mut().asset = \"assets/hero.png\";"),
          "the asset is the literal src");
    check(contains(source, "node_2->set_paint_data(std::move(paint_node_2));"),
          "the payload is attached");
    check(!contains(source, "paint_node_2.image_mut().decode_original"),
          "display (the default) does not set decode_original");
}

void test_alt_mapping() {
    const ir::IrModule module = make_image_module();
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "the module generates");
    if (!result) {
        return;
    }
    const std::string source = concatenated(*result);
    check(contains(source, "node_2->set_aria(tessera::ui::AriaKey::Label, \"Hero\");"),
          "a non-empty alt becomes the accessible name");
    check(contains(source, "node_3->set_role(tessera::ui::AriaRole::Presentation);"),
          "alt=\"\" marks the image decorative");
    check(!contains(source, "node_3->set_aria(tessera::ui::AriaKey::Label, \"\")"),
          "a decorative image gets no empty aria-label");
    check(contains(source, "node_5->set_aria(tessera::ui::AriaKey::Label, \"Settings\");"),
          "the explicit aria-label is emitted");
    check(!contains(source, "node_5->set_aria(tessera::ui::AriaKey::Label, \"Icon\")"),
          "alt does not overwrite an explicit aria-label");
}

void test_decode_original() {
    const ir::IrModule module = make_image_module();
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "the module generates");
    if (!result) {
        return;
    }
    const std::string source = concatenated(*result);
    check(contains(source, "paint_node_4.image_mut().decode_original = true;"),
          "decodeSize=original sets decode_original");
}

void test_rejects_missing_src() {
    ir::IrModule module = make_image_module();
    child(module, 0).props.erase("src");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(!result.has_value(), "a missing src is rejected");
    check(contains(first_error(result), "needs a `src`"), "the error names the src rule");
}

// #1300: an https src is a network source (bound to the node), every other scheme is rejected.
void test_url_src_schemes() {
    ir::IrModule module = make_image_module();
    child(module, 0).props["src"] = ir::make_literal(std::string("https://example.com/a.png"));
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "an https src generates: " + first_error(result));
    if (result) {
        const std::string source = concatenated(*result);
        check(contains(source, "image_mut().asset = \"https://example.com/a.png\";"),
              "the URL is the payload's source");
        check(contains(source, "tessera::ui::paint::bind_remote_image(paint_node_2, &*node_2);"),
              "the node binding is created before the payload moves");
        check(contains(source, "#include \"tessera/ui/paint/remote_image_binding.hpp\""),
              "the generated source includes the binding header");
    }
    for (const char* bad : {"http://example.com/a.png", "file:///a.png", "data:image/png;base64,x",
                            "//example.com/a.png"}) {
        ir::IrModule rejected = make_image_module();
        child(rejected, 0).props["src"] = ir::make_literal(std::string(bad));
        const codegen::CodegenResult failed = codegen::generate(rejected, {}, std::nullopt);
        check(!failed.has_value() && contains(first_error(failed), "https://"),
              std::string("a rejected scheme fails the build: ") + bad);
    }
}

void test_placeholder_and_loading() {
    ir::IrModule module = make_image_module();
    child(module, 0).props["placeholder"] = ir::make_literal(std::string("#ff000080"));
    child(module, 0).props["loading"] = ir::make_literal(std::string("lazy"));
    child(module, 1).props["placeholder"] = ir::make_literal(std::string("assets/blur.png"));
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "placeholder/loading generate: " + first_error(result));
    if (result) {
        const std::string source = concatenated(*result);
        check(
            contains(source,
                     "extras_mut().placeholder_color = tessera::rendering::rhi::Color{1.0f, 0.0f, "
                     "0.0f, 0.5019608f};"),
            "a hex placeholder becomes a colour");
        check(contains(source, "image_mut().extras_mut().lazy = true;"), "loading=lazy");
        check(contains(source, "extras_mut().placeholder_asset = \"assets/blur.png\";"),
              "an asset placeholder is named");
    }
    ir::IrModule url = make_image_module();
    child(url, 0).props["placeholder"] = ir::make_literal(std::string("https://x.example/p.png"));
    check(!codegen::generate(url, {}, std::nullopt).has_value(), "a URL placeholder is rejected");
    ir::IrModule loading = make_image_module();
    child(loading, 0).props["loading"] = ir::make_literal(std::string("soon"));
    check(!codegen::generate(loading, {}, std::nullopt).has_value(), "an unknown loading fails");

    // #1727: a placeholder asset follows the same normalized-name rule as `src` — export
    // punctuation is valid, and a refused byte is named instead of emitting a bundle key the
    // lookup would refuse as invalid_name.
    ir::IrModule paren = make_image_module();
    child(paren, 0).props["placeholder"] = ir::make_literal(std::string("assets/blur(1).png"));
    const codegen::CodegenResult placed = codegen::generate(paren, {}, std::nullopt);
    check(placed.has_value(), "a parenthesized placeholder generates: " + first_error(placed));
    if (placed) {
        check(contains(concatenated(*placed),
                       "extras_mut().placeholder_asset = \"assets/blur(1).png\";"),
              "the placeholder asset is named verbatim");
    }
    ir::IrModule spaced = make_image_module();
    child(spaced, 0).props["placeholder"] = ir::make_literal(std::string("assets/my blur.png"));
    const codegen::CodegenResult refused = codegen::generate(spaced, {}, std::nullopt);
    check(!refused.has_value(), "a placeholder with a space is rejected");
    check(contains(first_error(refused), "the character ` `"),
          "the placeholder refusal names the character: " + first_error(refused));
}

void test_rejects_bad_path() {
    ir::IrModule module = make_image_module();
    child(module, 0).props["src"] = ir::make_literal(std::string("../escape.png"));
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(!result.has_value(), "a '..' escape is rejected");
    // #1727: the refusal names the offending segment, not a generic "disallowed character".
    check(contains(first_error(result), "the segment `..` is not allowed"),
          "a '..' escape names the segment: " + first_error(result));
    check(contains(first_error(result), "TESSERA_CODEGEN_UNSUPPORTED"),
          "the diagnostic code is unchanged");
}

// Issue #1311: `fit` maps to the draw's `ImageFit`. `contain` is the default and emits no line; the
// other three emit `.image_mut().fit`.
void test_fit_maps_to_image_fit() {
    for (const std::string& value :
         {std::string("cover"), std::string("fill"), std::string("none")}) {
        ir::IrModule module = make_image_module();
        child(module, 0).props["fit"] = ir::make_literal(value);
        const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
        check(result.has_value(), "fit=" + value + " generates: " + first_error(result));
        if (result) {
            std::string expected = "image_mut().fit = tessera::ui::paint::ImageFit::";
            expected += value == "cover" ? "Cover" : value == "fill" ? "Fill" : "None";
            expected += ";";
            check(contains(concatenated(*result), expected),
                  "fit=" + value + " emits the matching ImageFit");
        }
    }
    // `contain` (the default) emits no fit line, so a plain image's payload is unchanged.
    ir::IrModule module = make_image_module();
    child(module, 0).props["fit"] = ir::make_literal(std::string("contain"));
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "fit=contain generates");
    if (result) {
        check(!contains(concatenated(*result), "image_mut().fit"),
              "contain (the default) emits no fit line");
    }
}

void test_backslash_and_leading_slash() {
    ir::IrModule module = make_image_module();
    child(module, 0).props["src"] = ir::make_literal(std::string("\\assets\\hero.png"));
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "a Windows path normalizes: " + first_error(result));
    if (result) {
        check(contains(concatenated(*result), "image_mut().asset = \"assets/hero.png\";"),
              "backslashes become '/'");
    }
}

void test_srcset_density() {
    const ir::IrModule module = make_srcset_module("assets/a.png 1x, assets/b.png 2x");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "a srcSet module generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string source = concatenated(*result);
    check(contains(source, "paint_node_2_sources.candidates[0] = "
                           "tessera::ui::paint::ImageSourceCandidate{.src = \"assets/a.png\", "
                           ".x = 1.0f, .w = 0, .media = \"\", .media_matches = true, .group = 0};"),
          "the first candidate is 1x");
    check(contains(source, "paint_node_2_sources.candidates[1] = "
                           "tessera::ui::paint::ImageSourceCandidate{.src = \"assets/b.png\", "
                           ".x = 2.0f, .w = 0, .media = \"\", .media_matches = true, .group = 0};"),
          "the second candidate is 2x");
    check(contains(source, "paint_node_2.image_mut().sources = paint_node_2_sources;"),
          "the sources payload is attached");
}

void test_srcset_width() {
    const ir::IrModule module = make_srcset_module("assets/a.png 400w, assets/b.png 800w");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "a w srcSet generates: " + first_error(result));
    if (result) {
        check(contains(concatenated(*result),
                       "ImageSourceCandidate{.src = \"assets/b.png\", .x = 0.0f, .w = 800, "
                       ".media = \"\", .media_matches = true, .group = 0};"),
              "a w candidate carries its width");
    }
}

void test_srcset_no_descriptor_is_1x() {
    const ir::IrModule module = make_srcset_module("assets/a.png");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "a descriptor-less srcSet generates: " + first_error(result));
    if (result) {
        check(contains(concatenated(*result),
                       "ImageSourceCandidate{.src = \"assets/a.png\", .x = 0.0f, .w = 0, "
                       ".media = \"\", .media_matches = true, .group = 0};"),
              "an entry with no descriptor keeps the 1x default");
    }
}

void test_sizes_emitted_with_w_candidates() {
    // `sizes` names the width a `w` descriptor is measured against (#1299 decision 4); it is
    // emitted verbatim so the runtime resolves its `vw`/`px` and media conditions.
    const ir::IrModule module = make_srcset_module("assets/a.png 400w, assets/b.png 800w",
                                                   "(min-width: 800px) 50vw, 100vw");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "a sized w srcSet generates: " + first_error(result));
    if (result) {
        check(contains(concatenated(*result),
                       "paint_node_2_sources.group_sizes[0] = \"(min-width: 800px) 50vw, 100vw\";"),
              "the sizes text is emitted on the sources list");
    }
}

// ADR-092 (#1299): a structured `sources` list emits one `ResponseSources` with the group index on
// each candidate and the group's `sizes` on `group_sizes`, the shape the runtime selects from.
void test_structured_sources_emit() {
    const ir::IrModule module = make_sources_module();
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "a structured sources module generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string source = concatenated(*result);
    check(contains(source, "ImageSourceCandidate{.src = \"assets/wide.png\", .x = 1.0f, .w = 0, "
                           ".media = \"(min-width: 800px)\", .media_matches = true, .group = 0};"),
          "the first group's 1x candidate carries group 0 and the media query");
    check(contains(source, "ImageSourceCandidate{.src = \"assets/wide-2x.png\", .x = 2.0f"),
          "the first group's 2x candidate");
    check(contains(source, "ImageSourceCandidate{.src = \"assets/hero.png\", .x = 0.0f, .w = 0, "
                           ".media = \"\", .media_matches = true, .group = 1};"),
          "the img fallback is group 1 with no media");
    check(contains(source, "paint_node_2_sources.group_sizes[0] = \"50vw\";"),
          "the source group's sizes reaches group_sizes[0]");
    check(contains(source, "paint_node_2_sources.count = 3;"), "all three candidates are counted");
    check(contains(source, "paint_node_2.image_mut().sources = paint_node_2_sources;"),
          "the grouped list is attached");
}

void test_sizes_with_x_list_rejected() {
    // `sizes` has no meaning on an `x` list, where the descriptor is the density directly: a
    // `sizes` there is a build error, not a silently ignored prop.
    const ir::IrModule module = make_srcset_module("assets/a.png 1x, assets/b.png 2x", "100vw");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(!result.has_value(), "a sizes on an x srcSet is rejected");
    check(contains(first_error(result), "`sizes` applies to `w` descriptors only"),
          "the error names the rule");
}

void test_sizes_without_srcset_rejected() {
    ir::IrModule module = make_image_module();
    child(module, 0).props["sizes"] = text("100vw");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(!result.has_value(), "a sizes without a srcSet is rejected");
    check(contains(first_error(result), "`sizes` describes a `w` descriptor list"),
          "the error names the rule");
}

void test_srcset_mixed_kinds_rejected() {
    const ir::IrModule module = make_srcset_module("assets/a.png 1x, assets/b.png 800w");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(!result.has_value(), "mixing x and w descriptors is rejected");
    check(contains(first_error(result), "mixes `x` and `w`"), "the error names the rule");
}

void test_srcset_bad_descriptor_rejected() {
    const ir::IrModule module = make_srcset_module("assets/a.png 1q");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(!result.has_value(), "an unknown descriptor unit is rejected");
    check(contains(first_error(result), "expected `<n>x` or `<n>w`"), "the error names the shape");
}

void test_srcset_with_fallback_src() {
    ir::IrModule module = make_srcset_module("assets/a.png 1x, assets/b.png 2x");
    module.components[0].root.children[0].props["src"] = text("assets/fallback.png");
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "srcSet + src generates: " + first_error(result));
    if (result) {
        check(contains(concatenated(*result), "image_mut().asset = \"assets/fallback.png\";"),
              "a src alongside srcSet is the fallback asset");
    }
}

// `Image onLoad`/`onError` (#1358, ADR-098): each adapted node gets a tracker member, its pending
// report, the tracker armed in build() with the observer pointer set on the payload, and a
// dispatch_image_loads() definition that flush_update() calls at its top (outside paint).
void test_image_load_events_wire_trackers() {
    const ir::IrModule module = tessera::test::codegen_image::make_image_load_module();
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "the image-load module generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string source = concatenated(*result);
    check(contains(source, "#include \"tessera/ui/paint/image_load.hpp\""),
          "the tracker header is included");
    // Node 2 (onLoad) and node 3 (onError): a tracker member, the two pending flags, an index.
    check(contains(source,
                   "std::optional<tessera::ui::paint::ImageLoadTracker> image_load_tracker_2_;"),
          "node 2 declares a tracker");
    check(contains(source,
                   "std::optional<tessera::ui::paint::ImageLoadTracker> image_load_tracker_3_;"),
          "node 3 declares a tracker");
    check(contains(source, "bool image_load_pending_2_ = false;"), "node 2's load pending flag");
    check(contains(source, "std::size_t image_load_index_2_ = 0;"), "node 2's recorded index");
    check(contains(source, "bool image_error_pending_3_ = false;"), "node 3's error pending flag");
    check(contains(source, "void dispatch_image_loads();"), "the dispatcher is declared");
    // The tracker is armed before the payload moves, and the observer points at it.
    check(contains(source, "tessera_tracker_2->set_handlers("),
          "the tracker's handlers are installed");
    check(contains(source,
                   "paint_node_2.image_mut().extras_mut().load_observer = &*tessera_tracker_2;"),
          "node 2's payload carries the tracker");
    check(contains(source,
                   "paint_node_3.image_mut().extras_mut().load_observer = &*tessera_tracker_3;"),
          "node 3's payload carries the tracker");
    // The flush dispatch calls each handler with the recorded report.
    check(contains(source, "void GalleryBase<Self>::dispatch_image_loads()"),
          "the dispatcher is defined");
    check(contains(source, "handler_1(tessera::ui::ImageLoadEvent{static_cast<int>(this->"
                           "image_load_index_2_)});"),
          "the onLoad handler gets the recorded index");
    check(contains(source, "handler_2(tessera::ui::Event{});"),
          "the onError handler gets an empty payload (its method takes the Event form)");
    check(contains(source, "this->image_load_pending_2_ = false;"),
          "the pending flag is cleared before the handler runs");
    check(contains(source, "dispatch_image_loads();"), "flush_update calls the dispatcher");
}

// #1359: a structured `sources` group whose `type` the target cannot decode is left out of the
// emitted payload; the remaining groups are renumbered contiguously and carry their own `sizes`.
void test_structured_sources_target_filter() {
    ir::IrModule module = make_sources_module();
    child(module, 0).image_sources[0].type = "image/avif";
    codegen::CodegenOptions options;
    options.image_target = "linux";
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt, options);
    check(result.has_value(), "a target-filtered sources module generates: " + first_error(result));
    if (result) {
        const std::string source = concatenated(*result);
        check(!contains(source, "assets/wide.png"),
              "the AVIF group is left out for a target without an AVIF decoder");
        check(contains(source, "ImageSourceCandidate{.src = \"assets/hero.png\", .x = 0.0f, "
                               ".w = 0, .media = \"\", .media_matches = true, .group = 0};"),
              "the fallback becomes group 0 after the drop");
        check(contains(source, "paint_node_2_sources.count = 1;"),
              "the candidate count reflects the kept groups");
        check(!contains(source, "group_sizes[0] = \"50vw\""),
              "the dropped group's sizes is not emitted");
    }
    ir::IrModule empty = make_sources_module();
    child(empty, 0).image_sources[0].type = "image/avif";
    child(empty, 0).image_sources[1].type = "image/avif";
    const codegen::CodegenResult none = codegen::generate(empty, {}, std::nullopt, options);
    check(!none.has_value(), "a target left with no source fails the build");
    check(contains(first_error(none), "no source left for target `linux`"),
          "the error names the target: " + first_error(none));
}

} // namespace

int main() {
    test_payload();
    test_alt_mapping();
    test_decode_original();
    test_rejects_missing_src();
    test_url_src_schemes();
    test_placeholder_and_loading();
    test_rejects_bad_path();
    test_fit_maps_to_image_fit();
    test_backslash_and_leading_slash();
    test_srcset_density();
    test_srcset_width();
    test_srcset_no_descriptor_is_1x();
    test_sizes_emitted_with_w_candidates();
    test_structured_sources_emit();
    test_structured_sources_target_filter();
    test_sizes_with_x_list_rejected();
    test_sizes_without_srcset_rejected();
    test_srcset_mixed_kinds_rejected();
    test_srcset_bad_descriptor_rejected();
    test_srcset_with_fallback_src();
    test_image_load_events_wire_trackers();
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "codegen image tests passed\n";
    return 0;
}
