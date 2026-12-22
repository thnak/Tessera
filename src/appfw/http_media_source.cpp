// SPDX-License-Identifier: MIT

#include "http_media_blocks.hpp"
#include "tessera/appfw/http_media_source.hpp"
#include "tessera/appfw/http_service.hpp"
#include "tessera/runtime/async.hpp"

#include <algorithm>
#include <format>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace {

using ui::media::MediaByteSource;
using ui::media::MediaError;
using ui::media::MediaErrorCode;

[[nodiscard]] MediaError network_error(std::string message) {
    return {MediaErrorCode::Network, std::move(message)};
}

[[nodiscard]] bool worth_a_retry(const NetResult& result) noexcept {
    if (result) {
        return result->status >= 500;
    }
    switch (result.error().kind) {
    case NetErrorKind::Timeout:
    case NetErrorKind::Offline:
    case NetErrorKind::Dns:
    case NetErrorKind::Connect:
    case NetErrorKind::Other:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] MediaError refusal(const NetResult& result) {
    if (!result) {
        return network_error(
            std::format("the request failed ({})", net_error_kind_name(result.error().kind)));
    }
    switch (result->status) {
    case 404:
    case 410:
        return {MediaErrorCode::SourceNotFound, std::format("HTTP {}", result->status)};
    case 401:
    case 403:
        return {MediaErrorCode::PermissionDenied, std::format("HTTP {}", result->status)};
    default:
        return network_error(std::format("HTTP {}", result->status));
    }
}

class HttpMediaSource final : public MediaByteSource,
                              public std::enable_shared_from_this<HttpMediaSource> {
public:
    HttpMediaSource(HttpService& http, runtime::CompletionQueue& completions,
                    const HttpMediaOptions& options, std::string url)
        : http_(http),
          completions_(completions),
          options_(options),
          url_(std::move(url)),
          blocks_(options.block_bytes, options.max_blocks) {}
    ~HttpMediaSource() override {
        stop_.cancel();
    }

    void open(std::function<void(InfoResult)> on_done) override {
        Outbox outbox;
        {
            const std::lock_guard lock(mutex_);
            if (info_ || error_) {
                outbox.infos.emplace_back(std::move(on_done), info_result());
            } else {
                openers_.push_back(std::move(on_done));
                request(0, outbox);
            }
        }
        send(std::move(outbox));
    }

    void read(std::uint64_t offset, std::size_t size,
              std::function<void(ReadResult)> on_done) override {
        Outbox outbox;
        {
            const std::lock_guard lock(mutex_);
            reads_.push_back(Read{offset, size, std::move(on_done)});
            serve(outbox);
        }
        send(std::move(outbox));
    }

    void cancel() override {
        stop_.cancel(runtime::CancelReason::Requested);
        Outbox outbox;
        {
            const std::lock_guard lock(mutex_);
            fail(network_error("cancelled"), outbox);
        }
        send(std::move(outbox));
    }

private:
    struct Read {
        std::uint64_t offset = 0;
        std::size_t size = 0;
        std::function<void(ReadResult)> on_done;
    };
    // What a locked section leaves to be done without the lock: callbacks and requests.
    struct Outbox {
        std::vector<std::pair<std::function<void(InfoResult)>, InfoResult>> infos;
        std::vector<std::pair<std::function<void(ReadResult)>, ReadResult>> reads;
        std::vector<std::uint64_t> requests;
    };

    [[nodiscard]] InfoResult info_result() const {
        return error_ ? InfoResult(std::unexpected(*error_)) : InfoResult(*info_);
    }

    void send(Outbox outbox) {
        for (auto& [done, result] : outbox.infos) {
            done(std::move(result));
        }
        for (auto& [done, result] : outbox.reads) {
            done(std::move(result));
        }
        for (const std::uint64_t block : outbox.requests) {
            const bool queued = completions_.post(
                runtime::CompletionPriority::Visible,
                [weak = weak_from_this(), block] {
                    if (const std::shared_ptr<HttpMediaSource> self = weak.lock()) {
                        self->submit(block);
                    }
                },
                stop_.token());
            if (!queued) {
                on_response(block, std::unexpected(NetError{NetErrorKind::Other,
                                                            "the completion queue is full", 0}));
            }
        }
    }

    // On the completion queue's thread.
    void submit(std::uint64_t block) {
        NetRequest request;
        request.url = url_;
        request.timeout_ms = options_.timeout_ms;
        request.max_response_bytes = std::max(options_.max_whole_bytes, options_.block_bytes);
        const std::uint64_t first = block * options_.block_bytes;
        request.headers = {
            {"Range", std::format("bytes={}-{}", first, first + options_.block_bytes - 1)},
            // A compressed answer has other offsets than the file.
            {"Accept-Encoding", "identity"}};
        {
            const std::lock_guard lock(mutex_);
            if (error_) {
                return;
            }
            if (!validator_.empty()) {
                // A file that changed answers with the whole new one, which on_response refuses.
                request.headers.emplace_back("If-Range", validator_);
            }
        }
        const std::expected<NetTicket, NetError> ticket = http_.submit(
            std::move(request), stop_.token(), [weak = weak_from_this(), block](NetResult result) {
                if (const std::shared_ptr<HttpMediaSource> self = weak.lock()) {
                    self->on_response(block, std::move(result));
                }
            });
        if (!ticket) {
            on_response(block, std::unexpected(ticket.error()));
        }
    }

    void on_response(std::uint64_t block, NetResult result) {
        Outbox outbox;
        {
            const std::lock_guard lock(mutex_);
            if (error_) {
                return;
            }
            if (worth_a_retry(result) && blocks_.failures(block) < options_.retries) {
                blocks_.note_failure(block);
                outbox.requests.push_back(block);
            } else if (std::optional<MediaError> refused = accept(block, result)) {
                fail(std::move(*refused), outbox);
            } else {
                for (std::function<void(InfoResult)>& opener : openers_) {
                    outbox.infos.emplace_back(std::move(opener), info_result());
                }
                openers_.clear();
                serve(outbox);
            }
        }
        send(std::move(outbox));
    }

    // Stores the bytes of an answer; the error when it cannot be used.
    [[nodiscard]] std::optional<MediaError> accept(std::uint64_t block, NetResult& result) {
        if (!result || (result->status != 206 && result->status != 200)) {
            return refusal(result);
        }
        const std::string* const type = find_header(result->headers, "Content-Type");
        if (result->status == 200) {
            if (info_ || block != 0) {
                return network_error("the file changed while it was played");
            }
            info_ = Info{result->body.size(), type != nullptr ? *type : std::string{}};
            blocks_.set_whole(std::move(result->body));
            return std::nullopt;
        }
        const std::string* const range = find_header(result->headers, "Content-Range");
        const std::optional<HttpContentRange> served =
            range != nullptr ? parse_content_range(*range) : std::nullopt;
        const std::uint64_t first = block * options_.block_bytes;
        if (!served || served->first != first || result->body.empty() ||
            result->body.size() !=
                std::min<std::uint64_t>(options_.block_bytes, served->total - first) ||
            (info_ && info_->length != served->total)) {
            return network_error("the server answered with another range");
        }
        if (!info_) {
            info_ = Info{served->total, type != nullptr ? *type : std::string{}};
            const std::string* const tag = find_header(result->headers, "ETag");
            // Only a strong validator says that two ranges belong together.
            validator_ = tag != nullptr && !tag->starts_with("W/") ? *tag : std::string{};
        }
        blocks_.store(block, std::move(result->body));
        return std::nullopt;
    }

    // Answers every read whose blocks are here and asks for what is missing.
    void serve(Outbox& outbox) {
        if (error_) {
            for (Read& read : reads_) {
                outbox.reads.emplace_back(std::move(read.on_done), std::unexpected(*error_));
            }
            reads_.clear();
            return;
        }
        if (!info_) {
            return; // the open is on its way
        }
        std::vector<Read> waiting;
        for (Read& read : reads_) {
            const std::uint64_t end =
                std::min<std::uint64_t>(info_->length, read.offset + read.size);
            if (std::optional<std::string> bytes = blocks_.copy(read.offset, end)) {
                outbox.reads.emplace_back(std::move(read.on_done), std::move(*bytes));
            } else {
                waiting.push_back(std::move(read));
            }
            if (!blocks_.whole() && read.offset < info_->length) {
                want(read.offset, end, outbox);
            }
        }
        reads_ = std::move(waiting);
        blocks_.trim([this](std::uint64_t block) { return awaited(block); });
    }

    void want(std::uint64_t first, std::uint64_t end, Outbox& outbox) {
        const std::uint64_t size = options_.block_bytes;
        const std::uint64_t last =
            (std::max(end, first + 1) - 1) / size + options_.read_ahead_blocks;
        for (std::uint64_t block = first / size; block <= last && block * size < info_->length;
             ++block) {
            request(block, outbox);
        }
    }
    void request(std::uint64_t block, Outbox& outbox) {
        if (blocks_.reserve(block)) {
            outbox.requests.push_back(block);
        }
    }
    [[nodiscard]] bool awaited(std::uint64_t block) const {
        const std::uint64_t first = block * options_.block_bytes;
        return std::any_of(reads_.begin(), reads_.end(), [&](const Read& read) {
            return read.offset < first + options_.block_bytes && read.offset + read.size > first;
        });
    }

    void fail(MediaError error, Outbox& outbox) {
        if (!error_) {
            error_ = std::move(error);
        }
        for (std::function<void(InfoResult)>& opener : openers_) {
            outbox.infos.emplace_back(std::move(opener), info_result());
        }
        openers_.clear();
        serve(outbox);
        blocks_.clear();
    }

    HttpService& http_;
    runtime::CompletionQueue& completions_;
    const HttpMediaOptions options_;
    const std::string url_;
    runtime::CancellationSource stop_;

    std::mutex mutex_;
    HttpMediaBlocks blocks_;
    std::optional<Info> info_;
    std::optional<MediaError> error_; // sticky
    std::string validator_;
    std::vector<std::function<void(InfoResult)>> openers_;
    std::vector<Read> reads_;
};

} // namespace

ui::media::MediaByteSourceFactory http_media_sources(HttpService& http,
                                                     runtime::CompletionQueue& completions,
                                                     HttpMediaOptions options) {
    options.block_bytes = std::max<std::size_t>(options.block_bytes, 1024);
    return [&http, &completions, options](const std::string& url) {
        return std::make_shared<HttpMediaSource>(http, completions, options, url);
    };
}

} // namespace tessera::appfw
