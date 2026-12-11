// SPDX-License-Identifier: MIT

#include "net_image_loader_internal.hpp"
#include "tessera/appfw/net_url.hpp"
#include "tessera/ui/paint/image_src.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw {

CacheConfig net_image_cache_config(std::string_view cache_root) {
    CacheConfig config;
    config.root = std::string(cache_root);
    if (!config.root.empty() && config.root.back() != '/') {
        config.root += '/';
    }
    config.root += "images";
    config.max_bytes = 64U * 1024U * 1024U;
    config.max_entries = 2048;
    // A body at the default response cap, its URL and validators, and the storage envelope.
    config.max_entry_bytes = 8U * 1024U * 1024U + 16U * 1024U;
    return config;
}

NetImageLoader::NetImageLoader(NetImageLoaderConfig config, HttpService& net, CacheStore* disk)
    : impl_(std::make_shared<Impl>(std::move(config), net, disk)) {}

NetImageLoader::~NetImageLoader() {
    // Pending completions hold a weak reference and find nothing; cancel what is in flight so the
    // client and the cache stop working for a loader that is gone.
    for (auto& [url, record] : impl_->records) {
        impl_->cancel_load(*record);
    }
}

std::uint64_t NetImageLoader::acquire(std::string_view url, ui::paint::RemoteImageWaiter* waiter) {
    if (ui::paint::classify_image_src(url) != ui::paint::ImageSrcKind::network) {
        return 0; // the scheme rule: never fetched, never cached
    }
    Impl& impl = *impl_;
    const std::string key(url);
    Impl::Record* record = impl.find(key);
    if (record == nullptr) {
        auto created = std::make_unique<Impl::Record>();
        created->url = key;
        record = created.get();
        impl.records.emplace(key, std::move(created));
    } else if (record->state == Impl::State::ready) {
        ++impl.counters.memory_hits;
    } else if (record->phase != Impl::Phase::idle && record->phase != Impl::Phase::done) {
        ++impl.counters.dedup_joins;
    }
    const std::uint64_t lease = ++impl.next_lease;
    record->waiters.push_back(Impl::Waiter{lease, waiter});
    record->last_used = ++impl.tick;
    impl.leases.emplace(lease, record);
    if (record->phase == Impl::Phase::idle ||
        (record->phase == Impl::Phase::done && record->state == Impl::State::failed &&
         record->waiters.size() == 1)) {
        // A new load, or a retry of a failed one by a fresh holder (a node built again after an
        // offline spell). A failure that other holders still see is not retried per acquire.
        impl.in_acquire = true;
        impl.start(*record);
        impl.in_acquire = false;
    }
    return lease;
}

void NetImageLoader::release(std::uint64_t lease) noexcept {
    Impl& impl = *impl_;
    const auto found = impl.leases.find(lease);
    if (found == impl.leases.end()) {
        return;
    }
    Impl::Record& record = *found->second;
    impl.leases.erase(found);
    std::erase_if(record.waiters, [lease](const Impl::Waiter& w) { return w.lease == lease; });
    if (record.waiters.empty()) {
        if (record.phase == Impl::Phase::disk || record.phase == Impl::Phase::fetch ||
            record.phase == Impl::Phase::revalidate) {
            ++impl.counters.cancelled;
            impl.cancel_load(record);
        }
        if (record.state != Impl::State::ready) {
            const std::string key = record.url; // the record owns the string erase compares
            impl.records.erase(key);            // nothing worth keeping
        } else {
            impl.trim_memory();
        }
    }
}

ui::paint::RemoteImageView NetImageLoader::view(std::uint64_t lease) const {
    const auto found = impl_->leases.find(lease);
    if (found == impl_->leases.end()) {
        return {};
    }
    const Impl::Record& record = *found->second;
    ui::paint::RemoteImageView out;
    out.state = record.state;
    out.failure = record.failure;
    out.generation = record.generation;
    if (record.state == Impl::State::ready) {
        out.bytes = std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(record.bytes.data()), record.bytes.size());
    }
    return out;
}

NetImageLoaderStats NetImageLoader::stats() const {
    NetImageLoaderStats out = impl_->counters;
    out.memory_bytes = impl_->memory_bytes();
    out.records = impl_->records.size();
    out.leases = impl_->leases.size();
    return out;
}

std::vector<NetImageDiagnostic> NetImageLoader::diagnostics() const {
    // Oldest first: the ring's write cursor is the oldest slot once it has wrapped.
    std::vector<NetImageDiagnostic> out;
    const std::size_t size = impl_->ring.size();
    out.reserve(size);
    const std::size_t start = size < impl_->config.diagnostic_capacity ? 0 : impl_->ring_next;
    for (std::size_t index = 0; index < size; ++index) {
        out.push_back(impl_->ring[(start + index) % size]);
    }
    return out;
}

const NetImageLoaderConfig& NetImageLoader::config() const noexcept {
    return impl_->config;
}

NetImageLoader::Impl::Record* NetImageLoader::Impl::find(const std::string& url) {
    const auto found = records.find(url);
    return found == records.end() ? nullptr : found->second.get();
}

void NetImageLoader::Impl::finish(Record& record, State state, Failure failure) {
    record.state = state;
    record.failure = failure;
    record.phase = Phase::done;
    record.has_ticket = false;
    if (state == State::failed) {
        ++counters.failures;
        note(failure, record.url);
    }
    notify(record);
}

void NetImageLoader::Impl::notify(const Record& record) {
    if (in_acquire) {
        return;
    }
    // Copied first: a waiter's mark never calls back into the loader, but a copy keeps that a
    // property of this function rather than of every waiter.
    ui::paint::RemoteImageWaiter* targets[16];
    std::size_t count = 0;
    std::vector<ui::paint::RemoteImageWaiter*> overflow;
    for (const Waiter& waiter : record.waiters) {
        if (count < std::size(targets)) {
            targets[count++] = waiter.waiter;
        } else {
            overflow.push_back(waiter.waiter);
        }
    }
    for (std::size_t index = 0; index < count; ++index) {
        if (targets[index] != nullptr) {
            targets[index]->on_remote_image_changed();
        }
    }
    for (ui::paint::RemoteImageWaiter* waiter : overflow) {
        if (waiter != nullptr) {
            waiter->on_remote_image_changed();
        }
    }
}

void NetImageLoader::Impl::note(Failure failure, const std::string& url) {
    if (config.diagnostic_capacity == 0) {
        return;
    }
    NetImageDiagnostic entry{failure, redacted_url(url)};
    if (ring.size() < config.diagnostic_capacity) {
        ring.push_back(std::move(entry));
        ring_next = ring.size() % config.diagnostic_capacity;
        return;
    }
    ring[ring_next] = std::move(entry);
    ring_next = (ring_next + 1) % config.diagnostic_capacity;
}

std::size_t NetImageLoader::Impl::memory_bytes() const {
    std::size_t total = 0;
    for (const auto& [url, record] : records) {
        total += record->bytes.size();
    }
    return total;
}

void NetImageLoader::Impl::trim_memory() {
    std::size_t total = memory_bytes();
    while (total > config.max_memory_bytes) {
        Record* victim = nullptr;
        for (auto& [url, record] : records) {
            if (record->waiters.empty() && record->state == State::ready &&
                (victim == nullptr || record->last_used < victim->last_used)) {
                victim = record.get();
            }
        }
        if (victim == nullptr) {
            return; // everything left is held by a node: the bound is on unheld bytes
        }
        total -= victim->bytes.size();
        ++counters.memory_evictions;
        const std::string key = victim->url;
        records.erase(key);
    }
}

} // namespace tessera::appfw
