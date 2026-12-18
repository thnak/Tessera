// SPDX-License-Identifier: MIT
//
// Plain user-chosen files (issue #1247; docs/design/storage-module.md section 13). They skip the
// stored-entry envelope and the store's root sandbox: the path is the one the user picked,
// validated by the same shared rule the shell uses (`shell_path_check`), while size, cancellation,
// the I/O executor and the completion queue follow the rest of the module.

#include "storage_cancel.hpp"
#include "storage_impl.hpp"
#include "storage_paths.hpp"
#include "tessera/appfw/shell_path.hpp"

#include <expected>
#include <memory>
#include <utility>

namespace tessera::appfw {
namespace {

// The redacted name every plain-file diagnostic carries; section 8 of platform-shell-v1 forbids a
// full user path in diagnostics, and the storage ring has no redaction pass.
constexpr std::string_view kRedactedName = "user-file";

[[nodiscard]] bool is_user_file_path(std::string_view path) noexcept {
    return shell_path_check(path) == PathRejection::None;
}

[[nodiscard]] bool records_io_failure(StorageErrorCode code) noexcept {
    return code == StorageErrorCode::Io || code == StorageErrorCode::AccessDenied;
}

} // namespace

bool Storage::read_file(std::string path, runtime::CancellationToken token,
                        FileCallback completion) {
    if (!is_user_file_path(path) || token.cancelled()) {
        return false;
    }
    auto outcome = std::make_shared<std::expected<std::string, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.work = [impl, path = std::move(path), token, outcome] {
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        detail::TokenFileCancellation cancellation(token);
        auto bytes = impl->files.read(path, impl->config.max_file_bytes, &cancellation);
        if (!bytes) {
            StorageError error = detail::from_file_error("read-file", bytes.error());
            if (records_io_failure(error.code)) {
                impl->record(error.code, std::string(kRedactedName), error.step, error.native);
            }
            *outcome = std::unexpected(std::move(error));
            return;
        }
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        *outcome = std::move(*bytes);
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return impl_->executor.post(std::move(task));
}

bool Storage::write_file(std::string path, std::string data, runtime::CancellationToken token,
                         StatusCallback completion) {
    if (!is_user_file_path(path) || token.cancelled() ||
        data.size() > impl_->config.max_file_bytes) {
        return false;
    }
    auto outcome = std::make_shared<std::expected<void, StorageError>>();
    std::shared_ptr<Impl> impl = impl_;

    runtime::IoTask task;
    task.work = [impl, path = std::move(path), data = std::move(data), token, outcome] {
        if (token.cancelled()) {
            *outcome = std::unexpected(StorageError{StorageErrorCode::Cancelled, "cancelled"});
            return;
        }
        const std::uint64_t generation =
            impl->next_generation.fetch_add(1, std::memory_order_relaxed);
        AtomicWriteTrace trace;
        auto result = atomic_replace(impl->files, path, data, impl->config.durability, token,
                                     generation, &trace);
        if (trace.temp_removed) {
            impl->note_temp_removed();
        }
        impl->note_result(result ? std::string_view("ok") : result.error().step,
                          result.has_value());
        if (!result && records_io_failure(result.error().code)) {
            impl->record(result.error().code, std::string(kRedactedName), result.error().step,
                         result.error().native);
        }
        *outcome = std::move(result);
    };
    task.completion = [outcome, completion = std::move(completion)]() mutable {
        if (completion) {
            completion(std::move(*outcome));
        }
    };
    return impl_->executor.post(std::move(task));
}

} // namespace tessera::appfw
