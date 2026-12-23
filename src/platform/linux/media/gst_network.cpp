// SPDX-License-Identifier: MIT

#include "gst_network.hpp"

#include <algorithm>
#include <future>
#include <string>
#include <utility>

namespace tessera::platform::gstreamer {
namespace {

// A demuxer that names no length (`-1`) or a huge one gets this much.
constexpr std::size_t kMaxRead = 512 * 1024;

using ui::media::MediaByteSource;

} // namespace

std::expected<std::unique_ptr<NetworkFeed>, ui::media::MediaError>
NetworkFeed::open(std::shared_ptr<MediaByteSource> bytes) {
    auto answer = std::make_shared<std::promise<MediaByteSource::InfoResult>>();
    std::future<MediaByteSource::InfoResult> pending = answer->get_future();
    bytes->open([answer](MediaByteSource::InfoResult info) { answer->set_value(std::move(info)); });
    MediaByteSource::InfoResult info = pending.get();
    if (!info) {
        return std::unexpected(std::move(info.error()));
    }
    return std::unique_ptr<NetworkFeed>(new NetworkFeed(std::move(bytes), info->length));
}

void NetworkFeed::connect(const GstApi& api, GstAppSrc* source) {
    api_ = &api;
    offset_ = 0;
    api.gst_app_src_set_size(source, static_cast<gint64>(length_));
    api.gst_app_src_set_stream_type(source, GST_APP_STREAM_TYPE_RANDOM_ACCESS);
    GstAppSrcCallbacks callbacks{};
    callbacks.need_data = [](GstAppSrc* from, guint length, gpointer self) {
        static_cast<NetworkFeed*>(self)->push(from, length);
    };
    callbacks.seek_data = [](GstAppSrc*, guint64 offset, gpointer self) -> gboolean {
        auto* const feed = static_cast<NetworkFeed*>(self);
        const std::lock_guard lock(feed->mutex_);
        feed->offset_ = offset;
        return TRUE;
    };
    api.gst_app_src_set_callbacks(source, &callbacks, this, nullptr);
}

std::optional<ui::media::MediaError> NetworkFeed::error() const {
    const std::lock_guard lock(mutex_);
    return error_;
}

void NetworkFeed::push(GstAppSrc* source, std::size_t wanted) {
    std::uint64_t offset = 0;
    {
        const std::lock_guard lock(mutex_);
        offset = offset_;
    }
    const std::uint64_t left = offset < length_ ? length_ - offset : 0;
    const auto size =
        static_cast<std::size_t>(std::min<std::uint64_t>(std::min(wanted, kMaxRead), left));
    std::string data;
    // A source may answer with less than asked before its end; a pull needs the whole range.
    while (data.size() < size) {
        auto answer = std::make_shared<std::promise<MediaByteSource::ReadResult>>();
        std::future<MediaByteSource::ReadResult> pending = answer->get_future();
        bytes_->read(
            offset + data.size(), size - data.size(),
            [answer](MediaByteSource::ReadResult result) { answer->set_value(std::move(result)); });
        MediaByteSource::ReadResult read = pending.get();
        if (!read) {
            const std::lock_guard lock(mutex_);
            if (!error_) {
                error_ = std::move(read.error());
            }
            data.clear();
            break;
        }
        if (read->empty()) {
            break;
        }
        data.append(*read, 0, size - data.size());
    }
    if (data.empty()) {
        (void)api_->gst_app_src_end_of_stream(source);
        return;
    }
    GstBuffer* const buffer = api_->gst_buffer_new_allocate(nullptr, data.size(), nullptr);
    if (buffer == nullptr) {
        (void)api_->gst_app_src_end_of_stream(source);
        return;
    }
    (void)api_->gst_buffer_fill(buffer, 0, data.data(), data.size());
    GST_BUFFER_OFFSET(buffer) = offset;
    {
        const std::lock_guard lock(mutex_);
        offset_ = offset + data.size();
    }
    (void)api_->gst_app_src_push_buffer(source, buffer); // takes the buffer
}

} // namespace tessera::platform::gstreamer
