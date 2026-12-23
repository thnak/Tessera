// SPDX-License-Identifier: MIT
//
// Multi-window (issue #228, docs/design/multi-window.md): two windows present through one shared
// `WindowDevice`, closing one leaves the other running, and a resize or DPI change of one does not
// relayout the other.
//
// The test runs on whatever device the lane has. On a machine with no presentation surface the
// hosts report `available() == false` and the test prints `skipped`, which the CTest entry turns
// into a skip rather than a pass - a lane without a window backend proves nothing about this
// behaviour.
//
// What it asserts, and why each one is the acceptance rather than a proxy for it:
//
//   * **one device**: the public `WindowHost::device()` returns the same object for both windows.
//     Before this slice each host created its own, so this is the refactor's whole point. The
//     seam is public since #1703 (the test-hooks `device_for_testing()` dereferences the same
//     pointer and is asserted equal below).
//   * **one renderer and one text stack**: the group reports a single presentation, and both
//   windows
//     draw through it. A second renderer would mean a second vertex ring and a second glyph atlas.
//   * **closing one leaves the other**: the surviving window still presents after its sibling is
//     destroyed, which is what proves the shared caches are not owned by a window.
//   * **resize isolation**: a metrics change on one window moves only that window's layout. The
//     other window's root keeps its own size, which is what "does not relayout the other" means.

#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

// setenv/unsetenv do not exist on MSVC; a null value unsets.
void set_env(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value != nullptr ? value : "");
#else
    if (value != nullptr) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
#endif
}

using tessera::app::WindowDevice;
using tessera::app::WindowDeviceOptions;
using tessera::app::WindowHost;
using tessera::app::WindowOptions;
using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::style::compile_stylesheet;

int g_failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_multi: " << message << "\n";
        ++g_failures;
    }
    return condition;
}

// A root with one text label, so a frame has something to paint and the text stack is exercised.
std::unique_ptr<Node> make_root(std::uint64_t id, std::string text) {
    auto root = std::make_unique<Node>(id);
    auto label = std::make_unique<Node>(id + 1);
    label->set_element_kind("Text");
    PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = std::move(text);
    label->set_paint_data(std::move(data));
    root->add_child(std::move(label));
    return root;
}

WindowOptions window_options(std::string title, std::uint32_t width, std::uint32_t height) {
    WindowOptions options;
    options.title = std::move(title);
    options.width = width;
    options.height = height;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    return options;
}

void test_null_backend_shares_one_device() {
    // The acceptance's "on the Null RHI" half. The null backend records commands instead of
    // presenting, so it needs no surface and this case runs on a headless lane. What it proves is
    // the *device sharing* contract: two hosts created against one group see the same device
    // object, the group counts both, and closing one detaches without destroying the device.
    //
    // It deliberately does not assert a presented frame: the pipeline factories are
    // Vulkan-specific, so a null-backend group reports `available()` and then fails
    // `ensure_presentation` with a diagnostic rather than pretending to present. That split is
    // stated in `create_device`'s comment and is why the presentation half of this suite needs a
    // real device.
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    device_options.backend = tessera::rendering::rhi::Backend::Null;
    WindowDevice group(device_options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no null device)\n";
        return;
    }
    expect(group.device_or_null() != nullptr, "the null group has a device");

    auto first_root = make_root(1, "first");
    auto second_root = make_root(10, "second");
    WindowHost first(*first_root, compile_stylesheet("Text { font-size: 16px; }"),
                     window_options("first", 320, 200), group);
    WindowHost second(*second_root, compile_stylesheet("Text { font-size: 16px; }"),
                      window_options("second", 400, 260), group);

    // The device is shared even when the presentation cannot be built: this is the assertion the
    // null lane exists for. The public seam (#1703) and the test-hooks accessor must name the
    // same object, so hosted content built on either lands on the one group device.
    expect(first.device() == second.device(),
           "both null-backend windows share one device through WindowHost::device()");
    expect(first.device() == group.device_or_null(), "the windows' device is the group's device");
#if defined(TESSERA_VULKAN_TEST_HOOKS)
    expect(first.device() == &first.device_for_testing(),
           "the public device seam and the test-hooks accessor name the same device");
#endif
    expect(group.window_count() == 2, "the null group counts both windows");
}

void test_a_window_joins_a_group_that_already_has_a_wake() {
    // Regression: the group joined the new window to its wake from inside the host's constructor,
    // before the host could answer `window()`, and crashed. The notes sample hit it.
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    WindowDevice group(device_options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no usable device)\n";
        return;
    }
    tessera::runtime::CompletionQueue completions;
    group.loop().set_completion_queue(&completions);
    group.set_completion_wake(&completions);
    auto root = make_root(1, "woken");
    WindowHost host(*root, compile_stylesheet("Text { font-size: 16px; }"),
                    window_options("woken", 320, 200), group);
    expect(group.window_count() == (host.available() ? 1U : 0U),
           "a window built after the wake registers once");
    group.set_completion_wake(nullptr);
    group.loop().set_completion_queue(nullptr);
}

void test_two_windows_share_one_device() {
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    WindowDevice group(device_options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no usable device)\n";
        return;
    }

    auto first_root = make_root(1, "first window");
    auto second_root = make_root(10, "second window");
    WindowHost first(*first_root, compile_stylesheet("Text { font-size: 16px; }"),
                     window_options("first", 320, 200), group);
    WindowHost second(*second_root, compile_stylesheet("Text { font-size: 16px; }"),
                      window_options("second", 400, 260), group);

    if (!first.available() || !second.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no presentation surface)\n";
        return;
    }

    // The acceptance's first clause: one device, not two.
    expect(first.device() == second.device(), "both windows present through the same device");
    expect(first.device() == group.device_or_null(), "the windows' device is the group's device");
    expect(group.window_count() == 2, "the group counts both windows");
    expect(group.has_presentation(), "the group created one shared presentation");

    // Both windows present. A shared renderer with a per-window slot gate must let each one paint.
    const auto first_stats = first.run(2);
    const auto second_stats = second.run(2);
    expect(first_stats.available, "the first window is available");
    expect(second_stats.available, "the second window is available");
    expect(first_stats.presented > 0, "the first window presented a frame");
    expect(second_stats.presented > 0, "the second window presented a frame");
    // The run reports memory: the OS answers on every lane this test runs on, and a window that
    // presented holds at least its glyph atlas or vertex buffer in the allocator's accounting.
    expect(first_stats.process_memory.valid && first_stats.process_memory.resident_bytes > 0,
           "a run reports the process's resident memory");
    expect(first_stats.gpu_memory.block_bytes >= first_stats.gpu_memory.allocation_bytes,
           "the allocator's blocks cover its allocations");
}

void test_closing_one_leaves_the_other() {
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    WindowDevice group(device_options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no usable device)\n";
        return;
    }

    auto survivor_root = make_root(1, "survivor");
    WindowHost survivor(*survivor_root, compile_stylesheet("Text { font-size: 16px; }"),
                        window_options("survivor", 320, 200), group);
    if (!survivor.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no presentation surface)\n";
        return;
    }
    expect(survivor.run(1).presented > 0, "the survivor presented before the sibling existed");

    {
        auto doomed_root = make_root(10, "doomed");
        WindowHost doomed(*doomed_root, compile_stylesheet("Text { font-size: 16px; }"),
                          window_options("doomed", 320, 200), group);
        expect(doomed.available(), "the second window is available");
        expect(group.window_count() == 2, "both windows are attached");
        expect(doomed.run(1).presented > 0, "the second window presented");
    }
    // The sibling is gone; the group and its caches must still be there.
    expect(group.window_count() == 1, "the closed window detached from the group");
    expect(group.has_presentation(), "the shared presentation survived the close");
    expect(survivor.run(2).presented > 0, "the survivor still presents after its sibling closed");
}

void test_resize_does_not_relayout_the_other() {
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    WindowDevice group(device_options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no usable device)\n";
        return;
    }

    auto first_root = make_root(1, "first");
    auto second_root = make_root(10, "second");
    WindowHost first(*first_root, compile_stylesheet("Text { font-size: 16px; }"),
                     window_options("first", 320, 200), group);
    WindowHost second(*second_root, compile_stylesheet("Text { font-size: 16px; }"),
                      window_options("second", 400, 260), group);
    if (!first.available() || !second.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no presentation surface)\n";
        return;
    }
    (void)first.run(1);
    (void)second.run(1);

    const float second_width_before = second_root->bounds().width;
    const float second_height_before = second_root->bounds().height;

    // Resize only the first window, through the same seam a platform resize uses.
    tessera::hal::WindowMetrics metrics = first.window()->metrics();
    metrics.logical_width = 640;
    metrics.logical_height = 400;
    metrics.physical_width = 640;
    metrics.physical_height = 400;
    first.apply_metrics(metrics);
    (void)first.run(1);

    // The first window re-laid out at its new size...
    expect(first_root->bounds().width > 320.0f, "the resized window re-laid out at its new width");
    // ...and the second did not move at all.
    expect(second_root->bounds().width == second_width_before,
           "the other window's width did not change");
    expect(second_root->bounds().height == second_height_before,
           "the other window's height did not change");
}

void test_a_second_window_adopts_the_group_rate() {
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    WindowDevice group(device_options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no usable device)\n";
        return;
    }

    auto first_root = make_root(1, "first");
    WindowOptions first_options = window_options("first", 320, 200);
    first_options.max_fps = 30.0;
    WindowHost first(*first_root, compile_stylesheet("Text { font-size: 16px; }"), first_options,
                     group);
    if (!first.available()) {
        tessera::testing::out() << "app_window_multi: skipped (no presentation surface)\n";
        return;
    }
    const double rate_after_first = group.pacer().interval_seconds();

    // A second window with a different cap must not reset the app's pacing: one app presents at one
    // rate (docs/design/multi-window.md section 5).
    auto second_root = make_root(10, "second");
    WindowOptions second_options = window_options("second", 320, 200);
    second_options.max_fps = 120.0;
    WindowHost second(*second_root, compile_stylesheet("Text { font-size: 16px; }"), second_options,
                      group);
    expect(group.pacer().interval_seconds() == rate_after_first,
           "a second window does not reset the group's pacing");
}

void test_single_window_host_exposes_its_owned_device() {
    // Issue #1703: the single-window constructor builds a private group the caller never names,
    // so `WindowHost::device()` is the only way hosted content (a ChartSurface in a node) can
    // reach the device in window mode. The private group is always Vulkan, so availability
    // decides the branch: with a device the accessor must return it (and hosted content must be
    // able to allocate on it), without one it must answer nullptr rather than dereferencing the
    // empty group. The shared-device half on the null backend is
    // `test_null_backend_shares_one_device`.
    WindowDeviceOptions probe_options;
    probe_options.font_path = TESSERA_TEST_FONT;
    probe_options.blocking_font_load = true;
    probe_options.backend = tessera::rendering::rhi::Backend::Vulkan;
    WindowDevice probe(probe_options);
    auto root = make_root(1, "single");
    WindowHost host(*root, compile_stylesheet("Text { font-size: 16px; }"),
                    window_options("single", 320, 200));
    if (!probe.available()) {
        expect(host.device() == nullptr,
               "a single-window host with no usable device exposes nullptr");
        return;
    }
    expect(host.device() != nullptr,
           "a single-window host exposes its privately owned group's device");
    expect(host.device() == host.device(), "the exposed device is stable across reads");
    // Hosted content must be able to allocate on the borrowed device without waiting.
    const auto texture = host.device()->create_texture(tessera::rendering::rhi::TextureDesc{
        .extent = {4, 4}, .format = tessera::rendering::rhi::TextureFormat::R8G8B8A8Unorm});
    expect(texture != nullptr, "hosted content can create a texture on the exposed device");
}

void test_unavailable_group_device_is_null() {
    // The nullptr half of the contract: a group whose backend cannot be created reports no
    // device, and a window built on it must answer nullptr (never dereference the empty group),
    // so the caller can skip its hosted content. Vulkan with no ICD is the deterministic
    // unavailable case: instance creation fails and the factory reports nullptr. Where a
    // driver exists the case is genuinely unavailable to prove, so it skips rather than asserts
    // a falsehood.
#ifdef _WIN32
    // MSVC deprecates std::getenv (C4996 is fatal here); _dupenv_s is its bounds-checked form.
    char* saved_buffer = nullptr;
    std::size_t saved_size = 0;
    const bool has_saved =
        _dupenv_s(&saved_buffer, &saved_size, "VK_ICD_FILENAMES") == 0 && saved_buffer != nullptr;
    const std::string saved_value = has_saved ? saved_buffer : "";
    std::free(saved_buffer);
    const char* saved = has_saved ? saved_value.c_str() : nullptr;
#else
    const char* saved = std::getenv("VK_ICD_FILENAMES");
    const std::string saved_value = saved != nullptr ? saved : "";
#endif
    set_env("VK_ICD_FILENAMES", "/nonexistent/tessera-no-such-icd.json");
    WindowDeviceOptions device_options;
    device_options.font_path = TESSERA_TEST_FONT;
    device_options.blocking_font_load = true;
    device_options.backend = tessera::rendering::rhi::Backend::Vulkan;
    WindowDevice group(device_options);
    if (saved != nullptr) {
        set_env("VK_ICD_FILENAMES", saved_value.c_str());
    } else {
        set_env("VK_ICD_FILENAMES", nullptr);
    }
    if (group.available()) {
        tessera::testing::out()
            << "app_window_multi: skipped (a Vulkan device exists despite the bogus ICD)\n";
        return;
    }
    expect(group.device_or_null() == nullptr, "an unavailable group has no device");
    auto root = make_root(1, "unavailable");
    WindowHost host(*root, compile_stylesheet("Text { font-size: 16px; }"),
                    window_options("unavailable", 320, 200), group);
    expect(host.device() == nullptr, "a window on an unavailable group exposes no device");
    expect(!host.available(), "a window on an unavailable group is not available");
}

} // namespace

int main() {
    test_null_backend_shares_one_device();
    test_a_window_joins_a_group_that_already_has_a_wake();
    test_two_windows_share_one_device();
    test_closing_one_leaves_the_other();
    test_resize_does_not_relayout_the_other();
    test_a_second_window_adopts_the_group_rate();
    test_single_window_host_exposes_its_owned_device();
    test_unavailable_group_device_is_null();

    if (g_failures != 0) {
        tessera::testing::err() << "app_window_multi: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "app_window_multi: ok\n";
    return 0;
}
