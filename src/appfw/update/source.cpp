// SPDX-License-Identifier: MIT

#include "tessera/appfw/net_url.hpp"
#include "tessera/appfw/update/install.hpp"
#include "tessera/appfw/update/slot_files.hpp"
#include "tessera/appfw/update/source.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw::update {
namespace {

class TokenCancellation final : public hal::FileCancellation {
public:
    explicit TokenCancellation(const runtime::CancellationToken& token)
        : token_(token) {}
    [[nodiscard]] bool cancelled() const noexcept override {
        return token_.cancelled();
    }

private:
    const runtime::CancellationToken& token_;
};

[[nodiscard]] std::unexpected<UpdateError> fail(UpdateErrorCode code, std::string_view rule,
                                                std::string_view message) {
    return std::unexpected(UpdateError{code, std::string(rule), std::string(message)});
}

class DirectorySource final : public UpdateSource {
public:
    DirectorySource(hal::FileSystem& files, std::string root)
        : files_(files),
          root_(std::move(root)) {}

    std::expected<std::string, UpdateError> read(std::string_view relative, std::uint64_t offset,
                                                 std::size_t max_bytes,
                                                 const runtime::CancellationToken& token) override {
        TokenCancellation cancellation(token);
        auto bytes = files_.read_at(join_path(root_, relative), offset, max_bytes, &cancellation);
        if (bytes) {
            return std::move(*bytes);
        }
        if (bytes.error().code == hal::FileErrorCode::Cancelled) {
            return fail(UpdateErrorCode::Cancelled, "update.cancelled", "cancelled");
        }
        // An unplugged drive or an unreachable share looks like a missing file: ask for the root.
        if (bytes.error().code == hal::FileErrorCode::NotFound && files_.exists(root_)) {
            return fail(UpdateErrorCode::NotFound, "source.not-found", "no such document");
        }
        return fail(UpdateErrorCode::Unavailable, "source.unavailable",
                    "the update folder cannot be read");
    }

private:
    hal::FileSystem& files_;
    std::string root_;
};

[[nodiscard]] std::string percent_encode(std::string_view path) {
    constexpr std::string_view kHex = "0123456789ABCDEF";
    std::string out;
    for (const char c : path) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~' ||
                           c == '/';
        if (plain) {
            out.push_back(c);
        } else {
            const auto byte = static_cast<unsigned char>(c);
            out.push_back('%');
            out.push_back(kHex[byte >> 4U]);
            out.push_back(kHex[byte & 0x0FU]);
        }
    }
    return out;
}

class HttpSource final : public UpdateSource {
public:
    HttpSource(std::string base, BlockingHttp http)
        : base_(std::move(base)),
          http_(std::move(http)) {
        while (base_.ends_with('/')) {
            base_.pop_back();
        }
    }

    std::expected<std::string, UpdateError> read(std::string_view relative, std::uint64_t offset,
                                                 std::size_t max_bytes,
                                                 const runtime::CancellationToken& token) override {
        NetRequest request;
        request.url = base_ + "/" + percent_encode(relative);
        // A redirect could leave the allowed host or drop to http: it is not followed.
        request.redirect = RedirectPolicy::Manual;
        request.headers = {{"Range", "bytes=" + std::to_string(offset) + "-" +
                                         std::to_string(offset + max_bytes - 1)}};
        request.max_response_bytes = max_bytes;
        NetResult result = http_(std::move(request), token);
        if (!result) {
            if (result.error().kind == NetErrorKind::Cancelled) {
                return fail(UpdateErrorCode::Cancelled, "update.cancelled", "cancelled");
            }
            if (result.error().kind == NetErrorKind::TooLarge) {
                return fail(UpdateErrorCode::TooLarge, "source.range",
                            "the server sent more than was asked for (no range support?)");
            }
            return fail(UpdateErrorCode::Unavailable, "source.unavailable",
                        net_error_kind_name(result.error().kind));
        }
        if (result->body.size() > max_bytes) {
            return fail(UpdateErrorCode::TooLarge, "source.range", "the answer is too large");
        }
        // 200 is the whole document, usable only from the start; 416 is a read past its end.
        if (result->status == 206 || (result->status == 200 && offset == 0)) {
            return std::move(result->body);
        }
        if (result->status == 416) {
            return std::string();
        }
        if (result->status == 404) {
            return fail(UpdateErrorCode::NotFound, "source.not-found", "no such document");
        }
        return fail(UpdateErrorCode::Unavailable, "source.status",
                    "HTTP status " + std::to_string(result->status));
    }

private:
    std::string base_;
    BlockingHttp http_;
};

[[nodiscard]] bool absolute_path(std::string_view path) noexcept {
    const bool drive = path.size() > 2 && path[1] == ':' && (path[2] == '\\' || path[2] == '/');
    return path.starts_with('/') || path.starts_with("\\\\") || drive;
}

} // namespace

std::expected<std::unique_ptr<UpdateSource>, UpdateError>
make_source(const SourceConfig& config, hal::FileSystem& files, BlockingHttp http) {
    std::string_view location = config.location;
    if (location.starts_with("https://")) {
        const auto url = parse_url(location);
        if (!url || !url->userinfo.empty() || !url->query.empty() || !http) {
            return fail(UpdateErrorCode::BadPath, "source.url",
                        "the https location is malformed or there is no transport");
        }
        if (!config.from_policy && !config.allowed_hosts.empty() &&
            std::ranges::find(config.allowed_hosts, url->host) == config.allowed_hosts.end()) {
            return fail(UpdateErrorCode::Refused, "source.host", "the host is not on the list");
        }
        return std::make_unique<HttpSource>(std::string(location), std::move(http));
    }
    if (location.starts_with("file://")) {
        location.remove_prefix(7);
        // file:///C:/updates
        if (location.size() > 3 && location[0] == '/' && location[2] == ':') {
            location.remove_prefix(1);
        }
    }
    if (!absolute_path(location)) {
        return fail(UpdateErrorCode::BadPath, "source.location",
                    "a source is https or an absolute folder path");
    }
    return std::make_unique<DirectorySource>(files, std::string(location));
}

} // namespace tessera::appfw::update
