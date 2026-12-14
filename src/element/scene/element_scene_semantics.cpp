// SPDX-License-Identifier: MIT
//
// Semantics + test-command queries of the scene bridge (issue #1432 slice 4, spec sections 10
// and 11.5); see element_scene_host.hpp. `semantics_for` is the bridge's answer to "what does
// this hosted node announce": the host's manifest-seeded `semantics()`, refined by the element's
// `on_semantics`. Missing entry (plain node, detached entry) and a just-thrown hook both read
// `false` - the builder treats both as "no element here" and derives the node plainly; a disabled
// element answers its manifest seeds from the next query on. `a11y_semantics_source` hands the
// `std::function` views that borrow each entry's scratch strings (see the header contract).
// `test_command` routes the headless `custom` action's command; the protocol
// (`{action:"custom", uiId, command, args}`) and the `assertCustom` path evaluator live in
// appfw, and release gating is slice 6's job.

#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string_view>
#include <utility>

namespace tessera::element {
namespace {

ui::boundary::Error no_element(std::string_view operation) {
    ui::boundary::Error error;
    error.code = "TESSERA_ELEMENT_SCENE_NO_ELEMENT";
    error.message = std::string(operation) + ": node hosts no custom element";
    error.kind = ui::boundary::ErrorClass::Recoverable;
    return error;
}

} // namespace

bool ElementSceneHost::semantics_for(ui::Node& node, SemanticsBuilder& builder) {
    Entry* entry = find(node);
    if (entry == nullptr || entry->host == nullptr) {
        return false; // plain node, or a detached entry: the plain-node path
    }
    // Untouched-on-false: fill a scratch builder and move only on success, so a throwing hook
    // (which disables the element and returns the `_EXCEPTION` code) leaves the caller's builder
    // exactly as it was. The host seeds from the manifest regardless of the caller's contents,
    // so the scratch starts empty.
    SemanticsBuilder scratch;
    const std::expected<void, ui::boundary::Error> result = entry->host->semantics(scratch);
    if (!result) {
        return false; // the hook just threw; the element is disabled from here on
    }
    builder = std::move(scratch);
    return true;
}

std::expected<bool, ui::boundary::Error>
ElementSceneHost::test_command(ui::Node& node, std::string_view name, const TestArgs& args) {
    Entry* entry = find(node);
    if (entry == nullptr || entry->host == nullptr) {
        return std::unexpected(no_element("test_command"));
    }
    return entry->host->test_command(name, args);
}

ui::a11y::NodeSemanticsSource ElementSceneHost::a11y_semantics_source() {
    return [this](ui::NodeId id) -> std::optional<ui::a11y::NodeSemantics> {
        for (Entry& entry : entries_) {
            if (entry.node == nullptr || entry.node->id() != id) {
                continue;
            }
            // Same host answer `semantics_for` gives, written into the entry's own scratch so
            // the returned views borrow host-owned storage for the build's duration (see the
            // header contract). A miss (plain node / just-thrown hook) maps to `nullopt`.
            SemanticsBuilder& scratch = entry.semantics_scratch;
            if (!entry.host->semantics(scratch)) {
                return std::nullopt;
            }
            return ui::a11y::NodeSemantics{scratch.role, scratch.name, scratch.value,
                                           scratch.description};
        }
        return std::nullopt;
    };
}

} // namespace tessera::element
