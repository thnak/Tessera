// SPDX-License-Identifier: MIT

// The `<dialog>` HTML tag lowering (issue #1052, ADR-059 group E, ADR-081): `<dialog>` resolves to
// the imported library `Dialog` component; `open` is its controlled state (a bare flag is true, an
// absent attribute is the browser's closed default), `aria-label` becomes the required `title`,
// `onClose` is its payload-free callback, and the children are the body. Rejected attributes and
// diagnostics are checked against the tag table (docs/specs/jsx-intrinsics-v1/html-aliases.md
// section 3.8).

#include "lowering_module_test_util.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;

constexpr std::string_view kLibrary =
    "import { Children } from \"tessera\";\n"
    "export type DialogProps = { open: boolean; title: string; description?: string;\n"
    "  size?: string; flush?: boolean; dismissOnEscape?: boolean; dismissOnOutside?: boolean;\n"
    "  closeLabel?: string; primaryLabel?: string; secondaryLabel?: string; onClose?: () => void;\n"
    "  onPrimary?: () => void; onSecondary?: () => void; children: Children };\n"
    "export function Dialog({ open, title, children }: DialogProps) {\n"
    "  return <View role=\"region\" aria-label={title}>{children}</View>; }\n";

struct Lowered {
    Project project;
    lowering::ModuleLoweringResult result;
    const ir::Node* root = nullptr;
};

std::unique_ptr<Lowered> lower_page(std::string_view imports, std::string_view body) {
    auto lowered = std::make_unique<Lowered>();
    lowered->project.add(parse_file("ui/lib.tsx", std::string(kLibrary)));
    lowered->project.add(parse_file(
        "ui/Page.tsx",
        "import { useState } from \"tessera\";\n" + std::string(imports) +
            "\nexport function Page() {\n  const [on, setOn] = useState<boolean>(false);\n"
            "  return <View>" +
            std::string(body) + "</View>;\n}\n"));
    lowered->result = lowered->project.lower("app");
    if (lowered->result) {
        if (const ir::Component* page = find_component(*lowered->result, "Page")) {
            lowered->root = &page->root;
        }
    }
    return lowered;
}

std::string prop(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    return found == node.props.end() || !found->second ? "<absent>"
                                                       : expr_text(found->second.get());
}

constexpr const char* kImport = "import { Dialog } from \"./lib\";";

void test_dialog() {
    const auto page = lower_page(
        kImport, "<dialog open={on} aria-label=\"Delete project?\" onClose={() => setOn(false)} "
                 "className=\"d\"><Text>Gone.</Text></dialog>");
    check(page->result.has_value(), "a dialog lowers: " + first_message(page->result));
    if (page->root == nullptr || page->root->children.size() != 1) {
        return;
    }
    const ir::Node& node = page->root->children[0];
    check_eq(node.component, "comp::Dialog", "the dialog is the imported Dialog");
    check(node.props.count("open") == 1 && prop(node, "open") != "true" &&
              prop(node, "open") != "false",
          "open is the expression prop");
    check_eq(prop(node, "title"), "{\"kind\":\"literal\",\"value\":\"Delete project?\"}",
             "aria-label is the title");
    check(node.props.count("aria-label") == 0, "aria-label is not passed to Dialog");
    check(node.events.count("onClose") == 1, "onClose is the callback prop handler");
    check_eq(prop(node, "className"), "{\"kind\":\"literal\",\"value\":\"d\"}",
             "className is kept");
    check(node.children.size() == 1, "the body is the Dialog slot content");

    const auto closed =
        lower_page(kImport, "<dialog aria-label=\"Notice\"><Text>Hi</Text></dialog>");
    check(closed->result.has_value(),
          "a dialog without open lowers: " + first_message(closed->result));
    if (closed->root != nullptr && closed->root->children.size() == 1) {
        check_eq(prop(closed->root->children[0], "open"), "{\"kind\":\"literal\",\"value\":false}",
                 "absent open is closed");
    }
    const auto bare = lower_page(kImport, "<dialog open aria-label=\"Shown\" />");
    check(bare->result.has_value(), "a bare open flag lowers: " + first_message(bare->result));
    if (bare->root != nullptr && bare->root->children.size() == 1) {
        check_eq(prop(bare->root->children[0], "open"), "{\"kind\":\"literal\",\"value\":true}",
                 "a bare open flag is true");
    }
}

void test_dialog_diagnostics() {
    const auto unnamed = lower_page(kImport, "<dialog open><Text>x</Text></dialog>");
    check(!unnamed->result.has_value(), "a dialog without aria-label is rejected");
    check_eq(first_code(unnamed->result), "TESSERA_IR_UNSUPPORTED", "the unnamed code");
    if (!unnamed->result && !unnamed->result.error().empty()) {
        check(unnamed->result.error().front().suggestion.find("aria-label") != std::string::npos,
              "the suggestion names aria-label");
    }
    const auto unimported = lower_page("", "<dialog open aria-label=\"x\" />");
    check_eq(first_code(unimported->result), "TESSERA_IR_UNRESOLVED", "the Dialog import is named");
    check(!unimported->result && unimported->result.error().front().suggestion.find(
                                     "tessera-ui/Dialog") != std::string::npos,
          "the suggestion names the import");
    for (const char* body : {"<dialog open aria-label=\"x\" onCancel={() => setOn(false)} />",
                             "<dialog open aria-label=\"x\" aria-labelledby=\"t\" />",
                             "<dialog open aria-label=\"x\" value=\"y\" />"}) {
        const auto bad = lower_page(kImport, body);
        check_eq(first_code(bad->result), "TESSERA_JSX_SUBSET_HTML_ATTR",
                 std::string("a rejected dialog attribute: ") + body);
    }
}

} // namespace

int main() {
    test_dialog();
    test_dialog_diagnostics();
    return finish("lowering dialog tag tests");
}
