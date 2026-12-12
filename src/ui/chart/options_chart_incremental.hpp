// SPDX-License-Identifier: MIT
//
// Incremental scene refill for OptionsChartRaster appends (docs/design/perf-chart-scale.md):
// an append that extends the data without changing its extent keeps the held scene's buffers and
// redraws only the appended range into them, instead of rebuilding every shape. The held scene is
// the raster's `scene_` and the spec is its resolved `config_.spec`; the pure scene builder stays
// the only path that builds from scratch. Not installed, not public API.

#pragma once

#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_update.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace tessera::ui::chart::detail {

// One series' contribution to an axis extent: the min/max of its readable values. For a stacked
// bar chart the per-category positive and negative stack sums are kept too (sized by the
// categories), so a new category's sums can be formed and compared against the held extent
// without rescanning the series.
struct SeriesExtent {
    double lo = 0.0;
    double hi = 0.0;
    bool empty = true;
    std::vector<double> cat_pos; // stacked bars only
    std::vector<double> cat_neg; // stacked bars only
    void add(double v) noexcept {
        if (std::isfinite(v)) {
            if (empty) {
                lo = v;
                hi = v;
                empty = false;
            } else {
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
        }
    }
};

// The running extents of a spec, per series: the folded extent an in-place append updates instead
// of rescanning the data. For a scatter or bubble spec `xs`/`ys` are the point extents and `zs`
// the bubble sizes (empty unless bubble); for a category spec they are unused and `data` holds
// the value extents (and stack sums). `categories` is the shared category count.
struct SpecExtents {
    std::size_t categories = 0;
    std::vector<SeriesExtent> data;
    std::vector<SeriesExtent> xs;
    std::vector<SeriesExtent> ys;
    std::vector<SeriesExtent> zs;
};

// The extents of `spec` (a resolved, drawable, non-composed options spec). Rescanned from the
// data; called when the raster adopts a spec wholesale, never on the append path.
[[nodiscard]] SpecExtents spec_extents(const ChartSpec& spec);

// True when `append`, already applied to the spec, stays inside the nice domains the held scene
// was built with, so rebuilding the scale over the grown data would give the same domain, ticks
// and baseline. `effect` is the append's dirty range; `scene` supplies the held domains (the
// value domain always, the x domain for scatter and bubble). A window slide never qualifies:
// the dropped prefix may have held the extremum.
[[nodiscard]] bool append_keeps_extents(const SpecExtents& held, const ChartSpec& spec,
                                        const ChartAppend& append, const ChartAppendEffect& effect,
                                        const OptionsChartScene& scene) noexcept;

// Folds the appended range of `effect` into `held` (the spec already carries the new data).
// `held.categories` is the pre-append count.
void fold_append_extents(SpecExtents& held, const ChartSpec& spec, const ChartAppend& append,
                         const ChartAppendEffect& effect);

// Refills `scene` for the appended range, in place, at the plot and domain it was built with:
// the appended rects, marks and points are recomputed with the builders' arithmetic and the
// merged mark shapes rewritten segment by segment. `shapes_tail` is where rebuild marks start in
// `scene.shapes` (the static count without annotations). Returns false when the refilled layout
// cannot be the rebuilt one (a non-plain bar fill or a shape count that does not match); the
// caller falls back to a full rebuild, with identical output.
bool append_into_scene(OptionsChartScene& scene, const ChartSpec& spec,
                       const OptionsChartPalette& pal, const ChartAppend& append,
                       const ChartAppendEffect& effect, std::size_t shapes_tail,
                       std::size_t old_categories);

} // namespace tessera::ui::chart::detail
