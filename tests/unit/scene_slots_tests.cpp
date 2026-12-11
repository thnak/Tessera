// SPDX-License-Identifier: MIT
//
// Named and indexed slots in the design-time preview (ADR-131): the preview builder places a named
// slot's caller content where the callee writes `{name}`, skips a wrapper whose presence is
// false, shows the entry of an indexed slot that the callee's index picks (nothing out of range),
// and follows a forwarded slot into the inner component. Initial state is varied through the
// source, because each case reads the first frame's automation snapshot.

#include "scene_dynamic_test_support.hpp"
#include "scene_session.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace test = scene_dynamic_test;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "scene_slots: " << message << "\n";
        ++g_failures;
    }
}

// One file: `@HEADER@` and `@TAB@` are the caller's initial state.
constexpr std::string_view kSource = R"(import type { ReactNode } from "react";
function Shell({ header, children }: { header?: ReactNode; children: Children }): Node {
  return (
    <View>
      {header && <View>{header}<Text>rule</Text></View>}
      <Text>body-start</Text>
      {children}
    </View>
  );
}

function Switcher({ active, panels }: { active: int; panels: ReactNode[] }): Node {
  return (
    <View>
      <Text>head</Text>
      {panels[active]}
      <Text>tail</Text>
    </View>
  );
}

function Wrap({ title, children }: { title?: ReactNode; children?: ReactNode }): Node {
  return (
    <Shell header={title}>
      <Text>lead</Text>
      {children}
    </Shell>
  );
}

export function Page(): Node {
  const [show, setShow] = useState<bool>(@HEADER@);
  const [tab, setTab] = useState<int>(@TAB@);
  return (
    <View>
      <Shell header={show && <Text>top</Text>}>
        <Text>inside</Text>
      </Shell>
      <Switcher active={tab} panels={[<Text>p0</Text>, <Text>p1</Text>]} />
      <Wrap title={<Text>wrapped</Text>}>
        <Text>forwarded</Text>
      </Wrap>
    </View>
  );
}
)";

std::string source_with(std::string_view header, std::string_view tab) {
    std::string text(kSource);
    text.replace(text.find("@HEADER@"), 8, header);
    text.replace(text.find("@TAB@"), 5, tab);
    return text;
}

std::string painted(std::string_view header, std::string_view tab) {
    const std::string source = source_with(header, tab);
    cli::PreparedScene scene = cli::prepare_scene(source, test::options_for("ui/Page.tsx"), "Page");
    expect(scene.error.empty(), "the slot page prepares: " + scene.error);
    if (!scene.error.empty() || scene.root == nullptr) {
        return {};
    }
    std::string error;
    return test::join(test::texts(test::snapshot_of(scene, error)));
}

void test_named_and_indexed() {
    const std::string hidden = painted("false", "0");
    const std::string shown = painted("true", "1");
    const std::string outside = painted("false", "5");
    expect(hidden.find("top") == std::string::npos && hidden.find("rule|") == std::string::npos,
           "a false presence skips the header wrapper: " + hidden);
    expect(shown.find("top, rule, body-start, inside") != std::string::npos ||
               shown.find("top|rule|body-start|inside") != std::string::npos,
           "header content is placed where the callee writes {header}: " + shown);
    expect(hidden.find("p0") != std::string::npos && hidden.find("p1") == std::string::npos,
           "entry 0 shows for index 0: " + hidden);
    expect(shown.find("p1") != std::string::npos && shown.find("p0") == std::string::npos,
           "entry 1 shows for index 1: " + shown);
    expect(outside.find("p0") == std::string::npos && outside.find("p1") == std::string::npos &&
               outside.find("head") != std::string::npos,
           "an index outside the list shows nothing: " + outside);
    expect(hidden.find("wrapped") != std::string::npos &&
               hidden.find("forwarded") != std::string::npos &&
               hidden.find("lead") != std::string::npos,
           "forwarded header and children reach the inner Shell: " + hidden);
}

} // namespace

int main() {
    test_named_and_indexed();
    if (g_failures != 0) {
        std::cerr << g_failures << " scene slots check(s) failed\n";
        return 1;
    }
    std::cout << "scene slots tests passed\n";
    return 0;
}
