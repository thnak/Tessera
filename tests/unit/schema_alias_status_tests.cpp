// SPDX-License-Identifier: MIT

// ADR-059 section 1 (issue #540): every alias row has one of four statuses, a planned tag names a
// real issue, a rejected tag names a reason and no issue, and the section 5 table of
// html-aliases.md lists exactly the planned and rejected rows with the same status and issue.

#include "tessera/schema/intrinsics.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_ALIASES_DOC
#error "TESSERA_ALIASES_DOC must name docs/specs/jsx-intrinsics-v1/html-aliases.md"
#endif

namespace {

namespace schema = tessera::schema;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string trim(std::string text) {
    const auto first = text.find_first_not_of(" \t");
    const auto last = text.find_last_not_of(" \t");
    return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
}

std::vector<std::string> split_cells(const std::string& line) {
    std::vector<std::string> cells;
    std::string cell;
    bool in_code = false;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const char c = line[i];
        in_code = c == '`' ? !in_code : in_code;
        if (c == '|' && !in_code) {
            cells.push_back(trim(cell));
            cell.clear();
        } else {
            cell += c;
        }
    }
    return cells;
}

struct DocRow {
    std::string status;
    int issue = 0;
};

// The tags of one cell: every `name` between backticks.
std::vector<std::string> tags_of(const std::string& cell) {
    std::vector<std::string> tags;
    std::size_t at = 0;
    while ((at = cell.find('`', at)) != std::string::npos) {
        const auto close = cell.find('`', at + 1);
        if (close == std::string::npos) {
            break;
        }
        tags.push_back(cell.substr(at + 1, close - at - 1));
        at = close + 1;
    }
    return tags;
}

std::map<std::string, DocRow> read_section_five() {
    std::ifstream in(TESSERA_ALIASES_DOC);
    std::map<std::string, DocRow> rows;
    std::string line;
    bool in_section = false;
    while (std::getline(in, line)) {
        if (line.rfind("## ", 0) == 0) {
            in_section = line.rfind("## 5.", 0) == 0;
            continue;
        }
        if (!in_section || line.rfind("| ", 0) != 0) {
            continue;
        }
        const std::vector<std::string> cells = split_cells(line);
        if (cells.size() < 4 || (cells[1] != "planned" && cells[1] != "rejected")) {
            continue;
        }
        DocRow row{cells[1],
                   cells[2].size() > 1 && cells[2][0] == '#' ? std::stoi(cells[2].substr(1)) : 0};
        for (const std::string& tag : tags_of(cells[0])) {
            check(rows.emplace(tag, row).second, "section 5 lists `" + tag + "` once");
        }
    }
    return rows;
}

} // namespace

int main() {
    const std::map<std::string, DocRow> doc = read_section_five();
    check(!doc.empty(), "section 5 of html-aliases.md was read");

    std::size_t planned = 0;
    std::size_t rejected = 0;
    for (const schema::AliasRow& alias : schema::aliases()) {
        const std::string tag(alias.tag);
        const bool is_planned = alias.status == schema::AliasStatus::Planned;
        const bool is_rejected = alias.status == schema::AliasStatus::Rejected;
        if (!is_planned && !is_rejected) {
            check(alias.issue == 0, "`" + tag + "` is mapped and carries no issue");
            check(!doc.contains(tag), "`" + tag + "` is mapped but listed in section 5");
            continue;
        }
        planned += is_planned ? 1 : 0;
        rejected += is_rejected ? 1 : 0;
        check(alias.target.empty(), "`" + tag + "` has no target");
        if (is_planned) {
            check(alias.issue != 0, "planned `" + tag + "` names an issue");
        } else {
            check(alias.issue == 0 && !alias.note.empty(),
                  "rejected `" + tag + "` names a reason and no issue");
        }
        const auto found = doc.find(tag);
        check(found != doc.end(), "`" + tag + "` is listed in section 5");
        if (found != doc.end()) {
            check(found->second.status == schema::to_string(alias.status),
                  "`" + tag + "` has the status the table states");
            check(found->second.issue == static_cast<int>(alias.issue),
                  "`" + tag + "` has the issue the table states");
        }
    }
    check(doc.size() == planned + rejected,
          "section 5 lists exactly the planned and rejected rows");
    // Issue #1052: `<dialog>` is mapped and lowers onto the library `Dialog`; `form` (#1134) is
    // mapped and lowers onto the library `Form`.
    const schema::AliasRow* dialog = schema::find_alias("dialog");
    check(dialog != nullptr && dialog->status == schema::AliasStatus::Mapped &&
              dialog->issue == 0 && schema::find_library_lowering("dialog", "") != nullptr,
          "dialog is mapped and lowers onto the library Dialog (#1052)");
    const schema::AliasRow* form = schema::find_alias("form");
    check(form != nullptr && form->status == schema::AliasStatus::Mapped &&
              schema::find_library_lowering("form", "") != nullptr,
          "form is mapped and lowers onto the library Form (#1134)");
    check(rejected == 9,
          "canvas, iframe, embed, object, script, noscript, template, slot and popover are "
          "rejected");

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "schema_alias_status: ok (" << planned << " planned, " << rejected
                            << " rejected)\n";
    return 0;
}
