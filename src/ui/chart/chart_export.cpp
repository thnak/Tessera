// SPDX-License-Identifier: MIT

#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_export.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>

namespace tessera::ui::chart {
namespace {

bool scatter_type(ChartType t) noexcept {
    return t == ChartType::Scatter || t == ChartType::Bubble;
}

std::string series_name(const ChartSeriesSpec& s, std::size_t index) {
    return s.name.empty() ? std::format("Series {}", index + 1) : s.name;
}

std::string category_name(const ChartSpec& spec, std::size_t i) {
    const auto& names = spec.options.xaxis.categories;
    return i < names.size() ? names[i] : std::format("{}", i + 1);
}

std::size_t category_count(const ChartSpec& spec) {
    std::size_t n = spec.options.xaxis.categories.size();
    for (const ChartSeriesSpec& s : spec.series) {
        n = std::max(n, s.data.size());
    }
    return n;
}

// ---- CSV -------------------------------------------------------------------------------------

// A text cell that a spreadsheet could read as a formula gets a leading apostrophe (OWASP CSV
// injection guidance); quoting follows RFC 4180.
std::string csv_text(std::string_view cell, char sep) {
    std::string text(cell);
    if (!text.empty() && (text[0] == '=' || text[0] == '+' || text[0] == '-' || text[0] == '@' ||
                          text[0] == '\t' || text[0] == '\r')) {
        text.insert(text.begin(), '\'');
    }
    const bool quote = text.find_first_of(std::string{sep, '"', '\n', '\r'}) != std::string::npos;
    if (!quote) {
        return text;
    }
    std::string out = "\"";
    for (const char c : text) {
        out += c;
        if (c == '"') {
            out += '"';
        }
    }
    return out + "\"";
}

std::string csv_number(double v) {
    return std::isfinite(v) ? std::format("{}", v) : std::string();
}

void csv_row(std::string& out, const std::vector<std::string>& cells, char sep) {
    for (std::size_t i = 0; i < cells.size(); ++i) {
        out += (i == 0 ? "" : std::string(1, sep)) + cells[i];
    }
    out += '\n';
}

// ---- SVG -------------------------------------------------------------------------------------

std::string num(float v) {
    if (!std::isfinite(v)) {
        return "0";
    }
    std::string s = std::format("{:.2f}", v);
    while (!s.empty() && s.back() == '0') {
        s.pop_back();
    }
    if (!s.empty() && s.back() == '.') {
        s.pop_back();
    }
    return (s == "-0" || s.empty()) ? "0" : s;
}

std::string hex(rendering::path::Rgba8 c) {
    return std::format("#{:02x}{:02x}{:02x}", c.r, c.g, c.b);
}

std::string opacity_attr(const char* name, rendering::path::Rgba8 c) {
    return c.a == 255 ? std::string()
                      : std::format(" {}=\"{}\"", name, num(static_cast<float>(c.a) / 255.0f));
}

std::string escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&apos;";
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

void svg_shape(std::string& out, const path::PathShape& shape) {
    if (shape.path.segments.empty() || (!shape.paint.fill && !shape.paint.stroke)) {
        return;
    }
    std::string d;
    for (const path::PathSegment& s : shape.path.segments) {
        switch (s.kind) {
        case path::SegmentKind::move_to:
            d += std::format("M{} {}", num(s.p0.x), num(s.p0.y));
            break;
        case path::SegmentKind::line_to:
            d += std::format("L{} {}", num(s.p0.x), num(s.p0.y));
            break;
        case path::SegmentKind::quad_to:
            d += std::format("Q{} {} {} {}", num(s.p0.x), num(s.p0.y), num(s.p1.x), num(s.p1.y));
            break;
        case path::SegmentKind::cubic_to:
            d += std::format("C{} {} {} {} {} {}", num(s.p0.x), num(s.p0.y), num(s.p1.x),
                             num(s.p1.y), num(s.p2.x), num(s.p2.y));
            break;
        case path::SegmentKind::close:
            d += 'Z';
            break;
        }
    }
    out += std::format("<path d=\"{}\"", d);
    if (shape.paint.fill) {
        out += std::format(" fill=\"{}\"{}", hex(*shape.paint.fill),
                           opacity_attr("fill-opacity", *shape.paint.fill));
        if (shape.path.fill_rule == path::FillRule::even_odd) {
            out += " fill-rule=\"evenodd\"";
        }
    } else {
        out += " fill=\"none\"";
    }
    if (shape.paint.stroke) {
        const path::StrokeStyle& st = *shape.paint.stroke;
        static constexpr const char* kCap[] = {"butt", "round", "square"};
        static constexpr const char* kJoin[] = {"miter", "round", "bevel"};
        out += std::format(" stroke=\"{}\"{} stroke-width=\"{}\" stroke-linecap=\"{}\" "
                           "stroke-linejoin=\"{}\"",
                           hex(st.color), opacity_attr("stroke-opacity", st.color), num(st.width),
                           kCap[static_cast<int>(st.cap)], kJoin[static_cast<int>(st.join)]);
    }
    out += "/>\n";
}

void svg_run(std::string& out, const ChartTextRun& run) {
    if (run.text.empty()) {
        return;
    }
    const char* anchor = run.anchor == ChartTextAnchor::Start    ? "start"
                         : run.anchor == ChartTextAnchor::Middle ? "middle"
                                                                 : "end";
    out += std::format("<text x=\"{}\" y=\"{}\" font-size=\"{}\" fill=\"{}\"{} "
                       "text-anchor=\"{}\" font-family=\"sans-serif\"",
                       num(run.x), num(run.y), num(run.px), hex(run.color),
                       opacity_attr("fill-opacity", run.color), anchor);
    if (run.rotation != 0.0f) {
        out += std::format(" transform=\"rotate({} {} {})\"", num(run.rotation), num(run.x),
                           num(run.y));
    }
    out += ">" + escape(run.text) + "</text>\n";
}

std::string title_of(const ChartSpec& spec) {
    return spec.options.title.text.empty() ? std::format("{} chart", chart_type_name(spec.type))
                                           : spec.options.title.text;
}

} // namespace

std::string chart_to_csv(const ChartSpec& spec, const ChartCsvOptions& options) {
    const char sep = options.separator;
    std::string out;
    if (scatter_type(spec.type)) {
        const bool bubble = spec.type == ChartType::Bubble;
        if (options.header) {
            std::vector<std::string> head{"Series", "X", "Y"};
            if (bubble) {
                head.push_back("Size");
            }
            csv_row(out, head, sep);
        }
        for (std::size_t s = 0; s < spec.series.size(); ++s) {
            for (const ChartScatterPoint& p : spec.series[s].points) {
                std::vector<std::string> row{csv_text(series_name(spec.series[s], s), sep),
                                             csv_number(p.x), csv_number(p.y)};
                if (bubble) {
                    row.push_back(csv_number(p.z));
                }
                csv_row(out, row, sep);
            }
        }
        return out;
    }
    if (options.header) {
        std::vector<std::string> head{csv_text(spec.options.xaxis.title.text.empty()
                                                   ? std::string("Category")
                                                   : spec.options.xaxis.title.text,
                                               sep)};
        for (std::size_t s = 0; s < spec.series.size(); ++s) {
            head.push_back(csv_text(series_name(spec.series[s], s), sep));
        }
        csv_row(out, head, sep);
    }
    for (std::size_t i = 0; i < category_count(spec); ++i) {
        std::vector<std::string> row{csv_text(category_name(spec, i), sep)};
        for (const ChartSeriesSpec& s : spec.series) {
            row.push_back(i < s.data.size() ? csv_number(s.data[i]) : std::string());
        }
        csv_row(out, row, sep);
    }
    return out;
}

std::string chart_to_svg(const ChartSpec& spec, std::uint32_t width, std::uint32_t height,
                         const ChartTextContext* text, const ChartSvgOptions& options) {
    const float scale = text != nullptr && text->scale > 0.0f ? text->scale : 1.0f;
    const ChartSpec drawn = resolve_chart_responsive(spec, static_cast<double>(width) / scale);
    std::string out =
        std::format("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"{0}\" height=\"{1}\" "
                    "viewBox=\"0 0 {0} {1}\" role=\"img\" aria-label=\"{2}\">\n",
                    width, height, escape(options.label.empty() ? title_of(drawn) : options.label));
    out += "<title>" + escape(title_of(drawn)) + "</title>\n";
    out += "<desc>" + escape(describe_options_chart(drawn)) + "</desc>\n";
    if (options.background.a > 0) {
        out +=
            std::format("<rect width=\"{}\" height=\"{}\" fill=\"{}\"{}/>\n", width, height,
                        hex(options.background), opacity_attr("fill-opacity", options.background));
    }
    const ChartTextContext* ctx = (text != nullptr && text->backend != nullptr) ? text : nullptr;
    if (const ChartEmptyState state = chart_empty_state(drawn); state != ChartEmptyState::None) {
        const detail::EmptyStateDraw empty =
            detail::build_empty_state(drawn, width, height, ctx, state == ChartEmptyState::Loading,
                                      chart_loading_pulse(0.0, 1.0, true));
        for (const path::PathShape& s : empty.shapes) {
            svg_shape(out, s);
        }
        for (const ChartTextRun& r : empty.runs) {
            svg_run(out, r);
        }
        return out + "</svg>\n";
    }
    const OptionsChartScene scene = build_options_chart_scene(drawn, width, height, ctx);
    for (const path::PathShape& s : scene.shapes) {
        svg_shape(out, s);
    }
    for (const path::PathShape& s : scene.annotations.over) {
        svg_shape(out, s);
    }
    for (const path::PathShape& s : scene.overlay) {
        svg_shape(out, s);
    }
    for (const ChartTextRun& r : scene.text.runs) {
        svg_run(out, r);
    }
    for (const ChartTextRun& r : scene.annotations.runs) {
        svg_run(out, r);
    }
    for (const ChartTextRun& r : scene.data_labels) {
        svg_run(out, r);
    }
    return out + "</svg>\n";
}

ChartDataTable chart_data_table(const ChartSpec& spec, std::size_t max_rows) {
    ChartDataTable table;
    table.caption = title_of(spec);
    const auto value = [](double v) {
        return std::isfinite(v) ? std::format("{:g}", v) : std::string("no data");
    };
    const auto push = [&](std::vector<std::string> row) {
        if (table.rows.size() >= max_rows) {
            table.truncated = true;
            return;
        }
        table.rows.push_back(std::move(row));
    };
    if (scatter_type(spec.type)) {
        const bool bubble = spec.type == ChartType::Bubble;
        table.columns = {"Series", "X", "Y"};
        if (bubble) {
            table.columns.push_back("Size");
        }
        for (std::size_t s = 0; s < spec.series.size(); ++s) {
            for (const ChartScatterPoint& p : spec.series[s].points) {
                std::vector<std::string> row{series_name(spec.series[s], s), value(p.x),
                                             value(p.y)};
                if (bubble) {
                    row.push_back(value(p.z));
                }
                push(std::move(row));
            }
        }
        return table;
    }
    table.columns.push_back(spec.options.xaxis.title.text.empty() ? std::string("Category")
                                                                  : spec.options.xaxis.title.text);
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        table.columns.push_back(series_name(spec.series[s], s));
    }
    for (std::size_t i = 0; i < category_count(spec); ++i) {
        std::vector<std::string> row{category_name(spec, i)};
        for (const ChartSeriesSpec& s : spec.series) {
            row.push_back(i < s.data.size() ? value(s.data[i]) : std::string("no data"));
        }
        push(std::move(row));
    }
    return table;
}

std::string chart_data_table_text(const ChartDataTable& table) {
    std::string out = table.caption + "\n";
    const auto line = [&](const std::vector<std::string>& cells) {
        for (std::size_t i = 0; i < cells.size(); ++i) {
            out += (i == 0 ? "" : "\t") + cells[i];
        }
        out += '\n';
    };
    line(table.columns);
    for (const std::vector<std::string>& row : table.rows) {
        line(row);
    }
    if (table.truncated) {
        out += "(more rows not shown)\n";
    }
    return out;
}

} // namespace tessera::ui::chart
