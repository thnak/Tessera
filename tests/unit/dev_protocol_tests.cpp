// SPDX-License-Identifier: MIT

// The line protocol of a dev session when a reply is large: one over the transport's line limit,
// and more replies than the peer has read yet.

#include "dev_commands.hpp"
#include "dev_protocol.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace dev = tessera::dev;
namespace fs = std::filesystem;
namespace harness = tessera::harness;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "dev_protocol: " << message << "\n";
        ++failures;
    }
}

void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// `rows` components of 20 texts of `length` characters each: a snapshot as large as wanted from a
// small source.
std::unique_ptr<dev::DevSession> open(const fs::path& root, int rows, std::size_t length) {
    fs::remove_all(root);
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"dev.large"}})");
    std::string app = "function Row(): Node {\n  return (<View>";
    for (int i = 0; i < 20; ++i) {
        app += "<Text>" + std::string(length, 'x') + "</Text>";
    }
    app += "</View>);\n}\nexport function App(): Node {\n  return (<View>";
    for (int i = 0; i < rows; ++i) {
        app += "<Row />";
    }
    app += "</View>);\n}\n";
    write_file(root / "ui/App.tsx", app);
    dev::DevOptions options;
    options.project = root;
    options.backend = "null";
    auto opened = dev::DevSession::open(std::move(options));
    expect(opened.has_value() && (*opened)->running(), "the project opens and builds");
    return opened ? std::move(*opened) : nullptr;
}

// What the peer sent and took. `room` is how much it takes per write; 0 is a peer not reading.
struct Peer {
    std::string input;
    std::string output;
    std::size_t room = 0;

    [[nodiscard]] std::vector<std::string> lines() const {
        std::vector<std::string> out;
        for (std::size_t at = 0, end = 0; (end = output.find('\n', at)) != std::string::npos;
             at = end + 1) {
            out.push_back(output.substr(at, end - at));
        }
        return out;
    }
};

class PeerStream final : public harness::StdioStream {
public:
    explicit PeerStream(Peer& peer)
        : peer_(peer) {}
    harness::StdioIoResult read_some(std::span<char> buffer) override {
        if (peer_.input.empty()) {
            return {harness::StdioIoStatus::WouldBlock, 0};
        }
        const std::size_t count = std::min(buffer.size(), peer_.input.size());
        std::copy_n(peer_.input.data(), count, buffer.data());
        peer_.input.erase(0, count);
        return {harness::StdioIoStatus::Ok, count};
    }
    harness::StdioIoResult write_some(std::string_view bytes) override {
        if (peer_.room == 0) {
            return {harness::StdioIoStatus::WouldBlock, 0};
        }
        const std::size_t count = std::min(bytes.size(), peer_.room);
        peer_.output.append(bytes.substr(0, count));
        return {harness::StdioIoStatus::Ok, count};
    }

private:
    Peer& peer_;
};

std::string request(int id, std::string_view rest) {
    return R"({"protocolVersion":1,"id":")" + std::to_string(id) + R"(",)" + std::string(rest) +
           "}";
}

void test_oversized_reply(const fs::path& root) {
    const auto session = open(root, 100, 700);
    if (session == nullptr) {
        return;
    }
    const dev::DevReply reply = dev::handle_request(*session, request(1, R"("cmd":"snapshot")"));
    expect(reply.line.size() <= harness::kMaxLineBytes,
           "a reply fits a line: " + std::to_string(reply.line.size()) + " bytes");
    expect(reply.line.find(R"("ok":false)") != std::string::npos &&
               reply.line.find(R"("id":"1")") != std::string::npos &&
               reply.line.find("lineCap") != std::string::npos && !reply.close,
           "an oversized reply is an error for its request");

    const fs::path file = root / "snapshot.json";
    const dev::DevReply written = dev::handle_request(
        *session, request(2, R"("cmd":"snapshot","path":")" + file.generic_string() + R"(")"));
    expect(written.line.find(R"("ok":true)") != std::string::npos, "with `path` it succeeds");
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto document = harness::parse_json(text);
    expect(text.size() > harness::kMaxLineBytes && document && document->is_object() &&
               document->find("snapshot") != nullptr,
           "and the file holds the whole snapshot");

    const std::string event = dev::reload_event(*session, "reload", true, 100);
    expect(event.find(R"("event":"reload")") != std::string::npos &&
               event.find("TESSERA_DEV_LINE_CAP") != std::string::npos,
           "an event over the cap keeps its name and says so");
}

// A window's protocol with a peer that sends several requests before it reads any reply.
void test_slow_peer(const fs::path& root) {
    const auto session = open(root, 30, 700);
    if (session == nullptr) {
        return;
    }
    Peer peer;
    constexpr int kRequests = 6; // together far past the transport's 2 MiB queue
    for (int id = 1; id <= kRequests; ++id) {
        peer.input += request(id, R"("cmd":"snapshot")") + "\n";
    }
    peer.input += request(99, R"("cmd":"close")") + "\n";
    dev::DevReloader reloader(*session);
    dev::DevWindowProtocol protocol(std::make_unique<PeerStream>(peer));
    bool changed = false;
    bool alive = true;
    for (int i = 0; i < 20; ++i) {
        alive = alive && protocol.step(*session, reloader, changed);
    }
    expect(alive && protocol.sending() && peer.output.empty(),
           "a peer that is not reading does not end the session");

    peer.room = std::size_t{64} * 1024; // a pipe's worth at a time
    for (int i = 0; i < 2000 && alive; ++i) {
        alive = protocol.step(*session, reloader, changed);
    }
    expect(!alive, "close ends it once the earlier replies are out");
    protocol.finish(std::chrono::seconds(5));
    const std::vector<std::string> lines = peer.lines();
    expect(lines.size() == kRequests + 1, "every reply arrives: " + std::to_string(lines.size()));
    for (std::size_t i = 0; i + 1 < lines.size(); ++i) {
        const auto reply = harness::parse_json(lines[i]);
        expect(reply.has_value() &&
                   lines[i].find(R"("id":")" + std::to_string(i + 1) + R"(")") !=
                       std::string::npos &&
                   lines[i].size() > 512U * 1024U,
               "whole and in order");
    }
}

// Lines queued faster than the peer reads them: none is lost, and a peer that stops does not hold
// the exit.
void test_outbox() {
    Peer peer;
    harness::StdioTransport transport(std::make_unique<PeerStream>(peer));
    dev::DevOutbox outbox(transport);
    for (char c = 'a'; c < 'f'; ++c) {
        expect(outbox.send(std::string(harness::kMaxLineBytes, c)), "queued");
    }
    expect(!outbox.drain(std::chrono::milliseconds(20)) && !outbox.idle(),
           "draining gives up on a peer that takes nothing");
    peer.room = std::size_t{64} * 1024;
    expect(outbox.drain() && outbox.idle(), "drains");
    const std::vector<std::string> lines = peer.lines();
    expect(lines.size() == 5 && lines.back() == std::string(harness::kMaxLineBytes, 'e'),
           "all five lines arrive");
}

} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "tessera_dev_protocol_tests";
    test_oversized_reply(root / "oversized");
    test_slow_peer(root / "slow");
    test_outbox();
    std::error_code error;
    fs::remove_all(root, error);
    return failures == 0 ? 0 : 1;
}
