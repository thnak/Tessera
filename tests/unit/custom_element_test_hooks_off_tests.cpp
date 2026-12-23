// SPDX-License-Identifier: MIT
//
// Release gating of the custom-element test hooks (issue #1432, ADR-028 section 11.5,
// docs/specs/custom-elements-v1.md section 11.5). This target links `tessera_element_hooks_off`:
// the same element core compiled with `TESSERA_ENABLE_ELEMENT_TEST_HOOKS=0`. The double below
// deliberately has no `on_test_command` override (the virtual does not exist in that build), and a
// live element answers `test_command` with the named `TESSERA_ELEMENT_TEST_HOOKS_DISABLED` error
// without being disabled or detached.

#include "tessera/element/custom_element.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/testing/fake_context.hpp"
#include "tessera/testing/err_stream.hpp"

#include <expected>
#include <memory>
#include <string>
#include <string_view>

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
#error "custom_element_test_hooks_off_tests must link the hooks-off element library"
#endif

namespace {

namespace element = tessera::element;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

int g_detaches = 0;

class QuietElement final : public element::CustomElement {
public:
    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext&) override {
        ++attaches;
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }
    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        return {};
    }
    void on_detach() override {
        ++g_detaches;
    }

    int attaches = 0;
};

std::unique_ptr<element::CustomElement> make_quiet() {
    return std::make_unique<QuietElement>();
}

element::ElementManifest quiet_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Quiet";
    manifest.cpp_class = "app::Quiet";
    manifest.source = "ui/elements/Quiet.cpp";
    manifest.props = {
        {"value", element::PropType::Float, element::PropertyValue::floating(0.0), 0.0, 1.0}};
    manifest.shaders = {"quiet"};
    manifest.pipeline_shader = "quiet";
    return manifest;
}

void test_hooks_compiled_out() {
    element::ElementManifest manifest = quiet_manifest();
    element::ElementRegistry registry;
    check(registry.register_element("Quiet", &make_quiet), "factory registers");
    element::testing::FakeContext fake{manifest};
    element::ElementHost host{registry};
    check(host.attach(manifest, fake.context()).has_value(), "attach succeeds");
    check(host.state() == element::ElementState::Attached, "attached after on_attach");
    auto* element = static_cast<QuietElement*>(host.instance());
    check(element != nullptr && element->attaches == 1, "the quiet element attached once");

    const auto result = host.test_command("set_value", {});
    check(!result.has_value(), "test_command is refused in a hooks-off build");
    if (!result.has_value()) {
        check(result.error().code == "TESSERA_ELEMENT_TEST_HOOKS_DISABLED",
              "the refusal carries the named hooks-disabled code");
        check(!result.error().message.empty(), "the refusal explains the build option");
    }
    check(host.state() == element::ElementState::Attached,
          "a refused test command never disables or detaches the element");
    check(host.is_attached() && host.instance() != nullptr, "the instance stays live");

    // Parked and attached both take the compiled-out path; detach still runs cleanly.
    check(host.park().has_value(), "park succeeds");
    const auto parked = host.test_command("set_value", {});
    check(!parked.has_value() && parked.error().code == "TESSERA_ELEMENT_TEST_HOOKS_DISABLED",
          "parked test_command is refused with the same code");
    check(host.detach().has_value(), "detach succeeds");
    // The host destroyed the instance, so the count lives outside it.
    check(g_detaches == 1, "on_detach ran once");
    const auto detached = host.test_command("set_value", {});
    check(!detached.has_value() && detached.error().code == "TESSERA_ELEMENT_NOT_ATTACHED",
          "ordering gate still wins after detach");
}

} // namespace

int main() {
    test_hooks_compiled_out();
    if (failures != 0) {
        tessera::testing::err() << "custom_element_test_hooks_off: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "custom_element_test_hooks_off: ok\n";
    return 0;
}
