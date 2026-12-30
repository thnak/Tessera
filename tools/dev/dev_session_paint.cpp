// SPDX-License-Identifier: MIT

// The session's pixels and pointer: PNG screenshots, the frames of a live window, and scrolling.

#include "dev_session.hpp"
#include "preview_device.hpp"
#include "scene_canvas_motion.hpp"
#include "scene_frame_painter.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>
#include <exception>
#include <fstream>
#include <system_error>

namespace tessera::dev {

namespace fs = std::filesystem;
namespace harness = tessera::harness;
namespace ui = tessera::ui;

// One screenshot between its submit and its pixels.
struct ShotJob {
    fs::path path;
    rhi::Extent2D extent;
    std::unique_ptr<rhi::RenderTarget> target;
    std::unique_ptr<rhi::Buffer> readback;
    std::unique_ptr<cli::SceneFramePainter> painter;
    std::unique_ptr<rhi::CommandList> commands;
};

namespace {

rhi::RenderTargetDesc frame_desc(rhi::Extent2D extent, rhi::TextureFormat format) {
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    desc.format = format;
    desc.clear_color = cli::scene_frame_clear_color();
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    return desc;
}

std::string write_png(const ShotJob& job) {
    harness::RgbaImage image;
    image.width = job.extent.width;
    image.height = job.extent.height;
    image.rgba.resize(static_cast<std::size_t>(image.width) * image.height * 4);
    try {
        job.readback->read(image.rgba.data(), image.rgba.size());
    } catch (const std::exception& failure) {
        return std::string("screenshot: readback failed: ") + failure.what();
    }
    const auto encoded = harness::encode_png(image);
    if (!encoded) {
        return encoded.error().message;
    }
    std::error_code ignored;
    if (job.path.has_parent_path()) {
        fs::create_directories(job.path.parent_path(), ignored);
    }
    std::ofstream out(job.path, std::ios::binary | std::ios::trunc);
    out.write(encoded->data(), static_cast<std::streamsize>(encoded->size()));
    return out ? std::string() : "cannot write `" + job.path.generic_string() + "`";
}

} // namespace

std::string DevSession::record(cli::SceneFramePainter& painter, rhi::CommandList& commands,
                               const rhi::RenderTarget& target, float target_scale) {
    rhi::PipelineDesc pipeline = cli::preview_pipeline(*device_, target.format());
    return canvas_
        ->record(painter, commands, target, frame_desc(target.extent(), target.format()), pipeline,
                 text_.get(), target_scale)
        .error;
}

std::string DevSession::screenshot(const fs::path& path) {
    if (!running()) {
        return "no tree is running";
    }
    if (shot_ != nullptr) {
        return "a screenshot is already being written";
    }
    const auto scaled = [this](float logical) {
        return static_cast<std::uint32_t>(std::ceil(logical * options_.scale));
    };
    auto job = std::make_shared<ShotJob>();
    job->path = path;
    job->extent = {scaled(width_), scaled(height_)};
    const rhi::RenderTargetDesc desc = frame_desc(job->extent, rhi::TextureFormat::R8G8B8A8Unorm);
    job->target = device_->create_render_target(desc);
    rhi::BufferDesc bytes;
    bytes.size = static_cast<std::size_t>(job->extent.width) * job->extent.height * 4;
    bytes.usage = rhi::BufferUsage::Readback;
    job->readback = device_->create_buffer(bytes);
    job->painter = std::make_unique<cli::SceneFramePainter>(*device_);
    job->commands = device_->create_command_list();
    if (job->target == nullptr || job->readback == nullptr || job->commands == nullptr) {
        return "screenshot: the device could not create the frame's objects";
    }
    (void)canvas_->animate(clock_);
    (void)canvas_->preview()->run_animation_handlers();
    if (const std::string failure = record(*job->painter, *job->commands, *job->target);
        !failure.empty()) {
        return failure;
    }
    try {
        job->commands->copy_target_to_buffer(*job->target, *job->readback);
        job->commands->submit_async();
    } catch (const std::exception& failure) {
        return std::string("screenshot: ") + failure.what();
    }
    shot_ = std::move(job);
    if (options_.live) {
        return {};
    }
    // No window to keep responsive: wait here, a bounded time.
    if (!shot_->commands->wait(10'000)) {
        shot_.reset();
        return "screenshot: the GPU did not answer in 10 s";
    }
    return *poll_screenshot();
}

std::optional<std::string> DevSession::poll_screenshot() {
    if (shot_ == nullptr || !shot_->commands->is_complete()) {
        return std::nullopt;
    }
    std::string failure = write_png(*shot_);
    shot_.reset();
    return failure;
}

ui::Node* DevSession::node_under(float x, float y) {
    if (!running()) {
        return nullptr;
    }
    const cli::CanvasPickResult picked = canvas_->pick(x, y);
    cli::PreviewSession* preview = canvas_->preview();
    const ui::Node* node =
        picked.found ? preview->find_by_automation_id(picked.automation_id) : nullptr;
    return node != nullptr ? ui::find_node_by_id(preview->mutable_root(), node->id()) : nullptr;
}

std::string DevSession::scroll(float x, float y, float dx, float dy) {
    ui::Node* node = node_under(x, y);
    ui::Node* container = node != nullptr ? ui::scroll_target(*node) : nullptr;
    if (container == nullptr) {
        return "nothing scrolls there";
    }
    if (!ui::scroll_by(*container, dx, dy)) {
        return "nothing left to scroll that way";
    }
    settle();
    return {};
}

void DevSession::wheel_input(float x, float y, float wheel_x, float wheel_y) {
    if (ui::Node* node = node_under(x, y); node != nullptr) {
        (void)ui::apply_wheel_scroll(*node, wheel_x, wheel_y);
        settle();
    }
}

void DevSession::pointer_input(cli::PreviewInput::Kind kind, float x, float y, std::uint32_t button,
                               bool shift) {
    if (!running()) {
        return;
    }
    (void)canvas_->pointer(kind, x, y, button, shift);
    if (kind == cli::PreviewInput::Kind::PointerMove) {
        sync_services(); // a hover handler may have changed state
    } else {
        settle();
    }
}

void DevSession::key_input(cli::PreviewInput::Kind kind, std::uint32_t key, std::uint32_t modifiers,
                           bool repeat) {
    if (running()) {
        (void)canvas_->key(kind, key, modifiers, repeat);
        settle();
    }
}

void DevSession::text_input(cli::PreviewInput::Kind kind, std::string_view text) {
    if (running()) {
        (void)canvas_->text(kind, text);
        settle();
    }
}

} // namespace tessera::dev
