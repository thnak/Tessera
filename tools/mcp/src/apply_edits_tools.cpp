// SPDX-License-Identifier: MIT

#include "apply_edits_tools.hpp"
#include "compile_tools.hpp"
#include "mcp_protocol.hpp"
#include "project_files.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_write.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <utility>

namespace tessera::mcp {
namespace {

namespace fs = std::filesystem;

ToolResult refusal(std::string_view code, const std::string& message) {
    return ToolResult{true, std::string(code) + ": " + message};
}

ToolResult invalid(const std::string& message) {
    return refusal(kInvalidParamsCode, message);
}

bool editable(policy::ProjectFileKind kind) {
    return kind == policy::ProjectFileKind::Source || kind == policy::ProjectFileKind::Style ||
           kind == policy::ProjectFileKind::Config || kind == policy::ProjectFileKind::Theme;
}

bool continuation_byte(char byte) {
    return (static_cast<unsigned char>(byte) & 0xC0U) == 0x80U;
}

// The new text of one file, or the reason the edits do not apply.
std::expected<std::string, std::string> apply_to(const std::string& path, const std::string& base,
                                                 std::vector<const TextEdit*> edits) {
    std::stable_sort(edits.begin(), edits.end(),
                     [](const TextEdit* a, const TextEdit* b) { return a->offset < b->offset; });
    std::string text;
    std::size_t cursor = 0;
    for (const TextEdit* edit : edits) {
        if (edit->offset > base.size() || edit->length > base.size() - edit->offset) {
            return std::unexpected("an edit of `" + path + "` runs past the end of the file (" +
                                   std::to_string(base.size()) + " bytes)");
        }
        if (edit->offset < cursor) {
            return std::unexpected("edits of `" + path + "` overlap");
        }
        const std::size_t end = edit->offset + edit->length;
        if ((edit->offset < base.size() && continuation_byte(base[edit->offset])) ||
            (end < base.size() && continuation_byte(base[end]))) {
            return std::unexpected("an edit of `" + path +
                                   "` does not start and end on a UTF-8 code point boundary");
        }
        text.append(base, cursor, edit->offset - cursor);
        text.append(edit->new_text);
        cursor = end;
    }
    text.append(base, cursor, std::string::npos);
    if (text.size() > policy::kMaxProjectFileBytes) {
        return std::unexpected("`" + path + "` would exceed the 1 MiB per-file limit");
    }
    return text;
}

} // namespace

std::optional<std::vector<TextEdit>> parse_text_edits(const JsonValue& edits) {
    const auto* array = edits.as_array();
    if (array == nullptr) {
        return std::nullopt;
    }
    std::vector<TextEdit> parsed;
    for (const JsonValue& item : *array) {
        const JsonValue* file = item.find("file");
        const JsonValue* offset = item.find("offset");
        const JsonValue* length = item.find("length");
        const JsonValue* text = item.find("newText");
        if (!item.is_object() || file == nullptr || !file->is_string() || offset == nullptr ||
            text == nullptr || !text->is_string()) {
            return std::nullopt;
        }
        const std::optional<std::int64_t> at = offset->as_integer();
        const std::optional<std::int64_t> count =
            length == nullptr ? std::optional<std::int64_t>(0) : length->as_integer();
        if (!at || !count || *at < 0 || *count < 0) {
            return std::nullopt;
        }
        parsed.push_back(TextEdit{std::string(*file->as_string()), static_cast<std::size_t>(*at),
                                  static_cast<std::size_t>(*count),
                                  std::string(*text->as_string())});
    }
    return parsed;
}

ToolResult run_apply_edits_tool(SessionState& state, std::span<const TextEdit> edits, bool write) {
    const OpenProject* project = state.resolved_project();
    if (project == nullptr) {
        return refusal(policy::kPathEscapeCode, "the project root cannot be read");
    }
    auto listing = list_project(project->directory);
    if (!listing) {
        return refusal(listing.error().code, listing.error().message);
    }
    if (edits.empty() && !write) {
        return invalid("`edits` is empty and `write` is not set: nothing to do");
    }

    std::map<std::string, std::vector<const TextEdit*>> by_file;
    std::map<std::string, std::string> staged; // new text, committed only when every file applies
    std::vector<std::string> normalized_names;
    normalized_names.reserve(edits.size());
    for (const TextEdit& edit : edits) {
        std::string name = normalize_project_path(edit.file);
        if (name.empty()) {
            return refusal(policy::kPathEscapeCode,
                           "`" + edit.file + "` is not a path inside the project");
        }
        if (auto bad = policy::check_project_path(name)) {
            return refusal(bad->code, bad->message);
        }
        normalized_names.push_back(name);
        by_file[std::move(name)].push_back(&edit);
    }

    const std::string out_prefix = listing->out_dir + "/";
    const auto find_entry = [&](const std::string& name) -> const ListedFile* {
        const auto found = std::find_if(listing->files.begin(), listing->files.end(),
                                        [&](const ListedFile& f) { return f.path == name; });
        return found == listing->files.end() ? nullptr : &*found;
    };
    for (const auto& [name, file_edits] : by_file) {
        const ListedFile* entry = find_entry(name);
        if (name.compare(0, out_prefix.size(), out_prefix) == 0) {
            return refusal(policy::kPathEscapeCode,
                           "`" + name + "` is generated output; use `generate`");
        }
        if (entry == nullptr) {
            return invalid("`" + name + "` is not a file of the project");
        }
        if (entry->link || !editable(entry->kind)) {
            return refusal(policy::kPathEscapeCode,
                           "`" + name + "` is not editable project text (kind `" +
                               std::string(policy::to_string(entry->kind)) + "`)");
        }
        std::string base;
        if (const auto pending = state.pending_edits().find(name);
            pending != state.pending_edits().end()) {
            base = pending->second;
        } else {
            auto text = read_project_file(project->directory, *entry);
            if (!text) {
                return refusal(text.error().code, text.error().message);
            }
            base = std::move(*text);
        }
        auto applied = apply_to(name, base, file_edits);
        if (!applied) {
            return invalid(applied.error());
        }
        staged.emplace(name, std::move(*applied));
    }
    for (auto& [name, text] : staged) {
        state.pending_edits()[name] = std::move(text);
    }

    std::map<std::string, std::string> persisted;
    if (write) {
        // Write through the HAL's no-follow variant, not `std::ofstream`: a symbolic link planted
        // at one of these paths between the listing above and this loop would otherwise be followed
        // and the bytes written through it (TOCTOU, issue #1484). `write_no_follow` opens with
        // `O_NOFOLLOW` / `FILE_FLAG_OPEN_REPARSE_POINT` and refuses a link instead.
        hal::NativeFileSystem files;
        for (const auto& [name, text] : state.pending_edits()) {
            const fs::path target = project->directory / fs::path(name);
            auto written = files.write_no_follow(target.string(), text);
            if (!written) {
                return refusal(policy::kPathEscapeCode, "`" + name + "` cannot be written");
            }
        }
        persisted = std::move(state.pending_edits());
        state.pending_edits().clear();
    }
    const std::map<std::string, std::string>& shown = write ? persisted : state.pending_edits();

    const std::string services = read_project_services_manifest(state);
    JsonValue files = JsonValue::array();
    JsonValue pending = JsonValue::array();
    for (const auto& [name, text] : shown) {
        JsonValue item = JsonValue::object();
        item.set("path", JsonValue::string(name));
        item.set("size", JsonValue::integer(static_cast<std::int64_t>(text.size())));
        item.set("digest", JsonValue::string(policy::project_file_digest(text)));
        item.set("status", JsonValue::string(write ? "written" : "pending"));
        const ListedFile* entry = find_entry(name);
        if (entry != nullptr && entry->kind == policy::ProjectFileKind::Source) {
            const ToolResult report = run_diagnostics_tool(text, name, services);
            if (auto document = tessera::harness::parse_json(report.text)) {
                item.set("diagnostics", std::move(*document));
            }
        }
        files.push_back(std::move(item));
        if (!write) {
            pending.push_back(JsonValue::string(name));
        }
    }
    JsonValue document = JsonValue::object();
    document.set("write", JsonValue::boolean(write));
    document.set("applied", JsonValue::integer(static_cast<std::int64_t>(edits.size())));
    document.set("files", std::move(files));
    document.set("pending", std::move(pending));
    auto encoded = tessera::harness::to_json(document);
    if (!encoded) {
        return invalid("the result cannot be encoded");
    }
    return ToolResult{false, std::move(*encoded)};
}

} // namespace tessera::mcp
