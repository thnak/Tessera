// SPDX-License-Identifier: MIT
//
// `tessera sx-classify --project` (ADR-113 follow-up): finding every `sx={...}` attribute of a .tsx
// text (braces inside strings and templates, callbacks, a name that merely ends in sx), and the
// rewrite to className plus the style attribute.

#include "sx_project.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

using tessera::port_check::port_sx_file;
using tessera::port_check::scan_sx_sites;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}

bool has(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void test_scan() {
    const std::string tsx =
        "const a = <Box sx={{ p: 2, content: '}' }} />;\n"
        "const b = <Box sx={(theme) => ({ color: theme.palette.text.secondary })}>x</Box>;\n"
        "const c = <Box fooxsx={1} data-sx={{ p: 1 }} />;\n"
        "const d = <Box sx={{ width: `${w}px` }} />;\n";
    const auto scan = scan_sx_sites(tsx);
    check(scan.sites.size() == 3, "scan: three sites (a name ending in sx is not one)");
    check(scan.sites[0].line == 1 && scan.sites[1].line == 2 && scan.sites[2].line == 4,
          "scan: line numbers");
    check(scan.sites[0].value == "{ p: 2, content: '}' }",
          "scan: a brace in a string does not end it");
    check(has(scan.sites[1].value, "theme.palette.text.secondary"), "scan: a callback is one site");
    check(scan.unbalanced == 0, "scan: balanced");
    check(scan_sx_sites("<Box sx={{ p: 1 } />").unbalanced == 1, "scan: unbalanced is counted");
}

void test_port() {
    const std::string tsx =
        "export function Card({ w }) {\n"
        "  return <Box sx={{ p: 2, bgcolor: 'primary.main' }}><Box sx={{ width: w }} /></Box>;\n"
        "}\n";
    const auto ported = port_sx_file(tsx, "CardPanel");
    check(ported.sites == 2 && ported.unparsed == 0, "port: two sites");
    check(has(ported.text, "<Box className=\"card-panel-sx-1\">"),
          "port: a static sx becomes a className");
    check(has(ported.text, "<Box className=\"card-panel-sx-2\" style={{ \"--sx-width\": w }} />"),
          "port: a dynamic sx also gets the style attribute");
    check(!has(ported.text, "sx={"), "port: no sx attribute is left");
    check(has(ported.stylesheet, ".card-panel-sx-1 {") &&
              has(ported.stylesheet, "padding: 16px;") &&
              has(ported.stylesheet, "width: var(--sx-width);"),
          "port: one class per site in the stylesheet");
    check(ported.tokens.size() == 1 && ported.tokens[0] == "--accent", "port: tokens");
    // A dynamic width is a final length the classifier flags for review; nothing else is manual.
    check(ported.manual.size() == 1 && has(ported.manual[0], "width") && ported.merge.empty(),
          "port: only the dynamic width is flagged");
}

void test_merge_and_manual() {
    const std::string tsx = "<Box className=\"x\" sx={{ p: 1 }} />\n"
                            "<Box sx={{ ...rest, m: 1 }} />\n";
    const auto ported = port_sx_file(tsx, "a");
    check(ported.merge.size() == 1 && ported.merge[0] == 1,
          "merge: an element that already has className is listed");
    check(!ported.manual.empty() && has(ported.manual[0], "a:2"),
          "manual: a spread is reported with its line");
    check(has(ported.stylesheet, "margin: 8px;"),
          "manual: the rest of the entries are still ported");
}

} // namespace

int main() {
    test_scan();
    test_port();
    test_merge_and_manual();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "sx project tests passed\n";
    return 0;
}
