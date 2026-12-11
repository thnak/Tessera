// SPDX-License-Identifier: MIT
//
// NetImageLoader's disk cache (#1300 decision 2) over FakeFileSystem: a 200 is written with its
// validators, a restart serves it without the network and revalidates (304 keeps, 200 replaces),
// offline with an entry renders from disk, `no-store` is never written, a full disk and a corrupt
// entry are diagnostics, never failed images.

#include "appfw_net_image_test_support.hpp"
#include "tessera/appfw/net_image_entry.hpp"

#include <string>

namespace net_image_test {
namespace {

std::string entry_path(const Disk& disk) {
    return disk.cache_config.root + "/" + appfw::net_image_cache_name(kUrl);
}

// Loads kUrl once through a fresh loader over `disk` so the entry exists.
void prime(Disk& disk, appfw::NetResponse response) {
    Harness h({}, &disk);
    h.fake.push_response(std::move(response));
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    h.loader.release(lease);
}

void a_200_is_written_with_its_validators() {
    Disk disk;
    prime(disk, png_response("\"v1\"", "Tue, 01 Dec 2026 10:00:00 GMT"));
    expect(disk.files.has_file(entry_path(disk)), "the encoded bytes are on disk");
    expect(disk.files.temp_file_count() == 0, "through the atomic write");
}

void a_restart_serves_from_disk_and_revalidates_304() {
    Disk disk;
    prime(disk, png_response("\"v1\"", "Tue, 01 Dec 2026 10:00:00 GMT"));
    Harness h({}, &disk); // a new process: empty memory, same disk
    appfw::NetResponse not_modified;
    not_modified.status = 304;
    h.fake.push_response(not_modified, 50);
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.view(lease).state == State::ready && waiter.changes == 1,
           "a disk hit renders before the network answers");
    expect(h.fake.received().size() == 1, "and asks the origin once");
    if (!h.fake.received().empty()) {
        const auto& sent = h.fake.received().front().headers;
        const std::string* tag = appfw::find_header(sent, "If-None-Match");
        expect(tag != nullptr && *tag == "\"v1\"" && appfw::has_header(sent, "If-Modified-Since"),
               "a conditional GET with both validators");
    }
    h.advance(0.1);
    expect(h.loader.stats().not_modified == 1 && h.loader.stats().disk_hits == 1,
           "304 keeps the bytes");
    expect(waiter.changes == 1, "a 304 changes nothing on screen");
    h.loader.release(lease);
}

void a_revalidation_200_replaces_the_bytes() {
    Disk disk;
    prime(disk, png_response("\"v1\""));
    Harness h({}, &disk);
    h.fake.push_response(png_response("\"v2\""));
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.stats().replaced == 1 && h.loader.view(lease).generation == 2,
           "a 200 to the conditional GET is new content");
    expect(waiter.changes == 2, "told once for the disk bytes, once for the new ones");
    const auto stored = appfw::decode_net_image_entry(
        disk.files.content_of(entry_path(disk)).substr(24)); // past the storage envelope
    expect(stored.has_value() && stored->etag == "\"v2\"", "the disk entry was rewritten");
    h.loader.release(lease);
}

void offline_with_an_entry_renders_from_disk() {
    Disk disk;
    prime(disk, png_response("\"v1\""));
    Harness h({}, &disk);
    h.fake.set_offline(true);
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.view(lease).state == State::ready, "offline, the cached image still renders");
    expect(h.loader.stats().stale_served == 1, "the failed revalidation is counted, not shown");
    h.loader.release(lease);
}

void offline_without_an_entry_fails_fast() {
    Disk disk;
    Harness h({}, &disk);
    h.fake.set_offline(true);
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.view(lease).failure == Failure::offline && h.loader.stats().disk_misses == 1,
           "a miss offline fails with offline");
    h.loader.release(lease);
}

void no_store_is_never_written() {
    Disk disk;
    prime(disk, png_response("\"v1\""));
    Harness h({}, &disk);
    appfw::NetResponse fresh = png_response("\"v2\"");
    fresh.headers.emplace_back("Cache-Control", "private, No-Store");
    h.fake.push_response(fresh);
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.stats().no_store == 1, "the directive is honoured");
    expect(!disk.files.has_file(entry_path(disk)), "and the earlier entry is dropped");
    expect(h.loader.view(lease).state == State::ready, "the image itself still shows");
    h.loader.release(lease);
}

void a_full_disk_is_not_a_failed_image() {
    Disk disk;
    disk.files.fail_at(appfw::FailStep::Write);
    Harness h({}, &disk);
    h.fake.push_response(png_response());
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.view(lease).state == State::ready, "the image shows");
    expect(h.loader.stats().disk_write_failures == 1, "the write failure is a diagnostic");
    expect(disk.files.temp_file_count() == 0, "and leaves no temp file");
    h.loader.release(lease);
}

void a_corrupt_entry_is_dropped_and_fetched_again() {
    Disk disk;
    disk.files.put(entry_path(disk), "this is not a storage envelope");
    Harness h({}, &disk);
    h.fake.push_response(png_response());
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.stats().disk_corrupt == 1 && h.fake.received().size() == 1,
           "a bad envelope is dropped and the image fetched");
    expect(h.loader.view(lease).state == State::ready, "and shown");
    h.loader.release(lease);

    // A valid envelope around a payload the entry codec rejects: the same outcome.
    Disk second;
    bool stored = false;
    second.store->put(appfw::net_image_cache_name(kUrl), "garbage", {},
                      [&stored](auto done) { stored = done.has_value(); });
    second.executor.run(8);
    second.executor.run_completions(8);
    Harness h2({}, &second);
    h2.fake.push_response(png_response());
    const auto again = h2.loader.acquire(kUrl, &waiter);
    (void)h2.pump();
    expect(stored && h2.loader.stats().disk_corrupt == 1 &&
               h2.loader.view(again).state == State::ready,
           "an undecodable entry is replaced by a fresh fetch");
    h2.loader.release(again);
}

void the_entry_codec_round_trips() {
    const appfw::NetImageEntry entry{kUrl, "\"e\"", "Tue, 01 Dec 2026 10:00:00 GMT", "PNGBYTES"};
    const auto decoded = appfw::decode_net_image_entry(appfw::encode_net_image_entry(entry));
    expect(decoded.has_value() && *decoded == entry, "encode/decode round trip");
    expect(!appfw::decode_net_image_entry("TIMG1\n999\nx").has_value(), "an overrun is rejected");
    expect(appfw::net_image_cache_name(kUrl).size() == 20, "img- plus 16 hex digits");
}

} // namespace
} // namespace net_image_test

int main() {
    using namespace net_image_test;
    a_200_is_written_with_its_validators();
    a_restart_serves_from_disk_and_revalidates_304();
    a_revalidation_200_replaces_the_bytes();
    offline_with_an_entry_renders_from_disk();
    offline_without_an_entry_fails_fast();
    no_store_is_never_written();
    a_full_disk_is_not_a_failed_image();
    a_corrupt_entry_is_dropped_and_fetched_again();
    the_entry_codec_round_trips();
    return g_failures == 0 ? 0 : 1;
}
