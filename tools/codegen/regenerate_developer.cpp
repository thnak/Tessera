// SPDX-License-Identifier: MIT

// The developer-class half of the codegen driver (ADR-040): scaffold a missing
// `<Component>.hpp/.cpp` once, check an existing one for missing bindings. Split from
// regenerate.cpp for the file-size limit.

#include "project_identity.hpp"
#include "regenerate_developer.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/detail/write_if_changed.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::compiler::codegen::cli::detail {
namespace {

namespace fs = std::filesystem;
using internal::read_file;
using internal::report;

bool is_word_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// True when `text` contains `member(` as a whole word, i.e. a declaration, definition or call.
bool defines_member(std::string_view text, std::string_view member) {
    const std::string needle = std::string(member) + "(";
    for (std::size_t at = text.find(needle); at != std::string_view::npos;
         at = text.find(needle, at + 1)) {
        if (at == 0 || !is_word_char(text[at - 1])) {
            return true;
        }
    }
    return false;
}

// True when `component` is declared in a file under a package root (`--dev-dir` does not apply to
// it, #1224): nobody edits a package's developer class, and it must not be written into the
// project's sources.
bool from_package(const ir::IrModule& module, const std::string& component,
                  const std::vector<std::string>& package_roots) {
    for (const ir::Component& candidate : module.components) {
        if (candidate.name != component) {
            continue;
        }
        for (const std::string& root : package_roots) {
            if (candidate.source.file.rfind(root + "/", 0) == 0) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

void handle_developer_files(const ir::IrModule& module, const fs::path& output_dir,
                            const fs::path& developer_dir,
                            const std::vector<std::string>& package_roots, bool check_only,
                            bool verbose, Outcome& outcome) {
    const auto stubs = scaffold(module, /*compile_once=*/true);
    if (!stubs) {
        report(outcome, true, "tessera_codegen: " + stubs.error().front());
        outcome.exit_code = 1;
        return;
    }
    std::string error;
    const std::vector<RequiredBinding> required = required_bindings(module, error);
    std::set<std::string> components;
    for (const GeneratedFile& stub : *stubs) {
        components.insert(fs::path(stub.path).stem().string());
    }
    for (const std::string& component : components) {
        const fs::path& home =
            from_package(module, component, package_roots) ? output_dir : developer_dir;
        const fs::path header = home / (component + ".hpp");
        const fs::path source = home / (component + ".cpp");
        const bool exists = fs::exists(header) || fs::exists(source);
        if (!exists) {
            for (const GeneratedFile& stub : *stubs) {
                if (fs::path(stub.path).stem().string() == component) {
                    outcome.scaffolded.push_back(stub.path);
                }
            }
            if (check_only) {
                continue; // developer files are not generated content: nothing to drift from
            }
            for (const GeneratedFile& stub : *stubs) {
                if (fs::path(stub.path).stem().string() != component) {
                    continue;
                }
                if (tessera::detail::write_if_changed(home / stub.path, stub.text) ==
                    tessera::detail::WriteResult::Failed) {
                    report(outcome, true,
                           "tessera_codegen: cannot write `" + (home / stub.path).string() + "`");
                    outcome.exit_code = 2;
                    return;
                }
                if (verbose) {
                    report(outcome, false, (home / stub.path).string() + ": scaffolded");
                }
            }
            continue;
        }
        const std::string text =
            read_file(header).value_or("") + "\n" + read_file(source).value_or("");
        // An existing developer class keeps compiling unchanged; it just does not get the
        // compile-once base (scaffolds written before that carry no explicit-instantiation pair).
        if (verbose &&
            text.find("extern template struct gen::" + component + "Base<") == std::string::npos) {
            report(outcome, false,
                   header.string() + ": note: TESSERA_CG_BASE_INLINE: `" + component +
                       "` compiles its generated base in every translation unit; add `extern "
                       "template struct gen::" +
                       component + "Base<" + component + ">;` after the class in " +
                       header.filename().string() + " and `template struct gen::" + component +
                       "Base<" + component + ">;` in " + source.filename().string() +
                       "` to compile it once");
        }
        std::set<std::string> ids;
        for (const RequiredBinding& binding : required) {
            if (binding.component != component) {
                continue;
            }
            ids.insert(binding.id);
            if (!defines_member(text, binding.member)) {
                report(outcome, false,
                       header.string() + ": warning: TESSERA_CG_MISSING_BINDING: component `" +
                           component + "` needs `" + binding.signature + "` for " + binding.id +
                           " (" + binding.source + "); add it to the developer class");
            }
        }
        std::size_t line_start = 0;
        while (line_start < text.size()) {
            const std::size_t line_end = text.find('\n', line_start);
            std::string_view line(text.data() + line_start,
                                  (line_end == std::string::npos ? text.size() : line_end) -
                                      line_start);
            line_start = line_end == std::string::npos ? text.size() : line_end + 1;
            while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
                line.remove_prefix(1);
            }
            constexpr std::string_view kMarker = "// bind::";
            if (line.substr(0, kMarker.size()) != kMarker) {
                continue;
            }
            std::string id(line.substr(3));
            id = id.substr(0, id.find_first_of(" ("));
            if (ids.count(id) == 0) {
                report(outcome, false,
                       header.string() + ": warning: TESSERA_CG_BINDING_UNUSED: `" + id +
                           "` is no longer in the TSX of component `" + component +
                           "`; its developer member is now unused");
            }
        }
    }
}

void write_developer_unit(const ir::IrModule& module, const fs::path& developer_dir,
                          const std::vector<std::string>& package_roots, const fs::path& unit,
                          const fs::path& compiled_sources, Outcome& outcome) {
    std::vector<fs::path> listed;
    if (!compiled_sources.empty()) {
        const std::optional<std::string> text = read_file(compiled_sources);
        if (!text) {
            report(outcome, true,
                   "tessera_codegen: cannot read `" + compiled_sources.string() + "`");
            outcome.exit_code = 2;
            return;
        }
        std::istringstream lines(*text);
        for (std::string line; std::getline(lines, line);) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (!line.empty()) {
                // CMake writes the list in UTF-8, not in the ANSI code page of Windows.
                listed.emplace_back(std::u8string(line.begin(), line.end()));
            }
        }
    }
    std::set<std::string> includes; // sorted, so the unit is deterministic
    if (!developer_dir.empty()) {
        for (const ir::Component& component : module.components) {
            if (from_package(module, component.name, package_roots)) {
                continue;
            }
            const fs::path source = developer_dir / (component.name + ".cpp");
            std::error_code error;
            if (!fs::exists(source, error)) {
                continue;
            }
            // `equivalent` compares the files, not their spelling: a listed path may differ in
            // case, separators or symlinks.
            const bool is_listed = std::any_of(listed.begin(), listed.end(), [&](const auto& path) {
                std::error_code ignored;
                return fs::equivalent(path, source, ignored);
            });
            if (!is_listed) {
                // Relative to the unit and in UTF-8, so a non-ASCII project path still resolves.
                const fs::path absolute = fs::absolute(source).lexically_normal();
                fs::path shown = absolute.lexically_relative(
                    fs::absolute(unit).parent_path().lexically_normal());
                if (shown.empty()) { // another drive
                    shown = absolute;
                }
                const std::u8string utf8 = shown.generic_u8string();
                includes.emplace(utf8.begin(), utf8.end());
            }
        }
    }
    std::string text = "// SPDX-License-Identifier: MIT\n"
                       "// Generated by tessera_codegen --developer-unit: the developer classes "
                       "that the build does not\n// list as sources yet. Do not edit.\n";
    for (const std::string& include : includes) {
        text += "#include \"" + include + "\"\n";
    }
    if (includes.empty()) {
        // An object with no public symbol draws a librarian warning (MSVC LNK4221).
        std::string name = unit.stem().string();
        std::replace_if(name.begin(), name.end(), [](char c) { return !is_word_char(c); }, '_');
        text += "extern const char tessera_unit_" + name + ";\nconst char tessera_unit_" + name +
                " = 0;\n";
    }
    if (tessera::detail::write_if_changed(unit, text) == tessera::detail::WriteResult::Failed) {
        report(outcome, true, "tessera_codegen: cannot write `" + unit.string() + "`");
        outcome.exit_code = 2;
    }
}

} // namespace tessera::compiler::codegen::cli::detail
