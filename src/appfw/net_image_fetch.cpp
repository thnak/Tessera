// SPDX-License-Identifier: MIT
//
// The load of one network image (#1300): disk read, then the network (a plain GET on a miss, a
// conditional GET after a disk hit), the checks that happen before anything is decoded, and the
// disk write. Every completion carries the record's URL and epoch and is dropped when the record is
// gone or was restarted, so a cancelled load never resurrects.

#include "net_image_loader_internal.hpp"
#include "tessera/appfw/net_image_entry.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>

namespace tessera::appfw {
namespace {

using Failure = ui::paint::RemoteImageFailure;

Failure failure_of(NetErrorKind kind) {
    switch (kind) {
    case NetErrorKind::Offline:
        return Failure::offline;
    case NetErrorKind::Timeout:
        return Failure::timeout;
    case NetErrorKind::TooLarge:
        return Failure::too_large;
    case NetErrorKind::BadUrl:
    case NetErrorKind::Unsupported:
    case NetErrorKind::InvalidRequest:
        return Failure::rejected;
    default:
        return Failure::network;
    }
}

// The checks before decode (#1300 "Limits before decode"): the signature names the format, never
// `Content-Type`, and the declared size must fit the decode limits before the bytes are accepted.
Failure check_body(const std::string& body, const rendering::image::ImageLimits& limits) {
    const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(body.data()),
                                              body.size());
    if (body.empty() ||
        rendering::image::detect_format(bytes) == rendering::image::ImageFormat::unknown) {
        return Failure::bad_format;
    }
    if (body.size() > limits.max_input_bytes) {
        return Failure::too_large;
    }
    const auto probe = rendering::image::probe_image_size(bytes);
    if (!probe.has_value()) {
        // A decoder's own dimension cap is a limit, not a malformed body.
        return probe.error() == rendering::image::ImageError::limit_exceeded ? Failure::limit
                                                                              : Failure::bad_format;
    }
    const std::uint64_t pixels = std::uint64_t{probe->width} * std::uint64_t{probe->height};
    if (probe->width == 0 || probe->height == 0 || probe->width > limits.max_width ||
        probe->height > limits.max_height || pixels > limits.max_pixels) {
        return Failure::limit;
    }
    return Failure::none;
}

} // namespace

void NetImageLoader::Impl::start(Record& record) {
    ++record.epoch;
    record.cancel = std::make_unique<runtime::CancellationSource>();
    if (disk != nullptr) {
        read_disk(record);
    } else {
        fetch(record, false);
    }
}

void NetImageLoader::Impl::read_disk(Record& record) {
    record.phase = Phase::disk;
    const std::uint64_t epoch = record.epoch;
    const std::string url = record.url;
    const std::weak_ptr<Impl> weak = weak_from_this();
    const bool posted = disk->get(
        net_image_cache_name(url), record.cancel->token(),
        [weak, url, epoch](std::expected<StoredValue, StorageError> result) {
            const std::shared_ptr<Impl> self = weak.lock();
            if (!self) {
                return;
            }
            Record* current = self->find(url);
            if (current == nullptr || current->epoch != epoch || current->phase != Phase::disk) {
                return;
            }
            if (!result.has_value()) {
                if (result.error().code == StorageErrorCode::Corrupted) {
                    ++self->counters.disk_corrupt; // the store already deleted it
                } else {
                    ++self->counters.disk_misses;
                }
                self->fetch(*current, false);
                return;
            }
            std::optional<NetImageEntry> entry = decode_net_image_entry(result->data);
            if (!entry || entry->url != url ||
                check_body(entry->body, self->config.limits) != Failure::none) {
                // A codec failure, a hash collision or bytes that no longer pass the checks: drop
                // the entry and fetch as if it were absent.
                ++self->counters.disk_corrupt;
                (void)self->disk->remove(net_image_cache_name(url), {}, {});
                self->fetch(*current, false);
                return;
            }
            ++self->counters.disk_hits;
            current->bytes = std::move(entry->body);
            current->etag = std::move(entry->etag);
            current->last_modified = std::move(entry->last_modified);
            ++current->generation;
            current->state = State::ready;
            current->failure = Failure::none;
            self->notify(*current);
            // Served from disk at once (offline too); now ask the origin whether it changed.
            Record* again = self->find(url);
            if (again != nullptr && again->epoch == epoch) {
                self->fetch(*again, !again->etag.empty() || !again->last_modified.empty());
            }
        });
    if (!posted) {
        ++counters.disk_misses;
        fetch(record, false);
    }
}

void NetImageLoader::Impl::fetch(Record& record, bool conditional) {
    const bool revalidating = record.state == State::ready;
    record.phase = revalidating ? Phase::revalidate : Phase::fetch;
    NetRequest request;
    request.url = record.url;
    request.timeout_ms = config.timeout_ms;
    request.max_response_bytes = config.max_response_bytes;
    request.headers.emplace_back("Accept", "image/png, image/jpeg, image/webp");
    if (conditional) {
        if (!record.etag.empty()) {
            request.headers.emplace_back("If-None-Match", record.etag);
        }
        if (!record.last_modified.empty()) {
            request.headers.emplace_back("If-Modified-Since", record.last_modified);
        }
        ++counters.revalidations;
    } else {
        ++counters.fetches;
    }
    const std::uint64_t epoch = record.epoch;
    const std::string url = record.url;
    const std::weak_ptr<Impl> weak = weak_from_this();
    auto submitted =
        net->submit(std::move(request), record.cancel->token(),
                    [weak, url, epoch, conditional](NetResult result) {
                        if (const std::shared_ptr<Impl> self = weak.lock()) {
                            self->on_response(url, epoch, conditional, std::move(result));
                        }
                    });
    if (!submitted.has_value()) {
        if (revalidating) {
            ++counters.stale_served;
            record.phase = Phase::done;
            return;
        }
        finish(record, State::failed,
               submitted.error().kind == NetErrorKind::Unsupported ||
                       submitted.error().kind == NetErrorKind::BadUrl
                   ? Failure::rejected
                   : Failure::refused);
        return;
    }
    record.ticket = *submitted;
    record.has_ticket = true;
}

void NetImageLoader::Impl::on_response(const std::string& url, std::uint64_t epoch,
                                       bool conditional, NetResult result) {
    Record* record = find(url);
    if (record == nullptr || record->epoch != epoch ||
        (record->phase != Phase::fetch && record->phase != Phase::revalidate)) {
        return; // cancelled or restarted: a late result never resurrects a load
    }
    record->has_ticket = false;
    const bool revalidating = record->phase == Phase::revalidate;
    if (!result.has_value()) {
        if (result.error().kind == NetErrorKind::Cancelled) {
            record->phase = Phase::done;
            return;
        }
        if (revalidating) {
            // Offline (or any failure) after a disk hit: the cached bytes stay on screen.
            ++counters.stale_served;
            note(failure_of(result.error().kind), url);
            record->phase = Phase::done;
            return;
        }
        finish(*record, State::failed, failure_of(result.error().kind));
        return;
    }
    const NetResponse& response = *result;
    if (response.status == 304 && conditional && revalidating) {
        ++counters.not_modified;
        record->phase = Phase::done;
        return;
    }
    if (response.status != 200) {
        if (revalidating) {
            ++counters.stale_served;
            note(Failure::http_status, url);
            record->phase = Phase::done;
            return;
        }
        finish(*record, State::failed, Failure::http_status);
        return;
    }
    const Failure checked = check_body(response.body, config.limits);
    if (checked != Failure::none) {
        if (revalidating) {
            ++counters.stale_served;
            note(checked, url);
            record->phase = Phase::done;
            return;
        }
        finish(*record, State::failed, checked);
        return;
    }
    if (revalidating) {
        ++counters.replaced;
    }
    record->bytes = response.body;
    const std::string* etag = find_header(response.headers, "ETag");
    const std::string* modified = find_header(response.headers, "Last-Modified");
    record->etag = etag != nullptr ? *etag : std::string{};
    record->last_modified = modified != nullptr ? *modified : std::string{};
    ++record->generation;
    store(*record, response.headers);
    finish(*record, State::ready, Failure::none);
}

void NetImageLoader::Impl::store(Record& record, const NetHeaders& headers) {
    if (disk == nullptr) {
        return;
    }
    const std::string name = net_image_cache_name(record.url);
    if (cache_control_no_store(headers)) {
        // `no-store`: never written, and a copy from an earlier response is dropped.
        ++counters.no_store;
        (void)disk->remove(name, {}, {});
        return;
    }
    std::string payload = encode_net_image_entry(
        NetImageEntry{record.url, record.etag, record.last_modified, record.bytes});
    const std::weak_ptr<Impl> weak = weak_from_this();
    const bool posted =
        disk->put(name, std::move(payload), {}, [weak](std::expected<void, StorageError> done) {
            if (const std::shared_ptr<Impl> self = weak.lock()) {
                if (done.has_value()) {
                    ++self->counters.disk_writes;
                } else {
                    ++self->counters.disk_write_failures; // a full disk is not a failed image
                }
            }
        });
    if (!posted) {
        ++counters.disk_write_failures;
    }
}

void NetImageLoader::Impl::cancel_load(Record& record) {
    if (record.cancel) {
        record.cancel->cancel();
    }
    if (record.has_ticket) {
        (void)net->cancel(record.ticket);
        record.has_ticket = false;
    }
    ++record.epoch;
    record.phase = record.state == State::ready ? Phase::done : Phase::idle;
}

} // namespace tessera::appfw
