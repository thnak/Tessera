// SPDX-License-Identifier: MIT
//
// Accessibility text of the matrix charts: the data table fallback and the role-neutral description
// of every point.

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_matrix.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

std::string num(const MatrixOptions& o, double v) {
    return std::isfinite(v) ? format_chart_number(v, o.value_format, 2) : std::string("no data");
}

void add_row(MatrixDataTable& t, std::vector<std::string> row) {
    if (t.rows.size() >= kMaxMatrixTableRows) {
        t.truncated = true;
        return;
    }
    t.rows.push_back(std::move(row));
}

void treemap_rows(const MatrixSpec& spec, MatrixDataTable& t, const TreemapNode& node,
                  std::size_t id, const std::string& parent, double total) {
    std::size_t next = id + 1;
    for (const TreemapNode& child : node.children) {
        const double v = treemap_value(child);
        add_row(t, {child.name, parent, num(spec.options, v),
                    total > 0.0 ? matrix_percent(100.0 * v / total) + "%" : ""});
        treemap_rows(spec, t, child, next,
                     parent.empty() ? child.name : parent + " > " + child.name, total);
        next += treemap_node_count(child);
    }
}

} // namespace

MatrixDataTable matrix_data_table(const MatrixSpec& spec) {
    const MatrixOptions& o = spec.options;
    MatrixDataTable t;
    switch (spec.kind) {
    case MatrixKind::Heatmap: {
        std::size_t cols = spec.heatmap.columns.size();
        for (const auto& r : spec.heatmap.values) {
            cols = std::max(cols, r.size());
        }
        t.header.push_back("");
        for (std::size_t c = 0; c < cols; ++c) {
            t.header.push_back(c < spec.heatmap.columns.size() ? spec.heatmap.columns[c]
                                                               : "Column " + std::to_string(c + 1));
        }
        const std::size_t rows = std::max(spec.heatmap.rows.size(), spec.heatmap.values.size());
        for (std::size_t r = 0; r < rows; ++r) {
            std::vector<std::string> row{r < spec.heatmap.rows.size()
                                             ? spec.heatmap.rows[r]
                                             : "Row " + std::to_string(r + 1)};
            for (std::size_t c = 0; c < cols; ++c) {
                row.push_back(r < spec.heatmap.values.size() && c < spec.heatmap.values[r].size()
                                  ? num(o, spec.heatmap.values[r][c])
                                  : "no data");
            }
            add_row(t, std::move(row));
        }
        break;
    }
    case MatrixKind::Treemap: {
        t.header = {"Name", "Parent", "Value", "Share"};
        TreemapDrill drill = spec.drill;
        drill.validate(spec.treemap);
        const TreemapNode* view = treemap_find(spec.treemap, drill.focus());
        if (view != nullptr) {
            treemap_rows(spec, t, *view, drill.focus(), "", treemap_value(*view));
        }
        break;
    }
    case MatrixKind::BoxPlot: {
        t.header = {"Group", "Min", "Q1", "Median", "Q3", "Max", "Outliers"};
        BoxPlotOptions bo;
        bo.whisker_k = o.whisker_k;
        for (std::size_t i = 0; i < spec.boxes.size(); ++i) {
            const BoxPlotGroup& g = spec.boxes[i];
            const auto s = g.summary ? g.summary : summarize_boxplot(g.samples, o.whisker_k);
            const std::string name = g.name.empty() ? "Group " + std::to_string(i + 1) : g.name;
            if (!s || !boxplot_summary_valid(*s)) {
                add_row(t, {name, "no data", "", "", "", "", ""});
                continue;
            }
            std::string out;
            for (double v : s->outliers) {
                out += (out.empty() ? "" : " ") + num(o, v);
            }
            add_row(t, {name, num(o, s->min), num(o, s->q1), num(o, s->median), num(o, s->q3),
                        num(o, s->max), out});
        }
        break;
    }
    case MatrixKind::RangeBar:
    case MatrixKind::Timeline: {
        t.header = {"Series", "Category", "Start", "End", "Label"};
        const auto when = [&](double v) {
            if (!o.axis.time || !std::isfinite(v)) {
                return num(o, v);
            }
            return chart_date_time_text(
                tessera::time::Instant::from_micros(static_cast<std::int64_t>(v)), o.axis.zone);
        };
        for (std::size_t s = 0; s < spec.bars.series.size(); ++s) {
            const RangeBarSeries& ser = spec.bars.series[s];
            for (const RangeBarItem& it : ser.items) {
                add_row(t, {ser.name.empty() ? "Series " + std::to_string(s + 1) : ser.name,
                            it.category < spec.bars.categories.size()
                                ? spec.bars.categories[it.category]
                                : "",
                            when(std::min(it.start, it.end)), when(std::max(it.start, it.end)),
                            it.label});
            }
        }
        break;
    }
    case MatrixKind::RangeArea: {
        t.header = {"Series", "Category", "Low", "High"};
        for (std::size_t s = 0; s < spec.area.series.size(); ++s) {
            const RangeAreaSeries& ser = spec.area.series[s];
            const std::size_t n =
                std::max({ser.low.size(), ser.high.size(), spec.area.categories.size()});
            for (std::size_t i = 0; i < n; ++i) {
                const double lo = i < ser.low.size() ? ser.low[i] : std::nan("");
                const double hi = i < ser.high.size() ? ser.high[i] : std::nan("");
                add_row(t, {ser.name.empty() ? "Series " + std::to_string(s + 1) : ser.name,
                            i < spec.area.categories.size() ? spec.area.categories[i]
                                                            : std::to_string(i + 1),
                            num(o, std::min(lo, hi)), num(o, std::max(lo, hi))});
            }
        }
        break;
    }
    }
    return t;
}

std::string describe_matrix(const MatrixSpec& spec) {
    const MatrixDataTable table = matrix_data_table(spec);
    std::string out = std::string(matrix_kind_name(spec.kind)) + " chart";
    if (!spec.options.title.empty()) {
        out += ", " + spec.options.title;
    }
    out += ", " + std::to_string(table.rows.size()) + (table.rows.size() == 1 ? " row." : " rows.");
    std::size_t points = 0;
    constexpr std::size_t kMaxPoints = 200;
    for (const auto& row : table.rows) {
        if (row.empty()) {
            continue;
        }
        std::string line = " " + row[0] + ":";
        bool first = true;
        for (std::size_t c = 1; c < row.size(); ++c) {
            if (row[c].empty()) {
                continue;
            }
            if (points >= kMaxPoints) {
                out += line + "; and more";
                return out;
            }
            // A heading names the cell unless it is the first one of a keyed column ("Name").
            line +=
                std::string(first ? " " : ", ") +
                (c < table.header.size() && !table.header[c].empty() ? table.header[c] + " " : "") +
                row[c];
            first = false;
            ++points;
        }
        out += line + ".";
    }
    if (table.truncated) {
        out += " and more rows.";
    }
    return out;
}

} // namespace tessera::ui::chart
