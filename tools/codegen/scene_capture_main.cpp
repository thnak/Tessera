// SPDX-License-Identifier: MIT

// tessera_preview: the headless design-time capture CLI. The web Studio previews a .tsx in the
// browser (Wasm compiler + WebGPU canvas); this is the same evaluation without a browser, a
// window or a wall clock, for scripts and CI:
//
//   tessera_preview --png OUT.png FILE.tsx [--script FILE] [--times t0,t1,...] [options]
//   tessera_preview --png OUT.png --project DIR [options]
//
//   * the path is the source to preview (one .tsx; `--stylesheet` is its author CSS), or
//     `--project DIR` previews the whole folder: `app.entry` of its tessera.json, the files it
//     imports (relative and package specifiers), its stylesheets, theme, catalog and services,
//     salted by `app.namespace` unless `--salt` overrides it;
//   * `--script` is the interaction grammar (`click <automationId>` per line, the same file
//     `tessera_scene_preview --input-json` runs) applied before any capture;
//   * `--times` is a comma list of seconds on the manual clock (default `0`): one PNG per time,
//     `--png` naming the first and `--png-dir` (or a `%%d` pattern in `--png`) numbering the rest,
//     so a transition can be captured part-way exactly, not approximately;
//   * `--backend vulkan` renders through a real offscreen device (lavapipe in CI) and `--backend
//     null` records the command stream on the memory backend and writes no pixels.
//
// Exit codes: 0 frames written (or commands dumped); 1 the source produced no scene; 2 usage or
// setup ( unreadable input, bad script, no device). Diagnostics go to stderr in the compiler's
// own spelling.

#include "diagnose.hpp"
#include "preview_text.hpp"
#include "project_load.hpp"
#include "scene_capture.hpp"
#include "scene_failure.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/rendering/null/null_device.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(TESSERA_SCENE_FRAME_HAS_VULKAN)
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#endif

namespace {

namespace cli = tessera::compiler::codegen::cli;
namespace rhi = tessera::rendering::rhi;

constexpr std::string_view kUsage =
    "usage: tessera_preview --png OUT.png FILE.tsx [options]\n"
    "       tessera_preview --png OUT.png --project DIR [options]\n"
    "\n"
    "  --png PATH         first frame out (with %%d, the pattern for every frame)\n"
    "  --png-dir DIR      frame directory (out1.png, out2.png, ...); with --png, its basename\n"
    "  --project DIR      preview the project folder (app.entry of its tessera.json); mutually\n"
    "                     exclusive with the FILE.tsx path and with --file/--stylesheet\n"
    "  --script FILE      click script (one `click <automationId>` per line; `-` is stdin)\n"
    "  --times LIST       capture seconds on the manual clock, comma separated (default 0)\n"
    "  --backend NAME     vulkan (default where available), lavapipe or null\n"
    "  --size WxH[@DPI]   logical viewport; the target is logical x DPI (default 320x240@1)\n"
    "  --component NAME   the component to preview (default: the first in the file)\n"
    "  --file NAME        project-relative source name the ids are hashed with (single-file only)\n"
    "  --salt SALT        project salt (default: preview; in project mode, app.namespace)\n"
    "  --stylesheet FILE  author CSS (replaces the built-in sheet; default: none; single-file "
    "only)\n"
    "  --font PATH        font bytes to paint/measuring text with (default: boxes only)\n"
    "  --dump-commands    print per-frame draw counters (the null-backend proof)\n"
    "\n"
    "Exit codes: 0 frames written; 1 no scene; 2 usage/setup.\n";

int usage_error(std::string_view message) {
    std::cerr << "tessera_preview: " << message << "\n\n" << kUsage;
    return 2;
}

bool read_file(const std::string& path, std::string& out) {
    if (path == "-") {
        out.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
        return true;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

// `WxH` or `WxH@DPI`, the same spelling `tessera_scene_frame` accepts.
bool parse_size(std::string_view text, float& width, float& height, float& dpi) {
    const std::size_t at = text.find('@');
    const std::string_view box = text.substr(0, at);
    if (at != std::string_view::npos) {
        try {
            dpi = std::stof(std::string(text.substr(at + 1)));
        } catch (const std::exception&) {
            return false;
        }
    }
    const std::size_t x = box.find('x');
    if (x == std::string_view::npos) {
        return false;
    }
    try {
        width = std::stof(std::string(box.substr(0, x)));
        height = std::stof(std::string(box.substr(x + 1)));
    } catch (const std::exception&) {
        return false;
    }
    const auto bad = [](float value) {
        return !std::isfinite(value) || value <= 0.0f || value > 65535.0f;
    };
    return !bad(width) && !bad(height) && std::isfinite(dpi) && dpi > 0.0f && dpi <= 8.0f;
}

// `t0,t1,...` seconds. An empty list is just `0` (the caller defaults it); a malformed or
// descending list is refused here, before any device work.
bool parse_times(std::string_view text, std::vector<double>& out) {
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t comma = text.find(',', begin);
        const std::string_view piece = text.substr(
            begin, comma == std::string_view::npos ? std::string_view::npos : comma - begin);
        if (piece.empty()) {
            return false;
        }
        try {
            std::size_t used = 0;
            const double value = std::stod(std::string(piece), &used);
            if (used != piece.size() || !std::isfinite(value) || value < 0.0 ||
                (!out.empty() && value < out.back())) {
                return false;
            }
            out.push_back(value);
        } catch (const std::exception&) {
            return false;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        begin = comma + 1;
    }
    return !out.empty();
}

// The path of frame `index`: a `%%d` pattern substitutes the 1-based index, `--png-dir` joins the
// basename with a number, otherwise frames after the first refuse to overwrite the first.
std::string frame_path(const std::string& png, const std::string& png_dir, std::size_t index,
                       bool& ok) {
    ok = true;
    if (!png_dir.empty()) {
        const std::size_t slash = png.find_last_of("/\\");
        const std::string base = slash == std::string::npos ? png : png.substr(slash + 1);
        const std::size_t dot = base.find_last_of('.');
        const std::string stem = dot == std::string::npos ? base : base.substr(0, dot);
        const std::string ext = dot == std::string::npos ? ".png" : base.substr(dot);
        return png_dir + "/" + stem + std::to_string(index + 1) + ext;
    }
    if (const std::size_t at = png.find("%d"); at != std::string::npos) {
        return png.substr(0, at) + std::to_string(index + 1) + png.substr(at + 2);
    }
    if (index > 0) {
        ok = false;
        return {};
    }
    return png;
}

std::unique_ptr<rhi::Device> create_device(std::string_view backend, std::string& error) {
    if (backend == "null") {
        return tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    }
#if defined(TESSERA_SCENE_FRAME_HAS_VULKAN)
    if (backend == "vulkan" || backend == "lavapipe" || backend.empty()) {
        rhi::DeviceDesc desc;
        desc.backend = rhi::Backend::Vulkan;
        desc.validation = false;
        desc.device_index = -1;
        try {
            return tessera::rendering::vulkan::create_vulkan_device(desc);
        } catch (const std::exception& failure) {
            error = std::string("no Vulkan device: ") + failure.what();
            return nullptr;
        }
    }
    error = "unknown backend `" + std::string(backend) + "`; use vulkan or null";
    return nullptr;
#else
    error = "this build has no Vulkan backend; pass --backend null";
    return nullptr;
#endif
}

int write_frame(const std::string& path, const cli::SceneFrame& frame) {
    tessera::harness::RgbaImage image;
    image.width = frame.width;
    image.height = frame.height;
    image.rgba = frame.rgba;
    const auto encoded = tessera::harness::encode_png(image);
    if (!encoded.has_value()) {
        std::cerr << "tessera_preview: cannot encode the PNG: " << encoded.error().message << "\n";
        return 2;
    }
    if (path == "-") {
        std::cout.write(encoded->data(), static_cast<std::streamsize>(encoded->size()));
        return std::cout ? 0 : 2;
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::cerr << "tessera_preview: cannot write `" << path << "`\n";
        return 2;
    }
    out.write(encoded->data(), static_cast<std::streamsize>(encoded->size()));
    return out ? 0 : 2;
}

} // namespace

int main(int argc, char** argv) {
    std::string output;
    std::string output_dir;
    std::string script_path;
    std::string component;
    std::string project_file;
    std::string salt = "preview";
    std::string backend = "vulkan";
    std::vector<std::string> font_paths; // repeatable, primary first
    std::string stylesheet_path;
    std::string project_dir;
    bool salt_given = false;
    std::string input;
    float width = 320.0f;
    float height = 240.0f;
    float dpi = 1.0f;
    bool dump_commands = false;
    std::vector<double> times;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            std::cout << kUsage;
            return 0;
        }
        if (arg == "--dump-commands") {
            dump_commands = true;
            continue;
        }
        if (arg == "--png" || arg == "--png-dir" || arg == "--script" || arg == "--times" ||
            arg == "--component" || arg == "--salt" || arg == "--size" || arg == "--file" ||
            arg == "--backend" || arg == "--font" || arg == "--stylesheet" || arg == "--project") {
            if (i + 1 >= argc) {
                return usage_error("`" + std::string(arg) + "` needs a value");
            }
            const std::string value(argv[++i]);
            if (arg == "--png") {
                output = value;
            } else if (arg == "--png-dir") {
                output_dir = value;
            } else if (arg == "--script") {
                script_path = value;
            } else if (arg == "--times") {
                if (!parse_times(value, times)) {
                    return usage_error("`--times` takes ascending seconds, e.g. 0,0.25,0.5");
                }
            } else if (arg == "--component") {
                component = value;
            } else if (arg == "--file") {
                project_file = value;
            } else if (arg == "--salt") {
                salt = value;
                salt_given = true;
            } else if (arg == "--project") {
                if (!project_dir.empty()) {
                    return usage_error("one --project directory");
                }
                project_dir = value;
            } else if (arg == "--backend") {
                backend = value;
            } else if (arg == "--font") {
                font_paths.emplace_back(value);
            } else if (arg == "--stylesheet") {
                stylesheet_path = value;
            } else if (!parse_size(value, width, height, dpi)) {
                return usage_error("`--size` takes WxH or WxH@DPI, for example 320x240@2");
            }
            continue;
        }
        if (!arg.empty() && arg.front() == '-') {
            return usage_error("unknown option `" + std::string(arg) + "`");
        }
        if (!input.empty()) {
            return usage_error("one input .tsx file");
        }
        input = std::string(arg);
    }

    if (output.empty() && output_dir.empty()) {
        return usage_error("--png is required");
    }
    if (output.empty()) {
        output = "frame.png";
    }
    const bool project_mode = !project_dir.empty();
    if (project_mode && !input.empty()) {
        return usage_error("--project and a FILE.tsx path are two inputs; give one");
    }
    if (project_mode && (!project_file.empty() || !stylesheet_path.empty())) {
        return usage_error("--file and --stylesheet are single-file options; --project reads "
                           "the folder's own files");
    }
    if (!project_mode && input.empty()) {
        return usage_error("no input .tsx file (or --project DIR)");
    }
    if (times.empty()) {
        times.push_back(0.0);
    }

    // Project mode loads the folder before any device work, so a bad config is a setup error
    // (exit 2) with the loader's own words, and the entry/salt come from tessera.json.
    std::optional<cli::LoadedProject> loaded;
    if (project_mode) {
        auto result = cli::load_project_folder(project_dir, salt_given ? std::string_view(salt)
                                                                       : std::string_view{});
        if (!result) {
            std::cerr << "tessera_preview: " << result.error().code << ": "
                      << result.error().message << "\n";
            return 2;
        }
        loaded = std::move(*result);
        salt = loaded->salt;
    }

    std::string source;
    if (!project_mode && !read_file(input, source)) {
        std::cerr << "tessera_preview: cannot read `" << input << "`\n";
        return 2;
    }
    std::string script;
    if (!script_path.empty() && !read_file(script_path, script)) {
        std::cerr << "tessera_preview: cannot read `" << script_path << "`\n";
        return 2;
    }
    std::string stylesheet;
    if (!stylesheet_path.empty() && !read_file(stylesheet_path, stylesheet)) {
        std::cerr << "tessera_preview: cannot read `" << stylesheet_path << "`\n";
        return 2;
    }

    std::string device_error;
    std::unique_ptr<rhi::Device> device = create_device(backend, device_error);
    if (device == nullptr) {
        std::cerr << "tessera_preview: " << device_error << "\n";
        return 2;
    }

    std::unique_ptr<cli::PreviewTextStack> text;
    if (!font_paths.empty()) {
        std::vector<std::string> font_files;
        std::vector<std::span<const std::uint8_t>> font_bytes;
        for (const std::string& path : font_paths) {
            std::string bytes;
            if (!read_file(path, bytes)) {
                std::cerr << "tessera_preview: cannot read `" << path << "`\n";
                return 2;
            }
            font_files.push_back(std::move(bytes));
        }
        for (const auto& bytes : font_files) {
            font_bytes.emplace_back(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                    bytes.size());
        }
        auto stack = cli::PreviewTextStack::create_stack(font_bytes, *device);
        if (!stack) {
            std::cerr << "tessera_preview: the font is unusable: " << stack.error().message << "\n";
            return 2;
        }
        text = std::move(*stack);
    }

    cli::ScenePreviewOptions options;
    options.file = project_file.empty() ? std::string_view(input) : std::string_view(project_file);
    options.salt = salt;
    options.width = width;
    options.height = height;
    options.dpi_scale = dpi;
    if (!stylesheet.empty()) {
        options.stylesheet = stylesheet;
    }

    rhi::PipelineDesc pipeline =
        cli::scene_frame_pipeline_desc(rhi::TextureFormat::R8G8B8A8Unorm, 1);
#if defined(TESSERA_SCENE_FRAME_HAS_VULKAN)
    if (device->backend() == rhi::Backend::Vulkan) {
        pipeline = tessera::rendering::vulkan::batched2d_pipeline_desc(
            rhi::TextureFormat::R8G8B8A8Unorm, 1);
    }
#endif

    const auto scaled = [dpi](float logical) {
        return static_cast<std::uint32_t>(std::ceil(logical * dpi));
    };
    const rhi::Extent2D extent{scaled(width), scaled(height)};

    // The project input is taken after every move of `loaded` above, so its spans view the
    // strings at their final addresses; single-file mode keeps the text path unchanged.
    const cli::CaptureRunResult run =
        project_mode ? cli::capture_scene_run(loaded->input(), options, component, *device, extent,
                                              pipeline, text.get(), script, times)
                     : cli::capture_scene_run(source, options, component, *device, extent, pipeline,
                                              text.get(), script, times);
    if (!run.built) {
        std::cerr << "tessera_preview: " << run.error << "\n";
        if (project_mode) {
            // The whole-project diagnostics document, in the compiler's own spelling: the
            // failing file is named there, which a single-file failure line cannot know.
            std::cerr << cli::diagnose_project(loaded->input());
        } else if (!source.empty()) {
            std::cerr << cli::scene_failure_text(source, input, {});
        }
        return 1;
    }
    if (!run.error.empty()) {
        std::cerr << "tessera_preview: " << run.error << "\n";
        return 2;
    }

    for (std::size_t i = 0; i < run.clicks.size(); ++i) {
        const cli::PreviewClickResult& click = run.clicks[i];
        std::cout << "tessera_preview: click " << i << " found=" << (click.found ? 1 : 0)
                  << " dispatched=" << (click.dispatched ? 1 : 0) << "\n";
    }
    bool dump_failed = false;
    for (std::size_t i = 0; i < run.frames.size(); ++i) {
        if (dump_commands) {
            std::cout << "tessera_preview: frame " << i << " draws=" << run.draw_calls[i] << "\n";
        }
        if (backend == "null") {
            continue; // the null backend records commands; it has no pixels to write
        }
        bool frame_ok = true;
        const std::string path = frame_path(output, output_dir, i, frame_ok);
        if (!frame_ok) {
            std::cerr << "tessera_preview: several --times need --png-dir or a %d pattern in "
                         "--png\n";
            return 2;
        }
        if (const int code = write_frame(path, run.frames[i]); code != 0) {
            return code;
        }
        std::cout << "tessera_preview: captured " << path << " (t=" << times[i] << "s)\n";
    }
    if (backend == "null" && !dump_commands) {
        std::cout << "tessera_preview: backend=null recorded " << run.frames.size()
                  << " frame(s); pass --dump-commands for the counters\n";
    }
    (void)dump_failed;
    return 0;
}
