// SPDX-License-Identifier: MIT
// Export and the accessible data table of the options chart (parity doc sections 5 and 6): CSV with
// RFC 4180 quoting and formula-injection guarding, the SVG document, the data table and its text
// form (also through ChartSurface::accessibility), and the PNG of the retained raster.

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_export.hpp"
#include "tessera/ui/chart/chart_export_png.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;
using tessera::test::chart_text::BlockBackend;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kW = 240;
constexpr std::uint32_t kH = 140;

chart::ChartSpec bar_spec() {
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Bar;
    spec.series = {{"A", {10, 2.5, 15, std::nan("")}, {}}, {"B", {8, 12, 9, 14}, {}}};
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    return spec;
}

std::size_t count_of(std::string_view text, std::string_view needle) {
    std::size_t n = 0;
    for (std::size_t at = text.find(needle); at != std::string_view::npos;
         at = text.find(needle, at + needle.size())) {
        ++n;
    }
    return n;
}

void csv() {
    chart::ChartSpec spec = bar_spec();
    const std::string out = chart::chart_to_csv(spec);
    expect(out == "Category,A,B\nQ1,10,8\nQ2,2.5,12\nQ3,15,9\nQ4,,14\n",
           "a category chart is one row per category and one column per series, a gap is empty");
    chart::ChartCsvOptions semi;
    semi.separator = ';';
    semi.header = false;
    expect(chart::chart_to_csv(spec, semi) == "Q1;10;8\nQ2;2.5;12\nQ3;15;9\nQ4;;14\n",
           "the separator and the header are options");

    spec.options.xaxis.categories = {"He said \"hi\", ok", "=cmd|' /C calc'!A0", "-5 below",
                                     "line\nbreak"};
    spec.series[0].name = "=SUM(A1)";
    spec.series[1].name = "";
    const std::string tricky = chart::chart_to_csv(spec);
    expect(tricky.find("\"He said \"\"hi\"\", ok\"") != std::string::npos,
           "quotes, commas and newlines are quoted per RFC 4180");
    expect(tricky.find("\"line\nbreak\"") != std::string::npos, "a newline is quoted");
    expect(tricky.find("'=SUM(A1)") != std::string::npos &&
               tricky.find("'=cmd|' /C calc'!A0") != std::string::npos &&
               tricky.find("'-5 below") != std::string::npos,
           "a text cell a spreadsheet could read as a formula gets a leading apostrophe");
    expect(tricky.find(",Series 2\n") != std::string::npos, "an unnamed series is Series N");
    spec.series[1].data[0] = -4;
    expect(chart::chart_to_csv(spec).find(",-4\n") != std::string::npos,
           "a negative number is not guarded");

    chart::ChartSpec scatter;
    scatter.type = chart::ChartType::Scatter;
    scatter.series = {{"S", {}, {{1, 2}, {3.5, std::nan("")}}}};
    expect(chart::chart_to_csv(scatter) == "Series,X,Y\nS,1,2\nS,3.5,\n",
           "a scatter chart is one row per point");
    scatter.type = chart::ChartType::Bubble;
    scatter.series[0].points[0].z = 9;
    expect(chart::chart_to_csv(scatter) == "Series,X,Y,Size\nS,1,2,9\nS,3.5,,\n",
           "a bubble chart adds the size");
}

void data_table() {
    chart::ChartSpec spec = bar_spec();
    spec.options.title.text = "Sales";
    spec.options.xaxis.title.text = "Quarter";
    const chart::ChartDataTable table = chart::chart_data_table(spec);
    expect(table.caption == "Sales" &&
               table.columns == std::vector<std::string>({"Quarter", "A", "B"}) &&
               table.rows.size() == 4 && table.rows[3][1] == "no data" &&
               table.rows[1][1] == "2.5" && !table.truncated,
           "the table has the title as caption, a column per series and a row per category");
    const chart::ChartDataTable cut = chart::chart_data_table(spec, 2);
    expect(cut.rows.size() == 2 && cut.truncated, "the rows are capped and the cap is reported");
    const std::string text = chart::chart_data_table_text(cut);
    expect(text == "Sales\nQuarter\tA\tB\nQ1\t10\t8\nQ2\t2.5\t12\n(more rows not shown)\n",
           "the text form is tab separated with the caption first");
    chart::ChartSpec untitled = bar_spec();
    expect(chart::chart_data_table(untitled).caption == "bar chart",
           "the default caption names the kind");
    chart::ChartSpec scatter;
    scatter.type = chart::ChartType::Bubble;
    scatter.series = {{"S", {}, {{1, 2, 3}}}};
    const chart::ChartDataTable points = chart::chart_data_table(scatter);
    expect(points.columns.size() == 4 && points.rows[0][3] == "3",
           "a bubble chart table has the size");

    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    chart::OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = spec;
    auto surface = chart::ChartSurface::make_options(*device, rec, config, "Sales chart");
    const chart::ChartSurfaceAccessibility a = surface->accessibility();
    expect(a.data_table == chart::chart_data_table_text(chart::chart_data_table(spec)) &&
               a.role == "img" && !a.value.empty(),
           "the surface accessibility carries the data table next to the description");
}

void svg() {
    chart::ChartSpec spec = bar_spec();
    spec.options.title.text = "Sales & <Costs>";
    spec.options.annotations.y_lines = {[] {
        chart::ChartLineAnnotation l;
        l.at = 10.0;
        l.label.text = "Target";
        return l;
    }()};
    const BlockBackend backend;
    chart::ChartTextContext ctx;
    ctx.backend = &backend;
    const std::string svg = chart::chart_to_svg(spec, kW, kH, &ctx);
    expect(svg.starts_with("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"240\" height=\"140\" "
                           "viewBox=\"0 0 240 140\" role=\"img\"") &&
               svg.ends_with("</svg>\n") && count_of(svg, "<svg") == 1,
           "a standalone SVG document");
    expect(svg.find("<title>Sales &amp; &lt;Costs&gt;</title>") != std::string::npos &&
               svg.find("<desc>") != std::string::npos &&
               svg.find("bar chart, 2 series") != std::string::npos,
           "the title is escaped and the description is the text alternative");
    const chart::OptionsChartScene scene = chart::build_options_chart_scene(spec, kW, kH, &ctx);
    const auto drawable = [](const path::PathShape& s) {
        return !s.path.segments.empty() && (s.paint.fill || s.paint.stroke);
    };
    const std::size_t paths =
        static_cast<std::size_t>(std::ranges::count_if(scene.shapes, drawable) +
                                 std::ranges::count_if(scene.annotations.over, drawable) +
                                 std::ranges::count_if(scene.overlay, drawable));
    expect(count_of(svg, "<path ") == paths && paths > 4, "every drawable shape is a path");
    const std::size_t runs =
        scene.text.runs.size() + scene.annotations.runs.size() + scene.data_labels.size();
    expect(count_of(svg, "<text ") == runs && runs > 4 &&
               svg.find(">Target</text>") != std::string::npos,
           "every text run is a text element");
    expect(svg.find("nan") == std::string::npos && svg.find("inf") == std::string::npos,
           "no non-finite number reaches the document");
    expect(svg == chart::chart_to_svg(spec, kW, kH, &ctx), "the SVG is deterministic");

    const std::string no_text = chart::chart_to_svg(spec, kW, kH);
    expect(count_of(no_text, "<text ") == 0 && count_of(no_text, "<path ") > 0,
           "without a text backend there are paths and no text");
    chart::ChartSvgOptions options;
    options.background = {255, 255, 255, 255};
    options.label = "Quarterly sales";
    const std::string back = chart::chart_to_svg(spec, kW, kH, nullptr, options);
    expect(back.find("<rect width=\"240\" height=\"140\" fill=\"#ffffff\"/>") !=
                   std::string::npos &&
               back.find("aria-label=\"Quarterly sales\"") != std::string::npos,
           "an opaque background and an explicit label");

    chart::ChartSpec dark = bar_spec();
    dark.options.theme.mode = chart::ChartThemeMode::Dark;
    dark.options.fill.type = chart::ChartFillType::Solid;
    const std::string translucent = chart::chart_to_svg(dark, kW, kH);
    expect(translucent.find("fill-opacity=") != std::string::npos,
           "a translucent fill keeps its opacity");

    chart::ChartSpec line = bar_spec();
    line.type = chart::ChartType::Line;
    line.options.stroke.curve = chart::ChartCurve::Smooth;
    line.options.stroke.cap = path::LineCap::round;
    const std::string stroked = chart::chart_to_svg(line, kW, kH);
    bool cubic = false;
    for (std::size_t i = 1; i < stroked.size(); ++i) {
        cubic = cubic ||
                (stroked[i] == 'C' && std::isdigit(static_cast<unsigned char>(stroked[i - 1])));
    }
    expect(stroked.find("stroke-linecap=\"round\"") != std::string::npos && cubic,
           "a smooth line exports strokes and cubic segments");

    chart::ChartSpec none;
    none.type = chart::ChartType::Bar;
    const std::string empty = chart::chart_to_svg(none, kW, kH, &ctx);
    expect(count_of(empty, "<path") == 0 &&
               empty.find("<title>bar chart</title>") != std::string::npos &&
               empty.ends_with("</svg>\n"),
           "a spec that cannot be drawn gives a document with only its title and description");
    none.options.no_data.enabled = true;
    const std::string message = chart::chart_to_svg(none, kW, kH, &ctx);
    expect(message.find(">No data</text>") != std::string::npos,
           "the no-data state exports its message");
}

void png() {
    chart::ChartSpec spec = bar_spec();
    auto red = std::make_shared<chart::ChartAnnotationBitmap>();
    red->width = 1;
    red->height = 1;
    red->rgba = {255, 0, 0, 255};
    chart::ChartImageAnnotation image;
    image.x = 20.0f;
    image.y = 20.0f;
    image.width = 6.0f;
    image.height = 6.0f;
    image.bitmap = red;
    spec.options.annotations.images = {image};
    RecordingRasterizer rec;
    chart::OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = spec;
    chart::OptionsChartRaster raster(rec, config);
    (void)raster.update();

    auto encoded = chart::chart_export_png(raster);
    expect(encoded.has_value() && encoded->size() > 8 && encoded->substr(1, 3) == "PNG",
           "the raster encodes as PNG");
    auto decoded = tessera::harness::decode_png(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(encoded->data()), encoded->size()));
    expect(decoded.has_value() && decoded->width == kW && decoded->height == kH &&
               std::equal(decoded->rgba.begin(), decoded->rgba.end(), raster.pixels().begin(),
                          raster.pixels().end()),
           "decoding gives back the raster pixels exactly (straight alpha kept)");
    auto opaque = chart::chart_export_png(raster, {255, 255, 255, 255});
    auto flat = tessera::harness::decode_png(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(opaque->data()), opaque->size()));
    expect(flat.has_value() && flat->rgba[3] == 255 && flat->rgba[0] == 255 &&
               flat->rgba[1] == 255 && flat->rgba[(22 * kW + 22) * 4] == 255 &&
               flat->rgba[(22 * kW + 22) * 4 + 1] == 0,
           "with a background the image is opaque: white where empty, the red block kept");
}

} // namespace

int main() {
    csv();
    data_table();
    svg();
    png();
    return finish("chart_export");
}
