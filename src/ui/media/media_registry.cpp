// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/log.hpp"
#include "tessera/ui/media/media_governor.hpp"
#include "tessera/ui/media/media_registry.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::media {
namespace {

[[nodiscard]] char lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

[[nodiscard]] std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), lower);
    return out;
}

} // namespace

MediaTypeParts parse_media_type(std::string_view type) {
    MediaTypeParts parts;
    const std::size_t semicolon = type.find(';');
    parts.mime = lowered(trim(type.substr(0, semicolon)));
    // Parameters are split at `;` outside quotes: a codec list may be quoted and contain commas.
    while (type.size() > 0 && type.find(';') != std::string_view::npos) {
        type.remove_prefix(type.find(';') + 1);
        bool quoted = false;
        std::size_t end = 0;
        while (end < type.size() && (quoted || type[end] != ';')) {
            quoted = type[end] == '"' ? !quoted : quoted;
            ++end;
        }
        const std::string_view parameter = trim(type.substr(0, end));
        type.remove_prefix(end);
        const std::size_t equals = parameter.find('=');
        if (equals == std::string_view::npos ||
            lowered(trim(parameter.substr(0, equals))) != "codecs") {
            continue;
        }
        std::string_view value = trim(parameter.substr(equals + 1));
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            value = trim(value.substr(1, value.size() - 2));
        }
        parts.codecs = std::string(value);
        break;
    }
    return parts;
}

std::expected<void, MediaRegistryError>
MediaProviderRegistry::add(std::string id, std::unique_ptr<MediaProvider> provider) {
    if (id.empty()) {
        return std::unexpected(MediaRegistryError::InvalidId);
    }
    if (provider == nullptr) {
        return std::unexpected(MediaRegistryError::MissingProvider);
    }
    if (entries_.size() == kMaxProviders) {
        return std::unexpected(MediaRegistryError::Full);
    }
    if (std::any_of(entries_.begin(), entries_.end(),
                    [&id](const Entry& entry) { return entry.id == id; })) {
        return std::unexpected(MediaRegistryError::DuplicateId);
    }
    const MediaAvailability availability = provider->availability();
    if (!availability.available && logger_ != nullptr) {
        (void)logger_->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::Audio,
                           "TESSERA_MEDIA_PROVIDER_UNAVAILABLE: provider=" + id +
                               " reason=" + availability.reason);
    }
    entries_.push_back(Entry{std::move(id), std::move(provider), availability.available});
    cache_.clear();
    return {};
}

MediaCapabilityState MediaProviderRegistry::state(std::string_view id,
                                                  const MediaResourceGovernor& governor) const {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [id](const Entry& entry) { return entry.id == id; });
    if (found == entries_.end()) {
        return MediaCapabilityState::Absent;
    }
    if (!found->available) {
        return MediaCapabilityState::Installed;
    }
    return governor.decoder_available() ? MediaCapabilityState::Usable
                                        : MediaCapabilityState::Available;
}

DecodeSupport MediaProviderRegistry::can_decode(const MediaSource& source) const {
    if (!source.type.empty()) {
        const auto cached =
            std::find_if(cache_.begin(), cache_.end(), [&source](const CachedAnswer& answer) {
                return answer.type == source.type;
            });
        if (cached != cache_.end()) {
            return cached->support;
        }
    }
    DecodeSupport best = DecodeSupport::No;
    bool settled = true;
    for (const Entry& entry : entries_) {
        if (entry.available) {
            settled = settled && entry.provider->decode_answers_final();
            best = std::max(best, entry.provider->can_decode(source));
        }
    }
    if (settled && !source.type.empty() && cache_.size() < kMaxCachedAnswers) {
        cache_.push_back(CachedAnswer{source.type, best});
    }
    return best;
}

std::vector<std::size_t> MediaProviderRegistry::candidates(const MediaSource& source) const {
    std::vector<std::size_t> out;
    for (const DecodeSupport wanted : {DecodeSupport::Probably, DecodeSupport::Maybe}) {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            if (entries_[i].available && entries_[i].provider->can_decode(source) == wanted) {
                out.push_back(i);
            }
        }
    }
    return out;
}

} // namespace tessera::ui::media
