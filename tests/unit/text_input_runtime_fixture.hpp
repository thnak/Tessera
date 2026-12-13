// SPDX-License-Identifier: MIT
//
// Shared fixture for the `TextInputRuntime` tests. Extracted when the original test file reached
// the 500-line hard limit with the submit coverage (issue #1246): the fixture, the recording node
// and the event builders are what both files need, and nothing else.

#pragma once

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::test::text_input {

namespace ui = tessera::ui;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "text_input_runtime: " << message << "\n";
    }
    return condition;
}

struct ChangeSink {
    std::string value;
    std::uint32_t selection_start = 0;
    std::uint32_t selection_end = 0;
    int calls = 0;
};

inline void on_change(void* context, const ui::TextChangeEvent& event) {
    auto* sink = static_cast<ChangeSink*>(context);
    sink->value.assign(event.value.data(), event.value.size());
    sink->selection_start = event.selection_start;
    sink->selection_end = event.selection_end;
    ++sink->calls;
}

// A node that records the (type, phase) of every event it receives, so a test can check the route.
struct Recorder final : ui::Node {
    using Node::Node;

    struct Entry {
        ui::EventType type = ui::EventType::PointerDown;
        ui::EventPhase phase = ui::EventPhase::Target;

        bool operator==(const Entry&) const = default;
    };

    void on_event(ui::Event& event) override {
        log.push_back({event.type, event.phase});
    }

    std::vector<Entry> log;
};

struct Fixture {
    explicit Fixture(bool bind_handler = true, bool focus = true) {
        root.set_bounds({0, 0, 200, 200});
        auto owner = std::make_unique<ui::Node>(2);
        input = owner.get();
        input->set_bounds({0, 0, 100, 24});
        input->set_focusable(true);
        if (focus) {
            input->set_pseudo_state(ui::style::PseudoState::Focus, true);
        }
        root.add_child(std::move(owner));
        runtime.attach(input);
        if (bind_handler) {
            ui::bind_text_change(*input, binding);
        }
    }

    [[nodiscard]] std::size_t count_log(ui::EventType type) const {
        std::size_t count = 0;
        for (const Recorder::Entry& entry : root.log) {
            if (entry.type == type) {
                ++count;
            }
        }
        return count;
    }

    Recorder root{1};
    ui::Node* input = nullptr;
    ui::text::EditController controller;
    ui::text::TextInputRuntime runtime{controller};
    ChangeSink sink;
    ui::TextChangeBinding binding{&on_change, &sink};
};

inline ui::Event text_event(std::uint32_t codepoint) {
    ui::Event event;
    event.type = ui::EventType::Text;
    event.text_codepoint = codepoint;
    return event;
}

inline ui::Event key_event(std::uint32_t key, ui::Modifier modifiers = ui::Modifier::None,
                           bool repeat = false) {
    ui::Event event;
    event.type = ui::EventType::KeyDown;
    event.key = key;
    event.modifiers = modifiers;
    event.repeat = repeat;
    return event;
}

inline ui::Event payload_event(ui::EventType type, std::string_view text) {
    ui::Event event;
    event.type = type;
    event.set_text(text);
    return event;
}

} // namespace tessera::test::text_input
