// SPDX-License-Identifier: MIT
//
// Media Foundation over the app's HTTP service (issue #1303, Windows): the bytes of a clip come
// through `appfw::http_media_sources` from an in-memory server, never through a socket and never
// through Media Foundation's own network code. Checks the pictures, a seek, a server that fails and
// a close while a read waits. Skips without the codecs.

#include "playback_support.hpp"
#include "support/range_http_service.hpp"
#include "tessera/appfw/http_media_source.hpp"
#include "tessera/runtime/async.hpp"
#include "test_clip.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stop_token>
#include <string>
#include <thread>

namespace {

using namespace tessera::testing::media;

constexpr const char* kUrl = "https://example.com/clip.mp4";

// The thread an app drains its completion queue and answers its requests on.
class Server {
public:
    explicit Server(std::string file)
        : http(std::move(file)),
          thread_([this](const std::stop_token& stop) {
              while (!stop.stop_requested()) {
                  const std::size_t done = completions.run(16) + (held ? 0 : http.answer_all());
                  if (done == 0) {
                      std::this_thread::sleep_for(std::chrono::milliseconds(1));
                  }
              }
          }) {}

    tessera::net_test::RangeHttpService http;
    tessera::runtime::CompletionQueue completions;
    std::atomic<bool> held{false}; // requests stay unanswered

    // Blocks far smaller than the clip, so a read waits for the network again and again.
    [[nodiscard]] PlatformMediaConfig config() {
        PlatformMediaConfig result;
        result.open_url = tessera::appfw::http_media_sources(
            http, completions, {.block_bytes = 8192, .max_blocks = 6, .read_ahead_blocks = 2});
        return result;
    }

private:
    std::jthread thread_; // last: it ends before what it uses
};

void plays_over_http(const std::string& file) {
    Server server(file);
    const auto provider = create_platform_media_provider(server.config());
    const auto reader = PictureReader::create(0);
    Session session(*provider, kUrl, PreloadMode::Metadata);
    if (!expect(session.opened(), "a URL opens") ||
        !expect(reader != nullptr, "a device for the pictures")) {
        return;
    }
    expect(std::fabs(session.outcome.info.duration - 3.0) < 0.1, "with its duration");
    (void)provider->start_decoding(session.handle);
    session.open_audio();
    session.seek(0.0);
    std::uint32_t count = 0;
    bool in_order = true;
    while (const auto frame = session.next()) {
        const std::optional<Pixels> pixels = reader->read(*frame);
        in_order = in_order && pixels &&
                   picture_number(pixels->bytes.data(), pixels->pitch, pixels->width,
                                  pixels->height) == count;
        session.give_back(*frame);
        ++count;
    }
    expect(count == 90 && in_order, "every picture arrives in order");

    session.seek(1.0);
    const auto frame = session.next();
    expect(frame && std::fabs(frame->pts - 1.0) < 0.002, "a seek asks for other bytes");
    if (frame) {
        session.give_back(*frame);
    }
}

void a_failing_server_is_a_network_error(const std::string& file) {
    {
        Server server(file);
        server.http.status = 503;
        const auto provider = create_platform_media_provider(server.config());
        Session session(*provider, kUrl, PreloadMode::Auto);
        expect(!session.opened() && session.error && session.error->code == MediaErrorCode::Network,
               "a server that is down is a network error");
    }
    {
        Server server(file);
        server.http.status = 404;
        const auto provider = create_platform_media_provider(server.config());
        Session session(*provider, kUrl, PreloadMode::Auto);
        expect(!session.opened() && session.error &&
                   session.error->code == MediaErrorCode::SourceNotFound,
               "a missing file is not found");
    }
    {
        const auto provider = create_platform_media_provider();
        Session session(*provider, kUrl, PreloadMode::Auto);
        expect(session.error && session.error->code == MediaErrorCode::Network,
               "without a client there is no network");
    }
}

void a_close_never_waits_for_the_network(const std::string& file) {
    Server server(file);
    server.held = true;
    const auto provider = create_platform_media_provider(server.config());
    const double started = now_seconds();
    {
        const Session session(*provider, kUrl, PreloadMode::Auto);
        std::this_thread::sleep_for(std::chrono::milliseconds(50)); // it waits for its first bytes
    }
    expect(now_seconds() - started < 0.5, "a close does not wait");
    const double joining = now_seconds();
    {
        auto other = create_platform_media_provider(server.config());
        const Session session(*other, kUrl, PreloadMode::Auto);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    expect(now_seconds() - joining < 2.0, "and the decode thread ends without an answer");
}

int run() {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "tessera_media_network";
    std::filesystem::create_directories(folder);
    const std::string clip = (folder / "clip.mp4").string();
    if (write_test_clip(clip, {}) != ClipResult::Written) {
        tessera::testing::out() << "media_network: skipped (no Media Foundation codecs)\n";
        return 0;
    }
    std::ifstream in(clip, std::ios::binary);
    const std::string file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    expect(file.size() > 50'000, "the clip is larger than the kept blocks");
    plays_over_http(file);
    a_failing_server_is_a_network_error(file);
    a_close_never_waits_for_the_network(file);
    if (failures == 0) {
        tessera::testing::out() << "media_network: ok (" << file.size() << " bytes)\n";
    }
    return failures == 0 ? 0 : 1;
}

} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& error) {
        expect(false, error.what());
        return 1;
    }
}
