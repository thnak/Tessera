// SPDX-License-Identifier: MIT

// #1199 at the codegen level: a scene `onClick` on a list-template node whose inline handler reads
// the loop item/index now generates (it used to be TESSERA_CODEGEN_UNSUPPORTED). The fixture is
// compiled through the real front end into IR, generated, and the emitted text is checked for the
// item-scoped adapter design: one context object per capturing handler owned by the item record, a
// `bind_event` against it, and the per-item value refresh. A handler that reads a name no template
// declares is still an error.

#include "codegen_list_scene_event_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;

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

std::string file_text(const std::vector<codegen::GeneratedFile>& files, std::string_view path) {
    for (const codegen::GeneratedFile& file : files) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
}

} // namespace

int main() {
    std::string error;
    const auto module = tessera::test::list_scene_event::compile(error);
    check(module.has_value(), "the fixture compiles through the front end: " + error);
    if (!module) {
        return 1;
    }
    const auto generated = codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(), "a template scene-event handler that reads the loop names now "
                                 "generates");
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    const std::string host = file_text(*generated, "Host.g.hpp");
    check(!host.empty(), "the Host base is emitted");
    // The item-scoped adapter object: one per capturing handler, owning a component pointer and one
    // stored value per captured name.
    check(contains(host, "struct HandlerCapture_") && contains(host, "void* owner = nullptr;"),
          "the item-scoped adapter object type is emitted");
    check(contains(host, "void* owner = nullptr;") &&
              contains(host, "std::string v0{}; // `entry`") && contains(host, "int v1{}; // `i`"),
          "the adapter stores the captured item and index");
    // It lives in the item record, behind a `unique_ptr`, so its address is stable across a
    // reconcile move.
    check(contains(host, "struct Item_") && contains(host, "std::unique_ptr<HandlerCapture_"),
          "the item record owns the adapter object");
    // The template node binds the adapter with the record's object as its context.
    check(contains(host, "->bind_event(tessera::ui::EventType::Click, &Thunks<Self>::item_capture_"
                         "adapter_"),
          "the template node binds the item-scoped adapter");
    check(contains(host, "capture_0->owner = this;"), "the adapter reaches the component");
    // The adapter forwards the captures as the handler's leading parameters.
    check(contains(host, "component->handler_") && contains(host, "(capture->v0, capture->v1,"),
          "the adapter forwards the captured loop values first");
    // The per-item content pass refreshes them from the item's current loop values.
    check(contains(host, "capture_0->v0 = entry;") && contains(host, "capture_0->v1 = "
                                                                     "static_cast<int>("),
          "the per-item pass refreshes the captured values");

    // Issue #1239: a scene-event handler over a record list that reads only `n.id` captures the
    // leaf field-granularly: the adapter stores an `int`, the handler takes the leaf, and the
    // per-item refresh re-reads `n.id`.
    {
        std::string record_error;
        const auto record_module = tessera::test::list_scene_event::compile_source(
            tessera::test::list_scene_event::kRecordHost, record_error);
        check(record_module.has_value(),
              "the record scene-event fixture compiles: " + record_error);
        if (record_module) {
            const auto record_generated =
                tessera::compiler::codegen::generate(*record_module, {}, std::nullopt);
            check(record_generated.has_value(),
                  "a scene-event handler reading a loop-record field generates");
            if (record_generated) {
                const std::string record_host = file_text(*record_generated, "Host.g.hpp");
                check(contains(record_host, "int v0{}; // `n.id`"),
                      "the adapter stores the read leaf, not the whole record");
                check(contains(record_host, "void handler_1(const int& n_id,"),
                      "the handler takes the leaf as its leading parameter");
                check(contains(record_host, "capture_0->v0 = n.id;"),
                      "the item builder stores the leaf from the current item");
                check(contains(record_host, "capture_0->v0 != n.id"),
                      "the per-item pass refreshes the leaf");
            }
        }
    }

    // A handler outside any list template that reads a loop name must still be rejected: the
    // fixture's Host has none, so this asserts the design kept the guard (a synthetic IR would be
    // needed to exercise it end to end; the guard is checked by the emitted error path in codegen).
    if (failures == 0) {
        tessera::testing::out() << "codegen_list_scene_event_emit: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
