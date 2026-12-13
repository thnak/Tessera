// SPDX-License-Identifier: MIT

// Shared fixtures for the paint_text_decoration tests: recording sink, stub style provider and
// payload builders with deterministic stub metrics.

#pragma once

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
namespace paint_decoration_test {
using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Extent2D;
using tessera::rendering::rhi::Rect;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintTextAlign;
using tessera::ui::PaintWrap;
using tessera::ui::TextDecoration;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::frame::FramePaint;
using tessera::ui::frame::FramePipeline;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::RoundedClip;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::TextDraw;
using tessera::ui::style::ComputedStyle;

using tessera::ui::text::FontMetrics;
using tessera::ui::text::StubFontMetricsProvider;
using tessera::ui::text::TextStyle;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_text_decoration: " << message << "\n";
    }
    return condition;
}

inline ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

enum class EventKind { Fill, Text };

struct Event {
    EventKind kind = EventKind::Fill;
    Rect rect;
    Color color;
    std::string text;
    int active_clips = 0;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        events.push_back(Event{EventKind::Fill, rect, color, {}, active_clips});
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        fill_rect(rect, color);
    }
    void push_clip(const RoundedClip&) override {
        ++active_clips;
        ++clip_pushes;
    }
    void pop_clip() override {
        --active_clips;
        ++clip_pops;
    }
    void draw_text(const TextDraw& run) override {
        events.push_back(
            Event{EventKind::Text, run.rect, run.color, std::string(run.text), active_clips});
        ++texts;
    }
    const Event* first(EventKind kind) const {
        for (const Event& event : events) {
            if (event.kind == kind) {
                return &event;
            }
        }
        return nullptr;
    }
    std::size_t count(EventKind kind) const {
        std::size_t result = 0;
        for (const Event& event : events) {
            result += event.kind == kind ? 1U : 0U;
        }
        return result;
    }

    std::vector<Event> events;
    int active_clips = 0;
    int clip_pushes = 0;
    int clip_pops = 0;
    std::size_t texts = 0;
};

inline PaintData text_payload(std::string text, PaintWrap wrap = PaintWrap::NoWrap) {
    PaintData data;
    data.text = std::move(text);
    data.wrap = wrap;
    data.text_style_mut().font_size = 16.0f;
    return data;
}

inline TextDecoration decoration(std::size_t caret, std::size_t begin = 0, std::size_t end = 0) {
    TextDecoration value;
    value.caret_byte_offset = caret;
    value.selection_begin = begin;
    value.selection_end = end;
    return value;
}

inline ComputedStyle decoration_style() {
    return styled({{"font-size", "16px"}, {"color", "white"}});
}
} // namespace paint_decoration_test
