// SPDX-License-Identifier: MIT

// `onAnimationStart` / `onAnimationEnd` in the Studio canvas session (issue #1318, docs/specs/
// jsx-intrinsics-v1/common-and-events.md section 5). The preview is an IR evaluator: the motion
// driver's real frame pipeline delivers the scene event to the node, and the session runs the same
// IR body the generated base would, with an `AnimationEvent` record bound to the parameter. The
// handler sits on an ANCESTOR of the animated node, so the test also proves the bubbling. Time is
// the explicit timestamps the page would pass: no wall clock.

#include "scene_canvas_motion.hpp"
#include "scene_canvas_test_support.hpp"

#include <string>
#include <string_view>
#include <variant>

namespace {

using canvas_test::expect;
using canvas_test::source_for;
namespace cli = tessera::compiler::codegen::cli;

constexpr std::string_view kFader = R"tsx(import "./Preview.css";

export function Fader(): Node {
  const [started, setStarted] = useState<int>(0);
  const [ended, setEnded] = useState<int>(0);
  const [name, setName] = useState<string>("");
  return (
    <View onAnimationStart={() => setStarted(started + 1)}
          onAnimationEnd={(e) => { setEnded(ended + 1); setName(e.animationName); }}>
      <View className="pulse"><Text>{name}</Text></View>
    </View>
  );
}
)tsx";

constexpr std::string_view kCss = R"(.pulse { opacity: 1; animation: fade 1s linear forwards; }
@keyframes fade { from { opacity: 1; } to { opacity: 0; } }
)";

std::string state_string(const cli::CanvasSceneSession& session, std::string_view id) {
    for (const tessera::ui::StateCell& cell : session.state()) {
        if (cell.name == id) {
            if (const std::string* value = std::get_if<std::string>(&cell.value)) {
                return *value;
            }
        }
    }
    return {};
}

void events_bubble_to_the_handlers_and_carry_the_name() {
    cli::CanvasSceneSession session;
    cli::CanvasSessionSource source = source_for(kFader, "ui/Fader.tsx");
    source.stylesheet = kCss;
    source.stylesheet_file = "ui/Preview.css";
    const std::string error = session.start(source);
    expect(error.empty(), "the source evaluates: " + error);

    double now = 10.0;
    (void)session.animate(now); // primes the driver: the animation starts here
    for (int step = 0; step < 6; ++step) {
        now += 1.0 / 60.0;
        (void)session.animate(now);
    }
    expect(canvas_test::counter_value(session, "state::started") == 1,
           "the start bubbled from .pulse to the root's onAnimationStart exactly once");
    expect(canvas_test::counter_value(session, "state::ended") == 0, "not ended after 0.1 s");

    for (int step = 0; step < 70; ++step) {
        now += 1.0 / 60.0;
        (void)session.animate(now);
    }
    expect(canvas_test::counter_value(session, "state::ended") == 1,
           "the end ran the handler once, after a second of display time");
    expect(state_string(session, "state::name") == "fade",
           "e.animationName is the @keyframes name");
    expect(canvas_test::counter_value(session, "state::started") == 1,
           "the rebuild the handler caused did not restart the animation");
}

} // namespace

int main() {
    events_bubble_to_the_handlers_and_carry_the_name();
    return canvas_test::failures() == 0 ? 0 : 1;
}
