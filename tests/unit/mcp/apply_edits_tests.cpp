// SPDX-License-Identifier: MIT

// `apply_edits` of `tessera-mcp` (issue #396, docs/specs/mcp-server-v1.md section 6): edits stay in
// memory until `write: true`, the pending text is what `diagnostics` with a `file` reads, and every
// refusal leaves both memory and disk untouched. Deterministic: fixed files under the build tree.
//
// Usage: mcp_apply_edits_tests <scratch-dir>

#include "project_test_support.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;
namespace mcp = tessera::mcp;
namespace harness = tessera::harness;
using mcp_project_test::kWho;
using mcp_project_test::make_project;
using mcp_project_test::open_project;
using mcp_project_test::read_file;
using mcp_test::call;
using mcp_test::decode;
using mcp_test::expect;
using mcp_test::result_is_error;
using mcp_test::result_text;
using mcp_test::string_at;

// The fixture's broken entry: `NotAThing` starts at byte 34 and is 9 bytes long.
constexpr std::string_view kFixEntry =
    R"({"edits":[{"file":"ui/App.tsx","offset":34,"length":9,"newText":"View"}]})";

std::size_t diagnostic_count(const std::string& document) {
    const harness::JsonValue parsed = decode(document, kWho);
    const harness::JsonValue* list = parsed.find("diagnostics");
    return list != nullptr && list->as_array() != nullptr ? list->as_array()->size() : 99;
}

void test_in_memory_then_write(const fs::path& base) {
    const fs::path root = make_project(base, "edit", true);
    mcp::McpSession session;
    mcp_test::greet(session, kWho);
    open_project(session, root);

    expect(diagnostic_count(result_text(call(session, "diagnostics", "{}", kWho))) > 0,
           "mcp_apply_edits: the fixture entry is broken on disk");

    const harness::JsonValue applied = call(session, "apply_edits", kFixEntry, kWho);
    expect(!result_is_error(applied), "mcp_apply_edits: a valid edit applies");
    const harness::JsonValue document = decode(result_text(applied), kWho);
    const harness::JsonValue* files = document.find("files");
    expect(files != nullptr && files->as_array() != nullptr && files->as_array()->size() == 1,
           "mcp_apply_edits: one touched file is reported");
    const harness::JsonValue& entry = files->as_array()->front();
    expect(string_at(entry, "status") == "pending" && string_at(entry, "path") == "ui/App.tsx",
           "mcp_apply_edits: the edit is pending, not written");
    const harness::JsonValue* diagnostics = entry.find("diagnostics");
    const harness::JsonValue* list =
        diagnostics == nullptr ? nullptr : diagnostics->find("diagnostics");
    expect(list != nullptr && list->as_array() != nullptr && list->as_array()->empty(),
           "mcp_apply_edits: the result carries the edited source's clean diagnostics");
    expect(read_file(root / "ui/App.tsx").find("NotAThing") != std::string::npos,
           "mcp_apply_edits: nothing is written without write:true");

    // `file` without `source` reads the pending text; the folder still reads the disk.
    expect(diagnostic_count(
               result_text(call(session, "diagnostics", "{\"file\":\"ui/App.tsx\"}", kWho))) == 0,
           "mcp_apply_edits: diagnostics with a file reads the pending text");
    expect(!result_is_error(call(session, "get_ir", "{\"file\":\"ui/App.tsx\"}", kWho)),
           "mcp_apply_edits: get_ir with a file lowers the pending text");
    expect(diagnostic_count(result_text(call(session, "diagnostics", "{}", kWho))) > 0,
           "mcp_apply_edits: the folder-wide compile still reads the disk");

    // An empty edit list with write flushes everything pending, including earlier calls.
    const harness::JsonValue flushed =
        call(session, "apply_edits", R"({"edits":[],"write":true})", kWho);
    expect(!result_is_error(flushed), "mcp_apply_edits: write:true flushes the pending set");
    expect(string_at(decode(result_text(flushed), kWho).find("files")->as_array()->front(),
                     "status") == "written",
           "mcp_apply_edits: the flushed file is reported written");
    expect(read_file(root / "ui/App.tsx").find("<View />") != std::string::npos,
           "mcp_apply_edits: the disk now holds the edit");
    expect(diagnostic_count(result_text(call(session, "diagnostics", "{}", kWho))) == 0,
           "mcp_apply_edits: the folder compiles clean after the write");
    const harness::JsonValue again =
        call(session, "apply_edits", R"({"edits":[],"write":true})", kWho);
    expect(decode(result_text(again), kWho).find("files")->as_array()->empty(),
           "mcp_apply_edits: the overlay is empty after a write");
}

void test_offsets_refer_to_the_original(const fs::path& base) {
    const fs::path root = make_project(base, "multi", false);
    mcp::McpSession session;
    mcp_test::greet(session, kWho);
    open_project(session, root);
    // Two edits of one file, given in descending order: both offsets are into the original text
    // ("export function Ok() {\n" is 23 bytes; the file ends with "}\n").
    const harness::JsonValue applied = call(
        session, "apply_edits",
        R"({"write":true,"edits":[{"file":"ui/Ok.tsx","offset":0,"newText":"// a\n"},{"file":"ui/Ok.tsx","offset":16,"length":2,"newText":"Fine"}]})",
        kWho);
    expect(!result_is_error(applied), "mcp_apply_edits: two edits of one file apply");
    expect(read_file(root / "ui/Ok.tsx").rfind("// a\nexport function Fine() {", 0) == 0,
           "mcp_apply_edits: offsets refer to the text before the call");
}

void test_refusals(const fs::path& base) {
    const fs::path root = make_project(base, "refuse", true);
    mcp::McpSession session;
    mcp_test::greet(session, kWho);
    open_project(session, root);
    const std::string original = read_file(root / "ui/App.tsx");

    const auto refused = [&](std::string_view arguments, std::string_view code,
                             std::string_view what) {
        const harness::JsonValue response = call(session, "apply_edits", arguments, kWho);
        expect(response.find("error") == nullptr && result_is_error(response) &&
                   result_text(response).find(code) != std::string::npos,
               std::string("mcp_apply_edits: ") + std::string(what));
    };
    refused(R"({"edits":[{"file":"../x.tsx","offset":0,"newText":"a"}]})",
            "TESSERA_SEC_PATH_ESCAPE", "a path outside the project is refused");
    refused(R"({"edits":[{"file":"src/Impl.cpp","offset":0,"newText":"a"}]})",
            "TESSERA_SEC_PATH_ESCAPE", "developer C++ is never edited");
    refused(R"({"edits":[{"file":"generated/App.g.hpp","offset":0,"newText":"a"}]})",
            "TESSERA_SEC_PATH_ESCAPE", "generated output is never edited");
    refused(R"({"edits":[{"file":"node_modules/dep/index.tsx","offset":0,"newText":"a"}]})",
            "TESSERA_", "a pruned directory is not entered");
    refused(R"({"edits":[{"file":"ui/Nope.tsx","offset":0,"newText":"a"}]})",
            "TESSERA_MCP_INVALID_PARAMS", "a missing file is refused");
    refused(R"({"edits":[{"file":"ui/App.tsx","offset":9999,"newText":"a"}]})",
            "TESSERA_MCP_INVALID_PARAMS", "an offset past the end is refused");
    refused(
        R"({"edits":[{"file":"ui/App.tsx","offset":0,"length":10,"newText":"a"},{"file":"ui/App.tsx","offset":5,"newText":"b"}]})",
        "TESSERA_MCP_INVALID_PARAMS", "overlapping edits are refused");
    refused(R"({"edits":[]})", "TESSERA_MCP_INVALID_PARAMS",
            "an empty edit list without write is refused");
    // One bad edit refuses the good one beside it.
    refused(
        R"({"write":true,"edits":[{"file":"ui/App.tsx","offset":34,"length":9,"newText":"View"},{"file":"src/Impl.cpp","offset":0,"newText":"a"}]})",
        "TESSERA_SEC_PATH_ESCAPE", "the call is atomic");
    expect(read_file(root / "ui/App.tsx") == original,
           "mcp_apply_edits: a refused call writes nothing");
    expect(decode(result_text(call(session, "apply_edits", R"({"edits":[],"write":true})", kWho)),
                  kWho)
               .find("files")
               ->as_array()
               ->empty(),
           "mcp_apply_edits: a refused call leaves nothing pending");

    // A multi-byte character: an edit may not split it.
    const fs::path utf = root / "ui/Utf.tsx";
    mcp_project_test::write_file(utf,
                                 "export function U() {\n  return <Text>\xC3\xA9</Text>;\n}\n");
    const std::size_t inside = std::string("export function U() {\n  return <Text>").size() + 1;
    refused(R"({"edits":[{"file":"ui/Utf.tsx","offset":)" + std::to_string(inside) +
                R"(,"newText":"a"}]})",
            "TESSERA_MCP_INVALID_PARAMS", "an edit inside a UTF-8 sequence is refused");

    // Argument shape: protocol errors, not tool errors.
    for (const std::string_view bad :
         {R"({})", R"({"edits":"x"})", R"({"edits":[{"file":"ui/App.tsx"}]})",
          R"({"edits":[{"file":"ui/App.tsx","offset":-1,"newText":"a"}]})",
          R"({"edits":[],"write":"yes"})"}) {
        const harness::JsonValue response = call(session, "apply_edits", bad, kWho);
        expect(response.find("error") != nullptr,
               std::string("mcp_apply_edits: a malformed call is a protocol error: ") +
                   std::string(bad));
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <scratch-dir>\n";
        return 2;
    }
    const fs::path base = fs::absolute(fs::path(argv[1]));
    std::error_code ignored;
    fs::remove_all(base, ignored);
    fs::create_directories(base);
    test_in_memory_then_write(base);
    test_offsets_refer_to_the_original(base);
    test_refusals(base);
    if (mcp_test::failures == 0) {
        std::cout << "mcp_apply_edits: ok\n";
    }
    return mcp_test::failures == 0 ? 0 : 1;
}
