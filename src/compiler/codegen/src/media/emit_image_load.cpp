// SPDX-License-Identifier: MIT

// Image load-outcome emission (#1358, ADR-098): the tracker member names, the header declarations
// and the flush-time dispatcher. Split from emit_events.cpp so both TUs stay under the file limit.

#include "emit_image_load.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

bool component_has_image_loads(const std::vector<EventAdapter>& adapters) {
    return std::any_of(adapters.begin(), adapters.end(), [](const EventAdapter& adapter) {
        return adapter.image_load || adapter.image_load_error;
    });
}

std::string image_load_tracker_member(unsigned ordinal) {
    return "image_load_tracker_" + std::to_string(ordinal) + "_";
}

std::string image_load_pending_member(unsigned ordinal) {
    return "image_load_pending_" + std::to_string(ordinal) + "_";
}

std::string image_load_index_member(unsigned ordinal) {
    return "image_load_index_" + std::to_string(ordinal) + "_";
}

std::string image_error_pending_member(unsigned ordinal) {
    return "image_error_pending_" + std::to_string(ordinal) + "_";
}

void emit_image_load_declarations(CppWriter& writer, const std::vector<EventAdapter>& adapters) {
    if (!component_has_image_loads(adapters)) {
        return;
    }
    // One tracker member per adapted node, its pending report, and the flush-time dispatch. The
    // tracker's address is stable (emplace() once, a node never moves while mounted), so the
    // payload's borrowed observer pointer holds.
    writer.line("// Image load outcome (onLoad/onError): one tracker per image node (#1358).");
    std::vector<unsigned> seen;
    for (const EventAdapter& adapter : adapters) {
        if (!adapter.image_load && !adapter.image_load_error) {
            continue;
        }
        // `onLoad` and `onError` on one Image are two adapters for one node and share its
        // tracker; emit the members once per ordinal.
        const unsigned ordinal = adapter.ordinal;
        if (std::find(seen.begin(), seen.end(), ordinal) != seen.end()) {
            continue;
        }
        seen.push_back(ordinal);
        writer.line("std::optional<tessera::ui::paint::ImageLoadTracker> " +
                    image_load_tracker_member(ordinal) + ";");
        writer.line("bool " + image_load_pending_member(ordinal) + " = false;");
        writer.line("std::size_t " + image_load_index_member(ordinal) + " = 0;");
        writer.line("bool " + image_error_pending_member(ordinal) + " = false;");
    }
    writer.line("// Runs the pending onLoad/onError handlers; flush_update() calls it before");
    writer.line("// apply_state(), never inside the paint pass (a handler mutates the scene).");
    writer.line("void dispatch_image_loads();");
}

void emit_image_load_dispatch(CppWriter& writer, std::string_view component_name,
                              const std::vector<EventAdapter>& adapters) {
    if (!component_has_image_loads(adapters)) {
        return;
    }
    // One entry per adapted image node, in ordinal order (deterministic emission).
    struct NodeSlot {
        unsigned ordinal = 0;
        const EventAdapter* load = nullptr;
        const EventAdapter* error = nullptr;
    };
    std::vector<NodeSlot> slots;
    for (const EventAdapter& adapter : adapters) {
        if (!adapter.image_load && !adapter.image_load_error) {
            continue;
        }
        auto found = std::find_if(slots.begin(), slots.end(), [&](const NodeSlot& slot) {
            return slot.ordinal == adapter.ordinal;
        });
        if (found == slots.end()) {
            slots.push_back(NodeSlot{adapter.ordinal, nullptr, nullptr});
            found = slots.end() - 1;
        }
        if (adapter.image_load) {
            found->load = &adapter;
        } else {
            found->error = &adapter;
        }
    }
    std::sort(slots.begin(), slots.end(),
              [](const NodeSlot& a, const NodeSlot& b) { return a.ordinal < b.ordinal; });
    writer.open("void " + std::string(component_name) + "::dispatch_image_loads()");
    for (const NodeSlot& slot : slots) {
        writer.line("// Image node " + std::to_string(slot.ordinal) + " (#1358).");
        if (slot.load != nullptr) {
            writer.open("if (this->" + image_load_pending_member(slot.ordinal) + ")");
            writer.line("this->" + image_load_pending_member(slot.ordinal) + " = false;");
            const std::string arg = slot.load->image_load_typed
                                        ? "tessera::ui::ImageLoadEvent{static_cast<int>(this->" +
                                              image_load_index_member(slot.ordinal) + ")}"
                                        : "tessera::ui::Event{}";
            writer.line("this->" + slot.load->method + "(" + arg + ");");
            writer.close("");
        }
        if (slot.error != nullptr) {
            writer.open("if (this->" + image_error_pending_member(slot.ordinal) + ")");
            writer.line("this->" + image_error_pending_member(slot.ordinal) + " = false;");
            writer.line("this->" + slot.error->method + "(tessera::ui::Event{});");
            writer.close("");
        }
    }
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
