// SPDX-License-Identifier: MIT
//
// gallery: the Instrument library gallery skeleton (issue #239, ADR-047 item 10, native lane).
//
// The page is the generated `gallery::Gallery` (samples/gallery/Gallery.tsx, importing the
// library `Button`). The switches are host-side state around it, never page logic:
//   --theme ID         instrument-light (default), instrument-dark or instrument-high-contrast
//   --density D        comfortable (default) or compact: token overrides in gallery.css
//   --text-scale N     100 (default), 125 or 150: token overrides in gallery.css
//   --rtl              `direction: rtl` on the window root (inherited)
//   --state S          none (default), hover, active or focus: forces that pseudo-state on every
//                      enabled Button, so a capture shows the state without a pointer
//   --emit-module-css DIR  writes the form's scoped CSS + class map for the Chrome twin
//   --click C[:N]      clicks the Nth (default 0) node carrying class C, as an accessibility
//                      activation, before the capture (a page's own onClick runs)
//   --advance-ms N     runs N more milliseconds after the click, so a transition it started is
//                      captured part-way (the clock is manual: the instant is exact)
//   --page P           buttons (default), safe-area, form, dash (the parity pages, tools/parity) or
//                      swatch (every colour token of the theme, issue #280) icons (#530) lists
//                      (#1006), controls (Switch, Checkbox, Radio; #240), tables (#543) or
//                      tags (input checkbox/radio/range, progress, meter, details; #1041),
//                      dialog (the `<dialog>` tag over the library Dialog; #1052) or
//                      widgets (Tabs, IconButton, Link, Chip, Banner, EmptyState; #240),
//                      inputs (TextField, TextAreaField, List; #240), hotkeys (useHotkeys, #1200),
//                      display (Badge, Divider, Card, Avatar, Skeleton, Spinner; #240) or
//                      charts (BarChart and the shared chart parts; #1076) or
//                      foundations (Heading, VisuallyHidden, Stack; #240) or
//                      wavec (the overlay and date components; click a trigger with --click) or
//                      datagrid (DataGrid; #1531) or instrument (the Instrument material layer and
//                      the Controls screen; #1885)
//   --device D         none (default), notch, gesture, keyboard or fold: scripts the window metrics
//                      a SafeArea reads (insets, cutout, keyboard, hinge) and, unless --width and
//                      --height are given, the window size of that device
//
// Pages are listed in `page_table.hpp`; adding one is an entry there plus its `.tsx`/`.css`. The
// table is also what validates `--page` and what the usage text reports, so those three cannot
// disagree.
//
// Modes:
//   gallery --capture out.png     windowless offscreen capture (any Vulkan device, lavapipe in CI)
//   gallery --golden base.png     the same capture compared with a committed lavapipe baseline
//                                 (--artifacts DIR keeps frame/diff/report, --update-goldens
//                                 rewrites)
//   gallery [--hidden] [--frames N] [--bench-out FILE|-]  window; the switches above set its
//   initial state

#include "args.hpp"
#include "charts_host.hpp"
#include "form_module.hpp"
#include "gallery_vector_assets.hpp"
#include "golden.hpp"
#include "page_table.hpp"
#include "resources.hpp"
#include "stb_image_write.h"
#include "tessera/app/behavior_host.hpp"
#include "tessera/app/bench_report.hpp"
#include "tessera/app/window.hpp"
#include "tessera/hal/cutout.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace style = tessera::ui::style;
using tessera::ui::Node;

using gallery::Args;

// The scene root is the window's content node; the id is outside the generated id range.
// `kRootId` and `Scene` live in page_table.hpp now (issue #528): the table builds every page, so
// the root id and the page-in-a-root shape have to be visible to it.

using gallery::load_resources;
using gallery::make_sheet;
using gallery::Resources;
using gallery::root_classes;

void collect_buttons(Node& node, std::vector<Node*>& out) {
    if (node.role() == "button" && node.focusable() &&
        !style::has_state(node.pseudo_state(), style::PseudoState::Disabled) &&
        node.class_name().find("tbtn-disabled") == std::string_view::npos) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_buttons(*child, out);
    }
}

// Forces the requested pseudo-state on every enabled Button; the stylesheet rules are the ones a
// real pointer or keyboard focus would trigger.
void apply_state(Node& root, std::string_view state) {
    style::PseudoState bits = style::PseudoState::None;
    if (state == "hover") {
        bits = style::PseudoState::Hover;
    } else if (state == "active") {
        bits = style::PseudoState::Hover | style::PseudoState::Active;
    } else if (state == "focus") {
        bits = style::PseudoState::Focus | style::PseudoState::FocusVisible;
    }
    if (bits == style::PseudoState::None) {
        return;
    }
    std::vector<Node*> buttons;
    collect_buttons(root, buttons);
    for (Node* button : buttons) {
        button->set_pseudo_state(bits, true);
    }
}

bool has_class(const Node& node, std::string_view token) {
    std::string_view classes = node.class_name();
    while (!classes.empty()) {
        const std::size_t end = classes.find(' ');
        const std::string_view word = classes.substr(0, end);
        if (word == token) {
            return true;
        }
        classes = end == std::string_view::npos ? std::string_view{} : classes.substr(end + 1);
    }
    return false;
}

Node* find_by_class(Node& node, std::string_view token, int& skip) {
    if (has_class(node, token) && skip-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_by_class(*child, token, skip)) {
            return found;
        }
    }
    return nullptr;
}

// `--click C[:N]`: activates the Nth node with class C the way an accessibility invoke does, so the
// page's generated onClick handler runs and its state change reaches the next frame.
void apply_click(Node& root, const std::string& spec) {
    if (spec.empty()) {
        return;
    }
    const std::size_t colon = spec.find(':');
    int skip = colon == std::string::npos ? 0 : std::atoi(spec.c_str() + colon + 1);
    Node* target = find_by_class(root, std::string_view(spec).substr(0, colon), skip);
    if (target == nullptr) {
        std::cerr << "gallery: --click found no node `" << spec << "`\n";
        std::exit(2);
    }
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    event.click_source = tessera::ui::ClickSource::Accessibility;
    (void)tessera::ui::dispatch_event_to(*target, event);
}

// The scripted devices of safe-area-v1 section 9. Sizes are logical pixels.
struct Device {
    int width;
    int height;
    tessera::hal::WindowMetrics metrics;
};

std::optional<Device> device_for(const std::string& name) {
    namespace hal = tessera::hal;
    Device device{360, 720, {}};
    hal::WindowMetrics& metrics = device.metrics;
    if (name == "notch") {
        // A phone with a status bar and a top-center punch-hole inside it.
        metrics.insets = {0, 28, 0, 0};
        const std::array<hal::WindowRect, 1> hole{hal::WindowRect{150, 0, 60, 44}};
        metrics.cutouts = hal::make_cutout_info(hole);
    } else if (name == "gesture") {
        // Gesture navigation: no bottom bar, but a gesture zone at the sides and the bottom.
        metrics.insets = {0, 28, 0, 0};
        metrics.gesture_insets = {16, 0, 16, 24};
    } else if (name == "keyboard") {
        // A bottom keyboard over a navigation bar.
        device.width = 600;
        device.height = 480;
        metrics.insets = {0, 24, 0, 48};
        metrics.ime_insets = {0, 0, 0, 220};
    } else if (name == "fold") {
        // Book mode: a vertical hinge across the middle that occludes content.
        device.width = 720;
        device.height = 480;
        metrics.fold.state = hal::FoldState::HalfOpened;
        metrics.fold.orientation = hal::FoldOrientation::Vertical;
        metrics.fold.occlusion = hal::FoldOcclusion::Full;
        metrics.fold.separating = true;
        metrics.fold.hinge_bounds = {350, 0, 20, 480};
    } else if (name != "none") {
        return std::nullopt;
    }
    return device;
}

void configure(tessera::app::AppHost& host, const Resources& resources, const Args& args) {
    // The Instrument page reads the material layer (#1885): a separate theme asset with the same
    // ids and core tokens plus the proposed `--mat-*` recipes, so Instrument core stays flat.
    host.register_embedded_theme(args.page == "instrument" ? resources.material_theme_blob
                                                           : resources.theme_blob);
    if (const std::optional<Device> device = device_for(args.device);
        device && args.device != "none") {
        tessera::hal::WindowMetrics metrics = device->metrics;
        metrics.logical_width = static_cast<std::uint32_t>(args.width);
        metrics.logical_height = static_cast<std::uint32_t>(args.height);
        host.set_window_metrics(metrics);
    }
    if (!host.set_theme(args.theme)) {
        std::cerr << "gallery: unknown theme `" << args.theme << "`\n";
        std::exit(2);
    }
}

bool write_png(const std::string& path, const tessera::app::CapturedFrame& frame) {
    return stbi_write_png(path.c_str(), static_cast<int>(frame.width),
                          static_cast<int>(frame.height), 4, frame.rgba.data(),
                          static_cast<int>(frame.width) * 4) != 0;
}

template<typename Scene>
int run_capture(const Args& args, const Resources& resources, Scene& scene) {
    std::string unavailable;
    if (!args.golden.empty() && !gallery_golden::available(unavailable)) {
        std::cout << "gallery: skipped golden (" << unavailable << ")\n";
        return 0;
    }
    std::unique_ptr<gallery::ChartsHost> charts;
    tessera::app::CaptureOptions options;
    options.width = static_cast<std::uint32_t>(args.width);
    options.height = static_cast<std::uint32_t>(args.height);
    options.font_path = args.fonts.front();
    options.extra_font_paths.assign(args.fonts.begin() + 1, args.fonts.end());
    options.scheduler = &scene.scheduler;
    const tessera::ui::assets::AssetBundle vector_bundle = gallery::gen::vector_assets::bundle();
    options.vector_assets = &vector_bundle;
    tessera::app::AppHost* chart_host = nullptr;
    options.configure_host = [&](tessera::app::AppHost& host) {
        chart_host = &host;
        configure(host, resources, args);
        // An overlay page (wavec) mounts over the host's overlay layer; other pages ignore it.
        scene.mount_overlays(host.overlays());
    };
    options.lend_device =
        [&]([[maybe_unused]] tessera::rendering::rhi::Device& device,
            [[maybe_unused]] tessera::rendering::path::PathRasterizer& rasterizer) {
            if constexpr (std::is_same_v<decltype(scene.page), gallery::ChartsPage>) {
                charts = std::make_unique<gallery::ChartsHost>(device, rasterizer, scene.root);
                if (chart_host != nullptr) {
                    (void)chart_host->add_tick_host(*charts);
                    (void)chart_host->add_node_paint_hook(*charts->paint_hook());
                }
            }
        };
    options.before_teardown = [&](tessera::app::AppHost& host) {
        scene.unmount_overlays();
        if (charts != nullptr) {
            (void)host.remove_node_paint_hook(*charts->paint_hook());
            (void)host.remove_tick_host(*charts);
            charts->detach(scene.root);
            charts.reset();
        }
    };
    options.advance_seconds = static_cast<double>(args.advance_ms) / 1000.0;
    const std::optional<tessera::app::CapturedFrame> frame =
        tessera::app::capture_frame(scene.root, make_sheet(resources), options, [&] {
            apply_state(scene.root, args.state);
            apply_click(scene.root, gallery::scope_click_spec(resources.form_module, args.click));
        });
    if (!frame) {
        std::cout << "gallery: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    if (!args.golden.empty()) {
        return gallery_golden::check(*frame, args.golden, args.artifact_dir, args.update_goldens);
    }
    if (!write_png(args.capture, *frame)) {
        std::cerr << "gallery: failed to write " << args.capture << "\n";
        return 4;
    }
    std::cout << "gallery: captured " << args.capture << " (" << frame->width << "x"
              << frame->height << ", theme=" << args.theme << ", density=" << args.density
              << ", text-scale=" << args.text_scale << ", rtl=" << (args.rtl ? "yes" : "no")
              << ", state=" << args.state << ")\n";
    return 0;
}

template<typename Scene>
int run_window(const Args& args, const Resources& resources, Scene& scene) {
    const tessera::ui::assets::AssetBundle vector_bundle = gallery::gen::vector_assets::bundle();
    tessera::app::WindowOptions options;
    options.vector_assets = &vector_bundle;
    options.title = "Tessera gallery";
    options.width = static_cast<std::uint32_t>(args.width);
    options.height = static_cast<std::uint32_t>(args.height);
    options.visible = !args.hidden;
    options.vsync = true;
    options.font_path = args.fonts.front();
    options.extra_font_paths.assign(args.fonts.begin() + 1, args.fonts.end());
    tessera::app::WindowHost host(scene.root, make_sheet(resources), options, &scene.scheduler);
    if (!host.available()) {
        std::cout << "gallery: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    configure(host.host(), resources, args);
    // Declared after the window so it unmounts first: the entries close on the window's host.
    const gallery::OverlayMount overlay_mount(scene, host.host().overlays());
    std::unique_ptr<gallery::ChartsHost> charts;
    std::unique_ptr<tessera::rendering::path::PathRasterizer> chart_rasterizer;
    if constexpr (std::is_same_v<decltype(scene.page), gallery::ChartsPage>) {
        // WindowHost::device() is the public twin of the capture lane's lend_device (#1703):
        // the charts host its surfaces on the window's own device, in production builds too.
        chart_rasterizer = tessera::rendering::path::make_path_rasterizer(
            tessera::rendering::path::PathBackend::thorvg);
        if (chart_rasterizer != nullptr) {
            if (tessera::rendering::rhi::Device* device = host.device(); device != nullptr) {
                charts =
                    std::make_unique<gallery::ChartsHost>(*device, *chart_rasterizer, scene.root);
                (void)host.host().add_tick_host(*charts);
                (void)host.host().add_node_paint_hook(*charts->paint_hook());
            }
        }
    }
    apply_state(scene.root, args.state);
    // The library controls (Button on usePressFeedback) are inert until attached to the window's
    // input router; the binding also refreshes them after every input batch (issue #1183).
    auto behaviors = tessera::app::bind_behaviors(host, scene.page);
    (void)behaviors;
    const tessera::app::WindowFrameStats stats = host.run(static_cast<std::uint32_t>(args.frames));
    std::cout << "gallery: frames=" << stats.frames << " presented=" << stats.presented
              << " idle_waits=" << stats.idle_waits << " input=" << stats.input_events << "\n";
    if (!args.bench_out.empty()) {
        const std::string json = tessera::app::format_bench_json(
            "tessera-gallery", stats, tessera::app::kBenchWarmupFrames, args.main_start);
        if (!tessera::app::write_bench_report(args.bench_out, json)) {
            std::cerr << "gallery: cannot write " << args.bench_out << "\n";
            return 1;
        }
    }
    return args.frames > 0 && stats.frames == 0 ? 1 : 0;
}

[[noreturn]] void usage(int code) {
    std::cout
        << "usage: gallery [--capture out.png] [--theme ID] [--density comfortable|compact]\n"
           "               [--text-scale 100|125|150] [--rtl] [--state none|hover|active|focus]\n"
           "               [--page "
           "buttons|safe-area|form|dash|swatch|icons|lists|controls|instrument|tables|tags|dialog|"
           "settings|"
           "display|"
           "wavea|wavec|waved|wavee|datagrid|"
           "charts|foundations|widgets|inputs|hotkeys|chart-options|chart-maps] "
           "[--device "
           "none|notch|gesture|keyboard|fold]\n"
           "               [--click CLASS[:N]] [--advance-ms N]\n"
           "               [--bench-out FILE|-] [--hidden] [--frames N] [--width N] [--height N] "
           "[--font path]... "
           "(repeat for more weights)\n";
    std::exit(code);
}

Args parse_args(int argc, char** argv) {
    Args args;
    for (int index = 1; index < argc; ++index) {
        const std::string arg = argv[index];
        const bool has_value = index + 1 < argc;
        if (arg == "--capture" && has_value) {
            args.capture = argv[++index];
        } else if (arg == "--golden" && has_value) {
            args.golden = argv[++index];
            args.capture = "golden";
        } else if (arg == "--artifacts" && has_value) {
            args.artifact_dir = argv[++index];
        } else if (arg == "--update-goldens") {
            args.update_goldens = true;
        } else if (arg == "--theme" && has_value) {
            args.theme = argv[++index];
        } else if (arg == "--density" && has_value) {
            args.density = argv[++index];
        } else if (arg == "--state" && has_value) {
            args.state = argv[++index];
        } else if (arg == "--emit-module-css" && has_value) {
            args.emit_module_css = argv[++index];
        } else if (arg == "--click" && has_value) {
            args.click = argv[++index];
        } else if (arg == "--advance-ms" && has_value) {
            args.advance_ms = std::atoi(argv[++index]);
        } else if (arg == "--page" && has_value) {
            args.page = argv[++index];
        } else if (arg == "--device" && has_value) {
            args.device = argv[++index];
        } else if (arg == "--text-scale" && has_value) {
            args.text_scale = std::stoi(argv[++index]);
        } else if (arg == "--font" && has_value) {
            args.fonts.emplace_back(argv[++index]);
        } else if (arg == "--width" && has_value) {
            args.width = std::stoi(argv[++index]);
        } else if (arg == "--height" && has_value) {
            args.height = std::stoi(argv[++index]);
        } else if (arg == "--frames" && has_value) {
            args.frames = std::stoi(argv[++index]);
        } else if (arg == "--bench-out" && has_value) {
            args.bench_out = argv[++index];
        } else if (arg == "--rtl") {
            args.rtl = true;
        } else if (arg == "--hidden") {
            args.hidden = true;
        } else if (arg == "--help" || arg == "-h") {
            usage(0);
        } else {
            std::cerr << "gallery: unknown argument " << arg << "\n";
            usage(2);
        }
    }
    if (args.fonts.empty()) {
        args.fonts.emplace_back(TESSERA_GALLERY_FONT);
    }
    const bool density_ok = args.density == "comfortable" || args.density == "compact";
    const bool scale_ok =
        args.text_scale == 100 || args.text_scale == 125 || args.text_scale == 150;
    const bool state_ok = args.state == "none" || args.state == "hover" || args.state == "active" ||
                          args.state == "focus";
    const bool page_ok = gallery::is_page(args.page);
    const std::optional<Device> device = device_for(args.device);
    if (!density_ok || !scale_ok || !state_ok || !page_ok || !device) {
        std::cerr << "gallery: invalid --density, --text-scale, --state, --page or --device\n";
        usage(2);
    }
    // A device brings its own window size unless the command line gave one.
    const bool scripted = args.device != "none";
    if (args.width == 0) {
        args.width = scripted ? device->width : 520;
    }
    if (args.height == 0) {
        args.height = scripted ? device->height : 300;
    }
    return args;
}

} // namespace

int main(int argc, char** argv) {
    const double main_start = tessera::hal::steady_now_seconds();
    Args args = parse_args(argc, argv);
    args.main_start = main_start;
    const std::optional<Resources> resources = load_resources();
    if (!resources) {
        return 3;
    }
    if (!args.emit_module_css.empty()) {
        // Only the form page has a CSS module (issue #463). Emitting it while another page is
        // selected would write the form's classes under a name that says otherwise.
        if (!gallery::page_has_module_css(args.page)) {
            std::cerr << "gallery: --emit-module-css needs --page form (it is the only page with a "
                         "CSS module)\n";
            return 3;
        }
        return gallery::write_parity_twin(resources->form_module, args.emit_module_css) ? 0 : 3;
    }
    const std::string classes = root_classes(args);
    // `Node` keeps a view of its class name, so the text outlives the scene: `classes` is owned
    // here.
    const auto run = [&](auto& scene) {
        scene.root.set_class_name(classes);
        if (!args.capture.empty()) {
            return run_capture(args, *resources, scene);
        }
        return run_window(args, *resources, scene);
    };
    // One branch per page, in page_table.hpp (issue #528). `args.page` was validated as a page by
    // `parse_args`, so the optional is always set here; the fallback exists so the compiler does
    // not have to trust that and so a future validation change cannot become a null dereference.
    const std::optional<int> exit = gallery::run_page(args.page, run);
    return exit.value_or(3);
}
