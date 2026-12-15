// SPDX-License-Identifier: MIT

// The project-folder tools of `tessera-mcp` (issue #406, docs/specs/designer-studio-v1.md section
// 8): `list_files`, the folder-wide `diagnostics` and `get_ir`, and the three ways the folder is
// chosen (an explicit `open_project`, the client's `roots`, the server's working directory). The
// listing and the compile run over real files under the build tree; the policy that judges them is
// the shared `tessera::schema` unit, whose own cases are in `schema_project_files_tests`.
//
// Usage: mcp_project_tests <path-to-tessera-mcp> <scratch-dir>
// Deterministic: fixed files, no clock, no network. Exit 0 pass, 1 failure, 2 usage.

#include "mcp_test_support.hpp"
#include "project_files.hpp"
#include "project_test_support.hpp"
#include "regenerate.hpp"
#include "session.hpp"
#include "tessera/schema/project_files.hpp"
#include "tessera/ui/automation/sha256.hpp"
#include "tool_session.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(TESSERA_NO_SUBPROCESS) ||                                                              \
    (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
#define TESSERA_MCP_NO_SUBPROCESS 1
#endif

namespace {

namespace fs = std::filesystem;
namespace mcp = tessera::mcp;
namespace harness = tessera::harness;
namespace cli = tessera::compiler::codegen::cli;
using mcp_project_test::file_entry;
using mcp_project_test::file_uri;
using mcp_project_test::quoted_arg;
using mcp_project_test::send;
using mcp_project_test::sha256_of;
using mcp_test::call;
using mcp_test::decode;
using mcp_test::expect;
using mcp_test::result_is_error;
using mcp_test::result_text;
using mcp_test::string_at;

using mcp_project_test::listing_of;
using mcp_project_test::make_project;
using mcp_project_test::open_project;
using mcp_project_test::read_file;
using mcp_project_test::write_file;

constexpr std::string_view kWho = "mcp_project";

void test_listing(const fs::path& base) {
    const fs::path root = make_project(base, "listing", true);
    mcp::McpSession session;
    mcp_test::greet(session, kWho);
    open_project(session, root);

    const harness::JsonValue listing = listing_of(session);
    expect(string_at(listing, "rootSource") == "argument", "mcp_project: an explicit root says so");
    expect(string_at(listing, "folder") == "listing", "mcp_project: the root is named by folder");

    struct Want {
        std::string_view path;
        std::string_view kind;
        bool readable;
    };
    const Want wanted[] = {
        {"tessera.json", "config", true}, {"ui/App.tsx", "source", true},
        {"ui/Ok.tsx", "source", true},    {"ui/app.css", "style", true},
        {"src/Impl.cpp", "other", false}, {"node_modules", "other", false},
    };
    for (const Want& want : wanted) {
        const harness::JsonValue* entry = file_entry(listing, want.path);
        expect(entry != nullptr, "mcp_project: the listing names " + std::string(want.path));
        if (entry == nullptr) {
            continue;
        }
        expect(string_at(*entry, "kind") == want.kind,
               "mcp_project: " + std::string(want.path) + " has kind " + std::string(want.kind));
        const harness::JsonValue* readable = entry->find("readable");
        expect(readable != nullptr && readable->as_bool() == std::optional<bool>(want.readable),
               "mcp_project: " + std::string(want.path) + " readability");
        expect((entry->find("digest") != nullptr) == want.readable,
               "mcp_project: only a readable file carries a digest");
    }
    expect(file_entry(listing, "node_modules/dep/index.tsx") == nullptr,
           "mcp_project: a pruned directory is one entry and is never entered");

    const harness::JsonValue* app = file_entry(listing, "ui/App.tsx");
    expect(app != nullptr && string_at(*app, "digest") == tessera::schema::project_file_digest(
                                                              read_file(root / "ui/App.tsx")),
           "mcp_project: the digest is the shared digest of the file bytes");

    // Absolute host paths never leave the server.
    const std::string text = result_text(call(session, "list_files", "{}", kWho));
    expect(text.find(root.generic_string()) == std::string::npos &&
               text.find(root.parent_path().generic_string()) == std::string::npos,
           "mcp_project: the listing holds no absolute path");

    // Sorted by path, in byte order: the same listing every time.
    const harness::JsonValue::Array* files = listing.find("files")->as_array();
    bool sorted = true;
    for (std::size_t i = 1; i < files->size(); ++i) {
        sorted = sorted && string_at((*files)[i - 1], "path") < string_at((*files)[i], "path");
    }
    expect(sorted, "mcp_project: the listing is sorted by path");
}

// The folder-wide document equals what `tessera_codegen --diagnostics-json` writes for the same
// files, run from the project folder with the same relative inputs.
void test_folder_diagnostics_parity(const fs::path& base) {
    const fs::path root = make_project(base, "parity", true);
    mcp::McpSession session;
    mcp_test::greet(session, kWho);
    open_project(session, root);

    const std::string tool_document = result_text(call(session, "diagnostics", "{}", kWho));
    expect(!tool_document.empty(), "mcp_project: the folder diagnostics call answers");

    const fs::path previous = fs::current_path();
    fs::current_path(root);
    cli::Options options;
    options.inputs = {"ui/App.tsx", "ui/Ok.tsx"}; // the entry first, then the rest by path
    options.diagnostics_json_path = (base / "parity.diagnostics.json").string();
    const cli::Outcome outcome = cli::run(options);
    fs::current_path(previous);
    expect(outcome.exit_code == 1, "mcp_project: the CLI finds the broken entry");
    expect(tool_document == read_file(options.diagnostics_json_path),
           "mcp_project: the folder document is byte-identical to the CLI's");

    const harness::JsonValue parsed = decode(tool_document, kWho);
    const harness::JsonValue* list = parsed.find("diagnostics");
    expect(list != nullptr && list->as_array() != nullptr && list->as_array()->size() == 1,
           "mcp_project: one diagnostic from the broken entry");
    expect(string_at(parsed, "file") == "ui/App.tsx",
           "mcp_project: spans are project-relative, never absolute");

    const harness::JsonValue ir = call(session, "get_ir", "{}", kWho);
    expect(result_is_error(ir) && result_text(ir) == tool_document,
           "mcp_project: get_ir over a broken folder returns the diagnostics with isError");
}

void test_folder_ir(const fs::path& base) {
    const fs::path root = make_project(base, "clean", false);
    mcp::McpSession session;
    mcp_test::greet(session, kWho);
    open_project(session, root);

    const harness::JsonValue response = call(session, "get_ir", "{}", kWho);
    expect(!result_is_error(response), "mcp_project: a clean folder lowers");
    const harness::JsonValue module = decode(result_text(response), kWho);
    expect(module.find("components") != nullptr && module.find("diagnosticsVersion") == nullptr,
           "mcp_project: get_ir returns the IR document");
    const harness::JsonValue* components = module.find("components");
    expect(components != nullptr && components->as_array() != nullptr &&
               components->as_array()->size() == 2,
           "mcp_project: both source files of the folder are in the module");

    const harness::JsonValue diagnostics = call(session, "diagnostics", "{}", kWho);
    const harness::JsonValue document = decode(result_text(diagnostics), kWho);
    const harness::JsonValue* list = document.find("diagnostics");
    expect(list != nullptr && list->as_array() != nullptr && list->as_array()->empty(),
           "mcp_project: a clean folder reports no diagnostics");

    // The in-memory mode is untouched: `source` still compiles the text it carries.
    const harness::JsonValue inline_call = call(
        session, "diagnostics",
        R"({"source":"export function Tag() {\n  return <NotAThing />;\n}\n","file":"ui/Tag.tsx"})",
        kWho);
    expect(string_at(decode(result_text(inline_call), kWho), "file") == "ui/Tag.tsx",
           "mcp_project: a call with `source` keeps the in-memory behaviour");
}

void test_root_resolution(const fs::path& base) {
    const fs::path first = make_project(base, "root_a", false);
    const fs::path second = make_project(base, "root_b", false);

    // The client declares `roots`: after `initialized` the server asks, and the answer is the root.
    {
        mcp::McpSession session;
        const auto init = send(
            session,
            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{"roots":{"listChanged":true}},"clientInfo":{"name":"t","version":"1"}}})");
        expect(init.answered, "mcp_project: the handshake with a roots capability is answered");
        const auto acknowledged =
            send(session, R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
        expect(!acknowledged.answered, "mcp_project: the acknowledgement is not answered");
        expect(acknowledged.outbound.size() == 1,
               "mcp_project: the server asks for the roots after the handshake");
        if (acknowledged.outbound.size() == 1) {
            const harness::JsonValue request = decode(acknowledged.outbound.front(), kWho);
            expect(string_at(request, "method") == "roots/list",
                   "mcp_project: the server's request is roots/list");
            expect(string_at(request, "id") == "tessera-roots-1",
                   "mcp_project: the request id is the documented one");
        }
        // An answer with another id is not ours and changes nothing.
        send(session, R"({"jsonrpc":"2.0","id":"someone-else","result":{"roots":[{"uri":")" +
                          file_uri(second) + R"("}]}})");
        expect(!session.state().project().has_value(),
               "mcp_project: a response with an unknown id is dropped");

        send(session, R"({"jsonrpc":"2.0","id":"tessera-roots-1","result":{"roots":[{"uri":")" +
                          file_uri(first) + R"("}]}})");
        const harness::JsonValue listing = listing_of(session);
        expect(string_at(listing, "rootSource") == "roots",
               "mcp_project: the client's root is used");
        expect(string_at(listing, "folder") == "root_a", "mcp_project: the first root is chosen");

        // The client's roots changed: ask again, and the new answer wins.
        const auto changed =
            send(session, R"({"jsonrpc":"2.0","method":"notifications/roots/list_changed"})");
        expect(changed.outbound.size() == 1, "mcp_project: a changed root list is asked for again");
        send(session, R"({"jsonrpc":"2.0","id":"tessera-roots-2","result":{"roots":[{"uri":")" +
                          file_uri(second) + R"("}]}})");
        expect(string_at(listing_of(session), "folder") == "root_b",
               "mcp_project: the re-resolved root replaces the old one");

        // An explicit open_project overrides both, and a later roots answer cannot undo it.
        open_project(session, first);
        send(session, R"({"jsonrpc":"2.0","method":"notifications/roots/list_changed"})");
        send(session, R"({"jsonrpc":"2.0","id":"tessera-roots-3","result":{"roots":[{"uri":")" +
                          file_uri(second) + R"("}]}})");
        const harness::JsonValue pinned = listing_of(session);
        expect(string_at(pinned, "rootSource") == "argument" &&
                   string_at(pinned, "folder") == "root_a",
               "mcp_project: an explicit open_project overrides the client's roots");
    }

    // Without the capability the server never asks.
    {
        mcp::McpSession session;
        mcp_test::greet(session, kWho);
        const auto acknowledged =
            send(session, R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
        expect(acknowledged.outbound.empty(),
               "mcp_project: a client without the roots capability is not asked");
    }

    // The working directory is the root when nothing else says; a remote root is refused.
    {
        const fs::path previous = fs::current_path();
        fs::current_path(first);
        mcp::McpSession session;
        mcp_test::greet(session, kWho);
        const harness::JsonValue listing = listing_of(session);
        expect(string_at(listing, "rootSource") == "cwd" &&
                   string_at(listing, "folder") == "root_a",
               "mcp_project: the working directory is the default root");
        expect(file_entry(listing, "ui/App.tsx") != nullptr,
               "mcp_project: and its files are listed with no open_project");
        fs::current_path(previous);
    }
    {
        const fs::path previous = fs::current_path();
        fs::current_path(second);
        mcp::McpSession session;
        send(
            session,
            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{"roots":{}},"clientInfo":{"name":"t","version":"1"}}})");
        send(session, R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
        send(
            session,
            R"({"jsonrpc":"2.0","id":"tessera-roots-1","result":{"roots":[{"uri":"file://other-host/share/p"},{"uri":"https://example.test/x"}]}})");
        expect(string_at(listing_of(session), "rootSource") == "cwd",
               "mcp_project: a remote or non-file root falls back to the working directory");
        fs::current_path(previous);
    }

    expect(mcp::path_from_file_uri("file:///home/dev/my%20project") == "/home/dev/my project",
           "mcp_project: a POSIX file URI decodes");
    expect(mcp::path_from_file_uri("file:///C:/Users/dev/p") == "C:/Users/dev/p",
           "mcp_project: a Windows drive URI drops the leading slash");
    expect(mcp::path_from_file_uri("file://localhost/home/dev") == "/home/dev",
           "mcp_project: localhost names this machine");
    expect(mcp::path_from_file_uri("file://host/home/dev").empty(),
           "mcp_project: another host is refused");
    expect(mcp::path_from_file_uri("http://example.test/").empty(),
           "mcp_project: another scheme is refused");
    expect(mcp::path_from_file_uri("file:///a%00b").empty(),
           "mcp_project: an encoded NUL is refused");
    expect(mcp::path_from_file_uri("file:///a%2").empty(),
           "mcp_project: a truncated escape is refused");
}

void test_refusals(const fs::path& base) {
    // A symbolic link that leaves the root is refused with the named error. Creating one may need a
    // privilege (Windows), so the case is skipped, loudly, when the host cannot.
    {
        const fs::path root = make_project(base, "escape", false);
        const fs::path outside = make_project(base, "escape_target", false);
        std::error_code error;
        fs::create_directory_symlink(outside, root / "link", error);
        if (error) {
            tessera::testing::err() << "mcp_project: symbolic links unavailable ("
                                    << error.message() << "); the escape case is skipped\n";
        } else {
            mcp::McpSession session;
            mcp_test::greet(session, kWho);
            open_project(session, root);
            const harness::JsonValue response = call(session, "list_files", "{}", kWho);
            expect(result_is_error(response) &&
                       result_text(response).starts_with("TESSERA_SEC_PATH_ESCAPE:"),
                   "mcp_project: a symlink out of the root is a named refusal");
            expect(result_text(response).find("link") != std::string::npos &&
                       result_text(response).find(outside.generic_string()) == std::string::npos,
                   "mcp_project: it names the link, never an absolute path");
            const harness::JsonValue diagnostics = call(session, "diagnostics", "{}", kWho);
            expect(result_is_error(diagnostics),
                   "mcp_project: the compile tools refuse the same folder");
        }
    }

    // A symlinked `tessera.json` is listed (`link`) and never followed: the config read must go
    // through the walk's verdict rather than opening the path, or `assets.theme` from outside the
    // root would be read (issue #1484). Here the threat is a link at the config path itself.
    {
        const fs::path root = make_project(base, "config_link", false);
        std::error_code error;
        // An in-root link is listed, never followed (an out-of-root link would be refused by the
        // walk itself, which the escape case above covers). The config is a link, so the walk's
        // verdict is `link` and the listing must not read through it.
        write_file(root / "real.json", R"({"app":{"entry":"ui/App.tsx"}})");
        fs::remove(root / "tessera.json", error);
        error.clear();
        fs::create_symlink("real.json", root / "tessera.json", error);
        if (error) {
            tessera::testing::err()
                << "mcp_project: symbolic links unavailable (" << error.message()
                << "); the symlinked-config case is skipped\n";
        } else {
            mcp::McpSession session;
            mcp_test::greet(session, kWho);
            open_project(session, root);
            const harness::JsonValue listing = listing_of(session);
            const harness::JsonValue* config = file_entry(listing, "tessera.json");
            expect(config != nullptr && string_at(*config, "kind") == "other",
                   "mcp_project: a symlinked config is listed as other, not read (#1484)");
            expect(string_at(listing, "rootSource") == "argument",
                   "mcp_project: the listing still succeeds with a symlinked config");
            // The listing's JSON has no `entry`/`outDir` to inspect, so assert the read path every
            // tool uses: a `link` verdict must refuse rather than open the path (issue #1484).
            mcp::ListedFile linked{
                "tessera.json", mcp::policy::ProjectFileKind::Config, 32, {}, true};
            expect(!mcp::read_listed_text(root, linked).has_value(),
                   "mcp_project: read_listed_text refuses a listed link (#1484)");
        }
    }

    // Too many files: the count limit names itself.
    {
        const fs::path root = make_project(base, "many", false);
        for (std::size_t i = 0; i < tessera::schema::kMaxProjectFiles; ++i) {
            write_file(root / "ui" / ("n" + std::to_string(i) + ".txt"), "x");
        }
        mcp::McpSession session;
        mcp_test::greet(session, kWho);
        open_project(session, root);
        const harness::JsonValue response = call(session, "list_files", "{}", kWho);
        expect(result_is_error(response) &&
                   result_text(response).starts_with("TESSERA_SEC_FILE_LIMIT:"),
               "mcp_project: a folder over the file limit is refused with the named error");
    }

    // One accepted file over 1 MiB: refused, naming the file.
    {
        const fs::path root = make_project(base, "big", false);
        write_file(root / "ui/Big.tsx",
                   std::string(tessera::schema::kMaxProjectFileBytes + 1, ' '));
        mcp::McpSession session;
        mcp_test::greet(session, kWho);
        open_project(session, root);
        const harness::JsonValue response = call(session, "list_files", "{}", kWho);
        expect(result_is_error(response) &&
                   result_text(response).starts_with("TESSERA_SEC_FILE_LIMIT:") &&
                   result_text(response).find("ui/Big.tsx") != std::string::npos,
               "mcp_project: an over-size source file names itself");
    }

    // The same size in a file that is not accepted costs nothing: it is listed and never read.
    {
        const fs::path root = make_project(base, "big_other", false);
        write_file(root / "src/blob.bin",
                   std::string(tessera::schema::kMaxProjectFileBytes + 1, 'x'));
        mcp::McpSession session;
        mcp_test::greet(session, kWho);
        open_project(session, root);
        const harness::JsonValue listing = listing_of(session);
        const harness::JsonValue* blob = file_entry(listing, "src/blob.bin");
        expect(blob != nullptr && string_at(*blob, "kind") == "other",
               "mcp_project: an unaccepted large file is listed as other");
    }
}
#if !defined(TESSERA_MCP_NO_SUBPROCESS)

// ---- `generate` (issue #407) ----------------------------------------------------------------

// The real process started in the project folder, with no `open_project` and no roots capability:
// `list_files` answers for the working directory.
void test_process_in_project_directory(const fs::path& executable, const fs::path& base) {
    const fs::path root = make_project(base, "process_cwd", false);
    const std::string transcript =
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"t","version":"1"}}})"
        "\n"
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})"
        "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"list_files","arguments":{}}})"
        "\n";
    const fs::path input = base / "process_cwd.in.jsonl";
    const fs::path output = base / "process_cwd.out.jsonl";
    write_file(input, transcript);
#ifdef _WIN32
    const std::string command =
        "cd /d " + quoted_arg(root.string()) + " && call " + quoted_arg(executable.string()) +
        " < " + quoted_arg(input.string()) + " > " + quoted_arg(output.string()) + " 2>&1";
#else
    const std::string command = "cd '" + root.string() + "' && '" + executable.string() + "' < '" +
                                input.string() + "' > '" + output.string() + "' 2>&1";
#endif
    // `-1` means the command could not be run at all (no shell, or the path is wrong), which would
    // make every assertion below report something misleading. A nonzero exit from the server
    // itself is legitimate and is not what this test is about.
    expect(std::system(command.c_str()) != -1, "mcp_project: the server process could be started");
    const std::string responses = read_file(output);
    std::vector<std::string> lines;
    // Splits on '\n' with std::getline semantics (a trailing '\n' adds no empty line); the
    // explicit '\r' strip below is unchanged, so a CRLF pipe still yields clean JSON lines.
    std::string_view remaining(responses);
    while (!remaining.empty()) {
        const std::size_t newline = remaining.find('\n');
        std::string line(remaining.substr(0, newline));
        remaining.remove_prefix(newline == std::string_view::npos ? remaining.size() : newline + 1);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    expect(lines.size() == 2, "mcp_project: the server answers the two requests and nothing else");
    if (lines.size() == 2) {
        const harness::JsonValue reply = decode(lines[1], kWho);
        const harness::JsonValue* result = reply.find("result");
        expect(result != nullptr && !result_is_error(reply), "mcp_project: list_files succeeds");
        const harness::JsonValue listing = decode(result_text(reply), kWho);
        expect(string_at(listing, "rootSource") == "cwd" &&
                   string_at(listing, "folder") == "process_cwd",
               "mcp_project: a server started in a folder lists that folder");
        expect(file_entry(listing, "ui/App.tsx") != nullptr,
               "mcp_project: with no open_project, over a real pipe");
    }
}
#endif

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        tessera::testing::err() << "usage: " << argv[0] << " <tessera-mcp> <scratch-dir>\n";
        return 2;
    }
    const fs::path executable(argv[1]);
    const fs::path base = fs::absolute(fs::path(argv[2]));
    std::error_code ignored;
    fs::remove_all(base, ignored);
    fs::create_directories(base);

    test_listing(base);
    test_folder_diagnostics_parity(base);
    test_folder_ir(base);
    test_root_resolution(base);
    test_refusals(base);
    mcp_project_generate_tests::test_generate(base);
    mcp_project_generate_tests::test_generate_refusals(base);
#if !defined(TESSERA_MCP_NO_SUBPROCESS)
    if (fs::is_regular_file(executable, ignored)) {
        test_process_in_project_directory(executable, base);
    } else {
        tessera::testing::err() << "mcp_project: no server at " << executable.string() << "\n";
        ++mcp_test::failures;
    }
#endif
    return mcp_test::failures == 0 ? 0 : 1;
}
