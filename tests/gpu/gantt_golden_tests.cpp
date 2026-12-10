// SPDX-License-Identifier: MIT
//
// Gantt pixels through the ThorVG CPU rasterizer (docs/design/chart-companion-types.md section 4):
//  - analytic: the done part of a bar is exactly the bar color, weekend shading and the today line
//    have their own colors, the retained raster is deterministic across two rasterizers;
//  - golden: three panels against tests/golden/baseline/gantt/*.png, bit-exact. Regenerate with
//    `--update-goldens` on the reference host.
//
// With ThorVG compiled out the test prints "gantt-golden: skipped" and CTest skips it.

#include "tessera/testing/err_stream.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/gantt_raster.hpp"
#include "time_test_support.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_GANTT_GOLDEN_DIR
#error "TESSERA_GANTT_GOLDEN_DIR must point at tests/golden/baseline/gantt"
#endif

namespace {

using namespace tessera::ui::chart;
using tessera::time::Instant;
using tessera::time_test::expect;

constexpr std::int64_t kDay = tessera::time::kMicrosPerDay;
bool update_goldens = false;

Instant day(std::int64_t n) {
    return Instant::from_micros(tessera::time::days_from_civil(2026, 1, 5) * kDay + n * kDay);
}

GanttTask make(std::string id, std::int64_t first, std::int64_t days, float progress,
               std::string group = {}) {
    GanttTask t;
    t.label = id;
    t.id = std::move(id);
    t.start = day(first);
    t.end = day(first + days);
    t.progress = progress;
    t.group = std::move(group);
    return t;
}

void link(GanttTask& t, const char* pred, GanttLinkKind kind = GanttLinkKind::FinishToStart,
          std::int64_t lag_days = 0) {
    t.depends_on.push_back({pred, kind, lag_days * kDay});
}

std::vector<GanttTask> project() {
    std::vector<GanttTask> t;
    t.push_back(make("scope", 0, 3, 1.0f, "Plan"));
    t.push_back(make("design", 3, 5, 0.6f, "Plan"));
    GanttTask kickoff = make("kickoff", 3, 0, 0.0f, "Plan");
    kickoff.milestone = true;
    t.push_back(kickoff);
    t.push_back(make("api", 8, 6, 0.3f, "Build"));
    t.push_back(make("ui", 9, 5, 0.0f, "Build"));
    t.push_back(make("docs", 10, 4, 0.0f, "Build"));
    GanttTask release = make("release", 15, 0, 0.0f, "Build");
    release.milestone = true;
    t.push_back(release);
    t.push_back(make("audit", 2, 3, 0.5f));
    link(t[1], "scope");
    link(t[3], "design");
    link(t[4], "design", GanttLinkKind::StartToStart, 1);
    link(t[5], "api", GanttLinkKind::FinishToFinish);
    link(t[6], "api");
    link(t[6], "ui", GanttLinkKind::StartToFinish, 1);
    return t;
}

std::vector<GanttTask> crossing() {
    std::vector<GanttTask> t;
    t.push_back(make("a", 0, 2, 1.0f));
    t.push_back(make("long", 0, 9, 0.5f));
    t.push_back(make("c", 4, 2, 0.0f));
    t.push_back(make("d", 3, 2, 0.0f));
    t.push_back(make("e", 7, 2, 0.0f));
    link(t[2], "a");
    link(t[3], "a", GanttLinkKind::StartToStart, 1);
    link(t[4], "c", GanttLinkKind::StartToFinish);
    link(t[4], "d", GanttLinkKind::FinishToFinish);
    return t;
}

GanttStyle dark_style() {
    GanttStyle s;
    s.background = {18, 22, 30, 255};
    s.shading = {26, 31, 42, 255};
    s.grid = {40, 46, 60, 255};
    s.bar = {96, 150, 235, 255};
    s.critical = {236, 120, 84, 255};
    s.group = {170, 178, 196, 255};
    s.milestone = {170, 130, 230, 255};
    s.arrow = {150, 158, 176, 255};
    s.today = {240, 90, 110, 255};
    return s;
}

struct Panel {
    std::string name;
    std::vector<GanttTask> tasks;
    GanttStyle style;
    std::uint32_t width = 760;
    std::int64_t days = 19;
    bool calendar = true;
    bool today = true;
};

GanttLayout layout_of(const Panel& p, const GanttCalendar& calendar) {
    GanttLayoutOptions o;
    o.width = static_cast<float>(p.width);
    o.view = ChartTimeView{day(0), p.days * kDay};
    o.calendar = p.calendar ? &calendar : nullptr;
    if (p.today) {
        o.now = day(7);
    }
    return layout_gantt(p.tasks, o);
}

std::uint32_t height_of(const GanttLayout& l) {
    return static_cast<std::uint32_t>(l.content_height);
}

std::vector<std::uint8_t> render(tessera::rendering::path::PathRasterizer& rasterizer,
                                 const Panel& p, const GanttLayout& layout) {
    GanttRaster raster(rasterizer, p.width, height_of(layout));
    const auto update = raster.update(layout, p.style);
    expect(raster.valid() && update.changed && !update.failed, "the Gantt raster draws");
    return std::vector<std::uint8_t>(raster.pixels().begin(), raster.pixels().end());
}

const std::uint8_t* at(const std::vector<std::uint8_t>& image, std::uint32_t width, float x,
                       float y) {
    return image.data() + (static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)) * 4U;
}

bool is(const std::uint8_t* p, const tessera::rendering::path::Rgba8& c, int tolerance = 0) {
    return std::abs(p[0] - c.r) <= tolerance && std::abs(p[1] - c.g) <= tolerance &&
           std::abs(p[2] - c.b) <= tolerance && std::abs(p[3] - c.a) <= tolerance;
}

void analytic(const Panel& p, const GanttLayout& layout, const std::vector<std::uint8_t>& image) {
    // The done part of "scope" (task 0, fully done): the middle is exactly its color.
    const GanttBar& bar = layout.bars[0];
    const float cx = bar.progress.x + bar.progress.width * 0.5f;
    const float cy = bar.rect.y + bar.rect.height * 0.5f;
    expect(is(at(image, p.width, cx, cy), bar.critical ? p.style.critical : p.style.bar),
           "the done part of a bar is exactly the bar color");
    // The last row has only the audit bar (days 2..5): day 5.5 is Saturday shading.
    const float row_y = layout.rows.back().y + layout.rows.back().height * 0.5f;
    expect(is(at(image, p.width, 220.0f, row_y), p.style.shading),
           "weekend shading has its own color");
    expect(is(at(image, p.width, 100.0f, 3.0f), p.style.background),
           "a working day is the background");
    if (layout.today_x) {
        expect(is(at(image, p.width, *layout.today_x, row_y), p.style.today, 2) &&
                   is(at(image, p.width, *layout.today_x - 1.0f, row_y), p.style.today, 2),
               "the today line is drawn in its color");
    }
}

bool check_golden(const Panel& panel, const std::vector<std::uint8_t>& pixels,
                  std::uint32_t height) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_GANTT_GOLDEN_DIR) / (panel.name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width),
                                         static_cast<int>(height), 4, pixels.data(),
                                         static_cast<int>(panel.width) * 4);
        tessera::testing::out() << "gantt-golden: wrote " << baseline.string() << "\n";
        expect(wrote != 0, "baseline written");
        return wrote != 0;
    }
    int width = 0;
    int h = 0;
    int channels = 0;
    stbi_uc* decoded = stbi_load(baseline.string().c_str(), &width, &h, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        expect(false, ("cannot read baseline " + baseline.string()).c_str());
        return false;
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(h) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {panel.width, height}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(h)}, expected, 0);
    const bool ok = diff.mismatched == 0 && !diff.size_mismatch;
    expect(ok, (panel.name + " matches the baseline bit-exactly").c_str());
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    namespace path = tessera::rendering::path;
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out() << "gantt-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto first = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (first == nullptr || second == nullptr) {
        tessera::testing::err() << "gantt-golden: no rasterizer\n";
        return 1;
    }
    const GanttCalendar calendar =
        make_gantt_calendar(0x3E, {*tessera::time::DateOnly::make(2026, 1, 15)});
    std::vector<Panel> panels;
    panels.push_back({"project_light", project(), GanttStyle{}, 760, 19, true, true});
    panels.push_back({"project_dark", project(), dark_style(), 760, 19, true, true});
    panels.push_back({"dependencies_light", crossing(), GanttStyle{}, 400, 10, false, false});
    for (const Panel& panel : panels) {
        const GanttLayout layout = layout_of(panel, calendar);
        const std::vector<std::uint8_t> a = render(*first, panel, layout);
        const std::vector<std::uint8_t> b = render(*second, panel, layout);
        expect(a == b, (panel.name + ": two rasterizers draw identical bytes").c_str());
        if (panel.today && panel.name == "project_light") {
            analytic(panel, layout, a);
        }
        (void)check_golden(panel, a, height_of(layout));
    }
    return tessera::time_test::finish("gantt-golden");
}
