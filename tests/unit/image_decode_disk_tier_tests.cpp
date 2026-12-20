// SPDX-License-Identifier: MIT
//
// The decoded-image disk tier behind `ImageDecodeCache` (ADR-145 decision 2, issue #1860).
// Deterministic: `ManualIoExecutor` + `FakeFileSystem` for every cache/format case, and the
// storage suite's blocking fake plus a real `WorkerIoExecutor` for the "a read never delays the
// caller" case (a hang guard, not an assertion clock). No wall clock, no sleep, no random ids.

#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/storage_cache.hpp"
#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_decode_disk_tier.hpp"
#include "tessera/rendering/image/image_loader.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace image = tessera::rendering::image;
namespace runtime = tessera::runtime;

int g_failures = 0;

bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "image_decode_disk_tier: " << message << "\n";
        ++g_failures;
    }
    return condition;
}

[[nodiscard]] std::vector<std::uint8_t> read_fixture(const char* name) {
    const std::string path = std::string(TESSERA_IMAGE_FIXTURE_DIR) + "/" + name;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        tessera::testing::err() << "image_decode_disk_tier: cannot open fixture: " << path << "\n";
        return {};
    }
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(file)),
                                     std::istreambuf_iterator<char>());
}

constexpr std::size_t kKindBytes = 4U * 1024U * 1024U;
constexpr std::size_t kKindEntries = 64;
constexpr std::size_t kKindEntryBytes = 1024U * 1024U;

[[nodiscard]] appfw::CacheConfig cache_config(std::size_t kind_bytes = kKindBytes,
                                              std::size_t kind_entries = kKindEntries,
                                              std::size_t kind_entry_bytes = kKindEntryBytes) {
    appfw::CacheConfig config;
    config.root = "/cache";
    config.max_bytes = 256U * 1024U * 1024U;
    config.max_entries = 4096;
    config.max_entry_bytes = kind_entry_bytes;
    config.kinds.push_back(
        image::decoded_image_kind_config(kind_bytes, kind_entries, kind_entry_bytes));
    return config;
}

void drain(runtime::ManualIoExecutor& executor) {
    for (int round = 0; round < 64; ++round) {
        if (executor.pending_work() == 0 && executor.pending_completions() == 0) {
            return;
        }
        executor.run(64);
        executor.run_completions(64);
    }
}

// One simulated launch: its own store index, in-memory cache and attached disk tier. The executor
// and file system are shared so a second `Launch` sees the first launch's files (and `scan()`
// rebuilds the index from them).
struct Launch {
    appfw::CacheStore store;
    image::ImageDecodeCache cache;
    image::ImageDecodeDiskTier tier;
    runtime::ManualIoExecutor& executor;

    Launch(runtime::ManualIoExecutor& executor_, appfw::FakeFileSystem& files,
           appfw::CacheConfig config = cache_config(),
           image::ImageDecodeDiskTierConfig tier_config = {})
        : store(std::move(config), executor_, files),
          tier(store, executor_, std::move(tier_config)),
          executor(executor_) {
        cache.set_disk_tier(&tier);
    }
    ~Launch() {
        cache.set_disk_tier(nullptr);
    }
    Launch(const Launch&) = delete;
    Launch& operator=(const Launch&) = delete;

    void run() {
        drain(executor);
    }
    void scan() {
        (void)store.scan({}, {});
        run();
    }
};

[[nodiscard]] image::DecodedImage make_image(std::uint64_t hash, std::uint32_t width,
                                             std::uint32_t height) {
    image::DecodedImage image;
    image.width = width;
    image.height = height;
    image.source_width = width;
    image.source_height = height;
    image.format = image::ImageFormat::png;
    image.content_hash = hash;
    image.rgba.assign(static_cast<std::size_t>(width) * height * 4U,
                      static_cast<std::uint8_t>(hash & 0xFFU));
    return image;
}

void entry_name_is_stable_and_covers_the_identity() {
    const image::ImageLimits limits;
    const image::DecodeTarget target{128, 96};
    const std::uint64_t hash = 0x1122334455667788ULL;
    const std::string base = image::decoded_image_entry_name(hash, limits, target,
                                                             image::kDecodedImageDiskFormatVersion);
    expect(base == image::decoded_image_entry_name(hash, limits, target,
                                                   image::kDecodedImageDiskFormatVersion),
           "the entry name is deterministic");
    expect(base.size() <= 128U && appfw::is_valid_entry_name(base),
           "the entry name is a valid cache name of at most 128 bytes");
    expect(image::decoded_image_entry_name(hash + 1, limits, target) != base,
           "the content hash is part of the name");
    expect(image::decoded_image_entry_name(hash, limits, image::DecodeTarget{192, 128}) != base,
           "the target bucket is part of the name");
    image::ImageLimits looser = limits;
    looser.max_width += 1;
    expect(image::decoded_image_entry_name(hash, looser, target) != base,
           "the limits are part of the name");
    expect(image::decoded_image_entry_name(hash, limits, target,
                                           image::kDecodedImageDiskFormatVersion + 1) != base,
           "the format version is part of the name");
}

void second_launch_loads_without_decoding() {
    const std::vector<std::uint8_t> png = read_fixture("checker.png");
    if (png.empty()) {
        expect(false, "checker.png fixture is present");
        return;
    }
    const image::ImageLimits limits;
    const image::DecodeTarget target;

    runtime::ManualIoExecutor executor;
    appfw::FakeFileSystem files;
    std::optional<image::DecodedImage> first_launch;
    {
        Launch first(executor, files);
        const auto decoded = first.cache.acquire(png, limits, target);
        expect(decoded.has_value() && *decoded != nullptr, "the first launch decodes the image");
        if (decoded.has_value()) {
            first_launch = **decoded;
        }
        first.run();
        expect(first.cache.stats().decodes == 1, "the first launch decoded exactly once");
        expect(first.tier.stats().writes == 1, "the first launch persisted the decode");
        expect(files.has_file(
                   "/cache/decoded-images/" +
                   image::decoded_image_entry_name(image::image_content_hash(png), limits, target)),
               "the entry is stored under the decoded-images kind and its key");
    }

    {
        Launch second(executor, files);
        second.scan();
        expect(second.store.kind_stats(image::kDecodedImageKind).entries == 1,
               "a restart scan adopts the persisted entry");
        second.cache.prefetch(png, limits, target);
        second.run();
        expect(second.tier.stats().hits == 1, "the second launch reads the entry from disk");
        const auto decoded = second.cache.acquire(png, limits, target);
        expect(decoded.has_value() && second.cache.stats().decodes == 0,
               "the second launch serves the image without decoding");
        if (decoded.has_value() && first_launch.has_value()) {
            const image::DecodedImage& a = **decoded;
            expect(a.width == first_launch->width && a.height == first_launch->height &&
                       a.source_width == first_launch->source_width &&
                       a.source_height == first_launch->source_height &&
                       a.format == first_launch->format &&
                       a.content_hash == first_launch->content_hash && a.rgba == first_launch->rgba,
                   "the disk round trip preserves every DecodedImage field");
        }
    }
}

void corrupt_payload_is_dropped_and_cold_decoded() {
    const std::vector<std::uint8_t> png = read_fixture("checker.png");
    if (png.empty()) {
        expect(false, "checker.png fixture is present");
        return;
    }
    const image::ImageLimits limits;
    runtime::ManualIoExecutor executor;
    appfw::FakeFileSystem files;
    const std::string name =
        image::decoded_image_entry_name(image::image_content_hash(png), limits, {});
    const std::string path = "/cache/decoded-images/" + name;

    {
        Launch first(executor, files);
        (void)first.cache.acquire(png, limits, {});
        first.run();
        expect(files.has_file(path), "a valid entry exists before corruption");

        // Corrupt the inner raster while keeping the CacheStore envelope valid: the tier's own
        // checksum must catch it.
        std::expected<appfw::StoredValue, appfw::StorageError> stored =
            std::unexpected(appfw::StorageError{});
        (void)first.store.get(std::string(image::kDecodedImageKind), name, {},
                              [&](auto value) { stored = std::move(value); });
        first.run();
        if (expect(stored.has_value() && stored->data.size() > 60U, "the payload is readable")) {
            std::string payload = stored->data;
            payload[60] = static_cast<char>(payload[60] ^ 0x5A);
            expect(first.store.put(std::string(image::kDecodedImageKind), name, std::move(payload),
                                   {}, {}),
                   "the corrupted payload is rewritten under the same key");
            first.run();
        }
    }

    // A fresh launch has no negative-cache memory, so it reads the corrupt entry, drops it, and
    // then falls back to the cold decode.
    Launch second(executor, files);
    second.scan();
    second.cache.prefetch(png, limits, {});
    second.run();
    expect(second.tier.stats().dropped == 1, "the corrupt entry is counted as a drop");
    expect(!files.has_file(path), "the corrupt entry is removed from the disk");
    expect(second.store.kind_stats(image::kDecodedImageKind).entries == 0,
           "the corrupt entry left the index");
    const auto decoded = second.cache.acquire(png, limits, {});
    expect(decoded.has_value() && second.cache.stats().decodes == 1,
           "the cold path decodes after a corrupt entry");
}

void mismatched_target_is_dropped() {
    const std::vector<std::uint8_t> png = read_fixture("checker.png");
    if (png.empty()) {
        expect(false, "checker.png fixture is present");
        return;
    }
    const image::ImageLimits limits;
    runtime::ManualIoExecutor executor;
    appfw::FakeFileSystem files;
    Launch launch(executor, files);
    const std::uint64_t hash = image::image_content_hash(png);
    const std::string original_name =
        image::decoded_image_entry_name(hash, limits, image::DecodeTarget{});
    const std::string reduced_name =
        image::decoded_image_entry_name(hash, limits, image::DecodeTarget{4, 4});
    expect(original_name != reduced_name, "different targets have different keys");

    // Persist a decode for target {4,4}, then move its payload under the original target's name:
    // the outer envelope is valid but the inner target does not match the key.
    (void)launch.cache.acquire(png, limits, image::DecodeTarget{4, 4});
    launch.run();
    std::expected<appfw::StoredValue, appfw::StorageError> stored =
        std::unexpected(appfw::StorageError{});
    (void)launch.store.get(std::string(image::kDecodedImageKind), reduced_name, {},
                           [&](auto value) { stored = std::move(value); });
    launch.run();
    expect(stored.has_value(), "the reduced-target payload is readable");
    if (stored.has_value()) {
        (void)launch.store.put(std::string(image::kDecodedImageKind), original_name,
                               std::move(stored->data), {}, {});
        launch.run();
    }

    launch.cache.clear();
    launch.cache.prefetch(png, limits, {});
    launch.run();
    expect(launch.tier.stats().dropped == 1, "a target mismatch is dropped");
    expect(!files.has_file("/cache/decoded-images/" + original_name),
           "the mismatched entry is removed");
}

void limits_and_format_version_changes_miss() {
    const std::vector<std::uint8_t> png = read_fixture("checker.png");
    if (png.empty()) {
        expect(false, "checker.png fixture is present");
        return;
    }
    const std::uint64_t hash = image::image_content_hash(png);
    image::ImageLimits first_limits;
    image::ImageLimits changed_limits = first_limits;
    changed_limits.max_width += 1U;
    expect(image::decoded_image_entry_name(hash, first_limits, {}) !=
               image::decoded_image_entry_name(hash, changed_limits, {}),
           "a changed limit is a different key");

    runtime::ManualIoExecutor executor;
    appfw::FakeFileSystem files;
    Launch first(executor, files);
    (void)first.cache.acquire(png, first_limits, {});
    first.run();

    // Same store/disk, a cache that never saw the decode and is asking under stricter limits: the
    // key misses and the cold path runs (it is not treated as a corrupt entry).
    const std::uint64_t misses_before = first.tier.stats().misses;
    const std::uint64_t decodes_before = first.cache.stats().decodes;
    first.cache.clear();
    first.cache.prefetch(png, changed_limits, {});
    first.run();
    expect(first.tier.stats().misses == misses_before + 1 && first.tier.stats().dropped == 0,
           "a limits change is a miss, not a drop");
    const auto decoded = first.cache.acquire(png, changed_limits, {});
    expect(decoded.has_value() && first.cache.stats().decodes == decodes_before + 1,
           "a limits change falls back to the cold decode");

    // A format-version bump is a different key too: a fresh tier over the same store misses.
    image::ImageDecodeDiskTierConfig bumped;
    bumped.format_version = image::kDecodedImageDiskFormatVersion + 1;
    image::ImageDecodeDiskTier newer(first.store, first.executor, bumped);
    first.cache.set_disk_tier(&newer);
    first.cache.clear();
    first.cache.prefetch(png, first_limits, {});
    first.run();
    expect(newer.stats().misses == 1,
           "a format-version bump misses the entry written at the old version");
    first.cache.set_disk_tier(&first.tier);
}

void privacy_policy_refuses_the_put() {
    runtime::ManualIoExecutor executor;
    appfw::FakeFileSystem files;
    Launch launch(executor, files);
    const auto image = std::make_shared<const image::DecodedImage>(make_image(0xABCULL, 4, 4));
    image::ImageLimits limits;

    expect(!launch.tier.persist(image, {}, limits, image::DecodeDiskPolicy{true, false}),
           "a no-store put is refused");
    expect(!launch.tier.persist(image, {}, limits, image::DecodeDiskPolicy{false, true}),
           "an app-sensitive put is refused");
    launch.run();
    expect(launch.tier.stats().privacy_refused == 2, "both refusals are counted by the tier");
    expect(launch.store.stats().entries == 0 && files.files().empty(),
           "nothing was written for a refused put");

    // The store enforces the same rule itself, for any caller that bypasses the tier.
    expect(!launch.store.put(std::string(image::kDecodedImageKind), "direct", "payload", {}, {},
                             appfw::CacheWritePolicy{true, false}),
           "the store refuses a no-store put directly");
    expect(launch.store.stats().privacy_refused == 1, "the store counts its own privacy refusal");
}

void a_blocking_read_does_not_delay_the_caller() {
    const std::vector<std::uint8_t> png = read_fixture("checker.png");
    if (png.empty()) {
        expect(false, "checker.png fixture is present");
        return;
    }
    runtime::CompletionQueue queue(64);
    runtime::WorkerIoExecutor::Config config;
    config.max_in_flight = 1;
    config.workers = 1;
    config.queue_capacity = 8;
    config.background_max_in_flight = 1;
    config.background_workers = 1;
    config.background_queue_capacity = 8;
    config.shutdown_deadline_seconds = 10.0;
    runtime::WorkerIoExecutor executor(queue, config);
    appfw::FakeFileSystem files;
    files.set_block_until_cancelled(appfw::FailStep::Read);
    appfw::CacheStore store(cache_config(), executor, files);
    image::ImageDecodeCache cache;
    image::ImageDecodeDiskTier tier(store, executor);
    cache.set_disk_tier(&tier);

    // The read is posted and blocks inside the file system; `acquire` still decodes and returns.
    const auto decoded = cache.acquire(png);
    expect(decoded.has_value() && cache.stats().decodes == 1,
           "the caller decodes while the disk read is still blocked");
    expect(files.wait_until_blocked(std::chrono::seconds(10)),
           "the background read reached the file system");
    expect(tier.stats().in_flight == 1, "exactly one disk read is in flight");

    tier.cancel();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (tier.stats().in_flight != 0 && std::chrono::steady_clock::now() < deadline) {
        queue.run(8);
        std::this_thread::yield();
    }
    expect(tier.stats().in_flight == 0, "the cancelled read completes");
    expect(tier.stats().cancelled == 1, "the cancelled read is counted");
    cache.set_disk_tier(nullptr);
    expect(executor.shutdown() == runtime::ShutdownOutcome::Drained, "the executor drained");
}

void budget_eviction_keeps_the_kind_under_its_bounds() {
    // Two ~1 KiB rasters fit; the kind's own bound evicts the least recent, not the store's total.
    const std::size_t entry = 56U + 16U * 16U * 4U + 8U + 24U; // inner envelope + raster + outer
    runtime::ManualIoExecutor executor;
    appfw::FakeFileSystem files;
    Launch launch(executor, files, cache_config(2U * entry + entry / 2U, 64U));
    image::ImageLimits limits;
    for (std::uint64_t index = 1; index <= 5; ++index) {
        const auto image = std::make_shared<const image::DecodedImage>(make_image(index, 16, 16));
        expect(launch.tier.persist(image, {}, limits), "a distinct image is persisted");
    }
    launch.run();
    const appfw::CacheKindStats stats = launch.store.kind_stats(image::kDecodedImageKind);
    expect(stats.bytes <= 2U * entry + entry / 2U, "the kind stays under its byte budget");
    expect(stats.entries <= 2U, "the kind evicts to fit, keeping the newest entries");

    // The entry-count bound of the same kind applies independently.
    runtime::ManualIoExecutor count_executor;
    appfw::FakeFileSystem count_files;
    Launch counted(count_executor, count_files, cache_config(kKindBytes, 2U));
    for (std::uint64_t index = 11; index <= 15; ++index) {
        (void)counted.tier.persist(
            std::make_shared<const image::DecodedImage>(make_image(index, 8, 8)), {}, limits);
    }
    counted.run();
    expect(counted.store.kind_stats(image::kDecodedImageKind).entries <= 2U,
           "the kind's entry bound evicts independently of the byte bound");
}

} // namespace

int main() {
    entry_name_is_stable_and_covers_the_identity();
    second_launch_loads_without_decoding();
    corrupt_payload_is_dropped_and_cold_decoded();
    mismatched_target_is_dropped();
    limits_and_format_version_changes_miss();
    privacy_policy_refuses_the_put();
    a_blocking_read_does_not_delay_the_caller();
    budget_eviction_keeps_the_kind_under_its_bounds();

    if (g_failures != 0) {
        tessera::testing::err() << "image_decode_disk_tier: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "image_decode_disk_tier: ok\n";
    return 0;
}
