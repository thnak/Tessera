// SPDX-License-Identifier: MIT

#include "tessera/frames/texture_sink.hpp"

#include <exception>

namespace tessera::frames {

namespace rhi = tessera::rendering::rhi;

TextureSink::TextureSink(rhi::Device& device, FrameSource& source, TextureSinkConfig config)
    : device_(&device),
      source_(&source),
      filter_(config.filter),
      upload_(config.upload),
      uploader_(device, config.upload),
      mailbox_(config.drop, config.wake, config.wake_context) {
    (void)source.subscribe(mailbox_);
}

TextureSink::~TextureSink() {
    source_->unsubscribe(mailbox_);
}

bool TextureSink::fits(const ImageDesc& desc, rhi::TextureFormat format) const noexcept {
    return texture_ != nullptr && texture_->extent().width == desc.width &&
           texture_->extent().height == desc.height && texture_->format() == format;
}

void TextureSink::start_upload() {
    if (ImageHandle next = mailbox_.take()) {
        superseded_ += held_ ? 1U : 0U;
        held_ = std::move(next);
    }
    if (!held_ || !uploader_.has_free_slot()) {
        return;
    }
    const ImageDesc desc = held_.desc();
    const std::optional<rhi::TextureFormat> format = destination_format(*device_, desc, upload_);
    if (!format) {
        ++refused_;
        held_.reset();
        return;
    }
    if (!fits(desc, *format)) {
        if (!uploader_.idle()) {
            return; // the old texture still has copies pending
        }
        try {
            rhi::TextureDesc texture;
            texture.extent = {desc.width, desc.height};
            texture.format = *format;
            texture.filter = filter_;
            auto created = device_->create_texture(texture);
            previous_ = std::move(texture_);
            texture_ = std::move(created);
        } catch (const std::exception&) {
            device_->report_allocation_failure();
            ++refused_; // larger than one texture until tiling lands (issue #1835)
            held_.reset();
            return;
        }
    }
    if (uploader_.begin(std::move(held_), *texture_) != UploadStatus::Started) {
        ++refused_;
    }
}

bool TextureSink::pump(double now_s) {
    uploader_.poll(now_s);
    std::uint32_t updated = uploader_.submit(); // copies a worker finished since the last tick
    start_upload();
    updated += uploader_.submit();
    unpresented_ = unpresented_ || updated != 0;
    return updated != 0;
}

void TextureSink::presented(double now_s) noexcept {
    if (unpresented_) {
        unpresented_ = false;
        present_latency_s_ = now_s - uploader_.submitted_meta().source_time_s;
    }
}

bool TextureSink::busy() const noexcept {
    return static_cast<bool>(held_) || mailbox_.pending() || !uploader_.idle();
}

TextureSinkStats TextureSink::stats() const noexcept {
    return {uploader_.stats(), mailbox_.offered(), mailbox_.dropped() + superseded_, refused_,
            present_latency_s_};
}

} // namespace tessera::frames
