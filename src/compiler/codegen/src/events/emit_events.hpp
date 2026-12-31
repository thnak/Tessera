// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_controlled.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Event payload mapping and generated dispatch adapters (docs/design/compiler.md section 11).
// Kept out of emit_component.cpp so each codegen translation unit stays under the file limit.
namespace tessera::compiler::codegen::internal {

// One schema payload record -> C++ record and its conversion function.
struct PayloadRecord {
    std::string_view record;
    std::string_view cpp_type;
    std::string_view converter;
};

[[nodiscard]] const PayloadRecord* find_payload(std::string_view record);

// One JSX event name -> the scene EventType enumerator it binds to (emit_event_payloads.cpp).
struct EventTypeMapping {
    std::string_view jsx_name;
    std::string_view enum_name;
    // Issue #1861: the `on<Gesture>Capture` props bind in the capture phase.
    bool capture = false;
};

[[nodiscard]] const EventTypeMapping* find_event_type(std::string_view jsx_name);

// `const tessera::ui::ClickEvent& e` when the first IR param names a payload record, otherwise
// `const tessera::ui::Event& event`. `typed` says which form was chosen; nullopt means the IR
// names a payload record that has no C++ mapping.
[[nodiscard]] std::optional<std::string>
payload_signature(const std::vector<ir::Param>& params, bool& typed, std::string& param_name,
                  std::span<const ir::RecordType> records = {});

// The C++ parameter list of a handler (#1178). One parameter is a payload record, a scalar or a
// string; several (a behavior callback with a multi-value payload) must all be scalars or strings.
// `decl` is `int a, const std::string& b`, `types` the same without names (a member-pointer
// type), `args` the names to forward and `names` each one. Nullopt: a parameter has no C++ form.
struct PayloadParams {
    std::string decl;
    std::string types;
    std::string args;
    std::vector<std::string> names;
    // The declared type of each of `names`, for a caller that needs a value of its own.
    std::vector<std::string> each_type{};
    bool typed = false; // the single parameter is a payload record
};
[[nodiscard]] std::optional<PayloadParams>
payload_params(const std::vector<ir::Param>& params, std::span<const ir::RecordType> records = {});

// `handler::1` -> `handler_1`: the generated member name of an IR record id.
// The adapter statement that ends the scene dispatch when the handler just called asked for it
// (ADR-100); `owner` is the pointer variable of the component.
[[nodiscard]] std::string stop_readback(std::string_view owner);
[[nodiscard]] std::string stop_clear(std::string_view owner);
// Issue #1327: the same pair for `e.preventDefault()`; the readback writes the scene event's
// `prevent_default` flag (the field is writable in the adapter even though handlers see a record).
[[nodiscard]] std::string prevent_readback(std::string_view owner);
[[nodiscard]] std::string prevent_clear(std::string_view owner);
[[nodiscard]] std::string method_name(std::string_view id);

// One captured loop value with its IR and C++ types (issue #1196, shared with the item-scoped scene
// event adapter of #1199). A record loop item is captured field-granularly (issue #1239): when the
// handler reads only dotted leaves (`n.id`, `n.meta.id`) the capture names each leaf path instead
// of the whole record, so the stored value, the rebind hash and the handler parameter are the
// leaf's type. `name` is the loop name for a scalar/index capture and the dotted leaf path
// otherwise; the handler takes it as a parameter of that name only for a whole-name capture (a
// dotted path cannot be a C++ parameter name, so the handler body reconstructs it — see
// `handler_leaf_locals`).
struct HandlerCapture {
    std::string name;
    std::string ir_type;  // `int` for the index, the source list's element type for the item
    std::string cpp_type; // the by-value C++ type (`int`) or the element type (`std::string`)
    bool is_index = false;
    // Issue #1239: the dotted leaf path (`n.meta.id`) when this capture is one field of a record
    // loop item; empty for a whole-name (scalar, index, or whole-record) capture.
    std::string leaf_path;
    // Issue #1239: true when the handler reads the whole record (`n` itself, e.g. `setSel(n)`), so
    // the record is captured whole and hashed with its generated `hash_value`.
    bool whole_record = false;
};

// Handler id -> its captures, in `Handler::captures` order. A handler with none has no entry.
using HandlerCaptureTable = std::map<std::string, std::vector<HandlerCapture>>;

// C++ type text for an IR type used as a return type: a payload record maps to its C++ record,
// otherwise the primitive mapping. Empty when there is no C++ form.
[[nodiscard]] std::string handler_type(std::string_view ir_type,
                                       std::span<const ir::RecordType> records = {});

// A free adapter function the generated build() installs with Node::bind_event.
struct EventAdapter {
    unsigned ordinal = 0;   // pre-order node number, matching the generated `node_N` variable
    std::string jsx_name;   // node.events key (`onClick`)
    std::string event_type; // `tessera::ui::EventType::PointerUp`
    // Issue #1861: the `on<Gesture>Capture` form installs with `bind_capture_event` and runs in
    // the capture pass of `dispatch_event_to`.
    bool capture = false;
    std::string function; // `event_adapter_2_onClick`
    std::string call;     // `component->handler_1(tessera::ui::click_event(event));`
    // `onSizeChange`: not a scene event. `function` is the LayoutObservation thunk and
    // `event_type` is empty (emit_layout_observe.hpp).
    bool size_change = false;
    bool reads_size = false; // the handler takes the SizeChangeEvent payload
    // `onLoad`/`onError` (#1358, ADR-098): not a scene event. `function` is the thunk the node's
    // ImageLoadTracker installs (`void(void*, std::size_t)` / `void(void*)`); `event_type` is
    // empty. `image_load` is the onLoad side (the handler takes the winning source index),
    // `image_load_error` the onError side (no payload).
    bool image_load = false;
    bool image_load_error = false;
    bool image_load_typed = false; // the onLoad handler takes the ImageLoadEvent payload (`method`
                                   // below names the handler dispatch_image_loads() calls)
    // Issue #1615: a Markdown `onLink` handler (payload `string`). The binding installs `function`
    // as its LinkCallback thunk (`void(void*, const std::string&)`); `markdown_link_typed` is true
    // when the handler takes the destination string.
    bool markdown_link = false;
    bool markdown_link_typed = false;
    // A `Video`/`AudioPlayer` event (#1301): `function` is a MediaBinding::Handler, and
    // `media_typed` is true when the handler takes the MediaEvent payload.
    bool media = false;
    bool media_typed = false;
    // A `Lottie` event (#1323): `function` is a LottieBinding::Handler, which takes no payload.
    bool lottie = false;
    // Issue #1199: a handler bound to a scene event of a list-template node that reads the loop
    // item/index (`Handler::captures`). The adapter's context is then the item record's adapter
    // object, not the owner component, so a click on any template node runs the right item's values
    // (emit_item_captures.cpp). `item_ordinal` is the enclosing template's ordinal and
    // `capture_slot` the record member within it (collection order). `handler_id`, `method` and
    // `event_argument` describe the call the item-scoped adapter makes, and `captures` is the
    // resolved capture list (the same records the handler method takes as leading parameters).
    bool prevents = false; // the handler asks for `e.preventDefault()` (#1327)
    bool item_capture = false;
    // ADR-100: the handler holds `e.stopPropagation()`, so after the call the adapter ends the
    // dispatch when the handler asked for it.
    bool stops = false;
    unsigned item_ordinal = 0;
    unsigned capture_slot = 0;
    std::string handler_id;     // the IR handler id, the key into the capture table
    std::string method;         // `handler_1`, the generated member function
    std::string event_argument; // `tessera::ui::click_event(event)` or `event`
    std::vector<HandlerCapture> captures{};
};

// Walks the node tree in pre-order, assigning the same ordinals as emit_node, and resolves every
// node event to its handler method, payload type and EventType. Sets `error` on an unsupported
// JSX event name or an unresolved handler/binding target. `plan`, when given, resolves the list
// template an event node sits in so a handler that reads the loop names binds per item (#1199).
// `records` is the module record table (issue #1239): a record item read only through dotted
// leaves resolves to field captures.
[[nodiscard]] bool collect_event_adapters(const ir::Node& node, const ir::Component& component,
                                          const std::vector<const ir::Binding*>& bindings,
                                          const std::vector<ControlledInput>& controlled_inputs,
                                          unsigned& ordinal, std::vector<EventAdapter>& adapters,
                                          std::string& error, const DynamicPlan* plan = nullptr,
                                          bool in_item_template = false,
                                          std::span<const ir::RecordType> records = {});

// Emits the adapter functions in an anonymous namespace (deterministic IR order).
void emit_event_adapters(CppWriter& writer, std::string_view component_name,
                         const std::vector<EventAdapter>& adapters);

// The generated C++ type of a callback prop: `std::function<void(const <Record>&)>` for a prop
// whose IR type names a scene payload record, and `std::function<void()>` for the payload-free
// `callback` prop of a library component (`Form`'s `validate`/`onSubmit`). Empty when the type has
// no C++ mapping.
[[nodiscard]] std::string callback_prop_type(std::string_view ir_type);

} // namespace tessera::compiler::codegen::internal
