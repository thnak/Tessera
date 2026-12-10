// SPDX-License-Identifier: MIT
//
// SVG and CSV export of a map chart (chart_map_export.hpp).

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_map_export.hpp"

#include <cmath>
#include <format>
#include <string_view>

namespace tessera::ui::chart {
namespace {

namespace path = tessera::rendering::path;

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

std::string hex(path::Rgba8 c) {
    return std::format("#{:02x}{:02x}{:02x}", c.r, c.g, c.b);
}

std::string opacity(const char* name, path::Rgba8 c) {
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

std::string ring_d(const std::vector<path::PointF>& ring) {
    std::string d;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        d += std::format("{}{} {}", i == 0 ? "M" : "L", num(ring[i].x), num(ring[i].y));
    }
    return ring.empty() ? d : d + "Z";
}

std::string paint(path::Rgba8 fill, path::Rgba8 stroke, float stroke_width) {
    return std::format(" fill=\"{}\"{} stroke=\"{}\"{} stroke-width=\"{}\"", hex(fill),
                       opacity("fill-opacity", fill), hex(stroke),
                       opacity("stroke-opacity", stroke), num(stroke_width));
}

void svg_circle(std::string& out, path::PointF c, float r, path::Rgba8 fill, path::Rgba8 stroke,
                float stroke_width) {
    out += std::format("<circle cx=\"{}\" cy=\"{}\" r=\"{}\"{}/>\n", num(c.x), num(c.y), num(r),
                       paint(fill, stroke, stroke_width));
}

void svg_run(std::string& out, const ChartTextRun& run) {
    if (run.text.empty()) {
        return;
    }
    const char* anchor = run.anchor == ChartTextAnchor::Start    ? "start"
                         : run.anchor == ChartTextAnchor::Middle ? "middle"
                                                                 : "end";
    out += std::format("<text x=\"{}\" y=\"{}\" font-size=\"{}\" fill=\"{}\"{} "
                       "text-anchor=\"{}\" font-family=\"sans-serif\">{}</text>\n",
                       num(run.x), num(run.y), num(run.px), hex(run.color),
                       opacity("fill-opacity", run.color), anchor, escape(run.text));
}

std::string csv_text(std::string_view cell, char sep, bool guard) {
    std::string text(cell);
    if (guard && !text.empty() &&
        (text[0] == '=' || text[0] == '+' || text[0] == '-' || text[0] == '@' || text[0] == '\t' ||
         text[0] == '\r')) {
        text.insert(text.begin(), '\'');
    }
    if (text.find_first_of(std::string{sep, '"', '\n', '\r'}) == std::string::npos) {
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

} // namespace

std::string map_to_svg(const MapSpec& spec, const MapPack& pack, const MapDrillState& drill,
                       std::uint32_t width, std::uint32_t height, const ChartTextContext& text,
                       const MapSvgOptions& options) {
    const MapScene scene = build_map_scene(spec, pack, drill, width, height, text);
    const MapOptions& o = spec.options;
    const float s = text.scale > 0.0f ? text.scale : 1.0f;
    const std::string title =
        !o.title.empty() ? o.title : std::string(map_kind_name(spec.kind)) + " map";
    std::string out =
        std::format("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"{0}\" height=\"{1}\" "
                    "viewBox=\"0 0 {0} {1}\" role=\"img\" aria-label=\"{2}\">\n",
                    width, height, escape(options.label.empty() ? title : options.label));
    out += "<title>" + escape(title) + "</title>\n";
    out += "<desc>" + escape(describe_map(spec, pack)) + "</desc>\n";
    if (options.background.a > 0) {
        out += std::format("<rect width=\"{}\" height=\"{}\" fill=\"{}\"{}/>\n", width, height,
                           hex(options.background), opacity("fill-opacity", options.background));
    }
    const path::Rgba8 outline = map_outline(o.dark);
    const bool tiled = scene.tiles && o.layout != MapLayout::Boundary;
    for (const MapItem& it : scene.items) {
        if (it.kind != MapItemKind::Region) {
            continue;
        }
        std::string d;
        if (tiled) {
            d = ring_d(it.tile); // a region without a cell has no place on a tile map
        } else {
            for (const auto& polygon : it.polygons) {
                for (const auto& ring : polygon) {
                    d += ring_d(ring);
                }
            }
        }
        if (d.empty()) {
            continue;
        }
        out += std::format("<path d=\"{}\" fill-rule=\"evenodd\"{}><title>{}</title></path>\n", d,
                           paint(it.fill, outline, 1.0f * s), escape(it.title));
    }
    for (const MapItem& it : scene.items) {
        if (scene.loading) {
            break;
        }
        if (it.kind == MapItemKind::Bubble) {
            svg_circle(out, it.center, it.radius, it.fill, outline, 1.0f * s);
        } else if (it.kind == MapItemKind::Arc) {
            for (const auto& piece : it.pieces) {
                std::string d;
                for (std::size_t i = 0; i < piece.size(); ++i) {
                    d += std::format("{}{} {}", i == 0 ? "M" : "L", num(piece[i].x),
                                     num(piece[i].y));
                }
                out +=
                    std::format("<path d=\"{}\" fill=\"none\" stroke=\"{}\"{} stroke-width=\"{}\" "
                                "stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n",
                                d, hex(it.fill), opacity("stroke-opacity", it.fill), num(it.width));
            }
        }
    }
    for (const MapItem& it : scene.items) {
        if (it.kind == MapItemKind::Marker && !scene.loading) {
            svg_circle(out, it.center, it.radius, it.fill, outline, 1.5f * s);
        }
    }
    for (const MapLegendEntry& e : scene.legend) {
        const path::PointF c{e.swatch.x + e.swatch.width * 0.5f,
                             e.swatch.y + e.swatch.height * 0.5f};
        if (e.shape == MapLegendEntry::Shape::Circle) {
            svg_circle(out, c, e.swatch.width * 0.5f, e.color, outline, 1.0f * s);
        } else if (e.shape == MapLegendEntry::Shape::Line) {
            out += std::format("<line x1=\"{}\" y1=\"{}\" x2=\"{}\" y2=\"{}\" stroke=\"{}\"{} "
                               "stroke-width=\"{}\" stroke-linecap=\"round\"/>\n",
                               num(e.swatch.x), num(c.y), num(e.swatch.right()), num(c.y),
                               hex(e.color), opacity("stroke-opacity", e.color), num(3.0f * s));
        } else {
            out +=
                std::format("<rect x=\"{}\" y=\"{}\" width=\"{}\" height=\"{}\" fill=\"{}\"{}/>\n",
                            num(e.swatch.x), num(e.swatch.y), num(e.swatch.width),
                            num(e.swatch.height), hex(e.color), opacity("fill-opacity", e.color));
        }
    }
    for (const ChartTextRun& r : scene.labels) {
        svg_run(out, r);
    }
    if (text.backend != nullptr) {
        const ChartTextPalette tp = companion_text_palette(o.dark);
        for (const MapLegendEntry& e : scene.legend) {
            if (!e.text.empty()) {
                svg_run(out,
                        chart_text_run(e.text, 11.0f * s, e.text_at.x, e.text_at.y,
                                       scene.rtl ? ChartTextAnchor::End : ChartTextAnchor::Start,
                                       tp.muted));
            }
        }
    }
    return out + "</svg>\n";
}

std::string map_to_csv(const MapSpec& spec, const MapPack& pack, char separator) {
    const MapDataTable table = map_data_table(spec, pack);
    std::string out;
    const auto row = [&](const std::vector<std::string>& cells, bool header) {
        for (std::size_t i = 0; i < cells.size(); ++i) {
            // Names and keys are text a spreadsheet could read as a formula; the value is a number.
            const bool guard = !header && i != 2;
            out += (i == 0 ? "" : std::string(1, separator)) + csv_text(cells[i], separator, guard);
        }
        out += '\n';
    };
    if (table.header.empty()) {
        return out;
    }
    row(table.header, true);
    for (const auto& r : table.rows) {
        row(r, false);
    }
    return out;
}

} // namespace tessera::ui::chart
