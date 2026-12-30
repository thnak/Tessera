// SPDX-License-Identifier: MIT

// ADR-110, docs/specs/dom-substitutes-v1.md: a browser global or DOM method is rejected with a
// hint that names the typed replacement, a declared name of the same spelling is not a global, and
// `useShortcut` lowers to the same IR as the `useHotkeys` call it stands for.

#include "hook_expansion_test_util.hpp"
#include "tessera/compiler/ir/validate.hpp"

namespace {

using namespace hook_expansion_test;

std::string dom_report(const Pipeline& pipeline) {
    std::string out;
    if (pipeline.sink != nullptr) {
        for (const jsx::Diagnostic& diagnostic : pipeline.sink->diagnostics()) {
            out += std::string(diagnostic.code) + " | " + diagnostic.message + " | " +
                   diagnostic.suggestion + "\n";
        }
    }
    return out;
}

std::string component(const std::string& body, const std::string& props = "") {
    return "import { useState, useRef, useEffect, useHotkeys, useShortcut } from \"tessera\";\n"
           "export function A(" +
           props + ") {\n" + body + "  return <View/>;\n}\n";
}

void expect_rejected(const std::string& body, const std::string& what, const std::string& hint,
                     bool planned) {
    const Pipeline pipeline(component(body), true);
    const std::string report = dom_report(pipeline);
    check(report.find("TESSERA_JSX_SUBSET_DOM | ") == 0,
          what + ": TESSERA_JSX_SUBSET_DOM first: " + report);
    check(report.find("ADR-110") != std::string::npos, what + ": message cites ADR-110");
    check(report.find(hint) != std::string::npos, what + ": hint names " + hint + ": " + report);
    check((report.find("(planned,") != std::string::npos) == planned, what + ": planned marker");
    check(!pipeline.ok(), what + ": the module is not ok");
}

void test_rejections_name_the_replacement() {
    expect_rejected("  const t = document.title;\n", "document.title", "useDocumentTitle", false);
    expect_rejected("  const f = () => { document.querySelector(\"a\"); };\n", "querySelector",
                    "useRef", false);
    expect_rejected("  // Note: bind::resize\n  useEffect(() => { "
                    "window.addEventListener(\"resize\", f); }, []);\n",
                    "window.addEventListener", "useWindowEvent", false);
    expect_rejected("  const v = localStorage.getItem(\"k\");\n", "localStorage", "useStorage",
                    false);
    expect_rejected("  const o = IntersectionObserver;\n", "IntersectionObserver",
                    "useIntersection", false);
    expect_rejected("  const w = window.innerWidth;\n", "window.innerWidth", "useBreakpoint",
                    false);
    expect_rejected("  const f = () => { navigator.clipboard.writeText(\"x\"); };\n", "clipboard",
                    "useClipboard", false);
    expect_rejected("  const h = el.innerHTML;\n", "innerHTML", "JSX children", false);
    expect_rejected("  const r = el.getBoundingClientRect();\n", "getBoundingClientRect",
                    "useElementSize", false);
}

void test_declared_names_are_not_globals() {
    const Pipeline prop(
        component("  const t = document.title;\n", "{ document }: { document: Doc }"), true);
    check_eq(dom_report(prop), "", "a prop named document is not the browser global");
    const Pipeline local(component("  const window = { width: 3 };\n  const w = window.width;\n"),
                         true);
    check_eq(dom_report(local), "", "a const named window is not the browser global");
    const Pipeline param(component("  const f = (document) => { setX(document.title); };\n"), true);
    check_eq(dom_report(param), "", "an arrow parameter named document is not the global");
}

void test_one_report_per_use() {
    const Pipeline pipeline(component("  const t = document.title;\n  const u = document.title;\n"),
                            true);
    const std::string report = dom_report(pipeline);
    check(std::count(report.begin(), report.end(), '\n') == 2, "two uses, two reports: " + report);
}

void test_shortcut_lowers_like_hotkeys() {
    const std::string tail = "  return <Text>{`saved ${saved}`}</Text>;\n}\n";
    const std::string head =
        "export function Keys() {\n  const [saved, setSaved] = useState<int>(0);\n";
    const Pipeline hotkeys(
        "import { useState, useHotkeys } from \"tessera\";\n" + head +
            "  useHotkeys({ chords: \"ctrl+s\", onTrigger: () => setSaved(saved + 1) });\n" + tail,
        true);
    const Pipeline shortcut("import { useState, useShortcut } from \"tessera\";\n" + head +
                                "  useShortcut(\"ctrl+s\", () => setSaved(saved + 1));\n" + tail,
                            true);
    check(hotkeys.ok(), "the useHotkeys form is accepted: " + first_diagnostic(hotkeys));
    check(shortcut.ok(), "the useShortcut form is accepted: " + first_diagnostic(shortcut));
    const auto expected = hotkeys.lower();
    const auto actual = shortcut.lower();
    check(expected.has_value() && actual.has_value(), "both lower");
    if (expected && actual) {
        check_eq(component_ir(*actual), component_ir(*expected), "same IR as useHotkeys");
    }
}

void test_document_title_lowers_like_the_options_form() {
    const std::string head =
        "import { useState, useDocumentTitle } from \"tessera\";\n"
        "export function T() {\n  const [t, setT] = useState<string>(\"Inbox\");\n";
    const std::string tail = "  return <Text>{t}</Text>;\n}\n";
    const Pipeline longform(head + "  useDocumentTitle({ title: t });\n" + tail, true);
    const Pipeline shortform(head + "  useDocumentTitle(t);\n" + tail, true);
    check(longform.ok(), "the options form is accepted: " + first_diagnostic(longform));
    check(shortform.ok(), "the bare form is accepted: " + first_diagnostic(shortform));
    const auto expected = longform.lower();
    const auto actual = shortform.lower();
    check(expected.has_value() && actual.has_value(), "both lower");
    if (expected && actual) {
        check_eq(component_ir(*actual), component_ir(*expected), "same IR as the options form");
    }
    const Pipeline none(head + "  useDocumentTitle();\n" + tail, true);
    check(first_diagnostic(none).find("TESSERA_REACT_HOOK_ARG") == 0,
          "no argument is TESSERA_REACT_HOOK_ARG: " + first_diagnostic(none));
}

void test_window_event_lowers_like_the_options_form() {
    const std::string head = "import { useState, useWindowEvent } from \"tessera\";\n"
                             "export function W() {\n  const [n, setN] = useState<int>(0);\n";
    const std::string tail = "  return <Text>{n}</Text>;\n}\n";
    const Pipeline longform(
        head + "  useWindowEvent({ name: \"resize\", onEvent: () => setN(n + 1) });\n" + tail,
        true);
    const Pipeline positional(head + "  useWindowEvent(\"resize\", () => setN(n + 1));\n" + tail,
                              true);
    check(longform.ok(), "the options form is accepted: " + first_diagnostic(longform));
    check(positional.ok(), "the positional form is accepted: " + first_diagnostic(positional));
    const auto expected = longform.lower();
    const auto actual = positional.lower();
    check(expected.has_value() && actual.has_value(), "both lower");
    if (expected && actual) {
        check_eq(component_ir(*actual), component_ir(*expected), "same IR as the options form");
    }
    const Pipeline one(head + "  useWindowEvent(\"resize\");\n" + tail, true);
    check(first_diagnostic(one).find("TESSERA_REACT_HOOK_ARG") == 0,
          "one argument is TESSERA_REACT_HOOK_ARG: " + first_diagnostic(one));
}

void test_scroll_into_view_on_a_ref_is_the_substitute() {
    const Pipeline on_ref(
        component(
            "  const r = useRef<Element>(null);\n  const go = () => { r.scrollIntoView(); };\n"),
        true);
    check_eq(dom_report(on_ref), "", "ref.scrollIntoView() is not a DOM report");
    check(on_ref.ok(), "ref.scrollIntoView() is accepted: " + first_diagnostic(on_ref));
    expect_rejected("  const f = () => { el.scrollIntoView(); };\n", "scrollIntoView on a non-ref",
                    "r.scrollIntoView() on a `useRef`", false);
}

void test_ref_current_is_rejected_with_the_ref_ops_hint() {
    // A `useRef` has no `.current` (issue #1527, ADR-110): the ref IS the node, and the handler
    // forms are `r.focus()` / `r.blur()` / `r.scrollIntoView()` / `r.scrollTo(x, y)`. Reading
    // `r.current` in a handler is the React habit the port brings over, so the rejection names
    // the replacement instead of falling through to the generic body-shape rule.
    const Pipeline handler_read(
        component(
            "  const r = useRef<Element>(null);\n  const go = () => { r.current.focus(); };\n"),
        true);
    check(!handler_read.ok(),
          "r.current.focus() in a handler is rejected: " + first_diagnostic(handler_read));
    const std::string handler_report = dom_report(handler_read);
    check(handler_report.find("has no `.current`") != std::string::npos,
          "the handler rejection names the missing .current: " + handler_report);
    check(handler_report.find("r.focus()") != std::string::npos,
          "the handler rejection points at the ref op: " + handler_report);

    const Pipeline effect_read(component("  const r = useRef<Element>(null);\n"
                                         "  useEffect(() => { const node = r.current; }, []);\n"),
                               true);
    check(!effect_read.ok(),
          "r.current in an effect is rejected: " + first_diagnostic(effect_read));
    const std::string effect_report = dom_report(effect_read);
    check(effect_report.find("has no `.current`") != std::string::npos,
          "the effect rejection names the missing .current: " + effect_report);
}

void test_storage_lowers_to_a_persisted_state() {
    const std::string tail = "  return <Text>{name}</Text>;\n}\n";
    const Pipeline raw("import { useStorage } from \"tessera\";\nexport function S() {\n"
                       "  const [name, setName] = useStorage(\"k\", \"anon\");\n" +
                           tail,
                       true);
    check(raw.ok(), "useStorage is accepted: " + first_diagnostic(raw));
    const Pipeline json("import { useStorageJson } from \"tessera\";\nexport function S() {\n"
                        "  const [name, setName] = useStorageJson(\"k\", 3);\n" +
                            tail,
                        true);
    check(json.ok(), "useStorageJson is accepted: " + first_diagnostic(json));
    const Pipeline plain("import { useState } from \"tessera\";\nexport function S() {\n"
                         "  const [name, setName] = useState<string>(\"anon\");\n" +
                             tail,
                         true);
    const auto raw_ir = raw.lower();
    const auto plain_ir = plain.lower();
    check(raw_ir.has_value() && plain_ir.has_value(), "both lower");
    if (raw_ir && plain_ir) {
        const std::string text = component_ir(*raw_ir);
        check(text.find("\"persist\"") != std::string::npos &&
                  text.find("\"key\": \"k\"") != std::string::npos,
              "the state carries its persist key: " + text);
        check(text.find("\"format\": \"raw\"") != std::string::npos, "raw format");
        check(text.find("tessera.state_storage") != std::string::npos ||
                  text.find("svc::state_storage") != std::string::npos,
              "the component requires the storage service");
    }
    const Pipeline bad(component("  const [v, setV] = useStorage(key, \"d\");\n"), true);
    check(first_diagnostic(bad).find("TESSERA_REACT_HOOK_ARG") == 0,
          "a non-literal key is TESSERA_REACT_HOOK_ARG: " + first_diagnostic(bad));
}

// ADR-154: the types `useStorageJson` stores; anything else is an IR error that names the member.
void test_persisted_types() {
    const auto report = [](const std::string& types, const std::string& state) {
        const Pipeline pipeline("import { useStorageJson } from \"tessera\";\n" + types +
                                    "export function S() {\n  const [v, setV] = " + state +
                                    ";\n  return <View/>;\n}\n",
                                true);
        auto lowered = pipeline.lower();
        std::string out;
        if (!lowered) {
            return "not lowered: " + first_diagnostic(pipeline);
        }
        ir::IrModule module;
        module.name = lowered->name;
        module.components = std::move(lowered->components);
        module.types = lowered->types;
        for (const auto& diagnostic : ir::validate(module)) {
            // The unit is lowered without the id pass, so only this rule's reports are kept.
            if (diagnostic.message.starts_with("persisted state")) {
                out += diagnostic.code + " " + diagnostic.message + "\n";
            }
        }
        return out;
    };
    const std::string row = "type Row = { id: int; tags: string[]; due: string | null };\n";
    check_eq(report(row, "useStorageJson<Row[]>(\"k\", [])"), "", "a list of records");
    check_eq(report(row, "useStorageJson<Row | null>(\"k\", null)"), "", "a nullable record");
    const std::string wide =
        report("type Row = { big: uint64_t };\n", "useStorageJson<Row[]>(\"k\", [])");
    check(wide.find("member `Row.big`") != std::string::npos, "uint64_t is refused: " + wide);
    const std::string map = report("", "useStorageJson<Map<string, int>>(\"k\", new Map())");
    check(!map.empty(), "a map is refused: " + map);
}

void test_shortcut_argument_count() {
    const Pipeline pipeline(component("  useShortcut(\"ctrl+s\");\n"), true);
    check(dom_report(pipeline).find("SUBSET_DOM") == std::string::npos, "no DOM report");
    check(first_diagnostic(pipeline).find("TESSERA_REACT_HOOK_ARG") == 0,
          "one argument is TESSERA_REACT_HOOK_ARG: " + first_diagnostic(pipeline));
}

} // namespace

int main() {
    test_rejections_name_the_replacement();
    test_declared_names_are_not_globals();
    test_one_report_per_use();
    test_shortcut_lowers_like_hotkeys();
    test_persisted_types();
    test_shortcut_argument_count();
    test_scroll_into_view_on_a_ref_is_the_substitute();
    test_ref_current_is_rejected_with_the_ref_ops_hint();
    test_storage_lowers_to_a_persisted_state();
    test_document_title_lowers_like_the_options_form();
    test_window_event_lowers_like_the_options_form();
    return failures == 0 ? 0 : 1;
}
