// SPDX-License-Identifier: MIT

#include "child_process.hpp"
#include "mcp_protocol.hpp"
#include "project_files.hpp"
#include "project_tools.hpp"
#include "screenshot_tool.hpp"
#include "tessera/hal/fold_posture.hpp"
#include "tessera/harness/json_write.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::mcp {
namespace {

namespace fs = std::filesystem;

constexpr std::chrono::milliseconds kDefaultTimeout{30'000};
constexpr std::chrono::milliseconds kMaxTimeout{600'000};
// A reply is one transport line of at most 1 MiB; a larger picture is left on disk only.
constexpr std::size_t kMaxInlineBase64 = 768U * 1024U;

std::string environment(const char* name) {
#if defined(_MSC_VER)
    // MSVC rejects std::getenv under /WX; _dupenv_s hands back an owned copy.
    char* value = nullptr;
    std::size_t length = 0;
    const bool read = _dupenv_s(&value, &length, name) == 0 && value != nullptr;
    std::string result = read ? value : "";
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value == nullptr ? std::string() : std::string(value);
#endif
}

ToolResult failed(std::string_view code, const std::string& message) {
    return ToolResult{true, std::string(code) + ": " + message};
}

// The renderer binary. Only the operator (an environment variable) or the installation decides
// which program runs: never a tool argument, the project folder or `PATH`.
std::expected<fs::path, ToolResult> find_renderer() {
    std::error_code error;
    const std::string override_path = environment("TESSERA_PREVIEW_BIN");
    if (!override_path.empty()) {
        if (fs::is_regular_file(override_path, error)) {
            return fs::absolute(override_path, error);
        }
        return std::unexpected(
            failed(kScreenshotNoRendererCode, "`TESSERA_PREVIEW_BIN` does not name a file"));
    }
    std::vector<fs::path> candidates;
    if (const fs::path self = current_executable_path(); !self.empty()) {
#if defined(_WIN32)
        candidates.push_back(self.parent_path() / "tessera_preview.exe");
#else
        candidates.push_back(self.parent_path() / "tessera_preview");
#endif
    }
#if defined(TESSERA_MCP_PREVIEW_PATH)
    candidates.emplace_back(TESSERA_MCP_PREVIEW_PATH);
#endif
    for (const fs::path& candidate : candidates) {
        if (fs::is_regular_file(candidate, error)) {
            return candidate;
        }
    }
    return std::unexpected(
        failed(kScreenshotNoRendererCode,
               "no `tessera_preview` beside this server or in its build tree; build the "
               "`tessera_preview_cli` target or set `TESSERA_PREVIEW_BIN`"));
}

std::chrono::milliseconds render_timeout() {
    const std::string text = environment("TESSERA_PREVIEW_TIMEOUT_MS");
    long long value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size() || value <= 0) {
        return kDefaultTimeout;
    }
    return std::min(std::chrono::milliseconds(value), kMaxTimeout);
}

std::string number_text(float value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

// The output directory under `root`, created as needed. No component may be a symbolic link, so
// the picture cannot land outside the project.
std::expected<fs::path, ToolResult> output_directory(const fs::path& root) {
    fs::path directory = root;
    for (const char* part : {".tessera", "screenshots"}) {
        directory /= part;
        std::error_code error;
        const fs::file_status status = fs::symlink_status(directory, error);
        if (status.type() == fs::file_type::not_found) {
            fs::create_directory(directory, error);
            if (!error) {
                continue;
            }
        } else if (!error && fs::is_directory(status)) {
            continue;
        }
        return std::unexpected(failed("TESSERA_SEC_PATH_ESCAPE",
                                      "`" + std::string(kScreenshotDirectory) +
                                          "` is a link or cannot be a directory of the project"));
    }
    return directory;
}

std::string base64(std::string_view bytes) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t at = 0; at < bytes.size(); at += 3) {
        const std::size_t count = std::min<std::size_t>(3, bytes.size() - at);
        std::uint32_t group = 0;
        for (std::size_t i = 0; i < 3; ++i) {
            group <<= 8U;
            group |= i < count ? static_cast<unsigned char>(bytes[at + i]) : 0U;
        }
        for (std::size_t i = 0; i < 4; ++i) {
            out += i <= count ? kAlphabet[(group >> (18U - 6U * i)) & 63U] : '=';
        }
    }
    return out;
}

// The width and height of a PNG's IHDR, or false when the bytes are not one.
bool png_size(std::string_view bytes, std::int64_t& width, std::int64_t& height) {
    if (bytes.size() < 24 || bytes.substr(0, 8) != std::string_view("\x89PNG\r\n\x1a\n", 8)) {
        return false;
    }
    const auto big_endian = [bytes](std::size_t at) {
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            value = (value << 8U) | static_cast<unsigned char>(bytes[at + i]);
        }
        return static_cast<std::int64_t>(value);
    };
    width = big_endian(16);
    height = big_endian(20);
    return true;
}

// The renderer's last words for a result: no host path of the project, printable ASCII only (the
// tail may start inside a UTF-8 sequence, and the reply must be valid text).
std::string report_tail(std::string output, const fs::path& root) {
    output = redact_root(std::move(output), root);
    for (char& c : output) {
        const auto byte = static_cast<unsigned char>(c);
        if (c != '\n' && (byte < 0x20 || byte >= 0x7f)) {
            c = c == '\r' || c == '\t' ? ' ' : '?';
        }
    }
    return output;
}

std::vector<fs::path> project_fonts(const ProjectListing& listing, const fs::path& root) {
    std::vector<fs::path> fonts;
    for (const ListedFile& file : listing.files) {
        if (file.link || file.kind != policy::ProjectFileKind::Asset) {
            continue;
        }
        const std::string extension = fs::path(file.path).extension().string();
        if (extension == ".ttf" || extension == ".otf" || extension == ".ttc") {
            fonts.push_back(root / fs::path(file.path));
        }
    }
    return fonts;
}

} // namespace

bool is_screenshot_name(std::string_view name) noexcept {
    return !name.empty() && name.size() <= 64 && std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '_' || c == '-';
    });
}

ToolResult run_screenshot_tool(SessionState& state, std::string_view name) {
    const OpenProject* project = state.resolved_project();
    if (project == nullptr) {
        return failed("TESSERA_SEC_PATH_ESCAPE", "the project root cannot be read");
    }
    const ViewportState viewport = state.viewport();
    if (viewport.posture == hal::FoldPosture::Book ||
        viewport.posture == hal::FoldPosture::Tabletop) {
        return failed(kScreenshotUnsupportedCode,
                      "the native renderer has no fold posture; set `foldPosture` to `flat`");
    }
    std::error_code error;
    const fs::path root = fs::absolute(project->directory, error);
    if (error) {
        return failed("TESSERA_SEC_PATH_ESCAPE", "the project root cannot be read");
    }
    const auto listing = list_project(root);
    if (!listing) {
        return failed(listing.error().code, listing.error().message);
    }
    const auto renderer = find_renderer();
    if (!renderer) {
        return renderer.error();
    }
    const auto directory = output_directory(root);
    if (!directory) {
        return directory.error();
    }

    // `--png-dir` numbers the frame itself, so a `%d` in the project's own path is never read as
    // the renderer's frame pattern. The picture takes its name only once the render succeeded.
    const std::string stem(name);
    const fs::path partial = *directory / (stem + ".partial1.png");
    const fs::path target = *directory / (stem + ".png");
    fs::remove(partial, error);
    if (!error) {
        fs::remove(target, error); // a failed render must not leave an older picture behind
    }
    if (error) {
        return failed("TESSERA_SEC_PATH_ESCAPE", "the previous screenshot cannot be replaced");
    }

    std::vector<fs::path> arguments = {"--project",
                                       root,
                                       "--png-dir",
                                       *directory,
                                       "--png",
                                       stem + ".partial.png",
                                       "--size",
                                       number_text(viewport.width) + "x" +
                                           number_text(viewport.height) + "@" +
                                           number_text(viewport.dpr)};
    const std::vector<fs::path> fonts = project_fonts(*listing, root);
    for (const fs::path& font : fonts) {
        arguments.emplace_back("--font");
        arguments.push_back(font);
    }

    const std::chrono::milliseconds timeout = render_timeout();
    const ChildResult child = run_child(*renderer, arguments, timeout);
    const auto render_failure = [&](std::string_view code, const std::string& what) {
        std::error_code ignored;
        fs::remove(partial, ignored);
        const std::string tail = report_tail(child.output, root);
        return failed(code, tail.empty() ? what : what + ":\n" + tail);
    };
    switch (child.outcome) {
    case ChildOutcome::StartFailed:
        return render_failure(kScreenshotNoRendererCode, "the renderer cannot be started");
    case ChildOutcome::TimedOut:
        return render_failure(kScreenshotTimeoutCode, "the renderer was stopped after " +
                                                          std::to_string(timeout.count()) + " ms");
    case ChildOutcome::Crashed:
        return render_failure(kScreenshotRenderFailedCode,
                              "the renderer crashed (" + std::to_string(child.exit_code) + ")");
    case ChildOutcome::Exited:
        if (child.exit_code != 0) {
            return render_failure(kScreenshotRenderFailedCode,
                                  "the renderer exited with " + std::to_string(child.exit_code));
        }
        break;
    }

    std::string bytes;
    if (fs::is_regular_file(fs::symlink_status(partial, error))) {
        std::ifstream in(partial, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::int64_t width = 0;
    std::int64_t height = 0;
    if (!png_size(bytes, width, height)) {
        return render_failure(kScreenshotRenderFailedCode, "the renderer wrote no PNG");
    }
    fs::rename(partial, target, error);
    if (error) {
        return render_failure(kScreenshotRenderFailedCode, "the picture cannot be renamed");
    }

    std::string encoded = base64(bytes);
    const bool inlined = encoded.size() <= kMaxInlineBase64;
    JsonValue notes = JsonValue::array();
    if (fonts.empty()) {
        notes.push_back(
            JsonValue::string("the project lists no font in `assets`, so text is drawn as boxes"));
    }
    if (!state.pending_edits().empty()) {
        notes.push_back(
            JsonValue::string("pending `apply_edits` text is not in the picture until written"));
    }
    if (!inlined) {
        notes.push_back(
            JsonValue::string("the picture is too large for one reply; read it from `path`"));
    }
    JsonValue document = JsonValue::object();
    document.set("path",
                 JsonValue::string(std::string(kScreenshotDirectory) + "/" + stem + ".png"));
    document.set("width", JsonValue::integer(width));
    document.set("height", JsonValue::integer(height));
    document.set("size", JsonValue::integer(static_cast<std::int64_t>(bytes.size())));
    document.set("digest",
                 JsonValue::string("sha256:" + tessera::ui::automation::to_hex(
                                                   tessera::ui::automation::sha256(bytes))));
    document.set("golden", JsonValue::boolean(false));
    document.set("notes", std::move(notes));
    auto text = tessera::harness::to_json(document);
    if (!text) {
        return failed(kScreenshotRenderFailedCode, "the summary cannot be encoded");
    }
    ToolResult result{false, std::move(*text)};
    if (inlined) {
        result.png_base64 = std::move(encoded);
    }
    return result;
}

} // namespace tessera::mcp
