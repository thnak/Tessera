// SPDX-License-Identifier: MIT

#include "markdown_internal.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {
namespace {

constexpr std::size_t kMaxTextChunkBytes = 4000; // below PaintData::kMaxTextBytes (4096)
constexpr std::size_t kMaxSpanCount = 16;
constexpr std::size_t kMaxSpanBytes = 256;

struct RunStyle {
    bool strong = false;
    bool em = false;
    bool code = false;
    bool in_link = false;
    std::string_view link_url;
};

struct Pending {
    enum class Kind : std::uint8_t { Text, Image };
    Kind kind = Kind::Text;
    std::string text;
    RunStyle style;
    std::string_view url;
    std::string_view alt;
};

std::string classes_for(const RunStyle& style) {
    std::string classes;
    const auto add = [&](std::string_view part) {
        if (!classes.empty()) {
            classes += ' ';
        }
        classes += part;
    };
    if (style.strong) {
        add("tmd-strong");
    }
    if (style.em) {
        add("tmd-em");
    }
    if (style.code) {
        add("tcode tcode-text");
    }
    if (style.in_link) {
        add("tmd-link");
    }
    return classes;
}

void append_text(std::vector<Pending>& out, std::string text, const RunStyle& style) {
    if (text.empty()) {
        return;
    }
    if (!out.empty() && out.back().kind == Pending::Kind::Text &&
        classes_for(out.back().style) == classes_for(style) &&
        out.back().style.in_link == style.in_link && out.back().style.link_url == style.link_url) {
        out.back().text += text;
        return;
    }
    Pending pending;
    pending.kind = Pending::Kind::Text;
    pending.text = std::move(text);
    pending.style = style;
    out.push_back(std::move(pending));
}

void flatten_inlines(const std::vector<Inline>& nodes, const RunStyle& style,
                     std::vector<Pending>& out) {
    for (const Inline& node : nodes) {
        switch (node.kind) {
        case InlineKind::Text:
            append_text(out, node.text, style);
            break;
        case InlineKind::SoftBreak:
            append_text(out, " ", style);
            break;
        case InlineKind::HardBreak:
            append_text(out, "\n", style);
            break;
        case InlineKind::Code: {
            RunStyle code = style;
            code.code = true;
            append_text(out, node.text, code);
            break;
        }
        case InlineKind::Strong: {
            RunStyle strong = style;
            strong.strong = true;
            flatten_inlines(node.children, strong, out);
            break;
        }
        case InlineKind::Emphasis: {
            RunStyle em = style;
            em.em = true;
            flatten_inlines(node.children, em, out);
            break;
        }
        case InlineKind::Link: {
            RunStyle link = style;
            link.in_link = true;
            link.link_url = node.url;
            flatten_inlines(node.children, link, out);
            break;
        }
        case InlineKind::Image: {
            Pending image;
            image.kind = Pending::Kind::Image;
            image.url = node.url;
            image.alt = node.text;
            out.push_back(std::move(image));
            break;
        }
        }
    }
}

struct SpanPlan {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::string classes;
    bool link = false;
    std::string_view href;
};

struct TextPlan {
    std::string text;
    std::vector<SpanPlan> spans;
    std::size_t span_bytes = 0;
};

struct Output {
    enum class Kind : std::uint8_t { Text, Image };
    Kind kind = Kind::Text;
    TextPlan plan;
    std::string_view url;
    std::string_view alt;
};

std::vector<Output> pack_outputs(const std::vector<Pending>& pending) {
    std::vector<Output> outputs;
    TextPlan current;
    const auto flush = [&]() {
        if (!current.text.empty()) {
            Output out;
            out.kind = Output::Kind::Text;
            out.plan = std::move(current);
            outputs.push_back(std::move(out));
            current = TextPlan{};
        }
    };
    for (const Pending& item : pending) {
        if (item.kind == Pending::Kind::Image) {
            flush();
            Output out;
            out.kind = Output::Kind::Image;
            out.url = item.url;
            out.alt = item.alt;
            outputs.push_back(std::move(out));
            continue;
        }
        const std::string classes = classes_for(item.style);
        const bool styled = !classes.empty() || item.style.in_link;
        std::string_view remaining = item.text;
        while (!remaining.empty()) {
            if (current.text.size() >= kMaxTextChunkBytes ||
                (styled &&
                 (current.spans.size() >= kMaxSpanCount || current.span_bytes >= kMaxSpanBytes))) {
                flush();
            }
            std::size_t cap = kMaxTextChunkBytes - current.text.size();
            if (styled) {
                cap = std::min(cap, kMaxSpanBytes - current.span_bytes);
            }
            if (cap == 0) {
                flush();
                continue;
            }
            const std::size_t piece = std::min(remaining.size(), cap);
            const std::size_t begin = current.text.size();
            current.text.append(remaining.substr(0, piece));
            if (styled) {
                SpanPlan span;
                span.begin = begin;
                span.end = begin + piece;
                span.classes = classes;
                span.link = item.style.in_link;
                span.href = item.style.link_url;
                current.spans.push_back(std::move(span));
                current.span_bytes += piece;
            }
            remaining.remove_prefix(piece);
        }
    }
    flush();
    return outputs;
}

std::unique_ptr<ui::Node> make_image_node(RenderContext& context, std::string_view url,
                                          std::string_view alt) {
    auto node = std::make_unique<ui::Node>(next_markdown_node_id());
    node->set_element_kind("Image");
    node->set_class_name("tmd-image");
    if (alt.empty()) {
        node->set_role("presentation");
    } else {
        node->set_aria("aria-label", alt);
    }
    auto tracker = std::make_unique<paint::ImageLoadTracker>();
    tracker->set_handlers(
        [loads = context.image_load_count](std::size_t /*source_index*/) {
            if (loads != nullptr) {
                ++*loads;
            }
        },
        [errors = context.image_error_count]() {
            if (errors != nullptr) {
                ++*errors;
            }
        });
    paint::ImageLoadTracker* tracker_ptr = tracker.get();
    context.image_trackers->push_back(std::move(tracker));
    ui::PaintData data;
    data.kind = ui::PaintKind::Image;
    data.image_mut().extras_mut().load_observer = tracker_ptr;
    node->set_paint_data(std::move(data));
    ui::paint::apply_image_src(*node, url);
    return node;
}

std::unique_ptr<ui::Node> make_text_node(RenderContext& context, TextPlan plan,
                                         std::string_view text_class) {
    auto node = std::make_unique<ui::Node>(next_markdown_node_id());
    node->set_element_kind("Text");
    if (!text_class.empty()) {
        node->set_class_name(text_class);
    }
    ui::PaintData data;
    data.kind = ui::PaintKind::Text;
    data.wrap = ui::PaintWrap::Wrap;
    data.text = plan.text;
    for (const SpanPlan& span : plan.spans) {
        auto child = std::make_unique<ui::Node>(next_markdown_node_id());
        child->set_element_kind("Text");
        if (!span.classes.empty()) {
            child->set_class_name(span.classes);
        }
        if (span.link) {
            child->set_role("link");
            if (!span.href.empty()) {
                child->set_aria("aria-href", span.href);
            }
            child->set_focusable(true);
            child->set_tab_index(0);
            auto target = std::make_unique<LinkTarget>();
            target->owner = context.link_owner;
            target->notify = context.link_notify;
            target->url = std::string(span.href);
            LinkTarget* raw = target.get();
            context.link_targets->push_back(std::move(target));
            (void)child->bind_event(ui::EventType::Click, &markdown_link_click_handler, raw);
        }
        ui::PaintData span_data;
        span_data.kind = ui::PaintKind::Text;
        span_data.text = plan.text.substr(span.begin, span.end - span.begin);
        child->set_paint_data(std::move(span_data));
        const ui::NodeId child_id = child->id();
        (void)node->add_child(std::move(child));
        data.spans_mut().push_back(ui::PaintSpan{child_id, span.begin, span.end});
    }
    node->set_paint_data(std::move(data));
    return node;
}

std::unique_ptr<ui::Node> make_wrapper() {
    auto node = std::make_unique<ui::Node>(next_markdown_node_id());
    node->set_element_kind("View");
    return node;
}

} // namespace

void render_inlines_into(RenderContext& context, ui::Node& parent,
                         const std::vector<Inline>& inlines, std::string_view text_class,
                         bool mark_paragraph) {
    (void)mark_paragraph;
    std::vector<Pending> pending;
    flatten_inlines(inlines, RunStyle{}, pending);
    std::vector<Output> outputs = pack_outputs(pending);
    // Drop empty images? An empty alt is still an image (decorative); an empty URL is rejected by
    // apply_image_src's paint path. Keep it so the load outcome reports the failure.
    if (outputs.size() == 1 && outputs.front().kind == Output::Kind::Text) {
        parent.add_child(make_text_node(context, std::move(outputs.front().plan), text_class));
        return;
    }
    if (outputs.size() == 1 && outputs.front().kind == Output::Kind::Image) {
        parent.add_child(make_image_node(context, outputs.front().url, outputs.front().alt));
        return;
    }
    if (outputs.empty()) {
        return;
    }
    auto wrapper = make_wrapper();
    if (text_class.empty()) {
        wrapper->set_class_name("tmd-flow");
    } else {
        wrapper->set_class_name(std::string(text_class) + " tmd-flow");
    }
    for (Output& output : outputs) {
        if (output.kind == Output::Kind::Text) {
            wrapper->add_child(make_text_node(context, std::move(output.plan), {}));
        } else {
            wrapper->add_child(make_image_node(context, output.url, output.alt));
        }
    }
    parent.add_child(std::move(wrapper));
}

} // namespace tessera::ui::markdown::detail
