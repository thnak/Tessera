// SPDX-License-Identifier: MIT

// `screenshot` (issue #1147) over a fake renderer: the arguments it is given, the image block, each
// named failure, the confinement of the output path, and a reply larger than the output stream
// accepts at once.
//
// Usage: mcp_screenshot_tests <fake-preview> <scratch-dir>

#include "mcp_protocol.hpp"
#include "mcp_test_support.hpp"
#include "project_test_support.hpp"
#include "serve_stdio.hpp"
#include "session.hpp"
#include "tessera/harness/stdio_transport.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace {

namespace mcp = tessera::mcp;
namespace harness = tessera::harness;
namespace fs = std::filesystem;
using mcp_project_test::make_project;
using mcp_project_test::read_file;
using mcp_project_test::write_file;
using mcp_test::call;
using mcp_test::decode;
using mcp_test::expect;
using mcp_test::greet;
using mcp_test::result_is_error;
using mcp_test::result_text;
using mcp_test::string_at;

constexpr std::string_view kWho = "mcp_screenshot";

void set_environment(const char* name, const std::string& value) {
#if defined(_WIN32)
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

void open(mcp::McpSession& session, const fs::path& root) {
    greet(session, kWho);
    const std::string arguments = "{\"path\":\"" + root.generic_string() + "\"}";
    expect(!result_is_error(call(session, "open_project", arguments, kWho)),
           "mcp_screenshot: the project opens");
}

// The content blocks of a tool result, or null.
const harness::JsonValue::Array* content_of(const harness::JsonValue& response) {
    const harness::JsonValue* result = response.find("result");
    const harness::JsonValue* content = result == nullptr ? nullptr : result->find("content");
    return content == nullptr ? nullptr : content->as_array();
}

void expect_failure(mcp::McpSession& session, std::string_view code, std::string_view label) {
    const harness::JsonValue response = call(session, "screenshot", "{}", kWho);
    expect(result_is_error(response) &&
               result_text(response).find(std::string(code)) != std::string::npos,
           "mcp_screenshot: " + std::string(label) + ": " + result_text(response));
}

void test_picture(const fs::path& work) {
    // Spaces and shell syntax in the folder name reach the renderer as one argument.
    const fs::path root = make_project(work, "a b $(touch pwned) & c %d", false);
    write_file(root / "tessera.json", R"({"app":{"namespace":"mcp.fixture","entry":"ui/App.tsx"},)"
                                      R"("assets":{"fonts":["fonts/Body.ttf"]}})");
    write_file(root / "fonts/Body.ttf", "not really a font");
    mcp::McpSession session;
    open(session, root);
    (void)call(session, "set_viewport", R"({"width":"200","height":"100","dpr":"2"})", kWho);
    const harness::JsonValue response = call(session, "screenshot", "{}", kWho);
    expect(!result_is_error(response), "mcp_screenshot: renders: " + result_text(response));
    const harness::JsonValue document = decode(result_text(response), kWho);
    expect(string_at(document, "path") == ".tessera/screenshots/screenshot.png",
           "mcp_screenshot: the result names the project-relative path");
    expect(fs::is_regular_file(root / ".tessera/screenshots/screenshot.png"),
           "mcp_screenshot: the picture is in the project");
    expect(!fs::exists(root / ".tessera/screenshots/screenshot.partial1.png"),
           "mcp_screenshot: no partial file is left");
    expect(result_text(response).find(root.generic_string()) == std::string::npos,
           "mcp_screenshot: no absolute path in the result");
    const harness::JsonValue::Array* items = content_of(response);
    expect(items != nullptr && items->size() == 2, "mcp_screenshot: a text and an image block");
    if (items != nullptr && items->size() == 2) {
        expect(string_at(items->back(), "type") == "image" &&
                   string_at(items->back(), "mimeType") == "image/png" &&
                   string_at(items->back(), "data").starts_with("iVBORw0KGgo"),
               "mcp_screenshot: the image block is the PNG in base64");
    }
    const std::string arguments = read_file(root / ".tessera/screenshots/arguments.txt");
    expect(arguments.find("--project\n" + root.string() + "\n") != std::string::npos,
           "mcp_screenshot: the project folder is one argument");
    expect(arguments.find("--size\n200x100@2\n") != std::string::npos,
           "mcp_screenshot: the session viewport is rendered");
    expect(arguments.find("--font\n") != std::string::npos,
           "mcp_screenshot: the project's fonts are passed");

    const harness::JsonValue named =
        call(session, "screenshot", R"({"name":"after-click_2"})", kWho);
    expect(!result_is_error(named) &&
               fs::is_regular_file(root / ".tessera/screenshots/after-click_2.png"),
           "mcp_screenshot: `name` names the file");
}

void test_arguments_are_refused(const fs::path& work) {
    const fs::path root = make_project(work, "arguments", false);
    mcp::McpSession session;
    open(session, root);
    for (const char* arguments :
         {R"({"name":"../x"})", R"({"name":"a/b"})", R"({"name":""})", R"({"name":"a.png"})",
          R"({"name":7})", R"({"source":"export function A() { return <View />; }"})"}) {
        const harness::JsonValue response = call(session, "screenshot", arguments, kWho);
        expect(response.find("error") != nullptr,
               std::string("mcp_screenshot: refused: ") + arguments);
    }
    (void)call(session, "set_viewport", R"({"foldPosture":"book"})", kWho);
    expect_failure(session, mcp::kScreenshotUnsupportedCode, "a fold posture is named");
}

void test_failures(const fs::path& work, const std::string& fake) {
    const fs::path root = make_project(work, "failures", false);
    mcp::McpSession session;
    open(session, root);
    const fs::path picture = root / ".tessera/screenshots/screenshot.png";
    write_file(picture, "stale");

    set_environment("TESSERA_FAKE_PREVIEW", "fail");
    const harness::JsonValue failed = call(session, "screenshot", "{}", kWho);
    expect(result_text(failed).find(mcp::kScreenshotRenderFailedCode) != std::string::npos &&
               result_text(failed).find("exited with 1") != std::string::npos &&
               result_text(failed).find("fake_preview: no scene") != std::string::npos,
           "mcp_screenshot: a render error carries the renderer's words: " + result_text(failed));
    expect(result_text(failed).find(root.generic_string()) == std::string::npos,
           "mcp_screenshot: the renderer's words are redacted");
    expect(!fs::exists(picture), "mcp_screenshot: a failed render leaves no older picture");

    set_environment("TESSERA_FAKE_PREVIEW", "nothing");
    expect_failure(session, mcp::kScreenshotRenderFailedCode, "no PNG is a render failure");
    set_environment("TESSERA_FAKE_PREVIEW", "chatty");
    expect_failure(session, "last words", "a chatty renderer is drained");

    set_environment("TESSERA_FAKE_PREVIEW", "hang");
    set_environment("TESSERA_PREVIEW_TIMEOUT_MS", "200");
    expect_failure(session, mcp::kScreenshotTimeoutCode, "a hung renderer is stopped");
    set_environment("TESSERA_PREVIEW_TIMEOUT_MS", "");

    set_environment("TESSERA_PREVIEW_BIN", (work / "no-such-renderer").string());
    expect_failure(session, mcp::kScreenshotNoRendererCode, "a missing binary is named");
    set_environment("TESSERA_PREVIEW_BIN", (root / "ui/App.tsx").string());
    expect_failure(session, mcp::kScreenshotNoRendererCode, "a file that cannot run is named");
    set_environment("TESSERA_PREVIEW_BIN", fake);
    set_environment("TESSERA_FAKE_PREVIEW", "");
}

void test_link_is_refused(const fs::path& work) {
    const fs::path root = make_project(work, "linked", false);
    const fs::path outside = work / "outside";
    fs::create_directories(outside);
    std::error_code error;
    fs::create_directory_symlink(outside, root / ".tessera", error);
    if (error) {
        return; // the host does not let this user create links
    }
    mcp::McpSession session;
    open(session, root);
    const harness::JsonValue response = call(session, "screenshot", "{}", kWho);
    expect(result_is_error(response) && result_text(response).find("TESSERA_SEC_") == 0,
           "mcp_screenshot: a linked output directory is refused: " + result_text(response));
    expect(fs::is_empty(outside), "mcp_screenshot: nothing was written outside the project");
}

// An output stream that takes a few bytes at a time, as a full pipe does.
class NarrowStream final : public harness::StdioStream {
public:
    [[nodiscard]] harness::StdioIoResult read_some(std::span<char> buffer) override {
        const std::size_t count = std::min(buffer.size(), input.size() - position);
        if (count == 0) {
            return {harness::StdioIoStatus::EndOfStream, 0};
        }
        std::memcpy(buffer.data(), input.data() + position, count);
        position += count;
        return {harness::StdioIoStatus::Ok, count};
    }
    [[nodiscard]] harness::StdioIoResult write_some(std::string_view bytes) override {
        blocked = !blocked;
        if (blocked) {
            return {harness::StdioIoStatus::WouldBlock, 0};
        }
        const std::size_t count = std::min<std::size_t>(bytes.size(), 700);
        written.append(bytes.substr(0, count));
        return {harness::StdioIoStatus::Ok, count};
    }
    [[nodiscard]] bool wait_readable(std::chrono::milliseconds) override {
        return true;
    }
    std::string input;
    std::string written;
    std::size_t position = 0;
    bool blocked = false;
};

void test_large_reply_is_delivered() {
    auto stream = std::make_unique<NarrowStream>();
    NarrowStream& narrow = *stream;
    narrow.input =
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})"
        "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})"
        "\n";
    harness::StdioTransport transport(std::move(stream));
    mcp::McpSession session;
    mcp::ServeOptions options;
    options.output_blocked_sleep = {};
    const mcp::ServeResult result = mcp::serve_stdio(transport, session, options);
    expect(!result.failed && transport.pending_write_bytes() == 0 &&
               std::count(narrow.written.begin(), narrow.written.end(), '\n') == 2 &&
               narrow.written.ends_with("\n"),
           "mcp_screenshot: every byte of every reply is flushed before the loop returns");
}

void test_oversized_picture(const fs::path& work) {
    const fs::path root = make_project(work, "large", false);
    mcp::McpSession session;
    open(session, root);
    set_environment("TESSERA_FAKE_PREVIEW", "large");
    const harness::JsonValue response = call(session, "screenshot", "{}", kWho);
    const harness::JsonValue::Array* items = content_of(response);
    expect(!result_is_error(response) && items != nullptr && items->size() == 1 &&
               result_text(response).find("too large") != std::string::npos,
           "mcp_screenshot: a picture over the reply limit is left on disk only");
    set_environment("TESSERA_FAKE_PREVIEW", "");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        return 2;
    }
    const std::string fake = fs::absolute(argv[1]).string();
    const fs::path work = fs::absolute(argv[2]);
    fs::remove_all(work);
    fs::create_directories(work);
    set_environment("TESSERA_PREVIEW_BIN", fake);
    test_picture(work);
    test_arguments_are_refused(work);
    test_failures(work, fake);
    test_link_is_refused(work);
    test_large_reply_is_delivered();
    test_oversized_picture(work);
    if (mcp_test::failures == 0) {
        tessera::testing::out() << "mcp_screenshot: ok\n";
    }
    return mcp_test::failures == 0 ? 0 : 1;
}
