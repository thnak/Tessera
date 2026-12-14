// SPDX-License-Identifier: MIT

#pragma once

// Shared helpers for the tessera_tsx CLI tests, split across `tsx_cli_tests.cpp`
// (scripted steps/profile) and `tsx_cli_limits_tests.cpp` (sandbox/budget/exit
// codes) at the source-size limit. Helpers are inline so both units use them;
// the failure counter is a function-local static shared by both.

// tessera_tsx, the in-process TSX runner CLI: each case drives the built binary
// (argv[1]) through a script or flag and asserts on its exit code and machine
// output. argv[2] is the scratch directory; samples/parity-demo is named by
// TESSERA_TSX_SAMPLE_DIR. Cases mirror tests/unit/scene_failure_tests.cpp's
// subprocess pattern: a child exit code is only the pipe's verdict, so every
// case also asserts the output the contract promises.

#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_value.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace {

namespace fs = std::filesystem;
namespace harness = tessera::harness;

[[nodiscard]] inline int& tsx_cli_failures() noexcept {
    static int failures = 0;
    return failures;
}

inline void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++tsx_cli_failures();
    }
}

inline std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

inline void write_file(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// The run's exit code, or -1 when the child did not exit (mirrors the sibling
// scene_failure_tests.cpp).
inline int run_cli(const fs::path& cli, const std::string& arguments, const fs::path& dir) {
    // Each case works in its own subdirectory; the redirect needs it to
    // exist before the shell opens the logs.
    std::error_code ignored;
    fs::create_directories(dir, ignored);
#ifdef _WIN32
    const std::string prefix = "call ";
#else
    const std::string prefix;
#endif
    const std::string command = prefix + "\"" + cli.string() + "\" " + arguments + " > \"" +
                                (dir / "stdout.log").string() + "\" 2> \"" +
                                (dir / "stderr.log").string() + "\"";
    const int status = std::system(command.c_str());
#ifdef _WIN32
    return status;
#else
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

inline const fs::path& sample_project() {
    static const fs::path dir = TESSERA_TSX_SAMPLE_DIR;
    return dir;
}

inline std::optional<harness::JsonValue> run_json(const fs::path& cli, const std::string& arguments,
                                                  int expected, const fs::path& dir,
                                                  std::string_view what) {
    const int code = run_cli(cli, "--json " + arguments, dir);
    check(code == expected, std::string(what) + ": exit " + std::to_string(expected) + ", got " +
                                std::to_string(code) +
                                " (stderr: " + read_file(dir / "stderr.log") + ")");
    auto parsed = harness::parse_json(read_file(dir / "stdout.log"));
    check(parsed.has_value(), std::string(what) + ": stdout is one JSON document: " +
                                  (parsed ? std::string() : "parse failed"));
    if (!parsed || !parsed->is_object()) {
        return std::nullopt;
    }
    return *parsed;
}

// One member by name, or null: never dereference a missing member in a check.
inline const harness::JsonValue* field(const harness::JsonValue& object, std::string_view name) {
    return object.is_object() ? object.find(name) : nullptr;
}

inline const harness::JsonValue* cell_value(const harness::JsonValue& cells,
                                            std::string_view name) {
    const harness::JsonValue::Array* list = cells.is_array() ? cells.as_array() : nullptr;
    if (list == nullptr) {
        return nullptr;
    }
    for (const harness::JsonValue& cell : *list) {
        const harness::JsonValue* cell_name = field(cell, "name");
        if (cell_name != nullptr && cell_name->as_string() == name) {
            return field(cell, "value");
        }
    }
    return nullptr;
}

inline bool cell_int(const harness::JsonValue& cells, std::string_view name,
                     std::int64_t expected) {
    const harness::JsonValue* value = cell_value(cells, name);
    return value != nullptr && value->type() == harness::JsonType::Object &&
           value->find("kind") != nullptr && value->find("kind")->as_string() == "int" &&
           value->find("value") != nullptr &&
           value->find("value")->as_string() == std::to_string(expected);
}

inline bool cell_string(const harness::JsonValue& cells, std::string_view name,
                        std::string_view expected) {
    const harness::JsonValue* value = cell_value(cells, name);
    return value != nullptr && value->type() == harness::JsonType::Object &&
           value->find("kind") != nullptr && value->find("kind")->as_string() == "string" &&
           value->find("value") != nullptr && value->find("value")->as_string() == expected;
}

inline bool strings_contain(const harness::JsonValue& value, std::string_view needle) {
    const harness::JsonValue::Array* list = value.is_array() ? value.as_array() : nullptr;
    if (list == nullptr) {
        return false;
    }
    for (const harness::JsonValue& item : *list) {
        if (item.as_string() == needle) {
            return true;
        }
    }
    return false;
}

inline std::uint64_t node_id(const harness::JsonValue& scene, std::string_view text) {
    const harness::JsonValue* nodes = field(scene, "nodes");
    const harness::JsonValue::Array* list =
        nodes != nullptr && nodes->is_array() ? nodes->as_array() : nullptr;
    if (list == nullptr) {
        return 0;
    }
    for (const harness::JsonValue& node : *list) {
        const harness::JsonValue* node_text = field(node, "text");
        const harness::JsonValue* id = field(node, "uiId");
        if (node_text != nullptr && id != nullptr && node_text->as_string() == text &&
            id->as_string().has_value()) {
            return std::stoull(std::string(*id->as_string()));
        }
    }
    return 0;
}

inline const harness::JsonValue* step_at(const harness::JsonValue& document, std::size_t index) {
    const harness::JsonValue* steps = field(document, "steps");
    const harness::JsonValue::Array* list =
        steps != nullptr && steps->is_array() ? steps->as_array() : nullptr;
    if (list == nullptr || index >= list->size()) {
        return nullptr;
    }
    return &(*list)[index];
}

} // namespace
