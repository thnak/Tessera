// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 sections 3.1-3.2: `<AnimatePresence>` is recognized by the
// compiler, has no node, and marks its direct conditional or keyed-loop children with the additive
// IR `presence: {layout, initial}` field. Warnings: TESSERA_PRESENCE_CHILD (a direct child that
// never leaves), TESSERA_PRESENCE_WAIT (wait falls back to sync). The stored golden pins the
// lowered tree for the canonical shapes.

#include "lowering_nodes_test_util.hpp"
#include "tessera/compiler/ir/json_value.hpp"

#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#ifndef TESSERA_LOWERING_GOLDEN_DIR
#error "TESSERA_LOWERING_GOLDEN_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_nodes_test;

std::string presence_text(const ir::Node& node) {
    if (!node.presence) {
        return "<none>";
    }
    std::string out = node.presence->layout == ir::PresenceLayout::Pop ? "pop" : "keep";
    out += node.presence->initial ? " initial" : "";
    if (node.presence->wait) {
        out += " wait";
    }
    return out;
}

std::size_t warning_count(const lowering::LoweredComponentResult& result, std::string_view code) {
    if (!result) {
        return 0;
    }
    std::size_t count = 0;
    for (const jsx::Diagnostic& warning : result->warnings) {
        if (warning.code == code) {
            ++count;
        }
    }
    return count;
}

void test_conditional_child_gets_default_presence() {
    const auto fixture = parse(component("  const [open, setOpen] = useState(false);\n",
                                         "<View><AnimatePresence>{open && <Text>detail</Text>}"
                                         "</AnimatePresence></View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the conditional lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 1, "AnimatePresence adds no node of its own");
    if (root.children.size() != 1) {
        return;
    }
    const ir::Node& child = root.children.front();
    check_eq(std::string(node_kind(child)), "Text", "the conditional child is lowered in place");
    check(child.condition != nullptr, "the child keeps its condition");
    check_eq(presence_text(child), "keep", "default presence is keep, initial false, sync");
    check(warning_count(result, "TESSERA_PRESENCE_CHILD") == 0,
          "a conditional child has no child warning");
}

void test_presence_props_lower() {
    const auto fixture = parse(component(
        "  const [open, setOpen] = useState(false);\n",
        "<View><AnimatePresence initial layout=\"pop\">{open ? <Text>a</Text> : <Text>b</Text>}"
        "</AnimatePresence></View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the ternary lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 2, "both ternary branches are presence-controlled siblings");
    for (const ir::Node& child : root.children) {
        check_eq(presence_text(child), "pop initial",
                 "both branches carry layout=pop initial=true");
    }
}

void test_wait_mode_and_fallback() {
    const auto single = parse(component(
        "  const [open, setOpen] = useState(false);\n",
        "<View><AnimatePresence mode=\"wait\">{open && <Text>a</Text>}</AnimatePresence></View>"));
    const auto single_result = lower(*single);
    check(single_result.has_value(), "single-alternative wait lowers");
    if (single_result) {
        check(single_result->component.root.children.size() == 1, "one controlled child");
        if (single_result->component.root.children.size() == 1) {
            check_eq(presence_text(single_result->component.root.children.front()), "keep wait",
                     "mode=wait stays in presence for alternative conditionals");
        }
        check(warning_count(single_result, "TESSERA_PRESENCE_WAIT") == 0,
              "valid wait emits no fallback warning");
    }
    const auto multiple = parse(
        component("  const [open, setOpen] = useState(false);\n",
                  "<View><AnimatePresence mode=\"wait\">{open && <Text>a</Text>}<Text>b</Text>"
                  "</AnimatePresence></View>"));
    const auto multiple_result = lower(*multiple);
    check(multiple_result.has_value(), "wait with a second child still lowers");
    if (multiple_result) {
        check(warning_count(multiple_result, "TESSERA_PRESENCE_WAIT") == 1,
              "wait with simultaneous children warns and falls back");
        check(warning_count(multiple_result, "TESSERA_PRESENCE_CHILD") == 1,
              "the static child gets the child warning");
        if (multiple_result->component.root.children.size() == 2) {
            check_eq(presence_text(multiple_result->component.root.children.front()), "keep",
                     "the fallback clears wait");
            check(!multiple_result->component.root.children.back().presence.has_value(),
                  "the static child carries no presence");
        }
    }
}

void test_loop_child_presence_and_wait_fallback() {
    const auto fixture = parse(
        component("  const [open, setOpen] = useState(false);\n",
                  "<View><AnimatePresence mode=\"wait\">{props.items.map((row) => "
                  "<View key={row.id}><Text>{row.label}</Text></View>)}</AnimatePresence></View>",
                  "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the loop lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& child = result->component.root.children.front();
    check(child.loop.has_value(), "the keyed loop template is the controlled child");
    check_eq(presence_text(child), "keep", "the loop template carries presence");
    check(warning_count(result, "TESSERA_PRESENCE_WAIT") == 1,
          "wait on a keyed loop falls back to sync");
}

void test_static_child_warns() {
    const auto fixture =
        parse(component("", "<View><AnimatePresence><Text>always</Text></AnimatePresence></View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a static child lowers");
    if (!result) {
        return;
    }
    check(warning_count(result, "TESSERA_PRESENCE_CHILD") == 1,
          "a direct child without condition or loop warns once");
    check(result->component.root.children.size() == 1 &&
              !result->component.root.children.front().presence.has_value(),
          "the static child is attached without presence");
}

void test_root_presence_lowers_to_fragment() {
    const auto fixture =
        parse(component("  const [open, setOpen] = useState(false);\n",
                        "<AnimatePresence initial>{open && <Text>a</Text>}</AnimatePresence>"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "an AnimatePresence root lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(std::string(node_kind(root)), "Fragment",
             "a root AnimatePresence equals the multi-root fragment it wraps");
    check(root.children.size() == 1, "the controlled child is the fragment root");
    if (root.children.size() == 1) {
        check_eq(presence_text(root.children.front()), "keep initial",
                 "the child keeps its presence");
    }
}

void test_bad_presence_is_rejected() {
    const struct {
        const char* source;
        const char* code;
    } cases[] = {
        {"<View><AnimatePresence layout=\"slide\">{open && "
         "<Text>a</Text>}</AnimatePresence></View>",
         "TESSERA_IR_UNSUPPORTED"},
        {"<View><AnimatePresence mode=\"pop\">{open && <Text>a</Text>}</AnimatePresence></View>",
         "TESSERA_IR_UNSUPPORTED"},
        {"<View><AnimatePresence initial={open}>{open && <Text>a</Text>}</AnimatePresence></View>",
         "TESSERA_IR_UNSUPPORTED"},
        {"<View><AnimatePresence><AnimatePresence>{open && <Text>a</Text>}</AnimatePresence>"
         "</AnimatePresence></View>",
         "TESSERA_IR_UNSUPPORTED"},
    };
    for (const auto& item : cases) {
        const auto fixture =
            parse(component("  const [open, setOpen] = useState(false);\n", item.source));
        const auto result = lower(*fixture);
        check(!result.has_value() && first_code(result) == item.code,
              std::string(item.source) + " is rejected with " + item.code + " (got " +
                  (result ? std::string("ok") : describe_errors(*fixture, result)) + ")");
    }
}

std::string golden_document() {
    const std::string single =
        component("  const [open, setOpen] = useState(false);\n",
                  "<View><AnimatePresence initial layout=\"pop\">{open && <Text>a</Text>}"
                  "</AnimatePresence></View>");
    const std::string alternatives =
        component("  const [open, setOpen] = useState(false);\n",
                  "<View><AnimatePresence mode=\"wait\">{open ? <Text>a</Text> : <Text>b</Text>}"
                  "</AnimatePresence></View>");
    const std::string loop =
        component("",
                  "<View><AnimatePresence>{props.items.map((row) => "
                  "<View key={row.id}><Text>{row.label}</Text></View>)}</AnimatePresence></View>",
                  "props: P");
    const std::string cases[] = {single, alternatives, loop};
    ir::JsonValue document = ir::JsonValue::array();
    for (const std::string& source : cases) {
        const auto fixture = parse(source);
        const auto result = lower(*fixture);
        ir::JsonValue entry = ir::JsonValue::object();
        entry.set("source", ir::JsonValue::string(source));
        if (result) {
            entry.set("tree",
                      ir::JsonValue::string(ir::to_text(ir::to_json(result->component.root))));
        } else {
            entry.set("error", ir::JsonValue::string(describe_errors(*fixture, result)));
        }
        document.push(std::move(entry));
    }
    return ir::to_text(document);
}

std::string read_golden(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

bool write_golden(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    out << text;
    return out.good();
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--write") {
        check(write_golden(argv[2], golden_document()), "the presence golden is writable");
        return finish("lowering presence golden update");
    }
    test_conditional_child_gets_default_presence();
    test_presence_props_lower();
    test_wait_mode_and_fallback();
    test_loop_child_presence_and_wait_fallback();
    test_static_child_warns();
    test_root_presence_lowers_to_fragment();
    test_bad_presence_is_rejected();
    if (failures != 0) {
        return finish("lowering_presence");
    }
    const std::string path = std::string(TESSERA_LOWERING_GOLDEN_DIR) + "/presence.json";
    const std::string golden = read_golden(path);
    check(!golden.empty(), "the presence lowering golden is readable");
    check_eq(golden_document(), golden, "presence lowering matches the stored golden");
    return finish("lowering_presence");
}
