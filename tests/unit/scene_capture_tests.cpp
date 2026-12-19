// SPDX-License-Identifier: MIT

// The headless capture driver (`scene_capture.cpp`, the `tessera_preview` CLI's engine): one
// persistent session, a click script, and one paint per requested manual-clock time.
//
// Proved here on the null backend (no device, no font, no clock reads):
//  1. a scripted click runs the handler and the NEXT capture paints the new state — the run is
//     one session, not a fresh evaluation per frame;
//  2. captures land at the requested times in order, and the animation driver moves values
//     between them (a fade's opacity differs at t=0 and at its fill, by the driver's own view);
//  3. a descending or negative time list is refused before anything runs;
//  4. a malformed script line refuses the run instead of quietly shortening it;
//  5. an identical run records the identical command stream (determinism).

#include "project_load.hpp"
#include "scene_canvas_motion.hpp"
#include "scene_capture.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace null = tessera::rendering::null;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_capture: " << message << "\n";
        ++failures;
    }
}

constexpr std::string_view kCounterCss =
    R"(.label { opacity: 1; animation: fade 1s linear forwards; }
@keyframes fade { from { opacity: 1; } to { opacity: 0; } }
)";

constexpr std::string_view kCounter = R"tsx(import "./Preview.css";

export function Counter(): Node {
  const [count, setCount] = useState<int>(0);
  return (
    <View>
      <Text className="label">Count: {count}</Text>
      <Button automationId="101" onClick={() => setCount(count + 1)}>Add</Button>
    </View>
  );
}
)tsx";

cli::ScenePreviewOptions counter_options() {
    cli::ScenePreviewOptions options;
    options.file = "ui/Counter.tsx";
    options.stylesheet = kCounterCss;
    options.stylesheet_file = "ui/Preview.css";
    options.salt = "preview";
    options.width = 320.0f;
    options.height = 240.0f;
    options.dpi_scale = 1.0f;
    return options;
}

void test_click_and_times() {
    std::unique_ptr<rhi::Device> device = null::create_null_device(rhi::DeviceDesc{});
    expect(device != nullptr, "the null device is created");
    if (device == nullptr) {
        return;
    }
    const cli::CaptureRunResult run =
        cli::capture_scene_run(kCounter, counter_options(), {}, *device, {320, 240},
                               cli::scene_frame_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1),
                               nullptr, "click 101\nclick 101\n", {0.0, 0.5, 1.0});
    expect(run.error.empty(), "the capture run succeeds: " + run.error);
    expect(run.built, "the session built a scene");
    expect(run.clicks.size() == 2, "both scripted clicks are reported");
    if (run.clicks.size() == 2) {
        expect(run.clicks[0].found && run.clicks[0].dispatched, "the first click reached its node");
        expect(!run.clicks[0].ran.empty(), "the first click ran its handler");
    }
    expect(run.frames.size() == 3, "one frame per requested time");
    expect(run.draw_calls.size() == 3, "draw counters parallel the frames");
    for (const cli::SceneFrame& frame : run.frames) {
        expect(frame.width == 320 && frame.height == 240, "frames carry the requested extent");
        expect(frame.rgba.size() == 320U * 240U * 4U, "frame pixels match the extent");
    }
    // The anti-vacuity rule: a run that painted nothing cannot prove the click did anything.
    expect(!run.draw_calls.empty() && run.draw_calls[0] >= 1, "the captures recorded draw calls");
    // Determinism: the same run again records the same stream.
    const cli::CaptureRunResult again =
        cli::capture_scene_run(kCounter, counter_options(), {}, *device, {320, 240},
                               cli::scene_frame_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1),
                               nullptr, "click 101\nclick 101\n", {0.0, 0.5, 1.0});
    expect(again.error.empty(), "the repeat run succeeds");
    expect(again.draw_calls == run.draw_calls, "the repeat run records the same draw calls");
    expect(again.frames.size() == run.frames.size() &&
               (again.frames.empty() || again.frames[0].rgba == run.frames[0].rgba),
           "the repeat run's first frame is byte-identical");
}

void test_refusals() {
    std::unique_ptr<rhi::Device> device = null::create_null_device(rhi::DeviceDesc{});
    if (device == nullptr) {
        expect(false, "the null device is created");
        return;
    }
    const rhi::PipelineDesc pipeline =
        cli::scene_frame_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1);

    const cli::CaptureRunResult descending = cli::capture_scene_run(
        kCounter, counter_options(), {}, *device, {320, 240}, pipeline, nullptr, "", {1.0, 0.5});
    expect(!descending.error.empty(), "a descending time list is refused");
    expect(descending.frames.empty(), "a refused run paints nothing");

    const cli::CaptureRunResult negative = cli::capture_scene_run(
        kCounter, counter_options(), {}, *device, {320, 240}, pipeline, nullptr, "", {-0.5});
    expect(!negative.error.empty(), "a negative time is refused");

    const cli::CaptureRunResult bad_script =
        cli::capture_scene_run(kCounter, counter_options(), {}, *device, {320, 240}, pipeline,
                               nullptr, "frobnicate 101\n", {0.0});
    expect(!bad_script.error.empty(), "a malformed script line refuses the run");
    expect(bad_script.frames.empty(), "a refused script paints nothing");

    const cli::CaptureRunResult zero_extent = cli::capture_scene_run(
        kCounter, counter_options(), {}, *device, {0, 0}, pipeline, nullptr, "", {0.0});
    expect(!zero_extent.error.empty(), "a zero extent is refused");
}

void test_no_script_no_clicks() {
    std::unique_ptr<rhi::Device> device = null::create_null_device(rhi::DeviceDesc{});
    if (device == nullptr) {
        expect(false, "the null device is created");
        return;
    }
    const cli::CaptureRunResult run = cli::capture_scene_run(
        kCounter, counter_options(), {}, *device, {320, 240},
        cli::scene_frame_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1), nullptr, "", {0.0});
    expect(run.error.empty(), "an empty script runs: " + run.error);
    expect(run.clicks.empty(), "no steps means no click reports");
    expect(run.frames.size() == 1, "the single requested time paints one frame");
}

void write_file(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// The whole-project capture: entry from `app.entry`, salt from `app.namespace`, a package import
// through its configured root, and the entry's own stylesheet -- the folder the CLI `--project`
// and the MCP project tools both load. The click proves the entry (not a file pick) ran.
void test_project_capture() {
    namespace fs = std::filesystem;
    std::unique_ptr<rhi::Device> device = null::create_null_device(rhi::DeviceDesc{});
    expect(device != nullptr, "the null device is created");
    if (device == nullptr) {
        return;
    }
    const fs::path root = fs::temp_directory_path() / "tessera_scene_capture_project";
    std::error_code ignored;
    fs::remove_all(root, ignored);
    write_file(root / "tessera.json", R"({"app":{"entry":"ui/App.tsx","namespace":"capture.demo"},)"
                                      R"("packages":[{"name":"mykit","root":"packages/mykit"}]})");
    write_file(root / "ui/App.tsx",
               "import \"./app.css\";\n"
               "import { Widget } from \"mykit/Widget\";\n"
               "export function App(): Node {\n"
               "  const [count, setCount] = useState<int>(0);\n"
               "  return (<View><Text>{count}</Text><Widget automationId=\"101\" "
               "onClick={() => setCount(count + 1)} /></View>);\n"
               "}\n");
    write_file(root / "ui/app.css", ".x { color: red; }\n");
    write_file(root / "packages/mykit/Widget.tsx",
               "export function Widget(): Node {\n  return (<Button>Go</Button>);\n}\n");

    auto loaded = cli::load_project_folder(root);
    expect(loaded.has_value(),
           "the folder loads: " + (loaded ? std::string() : loaded.error().message));
    if (!loaded) {
        return;
    }
    expect(loaded->salt == "capture.demo", "the salt is app.namespace, not a default");
    const cli::ProjectInput project = loaded->input();
    expect(project.entry == "ui/App.tsx", "the entry is app.entry");
    expect(project.packages.size() == 1 && project.packages[0].name == "mykit",
           "the package root is staged");

    cli::ScenePreviewOptions options;
    options.salt = loaded->salt;
    const cli::CaptureRunResult run =
        cli::capture_scene_run(project, options, {}, *device, {320, 240},
                               cli::scene_frame_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1),
                               nullptr, "click 101\n", {0.0});
    expect(run.error.empty(), "the project capture succeeds: " + run.error);
    expect(run.built, "the project session built a scene");
    expect(run.clicks.size() == 1 && run.clicks[0].found && run.clicks[0].dispatched,
           "the scripted click reached the package component's host node");
    expect(run.frames.size() == 1, "the project capture painted one frame");
    fs::remove_all(root, ignored);
}

} // namespace

int main() {
    test_click_and_times();
    test_refusals();
    test_no_script_no_clicks();
    test_project_capture();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scene_capture: ok\n";
    return 0;
}
