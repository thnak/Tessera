// SPDX-License-Identifier: MIT
//
// MarkdownBinding runtime rendering (docs/specs/components/Markdown.md sections 4 to 9): block and
// inline scene output, memoized source cache, link activation and Image runtime src/load outcome.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/markdown/markdown_binding.hpp"
#include "tessera/ui/paint/image_load.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace md = tessera::ui::markdown;
namespace ui = tessera::ui;

int failures = 0;
int checks = 0;

bool expect(bool condition, std::string_view message) {
    ++checks;
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
    return condition;
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return {};
}

const ui::Node* find_node(const ui::Node& node, const std::string_view kind,
                          const std::string_view role = {}) {
    if ((kind.empty() || node.element_kind() == kind) && (role.empty() || node.role() == role)) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_node(*child, kind, role)) {
            return found;
        }
    }
    return nullptr;
}

std::size_t count_kind(const ui::Node& node, std::string_view kind) {
    std::size_t count = node.element_kind() == kind ? 1 : 0;
    for (const auto& child : node.children()) {
        count += count_kind(*child, kind);
    }
    return count;
}

std::vector<const ui::Node*> find_all(const ui::Node& node, std::string_view role) {
    std::vector<const ui::Node*> out;
    if (node.role() == role) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        std::vector<const ui::Node*> nested = find_all(*child, role);
        out.insert(out.end(), nested.begin(), nested.end());
    }
    return out;
}

struct LinkRecorder {
    std::string url;
    int calls = 0;
};

void record_link(void* context, const std::string& url) {
    auto* recorder = static_cast<LinkRecorder*>(context);
    recorder->url = url;
    ++recorder->calls;
}

void test_structure_and_memoization() {
    ui::Node host(1);
    host.set_element_kind("Markdown");
    host.set_class_name("tmd");
    host.set_role("group");
    host.set_aria("aria-label", "Document");
    md::MarkdownBinding binding(&host);
    const char* source = "## Heading **bold**\n\n"
                         "Paragraph with *em*, `code` and [site](https://example.test/a).\n\n"
                         "- one\n- two\n\n"
                         "3. three\n4. four\n\n"
                         "```cpp\nint x = 1;\nreturn x;\n```\n\n"
                         "> quoted\n\n"
                         "---\n\n"
                         "| Name | Count |\n| :--- | ---: |\n| alpha | 1 |\n\n"
                         "![alt text](assets/a.png)\n\n"
                         "![](https://example.test/pic.png)\n";
    binding.set_source(source);
    expect(binding.diagnostics().empty(), "the rich source parses without diagnostics");
    expect(binding.parse_count() == 1 && binding.build_count() == 1, "first source parses once");
    expect(host.children().size() == 10, "ten top-level blocks");
    if (host.children().size() != 10) {
        return;
    }
    const ui::Node& heading = *host.children()[0];
    expect(heading.role() == "heading" && aria(heading, "aria-level") == "2" &&
               heading.class_name() == "thd thd-2",
           "heading role, level and class");
    const ui::Node* heading_text = find_node(heading, "Text");
    expect(heading_text != nullptr && heading_text->paint_data().has_value() &&
               heading_text->paint_data()->text == "Heading bold",
           "heading inline text");
    expect(heading_text != nullptr && !heading_text->children().empty() &&
               heading_text->paint_data()->spans().size() == 1,
           "heading strong span");

    const ui::Node& paragraph = *host.children()[1];
    expect(paragraph.element_kind() == "Text" && paragraph.class_name() == "tmd-p" &&
               paragraph.paint_data().has_value() &&
               paragraph.paint_data()->text == "Paragraph with em, code and site.",
           "paragraph delegates to a Text node");
    if (paragraph.paint_data().has_value()) {
        const auto& spans = paragraph.paint_data()->spans();
        expect(spans.size() == 3, "em, code and link spans");
        bool em_class = false;
        bool code_class = false;
        bool link = false;
        for (const auto& span : spans) {
            const ui::Node* child = nullptr;
            for (const auto& candidate : paragraph.children()) {
                if (candidate->id() == span.node_id) {
                    child = candidate.get();
                    break;
                }
            }
            if (child == nullptr) {
                continue;
            }
            em_class = em_class || child->class_name().find("tmd-em") != std::string_view::npos;
            code_class = code_class || child->class_name().find("tcode") != std::string_view::npos;
            if (child->role() == "link") {
                link = aria(*child, "aria-href") == "https://example.test/a";
            }
        }
        expect(em_class && code_class && link, "span styles and link metadata");
    }

    const ui::Node& unordered = *host.children()[2];
    expect(unordered.role() == "list" && find_all(unordered, "listitem").size() == 2,
           "unordered list items");
    const ui::Node& ordered = *host.children()[3];
    expect(ordered.role() == "list" && find_all(ordered, "listitem").size() == 2,
           "ordered list items");
    const ui::Node* marker = find_node(*ordered.children()[0], "Text");
    expect(marker != nullptr && marker->paint_data().has_value() &&
               marker->paint_data()->text == "3.",
           "ordered list keeps its start number");

    const ui::Node& code = *host.children()[4];
    expect(code.class_name() == "tcbk" && code.role() == "region" &&
               aria(code, "aria-label") == "cpp",
           "fenced code renders the CodeBlock look");
    expect(count_kind(code, "Text") >= 3, "code block language and two lines");

    const ui::Node& quote = *host.children()[5];
    expect(quote.class_name() == "tbq" && quote.role() == "group",
           "blockquote renders the Blockquote look");
    expect(host.children()[6]->class_name() == "tdiv tdiv-horizontal" &&
               host.children()[6]->role() == "presentation",
           "thematic break renders a Divider");

    const ui::Node& table = *host.children()[7];
    expect(table.role() == "table" && table.class_name() == "ttbl", "table root");
    expect(find_all(table, "columnheader").size() == 2 && find_all(table, "cell").size() == 2,
           "table header and body cells");

    const ui::Node& first_image = *host.children()[8];
    expect(first_image.element_kind() == "Image" && aria(first_image, "aria-label") == "alt text",
           "image with alt carries its accessible name");
    if (first_image.paint_data().has_value()) {
        expect(first_image.paint_data()->kind == ui::PaintKind::Image &&
                   first_image.paint_data()->image().asset == "assets/a.png" &&
                   first_image.paint_data()->image().load_observer() != nullptr,
               "image payload has the runtime src and a load observer");
    }
    const ui::Node& remote_image = *host.children()[9];
    expect(remote_image.element_kind() == "Image" && remote_image.role() == "presentation",
           "empty-alt image is decorative");
    const ui::Node* image_node = find_node(host, "Image");
    expect(image_node != nullptr, "an Image node is reachable");

    // The same content is a cache hit: no parse, no build and the same nodes.
    const ui::NodeId first_id = host.children()[0]->id();
    binding.set_source(source);
    expect(binding.parse_count() == 1 && binding.build_count() == 1,
           "unchanged source does not reparse or rebuild");
    expect(host.children().front()->id() == first_id, "unchanged source keeps its nodes");

    binding.set_source("Changed\n");
    expect(binding.parse_count() == 2 && binding.build_count() == 2,
           "changed source reparses and rebuilds");
    expect(host.children().size() == 1 && find_node(host, "Text")->paint_data()->text == "Changed",
           "new source replaces the old children");
}

void test_link_and_image_outcomes() {
    ui::Node host(10);
    md::MarkdownBinding binding(&host);
    LinkRecorder recorder;
    binding.set_link_callback(&record_link, &recorder);
    binding.set_source(
        "[link](https://example.test/x) ![alt](https://example.test/i.png) ![](missing.png)");
    expect(host.children().size() == 1, "one mixed paragraph wrapper");
    const ui::Node* link = find_node(host, "Text", "link");
    expect(link != nullptr && link->focusable() && link->tab_index() == 0,
           "link span is focusable and in the tab order");
    if (link != nullptr) {
        ui::Event click;
        click.type = ui::EventType::Click;
        expect(link->run_event_bindings(click) == 1 && recorder.calls == 1 &&
                   recorder.url == "https://example.test/x",
               "link activation invokes onLink with the destination");
    }
    std::vector<const ui::Node*> images;
    for (const auto& child : host.children()[0]->children()) {
        if (child->element_kind() == "Image") {
            images.push_back(child.get());
        }
    }
    expect(images.size() == 2, "two image nodes");
    if (images.size() == 2) {
        expect(aria(*images[0], "aria-label") == "alt" &&
                   images[0]->paint_data()->image().asset == "https://example.test/i.png" &&
                   images[0]->paint_data()->image().remote() != nullptr,
               "remote image binds through the existing runtime image path");
        expect(images[1]->role() == "presentation" &&
                   images[1]->paint_data()->image().asset == "missing.png",
               "image without alt is decorative and still has its src");
        ui::paint::ImageLoadObserver* observer = images[0]->paint_data()->image().load_observer();
        expect(observer != nullptr, "image exposes the load observer");
        if (observer != nullptr) {
            observer->on_image_load(
                ui::paint::ImageLoadReport{ui::paint::ImageLoadOutcome::exhausted, 0, 1});
            observer->on_image_load(
                ui::paint::ImageLoadReport{ui::paint::ImageLoadOutcome::loaded, 0, 2});
            expect(binding.image_error_count() == 1 && binding.image_load_count() == 1,
                   "load outcome updates the Markdown image counters");
        }
    }
}

void test_limits_through_binding() {
    ui::Node host(20);
    md::MarkdownBinding binding(&host);
    std::string huge(md::kMaxMarkdownSourceBytes + 16, 'x');
    binding.set_source(huge);
    expect(binding.parse_count() == 1 && !binding.diagnostics().empty() &&
               binding.diagnostics()[0].code == md::DiagnosticCode::InputTooLarge,
           "oversized source reports a diagnostic through the binding");
    // The bounded prefix is cached: repeating the same oversized string does not reparse it.
    binding.set_source(huge);
    expect(binding.parse_count() == 1, "oversized unchanged source is memoized");
}

} // namespace

int main() {
    test_structure_and_memoization();
    test_link_and_image_outcomes();
    test_limits_through_binding();
    if (failures != 0) {
        tessera::testing::err() << failures << " of " << checks << " check(s) failed\n";
        return 1;
    }
    return 0;
}
