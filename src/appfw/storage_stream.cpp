// SPDX-License-Identifier: MIT
//
// Streaming reads and writes (issue #1047, docs/design/storage-module.md section 11).
//
// The write is the atomic-replace sequence with step 2 split into pieces:
//
//   1. create the parent directory
//   2a. write a zeroed 24-byte header placeholder to `<target>.<generation>.tmp`
//   2b. append each chunk the source yields, folding it into the running length and checksum
//   2c. overwrite the placeholder with the real header (`write_at`)
//   3-5. flush, replace, and (Durable) flush the directory exactly as `atomic_replace` does
//
// The placeholder is why no format change is needed: the header still precedes the payload, and
// until step 4 the temp file is invisible under the target's name, so a torn or placeholder-only
// temp file can never be read as an entry.

#include "storage_cancel.hpp"
#include "storage_envelope.hpp"
#include "storage_impl.hpp"
#include "storage_paths.hpp"
#include "tessera/appfw/service_id.hpp"

#include <algorithm>
#include <memory>
#include <utility>

namespace tessera::appfw {
namespace {

using detail::from_file_error;
using detail::join_path;

[[nodiscard]] StorageError cancelled_error(std::string_view step = "cancelled") {
    return StorageError{StorageErrorCode::Cancelled, step};
}

// Removes the temp file after a failed or cancelled stream and says whether one was removed.
void drop_temp(Storage::Impl& impl, const std::string& temp) {
    if (impl.files.exists(temp) && impl.files.remove(temp)) {
        impl.note_temp_removed();
    }
}

[[nodiscard]] std::expected<void, StorageError>
stream_write(Storage::Impl& impl, const std::string& path, const ChunkSource& source,
             const runtime::CancellationToken& token) {
    if (token.cancelled()) {
        return std::unexpected(cancelled_error());
    }
    detail::TokenFileCancellation cancellation(token);
    const std::string parent = detail::parent_path(path);
    if (!parent.empty()) {
        if (auto created = impl.files.create_directory(parent); !created) {
            return std::unexpected(from_file_error("create-directory", created.error()));
        }
    }
    const std::uint64_t generation = impl.next_generation.fetch_add(1, std::memory_order_relaxed);
    const std::string temp = temp_path_for(path, generation);

    auto fail = [&](StorageError error) -> std::expected<void, StorageError> {
        drop_temp(impl, temp);
        return std::unexpected(error);
    };

    const std::string placeholder(detail::kEnvelopeHeaderBytes, '\0');
    // No-follow: a symlink planted at the deterministic temp path is refused, not written through
    // (issue #1484). The append and header patch that follow act on the regular file this creates.
    if (auto written = impl.files.write_no_follow(temp, placeholder, &cancellation); !written) {
        return fail(from_file_error("write-temp", written.error()));
    }

    std::uint64_t length = 0;
    std::uint64_t checksum = fnv1a({});
    for (bool last = false; !last;) {
        if (token.cancelled()) {
            return fail(cancelled_error());
        }
        auto chunk = source();
        if (!chunk) {
            return fail(chunk.error());
        }
        if (chunk->data.size() >
            impl.config.max_stream_bytes - std::min(length, impl.config.max_stream_bytes)) {
            return fail(StorageError{StorageErrorCode::TooLarge, "append-temp"});
        }
        if (!chunk->data.empty()) {
            if (auto appended = impl.files.append(temp, chunk->data, &cancellation); !appended) {
                return fail(from_file_error("append-temp", appended.error()));
            }
            length += chunk->data.size();
            checksum = fnv1a(chunk->data, checksum);
        }
        last = chunk->last;
    }

    const std::string header = detail::encode_envelope_header(detail::EnvelopeHeader{
        detail::EnvelopeKind::Document, impl.config.format_version, length, checksum});
    if (auto patched = impl.files.write_at(temp, 0, header, &cancellation); !patched) {
        return fail(from_file_error("write-header", patched.error()));
    }
    if (auto flushed = impl.files.flush(temp, &cancellation); !flushed) {
        return fail(from_file_error("flush-temp", flushed.error()));
    }
    if (token.cancelled()) {
        return fail(cancelled_error());
    }
    if (auto replaced = impl.files.replace(temp, path); !replaced) {
        return fail(from_file_error("replace", replaced.error()));
    }
    if (impl.config.durability == hal::Durability::Durable) {
        const std::string directory = parent.empty() ? std::string(".") : parent;
        if (auto flushed = impl.files.flush_directory(directory, &cancellation); !flushed) {
            return std::unexpected(from_file_error("flush-dir", flushed.error()));
        }
    }
    return {};
}

[[nodiscard]] std::expected<void, StorageError>
stream_read(Storage::Impl& impl, const std::string& path, const ChunkSink& sink,
            const runtime::CancellationToken& token) {
    if (token.cancelled()) {
        return std::unexpected(cancelled_error());
    }
    detail::TokenFileCancellation cancellation(token);
    auto total = impl.files.size(path);
    if (!total) {
        return std::unexpected(from_file_error("size", total.error()));
    }
    auto head = impl.files.read_at(path, 0, detail::kEnvelopeHeaderBytes, &cancellation);
    if (!head) {
        return std::unexpected(from_file_error("read", head.error()));
    }
    auto header = detail::parse_envelope_header(*head, detail::EnvelopeKind::Document,
                                                impl.config.format_version);
    if (!header) {
        return std::unexpected(header.error());
    }
    if (header->length != *total - detail::kEnvelopeHeaderBytes) {
        return std::unexpected(StorageError{StorageErrorCode::Corrupted, "header-length"});
    }
    if (header->length > impl.config.max_stream_bytes) {
        return std::unexpected(StorageError{StorageErrorCode::TooLarge, "decode-size"});
    }

    const std::size_t chunk_bytes = std::max<std::size_t>(impl.config.stream_chunk_bytes, 1);
    std::uint64_t offset = detail::kEnvelopeHeaderBytes;
    std::uint64_t checksum = fnv1a({});
    while (offset < *total) {
        if (token.cancelled()) {
            return std::unexpected(cancelled_error());
        }
        auto chunk = impl.files.read_at(path, offset, chunk_bytes, &cancellation);
        if (!chunk) {
            return std::unexpected(from_file_error("read", chunk.error()));
        }
        if (chunk->empty()) {
            // The file shrank under us after the size check.
            return std::unexpected(StorageError{StorageErrorCode::Corrupted, "header-length"});
        }
        checksum = fnv1a(*chunk, checksum);
        offset += chunk->size();
        if (sink && !sink(*chunk)) {
            return std::unexpected(cancelled_error("sink"));
        }
    }
    if (checksum != header->checksum) {
        return std::unexpected(StorageError{StorageErrorCode::Corrupted, "checksum"});
    }
    return {};
}

} // namespace

bool Storage::save_stream(std::string name, ChunkSource source, runtime::CancellationToken token,
                          StatusCallback completion) {
    if (!source || !is_valid_entry_name(name) || token.cancelled()) {
        return false;
    }
    const std::string path = join_path(impl_->config.root, name);
    auto outcome = std::make_shared<std::expected<void, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.work = [impl, path, name, token, source = std::move(source), outcome] {
        *outcome = stream_write(*impl, path, source, token);
        impl->note_result(outcome->has_value() ? std::string_view("ok") : outcome->error().step,
                          outcome->has_value());
        if (!*outcome && outcome->error().code == StorageErrorCode::Io) {
            impl->record(StorageErrorCode::Io, name, outcome->error().step,
                         outcome->error().native);
        }
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return impl_->executor.post(std::move(task));
}

bool Storage::load_stream(std::string name, ChunkSink sink, runtime::CancellationToken token,
                          StatusCallback completion) {
    if (!sink || !is_valid_entry_name(name) || token.cancelled()) {
        return false;
    }
    const std::string path = join_path(impl_->config.root, name);
    auto outcome = std::make_shared<std::expected<void, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.work = [impl, path, name, token, sink = std::move(sink), outcome] {
        *outcome = stream_read(*impl, path, sink, token);
        if (!*outcome && outcome->error().code == StorageErrorCode::Corrupted) {
            impl->record(StorageErrorCode::Corrupted, name, outcome->error().step, 0);
        }
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return impl_->executor.post(std::move(task));
}

} // namespace tessera::appfw
