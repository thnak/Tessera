// SPDX-License-Identifier: MIT
//
// Progressive media over the HTTP service (issue #1303): reads become ranged block requests with a
// bounded cache and a read-ahead, and every way a server can go wrong ends in one error. No thread
// and no socket: the test drains the completion queue and answers the requests.

#include "http_media_blocks.hpp"
#include "support/range_http_service.hpp"
#include "tessera/appfw/http_media_source.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/testing/err_stream.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace {

namespace appfw = tessera::appfw;
using tessera::net_test::RangeHttpService;
using tessera::ui::media::MediaByteSource;
using tessera::ui::media::MediaErrorCode;

int failures = 0;

void expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: http_media_source: " << what << "\n";
        ++failures;
    }
}

std::string pattern(std::size_t size) {
    std::string bytes(size, '\0');
    for (std::size_t i = 0; i < size; ++i) {
        bytes[i] = static_cast<char>((i * 7 + i / 256) & 0xFF);
    }
    return bytes;
}

// Blocks of 1 KiB, four kept, one ahead.
struct Fixture {
    std::string file = pattern(10'000);
    RangeHttpService http{file};
    tessera::runtime::CompletionQueue completions;
    std::shared_ptr<MediaByteSource> source =
        appfw::http_media_sources(http, completions,
                                  {.block_bytes = 1024,
                                   .max_blocks = 4,
                                   .read_ahead_blocks = 1,
                                   .retries = 2,
                                   .max_whole_bytes = 16'384})("https://example.com/clip.mp4");

    void settle() {
        while (completions.run(16) + http.answer_all() > 0) {
        }
    }
    MediaByteSource::InfoResult open() {
        std::optional<MediaByteSource::InfoResult> info;
        source->open([&](MediaByteSource::InfoResult result) { info = std::move(result); });
        settle();
        expect(info.has_value(), "the open answers");
        return info.value_or(MediaByteSource::Info{});
    }
    MediaByteSource::ReadResult read(std::uint64_t offset, std::size_t size) {
        std::optional<MediaByteSource::ReadResult> bytes;
        source->read(offset, size,
                     [&](MediaByteSource::ReadResult result) { bytes = std::move(result); });
        settle();
        expect(bytes.has_value(), "the read answers");
        return bytes.value_or(std::string("no answer"));
    }
};

void reads_ranges() {
    Fixture f;
    const MediaByteSource::InfoResult info = f.open();
    expect(info && info->length == 10'000 && info->content_type == "video/mp4",
           "the first range names the length and the type");
    expect(f.http.requests.size() == 1 &&
               *appfw::find_header(f.http.requests[0].headers, "Range") == "bytes=0-1023",
           "one request opens it");
    expect(f.read(0, 100) == f.file.substr(0, 100), "a read from the first block");
    expect(f.http.requests.size() == 2 &&
               *appfw::find_header(f.http.requests[1].headers, "If-Range") == "\"one\"",
           "asks for the next one, of the same file");
    expect(f.read(1000, 100) == f.file.substr(1000, 100), "a read across two blocks");
    expect(f.read(4000, 5000) == f.file.substr(4000, 5000), "a read of more blocks than are kept");
    expect(f.read(9'990, 100) == f.file.substr(9'990), "a read across the end is short");
    expect(f.read(10'000, 10) == std::string{} && f.read(99'999, 10) == std::string{},
           "past the end there is nothing");
    const std::size_t before = f.http.requests.size();
    expect(f.read(9'000, 500) == f.file.substr(9'000, 500) && f.http.requests.size() == before,
           "a kept block is not asked for twice");
    expect(f.read(0, 10) == f.file.substr(0, 10) && f.http.requests.size() > before,
           "a dropped one is");
}

void plays_a_server_without_ranges() {
    Fixture f;
    f.http.supports_ranges = false;
    const MediaByteSource::InfoResult info = f.open();
    expect(info && info->length == 10'000, "the whole answer is the file");
    expect(f.read(5000, 4000) == f.file.substr(5000, 4000) && f.http.requests.size() == 1,
           "and serves every read");
}

void survives_a_bad_moment() {
    Fixture f;
    f.http.fail_next = 2;
    expect(f.open().has_value() && f.http.requests.size() == 3, "two timeouts are tried again");
    Fixture gone;
    gone.http.fail_next = 3;
    const MediaByteSource::InfoResult info = gone.open();
    expect(!info && info.error().code == MediaErrorCode::Network, "a third one is the end");
    expect(!gone.read(0, 10), "and stays the end");
}

void reports_what_went_wrong() {
    const auto open_with = [](int status) {
        Fixture f;
        f.http.status = status;
        const MediaByteSource::InfoResult info = f.open();
        return info ? static_cast<MediaErrorCode>(99) : info.error().code;
    };
    expect(open_with(404) == MediaErrorCode::SourceNotFound, "404 is source_not_found");
    expect(open_with(403) == MediaErrorCode::PermissionDenied, "403 is permission_denied");
    expect(open_with(503) == MediaErrorCode::Network, "503 is network");

    Fixture changed;
    expect(changed.open().has_value(), "open");
    changed.http.replace_file(pattern(12'000));
    const MediaByteSource::ReadResult bytes = changed.read(5000, 10);
    expect(!bytes && bytes.error().code == MediaErrorCode::Network,
           "a file that changes under the player is not mixed");

    Fixture wrong;
    wrong.http.wrong_range = true;
    expect(!wrong.open(), "another range than the asked one is refused");
}

void cancels() {
    Fixture f;
    expect(f.open().has_value(), "open");
    int answers = 0;
    bool failed = false;
    f.source->read(5000, 10, [&](const MediaByteSource::ReadResult& result) {
        ++answers;
        failed = !result;
    });
    (void)f.completions.run(16);
    expect(f.http.waiting() > 0 && answers == 0, "the read waits for the server");
    f.source->cancel();
    expect(answers == 1 && failed, "a cancel answers it at once");
    f.settle();
    expect(answers == 1, "and only once");
    f.source.reset();
    f.settle();

    // The source goes away with a request on its way.
    Fixture dropped;
    bool answered = false;
    dropped.source->open([&](const MediaByteSource::InfoResult&) { answered = true; });
    dropped.source.reset();
    dropped.settle();
    expect(!answered, "a source that is gone answers nothing");
}

void parses_content_range() {
    const auto range = appfw::parse_content_range("bytes 5-9/20");
    expect(range && range->first == 5 && range->last == 9 && range->total == 20, "a range");
    for (const std::string_view bad : {"", "bytes 5-9/*", "bytes 9-5/20", "bytes 0-20/20",
                                       "items 0-1/2", "bytes 0-1/2x", "bytes -1/2"}) {
        expect(!appfw::parse_content_range(bad), bad);
    }
}

} // namespace

int main() {
    reads_ranges();
    plays_a_server_without_ranges();
    survives_a_bad_moment();
    reports_what_went_wrong();
    cancels();
    parses_content_range();
    return failures == 0 ? 0 : 1;
}
