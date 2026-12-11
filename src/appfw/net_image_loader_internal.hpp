// SPDX-License-Identifier: MIT
//
// `NetImageLoader`'s records and flow, shared by net_image_loader.cpp (leases, memory, views) and
// net_image_fetch.cpp (disk read, fetch, revalidation, disk write).

#pragma once

#include "tessera/appfw/net_image_loader.hpp"
#include "tessera/appfw/net_state.hpp"
#include "tessera/runtime/async.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace tessera::appfw {

struct NetImageLoader::Impl : std::enable_shared_from_this<NetImageLoader::Impl> {
    using State = ui::paint::RemoteImageState;
    using Failure = ui::paint::RemoteImageFailure;

    // Where a record's load is. `idle` with no bytes means "start on the next acquire".
    enum class Phase : std::uint8_t { idle, disk, fetch, revalidate, done };

    struct Waiter {
        std::uint64_t lease = 0;
        ui::paint::RemoteImageWaiter* waiter = nullptr;
    };

    struct Record {
        std::string url;
        State state = State::pending;
        Failure failure = Failure::none;
        Phase phase = Phase::idle;
        std::string bytes; // encoded, valid when `state == ready`
        std::string etag;
        std::string last_modified;
        std::uint64_t generation = 0;
        // Bumped on every start and cancel; a completion carrying an older epoch is stale.
        std::uint64_t epoch = 0;
        std::uint64_t last_used = 0;
        std::vector<Waiter> waiters;
        std::unique_ptr<runtime::CancellationSource> cancel;
        NetTicket ticket{};
        bool has_ticket = false;
    };

    Impl(NetImageLoaderConfig cfg, HttpService& service, CacheStore* store)
        : config(std::move(cfg)),
          net(&service),
          disk(store) {}

    // --- flow (net_image_fetch.cpp) --------------------------------------------------------
    void start(Record& record);
    void read_disk(Record& record);
    void fetch(Record& record, bool conditional);
    void on_response(const std::string& url, std::uint64_t epoch, bool conditional,
                     NetResult result);
    void store(Record& record, const NetHeaders& headers);
    void cancel_load(Record& record);

    // --- records (net_image_loader.cpp) ----------------------------------------------------
    [[nodiscard]] Record* find(const std::string& url);
    void finish(Record& record, State state, Failure failure);
    void notify(const Record& record);
    void note(Failure failure, const std::string& url);
    void trim_memory();
    [[nodiscard]] std::size_t memory_bytes() const;

    NetImageLoaderConfig config;
    HttpService* net = nullptr;
    CacheStore* disk = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Record>> records;
    std::unordered_map<std::uint64_t, Record*> leases;
    std::uint64_t next_lease = 0;
    std::uint64_t tick = 0;
    NetImageLoaderStats counters;
    std::vector<NetImageDiagnostic> ring;
    std::size_t ring_next = 0;
    // True while `acquire` runs (it may be called from the paint pass): a load that fails before
    // returning (a refused submit) is seen through `view` at once, so its holders are not marked
    // dirty from inside the paint pass.
    bool in_acquire = false;
};

} // namespace tessera::appfw
