// SPDX-License-Identifier: MIT

// `tessera new` output must be born canonical (issue #1021, docs/specs/source-format-v1.md section
// 9): every .tsx, .css and tessera.json a template scaffolds passes `tessera_fmt --check`, so a
// fresh project does not start with a formatter diff. Runs in-process on the template text; no
// files are written.

#include "new_project.hpp"
#include "source_format_test_support.hpp"

#include <string>
#include <vector>

namespace source_format_test {

namespace format = tessera::compiler::format;

void run_templates_tests() {
    const tessera::generator::Options options{"hello-app", "hello_app", "Hello App"};
    const std::vector<std::string> names = tessera::generator::template_names();
    check(!names.empty(), "the generator knows at least one template");

    std::size_t checked = 0;
    for (const std::string& name : names) {
        const auto files = tessera::generator::project_files(name, options);
        check(!files.empty(), "template " + name + " scaffolds files");
        for (const tessera::generator::File& file : files) {
            const auto kind = format::file_kind_for_path(file.path);
            if (!kind) {
                continue;
            }
            ++checked;
            const std::string what = "template " + name + ": " + file.path;
            const format::FormatResult result = format::format_source(*kind, file.text);
            check(result.ok(), what + " is accepted by the formatter");
            check(result.ok() && !result.changed, what + " is already canonical");
        }
    }
    // A floor: a template that stops emitting its sources must not silently shrink the check.
    check(checked >= names.size() * 3, "the check covered tsx, css and tessera.json per template");
}

} // namespace source_format_test
