// SPDX-License-Identifier: MIT

// The generated dispatch-adapter functions (split out of `emit_events.cpp`, which collects the
// adapters): one free function per scene event, casting the binding context back to the owning
// component and calling the handler whose payload conversion `collect_event_adapters` chose.

#include "emit_events.hpp"

namespace tessera::compiler::codegen::internal {

void emit_event_adapters(CppWriter& writer, std::string_view component_name,
                         const std::vector<EventAdapter>& adapters) {
    if (adapters.empty()) {
        return;
    }
    writer.open("namespace");
    for (const EventAdapter& adapter : adapters) {
        if (adapter.item_capture) {
            continue; // emitted by emit_item_capture_adapters, whose context is the item record
        }
        std::string thunk_params = "(void* context, const tessera::ui::Event& event)";
        if (adapter.size_change) {
            thunk_params = "(void* context, const tessera::ui::layout::SizeChange& size)";
        } else if (adapter.image_load) {
            thunk_params = "(void* context, std::size_t index)";
        } else if (adapter.image_load_error || adapter.lottie) {
            thunk_params = "(void* context)";
        } else if (adapter.markdown_link) {
            thunk_params = "(void* context, const std::string& url)";
        } else if (adapter.media) {
            thunk_params = "(void* context, const tessera::ui::media::MediaEventInfo& event)";
        }
        writer.open("void " + adapter.function + thunk_params);
        writer.line("auto* component = static_cast<" + std::string(component_name) +
                    "*>(context);");
        if (adapter.size_change && !adapter.reads_size) {
            writer.line("(void)size; // the handler takes no payload");
        }
        if (adapter.image_load && adapter.call.find("index") == std::string::npos) {
            writer.line("(void)index; // the handler takes no index");
        }
        if (adapter.markdown_link && !adapter.markdown_link_typed) {
            writer.line("(void)url; // the handler takes no destination");
        }
        if (adapter.media && !adapter.media_typed) {
            writer.line("(void)event; // the handler takes no payload");
        }
        writer.line(adapter.call);
        writer.close("");
    }
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
