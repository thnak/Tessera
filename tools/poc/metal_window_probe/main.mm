// SPDX-License-Identifier: MIT

// Metal window probe: presents real frames through the Metal backend's CAMetalLayer swapchain.
//
// The conformance suite opens no window, so the swapchain path (acquire, record, presentDrawable:,
// present) is otherwise never run. This tool opens an NSWindow, creates the swapchain on its view
// and presents frames in one of three modes:
//
//   clear     a render pass that only clears, with a colour that changes per frame
//   triangle  the fullscreen "storage_probe" program, which draws a colour read from a storage
//             buffer
//   blit      renders to an offscreen target, then blit_target into the swapchain image
//
// It exits non-zero when any acquire, present or recording step fails. It does not read pixels
// back: run it with --hold and inspect the window from outside (see
// docs/guides/metal-on-windows-wsm.md).
// It needs a window server session, so it is not a ctest entry.

#import <AppKit/AppKit.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <string>

#include "tessera/rendering/metal/metal_device.hpp"
#include "tessera/rendering/metal/metal_shader_registry.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/swapchain.hpp"

namespace rhi = tessera::rendering::rhi;
namespace metal = tessera::rendering::metal;

namespace {

enum class Mode { Clear, Triangle, Blit };

struct Options {
    Mode mode = Mode::Clear;
    int frames = 120;
    double hold_seconds = 0.0;
};

constexpr rhi::TextureFormat kFormat = rhi::TextureFormat::B8G8R8A8Unorm;
constexpr std::array<float, 4> kTriangleColor = {0.25f, 0.5f, 0.75f, 1.0f};

bool parse(int argc, char** argv, Options& out) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--mode" && i + 1 < argc) {
            const std::string value = argv[++i];
            if (value == "clear") {
                out.mode = Mode::Clear;
            } else if (value == "triangle") {
                out.mode = Mode::Triangle;
            } else if (value == "blit") {
                out.mode = Mode::Blit;
            } else {
                return false;
            }
        } else if (arg == "--frames" && i + 1 < argc) {
            out.frames = std::atoi(argv[++i]);
        } else if (arg == "--hold" && i + 1 < argc) {
            out.hold_seconds = std::atof(argv[++i]);
        } else {
            return false;
        }
    }
    return out.frames > 0;
}

void pump(double seconds) {
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fprintf(stderr, "usage: metal_window_probe [--mode clear|triangle|blit] [--frames N] "
                             "[--hold SECONDS]\n");
        return 64;
    }

    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSWindow* window = [[NSWindow alloc]
            initWithContentRect:NSMakeRect(80, 80, 480, 320)
                      styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                        backing:NSBackingStoreBuffered
                          defer:NO];
        window.title = @"tessera-metal-probe";
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        NSView* view = window.contentView;
        const NSSize size = view.bounds.size;

        std::unique_ptr<rhi::Device> device;
        try {
            rhi::DeviceDesc device_desc;
            device_desc.backend = rhi::Backend::Metal;
            device = metal::create_metal_device(device_desc);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "no Metal device: %s\n", error.what());
            return 2;
        }

        rhi::SwapchainDesc swap_desc;
        swap_desc.extent = {static_cast<std::uint32_t>(size.width),
                            static_cast<std::uint32_t>(size.height)};
        swap_desc.format = kFormat;
        swap_desc.image_count = 3;
        swap_desc.native_window = (__bridge void*)view;
        auto created = device->create_swapchain(swap_desc);
        if (!created) {
            std::fprintf(stderr, "create_swapchain failed (%d)\n",
                         static_cast<int>(created.error()));
            return 2;
        }
        rhi::Swapchain& swapchain = **created;

        std::unique_ptr<rhi::Pipeline> pipeline;
        std::unique_ptr<rhi::Buffer> color_buffer;
        std::unique_ptr<rhi::RenderTarget> offscreen;
        try {
            if (options.mode == Mode::Triangle) {
                if (metal::find_msl_program(metal::kStorageProbeShaderId) == nullptr) {
                    std::fprintf(stderr,
                                 "no storage_probe MSL: configure with TESSERA_SHADER_CROSS=ON\n");
                    return 2;
                }
                rhi::PipelineDesc pipeline_desc;
                pipeline_desc.shader_id = metal::kStorageProbeShaderId;
                pipeline_desc.storage_buffer = true;
                pipeline_desc.color_format = kFormat;
                pipeline_desc.blend = rhi::BlendMode::None;
                pipeline = device->create_pipeline(pipeline_desc);
                color_buffer =
                    device->create_buffer({sizeof(kTriangleColor), rhi::BufferUsage::Storage});
                color_buffer->write(kTriangleColor.data(), sizeof(kTriangleColor));
            } else if (options.mode == Mode::Blit) {
                rhi::RenderTargetDesc target_desc;
                target_desc.extent = swapchain.extent();
                target_desc.format = kFormat;
                offscreen = device->create_render_target(target_desc);
            }
        } catch (const std::exception& error) {
            std::fprintf(stderr, "setup failed: %s\n", error.what());
            return 2;
        }

        int presented = 0;
        int timeouts = 0;
        int failures = 0;
        for (int frame = 0; frame < options.frames; ++frame) {
            pump(0.016);
            const auto image = swapchain.acquire_next_image(100);
            if (!image) {
                if (image.error() == rhi::SwapchainError::Timeout) {
                    ++timeouts;
                } else {
                    ++failures;
                    std::fprintf(stderr, "acquire failed (%d) at frame %d\n",
                                 static_cast<int>(image.error()), frame);
                }
                continue;
            }
            try {
                rhi::RenderTargetDesc pass;
                pass.extent = swapchain.extent();
                pass.format = kFormat;
                const float t = static_cast<float>(frame % 60) / 60.0f;
                pass.clear_color = {0.9f * t, 0.2f, 1.0f - t, 1.0f};
                auto commands = device->create_command_list();
                rhi::RenderTarget& target = *swapchain.image_target(*image);
                const rhi::Viewport viewport{0.0f, 0.0f, static_cast<float>(pass.extent.width),
                                             static_cast<float>(pass.extent.height), 0.0f, 1.0f};
                const rhi::Scissor scissor{0, 0, pass.extent.width, pass.extent.height};
                switch (options.mode) {
                case Mode::Clear:
                    commands->begin_render_pass(target, pass);
                    commands->end_render_pass();
                    break;
                case Mode::Triangle:
                    commands->begin_render_pass(target, pass);
                    commands->bind_pipeline(*pipeline);
                    commands->bind_storage_buffer(1, *color_buffer);
                    commands->set_viewport(viewport);
                    commands->set_scissor(scissor);
                    commands->draw(3);
                    commands->end_render_pass();
                    break;
                case Mode::Blit:
                    commands->begin_render_pass(*offscreen, pass);
                    commands->end_render_pass();
                    commands->blit_target(*offscreen, target, rhi::Filter::Nearest);
                    break;
                }
                commands->submit_async();
                const auto result = swapchain.present(*image);
                if (result) {
                    ++presented;
                } else {
                    ++failures;
                    std::fprintf(stderr, "present failed (%d) at frame %d\n",
                                 static_cast<int>(result.error()), frame);
                }
            } catch (const std::exception& error) {
                ++failures;
                std::fprintf(stderr, "frame %d threw: %s\n", frame, error.what());
                break;
            }
        }

        const char* mode_name = options.mode == Mode::Clear      ? "clear"
                                : options.mode == Mode::Triangle ? "triangle"
                                                                 : "blit";
        std::printf("mode=%s frames=%d presented=%d timeouts=%d failures=%d device_status=%d\n",
                    mode_name, options.frames, presented, timeouts, failures,
                    static_cast<int>(device->status()));
        std::fflush(stdout);
        if (options.hold_seconds > 0.0) {
            pump(options.hold_seconds);
        }
        return failures == 0 && presented > 0 ? 0 : 1;
    }
}
