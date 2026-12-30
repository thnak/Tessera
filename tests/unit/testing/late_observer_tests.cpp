// SPDX-License-Identifier: MIT
//
// A component mounted after the first layout hears its first size: `onSizeChange`,
// `useElementSize` and `useIntersection` in `LatePanel.tsx`, mounted on `TestApp` behind a tap.

#include "LatePanel.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstdint>
#include <string>

namespace {

namespace testing = tessera::testing;

constexpr std::uint64_t kOpen = 3001;
constexpr std::uint64_t kEventWidth = 3002;
constexpr std::uint64_t kHookWidth = 3003;
constexpr std::uint64_t kRatio = 3004;

class PanelApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(panel_);
    }

private:
    late::LatePanel panel_;
};

double number_at(PanelApp& app, std::uint64_t id) {
    const auto text = app.text_of(id);
    return text.has_value() ? std::stod(*text) : -1.0;
}

void test_late_mount_reports_its_first_size() {
    testing::note_case("late_mount_reports_its_first_size");
    PanelApp app;
    app.build();
    app.advance(0.1);
    testing::expect(app.tap(kOpen), "tapped Open");
    app.advance(0.1);
    testing::expect(number_at(app, kEventWidth) == 120.0, "onSizeChange reported the width");
    testing::expect(number_at(app, kHookWidth) == 120.0, "useElementSize reported the width");
    testing::expect(number_at(app, kRatio) == 1.0, "useIntersection reported the node in view");

    const std::size_t painted = app.frames_painted();
    app.advance(0.5);
    testing::expect(app.frames_painted() == painted, "the measured screen idles");
}

} // namespace

int main() {
    test_late_mount_reports_its_first_size();
    if (testing::failures() != 0) {
        tessera::testing::err() << "testing_late_observer: " << testing::failures()
                                << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "testing_late_observer: ok\n";
    return 0;
}
