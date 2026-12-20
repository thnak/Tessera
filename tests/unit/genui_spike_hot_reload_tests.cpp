// SPDX-License-Identifier: MIT
//
// Debug-build hot reload (ADR-140 section 7, issue #1801). A changed TSX source is re-lowered and
// the running instance re-evaluated: state survives a text edit when the hook layout is unchanged,
// and is reset when a hook is added (the acceptance's hook-layout change). Built only when
// TESSERA_GENUI_HOT_RELOAD is defined; a release build compiles the feature out and this test is a
// no-op.

#include "genui_hot_reload.hpp"
#include "genui_spike_support.hpp"

#include <string_view>

#if !defined(TESSERA_GENUI_HOT_RELOAD)

int main() {
    tessera::testing::out() << "genui_spike_hot_reload: skipped (release build; compiled out)\n";
    return 0;
}

#else

namespace {

using namespace genui_test;

constexpr std::string_view kV1 = R"tsx(import { useState } from "tessera";
export function Counter() {
  const [n, setN] = useState<int>(0);
  return <View aria-label="Add one" onClick={() => setN(n + 1)}><Text>{`Count ${n}`}</Text></View>;
}
)tsx";

// The same hooks, different text: the layout is unchanged, so the state survives.
constexpr std::string_view kV2 = R"tsx(import { useState } from "tessera";
export function Counter() {
  const [n, setN] = useState<int>(0);
  return <View aria-label="Add one" onClick={() => setN(n + 1)}><Text>{`Total ${n}`}</Text></View>;
}
)tsx";

// One more hook: the layout changes, so the state resets to the new initial values.
constexpr std::string_view kHookChange = R"tsx(import { useState } from "tessera";
export function Counter() {
  const [n, setN] = useState<int>(0);
  const [step, setStep] = useState<int>(2);
  return (
    <View aria-label="Add one" onClick={() => setN(n + step)}>
      <Text>{`Total ${n}/${step}`}</Text>
    </View>
  );
}
)tsx";

void test_the_hook_layout_signature() {
    auto v1 = gs::compile(kV1, gs::repository_package(), {});
    auto v2 = gs::compile(kV2, gs::repository_package(), {});
    auto changed = gs::compile(kHookChange, gs::repository_package(), {});
    check(v1.has_value() && v2.has_value() && changed.has_value(), "all three versions compile");
    if (!v1 || !v2 || !changed) {
        return;
    }
    check(gs::hook_layout((*v1)->module) == gs::hook_layout((*v2)->module),
          "a text edit keeps the hook layout");
    check(gs::hook_layout((*v1)->module) != gs::hook_layout((*changed)->module),
          "an added hook changes the layout");
}

void test_a_reload_keeps_and_resets_state() {
    gs::HotReloader::Options options;
    options.package = &gs::repository_package();
    options.style = style();
    gs::HotReloader reloader(options);
    check(!reloader.load(kV1), "the first load builds");
    if (reloader.instance() == nullptr) {
        return;
    }
    (void)reloader.instance()->click("Add one");
    check(has_text(*reloader.instance(), "Count 1"), "the click changed the state");

    auto kept = reloader.reload(kV2);
    check(kept.has_value() && kept->kept_state && !kept->hook_layout_changed,
          "a text edit keeps the state");
    check(reloader.instance() != nullptr && has_text(*reloader.instance(), "Total 1"),
          "the re-evaluated tree shows the new text with the old state");

    auto reset = reloader.reload(kHookChange);
    check(reset.has_value() && !reset->kept_state && reset->hook_layout_changed,
          "an added hook resets the state");
    check(reloader.instance() != nullptr && has_text(*reloader.instance(), "Total 0/2"),
          "the reset tree starts from the new initial values");

    auto broken = reloader.reload("export function Counter() { return <View>; }\n");
    check(!broken.has_value() && broken.error().code.starts_with("GENUI_"),
          "a broken edit reports a named diagnostic");
    check(reloader.instance() != nullptr && has_text(*reloader.instance(), "Total 0/2"),
          "the previous tree stays after a failed reload");
}

} // namespace

int main() {
    test_the_hook_layout_signature();
    test_a_reload_keeps_and_resets_state();
    return finish("genui_spike_hot_reload");
}

#endif // TESSERA_GENUI_HOT_RELOAD
