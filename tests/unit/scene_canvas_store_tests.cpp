// SPDX-License-Identifier: MIT
//
// A zustand-shim store in the canvas preview (issue #1102): the evaluator has no service, so the
// observable that reads the store's `state` is seeded with the store's initial record, and the
// first frame shows what the generated `tessera::store::CartStore` starts with.

#include "scene_canvas_test_support.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>

namespace {

using namespace canvas_test;

constexpr std::string_view kStoreApp = R"(import { create } from "zustand";
type Cart = { count: int; label: string };
const useCart = create<Cart>()((set) => ({
  count: 7,
  label: "cart",
  add: (n: int) => set((s) => ({ count: s.count + n })),
}));
export function Badge(): Node {
  const count = useCart((s) => s.count);
  const label = useCart((s) => s.label);
  return (
    <View>
      <Text>{label}</Text>
      <Text>{`${count}`}</Text>
    </View>
  );
}
)";

// A non-store service observable (the router's `pathname`, a `useObservable` read of a built-in
// service) has no preview service either; it reads the zero value of its type, as the generated
// accessor does before attach, so the first frame builds instead of failing on an unknown ref
// (#1057).
constexpr std::string_view kLocationApp = R"(import { useLocation } from "react-router-dom";
export function Where(): Node {
  const { pathname } = useLocation();
  return (
    <View>
      <Text>{`at:${pathname}`}</Text>
    </View>
  );
}
)";

std::string text_of(const ui::Node& node) {
    return node.paint_data().has_value() ? node.paint_data()->text : std::string("<none>");
}

void test_the_preview_shows_the_initial_state() {
    cli::CanvasSceneSession session;
    const std::string error = session.start(source_for(kStoreApp, "ui/Badge.tsx"));
    expect(error.empty(), "a store component starts: " + error);
    if (!error.empty() || session.root() == nullptr) {
        return;
    }
    const std::vector<const ui::Node*> texts = find_all(*session.root(), "Text");
    expect(texts.size() == 2, "two text nodes");
    if (texts.size() == 2) {
        expect(text_of(*texts[0]) == "cart", "the string field is seeded: " + text_of(*texts[0]));
        expect(text_of(*texts[1]) == "7", "the int field is seeded: " + text_of(*texts[1]));
    }
}

void test_a_service_observable_reads_its_zero_value() {
    cli::CanvasSceneSession session;
    const std::string error = session.start(source_for(kLocationApp, "ui/Where.tsx"));
    expect(error.empty(), "a component reading a service observable starts: " + error);
    if (!error.empty() || session.root() == nullptr) {
        return;
    }
    const std::vector<const ui::Node*> texts = find_all(*session.root(), "Text");
    expect(texts.size() == 1 && text_of(*texts[0]) == "at:",
           "the observable reads the zero value of its type before a service exists");
}

} // namespace

int main() {
    test_the_preview_shows_the_initial_state();
    test_a_service_observable_reads_its_zero_value();
    if (failures() != 0) {
        tessera::testing::err() << "scene_canvas_store: " << failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_canvas_store: ok\n";
    return 0;
}
