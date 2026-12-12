// SPDX-License-Identifier: MIT
//
// Multi-root components in the design-time preview (ADR-133): a component that returns a fragment
// has no host node, so its roots are built straight into the caller's parent, a conditional root
// shows only while its condition holds, a list root repeats in place, a nested multi-root instance
// splices through, and a fixed-count instance works as slot content and inside a list row. The tree
// is the one generated code builds (codegen_multi_root_runtime_tests checks the same strings).

#include "scene_dynamic_test_support.hpp"
#include "scene_session.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;
namespace ui = tessera::ui;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_multi_root: " << message << "\n";
        ++g_failures;
    }
}

// The multi_root_fixture.hpp components in one file; `@SHOW@` and `@FIRST@` are the caller's
// initial state.
constexpr std::string_view kSource = R"(function Pair({ a }: { a: string }): Node {
  return (
    <>
      <Text className="pair-a">{a}</Text>
      <Text className="pair-b">b</Text>
    </>
  );
}

function Lines({ first = "", second = "", hideEmpty = false, tags = [] }: { first?: string; second?: string; hideEmpty?: boolean; tags?: string[] }): Node {
  return (
    <>
      {(!hideEmpty || first !== "") && <Text className="l1">{first}</Text>}
      <Text className="mid">mid</Text>
      {(!hideEmpty || second !== "") && <Text className="l2">{second}</Text>}
      {tags.map((tag) => <Text key={tag} className="tag">{tag}</Text>)}
    </>
  );
}

function Nest({ x }: { x: string }): Node {
  return (
    <>
      <Text className="nest-head">head</Text>
      <Lines first={x} second="" hideEmpty={true} />
      <Pair a="nested" />
    </>
  );
}

function Box({ children }: { children: Children }): Node {
  return <View className="box">{children}</View>;
}

export function Host(): Node {
  const [show, setShow] = useState<bool>(@SHOW@);
  const [first, setFirst] = useState<string>("@FIRST@");
  const [tags, setTags] = useState<string[]>(["t1"]);
  const [rows, setRows] = useState<string[]>(["r1", "r2"]);
  return (
    <View className="host">
      {show && <Text className="before">before</Text>}
      <Lines first={first} second="two" hideEmpty={true} tags={tags} />
      <Text className="after">after</Text>
      <Nest x={first} />
      <Box>
        <Pair a="slot" />
        <Text className="slot-tail">tail</Text>
      </Box>
      <View className="rows">
        {rows.map((row) => (
          <View key={row} className="row">
            <Pair a={row} />
          </View>
        ))}
      </View>
    </View>
  );
}
)";

std::string source_with(std::string_view show, std::string_view first) {
    std::string text(kSource);
    text.replace(text.find("@SHOW@"), 6, show);
    text.replace(text.find("@FIRST@"), 7, first);
    return text;
}

// The class names of a node's children, `-` for a node without one (an instance host):
// `before|l1|mid`.
std::string classes(const ui::Node& node) {
    std::string out;
    for (const auto& child : node.children()) {
        const std::string_view name = child->class_name();
        out += (out.empty() ? "" : "|") + std::string(name.empty() ? "-" : name);
    }
    return out;
}

const ui::Node* find_class(const ui::Node& node, std::string_view name) {
    if (node.class_name() == name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_class(*child, name)) {
            return found;
        }
    }
    return nullptr;
}

struct Built {
    std::string host;  // the class names of the host View's children
    std::string box;   // of the Box root
    std::string row;   // of the first list row
    std::string texts; // every painted text, in order
};

Built build(std::string_view show, std::string_view first) {
    const std::string source = source_with(show, first);
    cli::PreparedScene scene = cli::prepare_scene(source, test::options_for("ui/Host.tsx"), "Host");
    expect(scene.error.empty(), "the multi-root page prepares: " + scene.error);
    Built built;
    if (!scene.error.empty() || scene.root == nullptr || scene.root->children().empty()) {
        return built;
    }
    const ui::Node& host = *scene.root->children()[0];
    built.host = classes(host);
    if (const ui::Node* box = find_class(host, "box")) {
        built.box = classes(*box);
    }
    if (const ui::Node* row = find_class(host, "row")) {
        built.row = classes(*row);
    }
    std::string error;
    built.texts = test::join(test::texts(test::snapshot_of(scene, error)));
    return built;
}

void test_roots_join_the_parent() {
    const Built quiet = build("false", "");
    expect(quiet.host == "mid|l2|tag|after|nest-head|mid|pair-a|pair-b|-|rows",
           "the roots are children of the caller's View, with no host node: " + quiet.host);
    expect(quiet.box == "pair-a|pair-b|slot-tail",
           "a fixed-count instance in slot content puts its roots in the slot: " + quiet.box);
    expect(quiet.row == "pair-a|pair-b", "a fixed-count instance in a list row: " + quiet.row);

    const Built busy = build("true", "x");
    expect(busy.host == "before|l1|mid|l2|tag|after|nest-head|l1|mid|pair-a|pair-b|-|rows",
           "conditional roots show in place, nested ones too: " + busy.host);
    expect(busy.texts.find("before | x | mid | two | t1 | after | head | x | mid | nested | b") !=
               std::string::npos,
           "the painted order follows the roots: " + busy.texts);
}

} // namespace

int main() {
    test_roots_join_the_parent();
    if (g_failures != 0) {
        tessera::testing::err() << g_failures << " scene multi-root check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scene multi-root tests passed\n";
    return 0;
}
