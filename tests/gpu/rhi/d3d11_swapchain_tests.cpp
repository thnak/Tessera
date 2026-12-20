// SPDX-License-Identifier: MIT
//
// The Direct3D 11 swapchain (ADR-150 slice 4) on a real Win32 window: acquire, draw, present, copy
// a frame target into the image, resize through OutOfDate, and the refusals. A host without a D3D11
// device or a window station prints a skip line and exits 0.

#include "d3d11_test_support.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace {

using namespace d3d11_test;

// A plain STATIC-class window is enough for DXGI; it is never shown.
HWND make_window(int width, int height) {
    return CreateWindowExW(0, L"STATIC", L"d3d11 swapchain test", WS_OVERLAPPEDWINDOW, 0, 0, width,
                           height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void test_refusals(rhi::Device& device) {
    rhi::SwapchainDesc none;
    none.extent = {64, 64};
    expect(device.create_swapchain(none).error() == rhi::SwapchainError::NotSupported,
           "a swapchain needs a window");
}

void test_present(rhi::Device& device, HWND window) {
    rhi::SwapchainDesc desc;
    desc.extent = {128, 96};
    desc.native_window = window;
    desc.format = rhi::TextureFormat::B8G8R8A8Unorm;
    auto created = device.create_swapchain(desc);
    if (!created.has_value()) {
        std::cout << "d3d11_swapchain: skipped (the window cannot present)\n";
        return;
    }
    rhi::Swapchain& chain = **created;
    expect(chain.extent().width == 128 && chain.extent().height == 96 &&
               chain.format() == rhi::TextureFormat::B8G8R8A8Unorm && chain.image_count() >= 1,
           "the swapchain reports what was asked");
    expect(chain.supports_copy_present() &&
               chain.supports_scaled_present() == !d3d11::d3d11_shader_ids().empty() &&
               chain.alpha_mode() == rhi::SwapchainAlphaMode::Opaque,
           "capabilities: copy present yes, scaled present with the blit program, alpha no");

    rhi::RenderTargetDesc pass;
    pass.extent = chain.extent();
    pass.format = chain.format();
    for (int frame = 0; frame < 4; ++frame) {
        const auto image = chain.acquire_next_image(1000);
        expect(image.has_value(), "a frame acquires an image");
        if (!image.has_value()) {
            return;
        }
        rhi::RenderTarget* target = chain.image_target(*image);
        expect(target != nullptr && target->presentable(), "the image is a presentable target");
        pass.clear_color = {0.0f, static_cast<float>(frame) / 4.0f, 1.0f, 1.0f};
        auto list = device.create_command_list();
        list->begin_render_pass(*target, pass);
        list->end_render_pass();
        list->submit_async();
        expect(chain.present(*image).has_value(), "a frame presents");
    }
    expect(chain.present(0).error() == rhi::SwapchainError::OutOfDate,
           "presenting an image that is not acquired is refused");

    // Copying a frame target into the image is the persistent-frame path (copy present).
    rhi::RenderTargetDesc frame_desc;
    frame_desc.extent = chain.extent();
    frame_desc.format = chain.format();
    frame_desc.clear_color = {1, 0, 0, 1};
    auto frame_target = device.create_render_target(frame_desc);
    {
        auto list = device.create_command_list();
        list->begin_render_pass(*frame_target, frame_desc);
        list->end_render_pass();
        list->submit();
    }
    const auto image = chain.acquire_next_image(1000);
    expect(image.has_value(), "acquire before the copy");
    if (image.has_value()) {
        auto list = device.create_command_list();
        list->copy_target_region(*frame_target, {0, 0, 128, 96}, *chain.image_target(*image));
        expect(throws<std::invalid_argument>([&] {
                   list->copy_target_region(*chain.image_target(*image), {0, 0, 8, 8},
                                            *frame_target);
               }),
               "a swapchain image is not a copy source");
        list->submit();
        expect(chain.present(*image).has_value(), "the copied frame presents");
    }

    // Resize: the next acquire reports OutOfDate and adopts the pending extent.
    chain.resize({160, 120});
    const auto stale = chain.acquire_next_image(1000);
    expect(!stale.has_value() && stale.error() == rhi::SwapchainError::OutOfDate,
           "a resize is reported as OutOfDate once");
    expect(chain.extent().width == 160 && chain.extent().height == 120,
           "the pending extent is adopted");
    const auto fresh = chain.acquire_next_image(1000);
    expect(fresh.has_value() && chain.image_target(*fresh) != nullptr &&
               chain.image_target(*fresh)->extent().width == 160,
           "after the resize the new image has the new extent");
    if (fresh.has_value()) {
        expect(chain.present(*fresh).has_value(), "the resized frame presents");
    }
}

} // namespace

int main() {
    auto device = open_device_or_skip();
    if (device == nullptr) {
        return 0;
    }
    HWND window = make_window(160, 120);
    if (window == nullptr) {
        std::cout << "d3d11_swapchain: skipped (no window station)\n";
        return 0;
    }
    test_refusals(*device);
    test_present(*device, window);
    DestroyWindow(window);
    if (failures != 0) {
        tessera::testing::err() << "d3d11_swapchain: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "d3d11_swapchain: ok\n";
    return 0;
}
