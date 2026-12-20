// SPDX-License-Identifier: MIT

#include "tessera/rendering/webgpu/error_log.hpp"

namespace tessera::rendering::webgpu {

void GpuErrorLog::record(GpuErrorKind kind, std::string_view context, std::string_view message) {
    switch (kind) {
    case GpuErrorKind::Validation:
        ++summary_.validation;
        break;
    case GpuErrorKind::OutOfMemory:
        ++summary_.out_of_memory;
        break;
    case GpuErrorKind::Internal:
        ++summary_.internal;
        break;
    case GpuErrorKind::Unknown:
        ++summary_.unknown;
        break;
    }
    if (kept_ >= kMaxMessages) {
        return;
    }
    std::string text;
    text.reserve(context.size() + 2 + message.size());
    text.append(context).append(": ").append(message);
    if (text.size() > kMaxMessageBytes) {
        text.resize(kMaxMessageBytes);
    }
    messages_[kept_++] = std::move(text);
}

std::string_view GpuErrorLog::message(std::size_t index) const {
    return index < kept_ ? std::string_view{messages_[index]} : std::string_view{};
}

void GpuErrorLog::clear() {
    summary_ = {};
    for (std::string& text : messages_) {
        text.clear();
    }
    kept_ = 0;
}

} // namespace tessera::rendering::webgpu
