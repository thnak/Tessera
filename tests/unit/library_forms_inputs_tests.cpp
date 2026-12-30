// SPDX-License-Identifier: MIT

// The forms-inputs library components (docs/specs/components/InputGroup.md, Typeahead.md,
// Tokenizer.md, ListInput.md, FileInput.md, CircleCheckIndicator.md, PinInput.md, RangeSlider.md,
// Rating.md): each lowers as a project
// together with a page that uses it, gets identity, validates and generates C++. The test pins the
// contract that does not need a window: the roles, the overlay popups of Typeahead and Tokenizer,
// and that every class the TSX can set is styled by its sheet with theme tokens only.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

const std::string kDir = TESSERA_LIBRARY_DIR;

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void add_file(Project& project, const std::string& relative) {
    std::string text = read(kDir + "/" + relative);
    check(!text.empty(), relative + " is readable");
    project.add(parse_file("packages/tessera-ui/" + relative, std::move(text)));
}

const ir::Node* find_kind(const ir::Node& node, ir::NodeKind kind) {
    if (node.kind == kind) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_kind(child, kind)) {
            return found;
        }
    }
    return nullptr;
}

std::string literal_prop(const ir::Node& node, const char* name) {
    const auto found = node.props.find(name);
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return {};
    }
    const auto* text = std::get_if<std::string>(&found->second->literal);
    return text == nullptr ? std::string() : *text;
}

std::optional<ir::IrModule> pipeline(const Project& project, const std::string& name) {
    auto result = project.lower(name);
    check(result.has_value(), name + " lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), name + ": identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          name + " validates: " + (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          name + " generates C++: " + (generated ? std::string() : generated.error().front()));
    return module;
}

const ir::Component* component(const ir::IrModule& module, std::string_view name) {
    for (const ir::Component& c : module.components) {
        if (c.name == name) {
            return &c;
        }
    }
    return nullptr;
}

// Every class name written as a string literal in `tsx` (`ttk-open`, ...), as the sheet must style
// it; state classes that deliberately carry no rule are listed in `quiet`.
void check_classes(const std::string& tsx_file, const std::string& css_file,
                   const std::string& prefix, const std::set<std::string>& quiet) {
    const std::string tsx = read(kDir + "/" + tsx_file);
    const std::string css = read(kDir + "/" + css_file);
    check(!css.empty(), css_file + " is readable");
    const std::regex word("\\b(" + prefix + "[a-z-]*)");
    std::set<std::string> seen;
    for (auto it = std::sregex_iterator(tsx.begin(), tsx.end(), word); it != std::sregex_iterator();
         ++it) {
        seen.insert((*it)[1].str());
    }
    for (const std::string& name : seen) {
        if (quiet.count(name) != 0 || name.back() == '-') {
            continue;
        }
        check(css.find("." + name) != std::string::npos, css_file + " styles ." + name);
    }
    check(css.find("var(--") != std::string::npos, css_file + " uses theme tokens");
    check(css.find("color: #") == std::string::npos, css_file + " has no hard-coded colors");
}

void check_overlay_picker(const ir::IrModule& module, const char* name, const char* focus,
                          const char* focus_what) {
    const ir::Component* c = component(module, name);
    check(c != nullptr, std::string("the ") + name + " component exists");
    if (c == nullptr) {
        return;
    }
    const ir::Node* overlay = find_kind(c->root, ir::NodeKind::Overlay);
    check(overlay != nullptr, std::string(name) + ": the popup is one Overlay (ADR-081)");
    if (overlay != nullptr) {
        check(literal_prop(*overlay, "layer") == "overlay", std::string(name) + ": overlay layer");
        check(literal_prop(*overlay, "focus") == focus, std::string(name) + ": " + focus_what);
        check(overlay->props.count("anchor") == 1, std::string(name) + ": anchored to the field");
        check(overlay->events.count("onDismiss") == 1, std::string(name) + ": dismissal handled");
        check(overlay->children.size() == 1 &&
                  literal_prop(overlay->children.front(), "role") == "listbox",
              std::string(name) + ": the popup is a listbox");
    }
    check(!c->refs.empty(), std::string(name) + ": the field ref is declared");
}

} // namespace

int main() {
    {
        Project project;
        for (const char* file :
             {"InputGroup.tsx", "CircleCheckIndicator.tsx", "Indicator.tsx", "FileInput.tsx",
              "Icon.tsx", "icons/IconGlyph.tsx", "Spinner.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/FormsPage.tsx", R"(
import { InputGroup } from "./InputGroup";
import { CircleCheckIndicator } from "./CircleCheckIndicator";
import { FileInput } from "./FileInput";
import { useState } from "tessera";
export function FormsPage() {
  const [picked, setPicked] = useState<bool>(false);
  return (
    <View>
      <InputGroup label="Website" prefixText="https://" suffixText=".com" error="Taken" />
      <CircleCheckIndicator checked={picked} label="Done" />
      <FileInput label="Resume" fileName="a.pdf" onBrowse={() => setPicked(true)} onClear={() => setPicked(false)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "forms_basic");
        if (module) {
            const ir::Component* group = component(*module, "InputGroup");
            check(group != nullptr && find_kind(group->root, ir::NodeKind::TextInput) != nullptr,
                  "InputGroup holds one TextInput");
            const ir::Component* file = component(*module, "FileInput");
            check(file != nullptr, "the FileInput component exists");
        }
        check_classes("InputGroup.tsx", "input-group.css", "tigr", {"tigr-valid", "tigr-enabled"});
        check_classes("CircleCheckIndicator.tsx", "circle-check.css", "tcci", {});
        check_classes("FileInput.tsx", "file-input.css", "tfin",
                      {"tfin-empty", "tfin-valid", "tfin-enabled", "tfin-rest"});
    }
    {
        Project project;
        for (const char* file : {"Typeahead.tsx", "Tokenizer.tsx", "TokenizerToken.tsx",
                                 "SelectOption.tsx", "Spinner.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/PickerPage.tsx", R"(
import { Typeahead } from "./Typeahead";
import { Tokenizer } from "./Tokenizer";
import { useState } from "tessera";
export function PickerPage() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <Typeahead label="City" options={["Hanoi", "Hue"]} groups={["North", "Centre"]} disabledOptions={[2]} onChange={(v: int) => setN(v)} />
      <Tokenizer label="Tags" tokens={["Bug"]} suggestions={["Bug", "Docs"]} onAdd={(v: int) => setN(v)} onRemove={(v: int) => setN(v)} onClear={() => setN(0)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "forms_pickers");
        if (module) {
            // Typeahead opens while typing: `focus="first"` never steals focus at open, and
            // ArrowDown descends through the generated `focusFirst()` action.
            check_overlay_picker(*module, "Typeahead", "first",
                                 "opens without taking focus (focus=first)");
            check_overlay_picker(*module, "Tokenizer", "content", "focus moves in");
            // The generated base carries the open-on-change wiring: the `focus="first"` policy,
            // the live-id write before the open edge, and the `focusFirst()` descent helper the
            // ArrowDown handler calls.
            const auto generated = codegen::generate(*module, {}, std::nullopt);
            check(generated.has_value(), "forms_pickers regenerates for the focus checks");
            if (generated) {
                bool policy = false;
                bool live_id = false;
                bool helper = false;
                bool descent = false;
                for (const codegen::GeneratedFile& file : *generated) {
                    policy = policy || file.text.find("OverlayFocus::First") != std::string::npos;
                    live_id =
                        live_id || file.text.find("set_first_focusable_id(") != std::string::npos;
                    helper = helper || file.text.find("overlay_focus_first_") != std::string::npos;
                    descent = descent ||
                              file.text.find("->focus_first(focus_manager_)") != std::string::npos;
                }
                check(policy && live_id && helper && descent,
                      "Typeahead generates the open-while-typing focus wiring");
            }
        }
        check_classes("Typeahead.tsx", "typeahead.css", "ttyp",
                      {"ttyp-closed", "ttyp-free", "ttyp-enabled"});
        check_classes("Tokenizer.tsx", "tokenizer.css", "ttk", {"ttk-closed", "ttk-enabled"});
        check_classes("TokenizerToken.tsx", "tokenizer.css", "ttk", {"ttk-token-enabled"});
    }
    {
        Project project;
        for (const char* file : {"ListInput.tsx", "ListInputRow.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/ListPage.tsx", R"(
import { ListInput } from "./ListInput";
import { useState } from "tessera";
export function ListPage() {
  const [n, setN] = useState<int>(0);
  return (
    <View>
      <ListInput label="Hosts" items={["a", "b"]} max={3} onAdd={() => setN(n + 1)} onRemove={(i: int) => setN(i)} onMoveUp={(i: int) => setN(i)} onMoveDown={(i: int) => setN(i)} onEdit={(i: int) => setN(i)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "forms_list");
        if (module) {
            const ir::Component* list = component(*module, "ListInput");
            check(list != nullptr && literal_prop(list->root, "role") == "group",
                  "ListInput is a group");
            const ir::Component* row = component(*module, "ListInputRow");
            check(row != nullptr && find_kind(row->root, ir::NodeKind::TextInput) != nullptr,
                  "a row holds one TextInput");
        }
        check_classes("ListInput.tsx", "list-input.css", "tlinp",
                      {"tlinp-valid", "tlinp-enabled", "tlinp-add-on"});
        check_classes("ListInputRow.tsx", "list-input.css", "tlinp",
                      {"tlinp-row-enabled", "tlinp-action-on"});
    }
    {
        Project project;
        for (const char* file :
             {"PinInput.tsx", "RangeSlider.tsx", "Rating.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
            add_file(project, file);
        }
        project.add(parse_file("packages/tessera-ui/CodeEntriesPage.tsx", R"(
import { PinInput } from "./PinInput";
import { RangeSlider } from "./RangeSlider";
import { Rating } from "./Rating";
import { useState } from "tessera";
export function CodeEntriesPage() {
  const [lo, setLo] = useState<int>(20);
  const [hi, setHi] = useState<int>(80);
  const [score, setScore] = useState<float>(2.5);
  return (
    <View>
      <PinInput label="Code" />
      <PinInput label="PIN" length={4} mask={true} error="Bad" onComplete={() => setLo(0)} />
      <PinInput label="Seeded" defaultValue="4821" />
      <RangeSlider label="Price" defaultLow={20} defaultHigh={80} />
      <RangeSlider label="Stepped" min={0} max={50} step={5} defaultLow={10} defaultHigh={40}
        onChangeLow={(v: int) => setLo(v)} onChangeHigh={(v: int) => setHi(v)} />
      <RangeSlider label="Locked" disabled={true} defaultLow={30} defaultHigh={60} />
      <Rating label="Quality" defaultValue={3} />
      <Rating label="Half steps" half={true} defaultValue={2.5} />
      <Rating label="Three stars" max={3} defaultValue={2} />
      <Rating label="Read only" readOnly={true} defaultValue={4} />
      <Rating label="Locked" disabled={true} defaultValue={2} />
      <Rating label="Score" controlled={true} value={score} onChange={(v: float) => setScore(v)} />
    </View>
  );
}
)"));
        const auto module = pipeline(project, "forms_code_entries");
        if (module) {
            const ir::Component* pin = component(*module, "PinInput");
            check(pin != nullptr, "the PinInput component exists");
            if (pin != nullptr) {
                check(pin->state.size() == 11,
                      "PinInput keeps six cell states and five paste/distribution states");
                check(find_kind(pin->root, ir::NodeKind::TextInput) != nullptr,
                      "PinInput holds TextInputs");
                check(literal_prop(pin->root, "role") == "group", "PinInput is a group");
            }
            const ir::Component* range = component(*module, "RangeSlider");
            check(range != nullptr, "the RangeSlider component exists");
            if (range != nullptr) {
                check(range->state.size() == 6,
                      "RangeSlider keeps low, high, width, thumb, active and grab state");
                check(find_kind(range->root, ir::NodeKind::View) != nullptr,
                      "RangeSlider is a View tree (no intrinsic slider)");
            }
            const ir::Component* rating = component(*module, "Rating");
            check(rating != nullptr, "the Rating component exists");
            if (rating != nullptr) {
                check(rating->state.size() == 1, "Rating keeps one value state");
                check(literal_prop(rating->root, "role") == "slider", "Rating is a slider");
            }
        }
        check_classes("PinInput.tsx", "pin-input.css", "tpin", {"tpin-valid", "tpin-enabled"});
        check_classes("RangeSlider.tsx", "range-slider.css", "trs", {"trs-enabled"});
        check_classes("Rating.tsx", "rating.css", "trt",
                      {"trt-enabled", "trt-glyph-l", "trt-half-l", "trt-half-r"});
    }
    {
        // Probe (PinInput section 9): PinInput seeds its cells from a `defaultValue` string and
        // distributes pasted text with the same slice, so a string receiver must survive
        // `.slice()` lowering (the string form, `string_slice`) while a list `.slice()` keeps the
        // list form (`slice_list`), and `includes` must lower for the digit filter.
        const auto slice_probe = [](std::string source, std::string_view module_name) {
            Project project;
            project.add(parse_file("packages/tessera-ui/SliceProbe.tsx", std::move(source)));
            auto result = project.lower(module_name);
            check(result.has_value(), "slice probe lowers: " + first_message(result));
            if (!result) {
                return std::pair<bool, bool>{false, false};
            }
            ir::IrModule module;
            module.name = result->name;
            module.components = std::move(result->components);
            module.bindings = std::move(result->bindings);
            module.stylesheets = std::move(result->stylesheets);
            module.types = std::move(result->types);
            check(ids::assign_identity(module, "tessera-ui-test").has_value(),
                  "slice probe: identity assigns");
            const auto diagnostics = ir::validate(module);
            check(diagnostics.empty(),
                  "slice probe validates: " +
                      (diagnostics.empty() ? std::string() : diagnostics[0].message));
            const auto generated = codegen::generate(module, {}, std::nullopt);
            check(generated.has_value(),
                  "slice probe generates C++: " +
                      (generated ? std::string() : generated.error().front()));
            bool slices_string = false;
            bool slices_list = false;
            bool includes_digit = false;
            if (generated) {
                for (const codegen::GeneratedFile& file : *generated) {
                    slices_string =
                        slices_string || file.text.find("string_slice(") != std::string::npos;
                    slices_list = slices_list || file.text.find("slice_list(") != std::string::npos;
                    includes_digit =
                        includes_digit || file.text.find("string_includes(") != std::string::npos;
                }
            }
            if (std::string(module_name) == "slice_probe") {
                check(includes_digit, "slice probe: `includes` lowers for the digit filter");
            }
            return std::pair<bool, bool>{slices_string, slices_list};
        };
        const auto string_slice = slice_probe(R"(
import { useState } from "tessera";
export function SliceProbe() {
  const [code, setCode] = useState<string>("4821");
  const [cell, setCell] = useState<string>(code.slice(0, 1));
  const [digit, setDigit] = useState<bool>("0123456789".includes(cell));
  return (<View><Text>{cell}</Text><Text>{digit ? "d" : "x"}</Text></View>);
}
)",
                                              "slice_probe");
        check(string_slice.first && !string_slice.second,
              "string .slice() emits string_slice and no slice_list");
        const auto list_slice = slice_probe(R"(
import { useState } from "tessera";
export function ListSliceProbe({ rows }: { rows: string[] }) {
  const [page, setPage] = useState<string[]>([]);
  const first = rows.slice(0, 2);
  return (<View><Text>{length(first)}</Text><Text>{length(page)}</Text></View>);
}
)",
                                            "slice_probe_list");
        check(list_slice.second && !list_slice.first,
              "list .slice() still emits slice_list and no string_slice");
    }
    {
        // The PinInput contract itself: the six `defaultValue` seeds and the paste distribution
        // slice a string, never a list, and the clipboard read is wired as a behavior.
        Project project;
        add_file(project, "PinInput.tsx");
        const auto module = pipeline(project, "pininput_contract");
        if (module) {
            const ir::Component* pin = component(*module, "PinInput");
            check(pin != nullptr, "the PinInput component exists for the contract probe");
            if (pin != nullptr) {
                bool seeded = pin->props.size() == 10;
                for (const ir::Prop& prop : pin->props) {
                    seeded = seeded && (prop.name != "defaultValue" || prop.type == "string");
                }
                check(seeded, "PinInput declares a string defaultValue prop with nine others");
                check(pin->behaviors.size() == 1 && pin->behaviors[0].behavior == "clipboard_read",
                      "PinInput reads the clipboard through the clipboard_read behavior");
            }
            const auto generated = codegen::generate(*module);
            check(generated.has_value(), "PinInput generates C++ for the contract probe");
            std::size_t seeds = 0;
            bool slices_list = false;
            bool reads_clipboard = false;
            if (generated) {
                for (const codegen::GeneratedFile& file : *generated) {
                    for (std::size_t at = file.text.find("string_slice(prop_defaultValue_");
                         at != std::string::npos;
                         at = file.text.find("string_slice(prop_defaultValue_", at + 1)) {
                        ++seeds;
                    }
                    slices_list = slices_list || file.text.find("slice_list(") != std::string::npos;
                    reads_clipboard = reads_clipboard ||
                                      file.text.find("create_clipboard_read") != std::string::npos;
                }
            }
            check(seeds >= 6, "all six cells seed from defaultValue with string_slice: " +
                                  std::to_string(seeds));
            check(!slices_list, "PinInput never emits the list slice form");
            check(reads_clipboard, "PinInput wires the clipboard_read behavior");
        }
    }
    return jsx_test::finish("library forms inputs");
}
