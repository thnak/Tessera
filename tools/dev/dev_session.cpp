// SPDX-License-Identifier: MIT

#include "dev_session.hpp"
#include "diagnose.hpp"
#include "preview_device.hpp"
#include "scene_canvas_motion.hpp"
#include "scene_capture.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/ui/key_code.hpp"
#include "wasm_canvas_support.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <set>

namespace tessera::dev {
namespace {

namespace fs = std::filesystem;
namespace harness = tessera::harness;
namespace ui = tessera::ui;

constexpr double kSettleSeconds = 1.0; // long enough for a transition to finish

std::optional<std::string> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// `window.width` / `window.height` of tessera.json, or 0.
std::pair<float, float> window_size(const fs::path& project) {
    const auto text = read_file(project / "tessera.json");
    if (!text) {
        return {0.0F, 0.0F};
    }
    const auto parsed = harness::parse_json(*text);
    const harness::JsonValue* window =
        parsed && parsed->is_object() ? parsed->find("window") : nullptr;
    const auto read = [&](const char* key) {
        const harness::JsonValue* node =
            window != nullptr && window->is_object() ? window->find(key) : nullptr;
        const auto value = node != nullptr ? node->as_number() : std::nullopt;
        return value && *value > 0.0 && *value < 16384.0 ? static_cast<float>(*value) : 0.0F;
    };
    return {read("width"), read("height")};
}

} // namespace

DevSession::DevSession(DevOptions options)
    : options_(std::move(options)),
      canvas_(std::make_unique<cli::CanvasSceneSession>()) {}

DevSession::~DevSession() {
    canvas_.reset(); // before the host, the font and the services it borrows
    host_.attach(nullptr);
}

std::expected<std::unique_ptr<DevSession>, std::string> DevSession::open(DevOptions options) {
    std::unique_ptr<DevSession> session(new DevSession(std::move(options)));
    DevOptions& opts = session->options_;
    std::error_code error;
    if (!fs::is_directory(opts.project, error)) {
        return std::unexpected("`" + opts.project.generic_string() + "` is not a folder");
    }
    if (opts.program.make_app != nullptr) {
        auto services = AppServices::create(opts.program, opts.project);
        if (!services) {
            return std::unexpected(services.error());
        }
        session->services_ = std::move(*services);
        session->style_ = session->services_->app().style();
        session->host_.attach(session->services_.get());
    }
    if (opts.fonts.empty()) {
        for (const fs::path& font : session->style_.fonts) {
            opts.fonts.push_back(font.is_absolute() ? font : opts.project / font);
        }
    }
    if (opts.fonts.empty() && !opts.default_font.empty()) {
        opts.fonts.push_back(opts.default_font);
    }
    session->device_ = opts.device;
    if (session->device_ == nullptr) {
        std::string device_error;
        session->owned_device_ = cli::create_preview_device(opts.backend, device_error);
        if (session->owned_device_ == nullptr) {
            return std::unexpected(device_error);
        }
        session->device_ = session->owned_device_.get();
    }
    if (!opts.fonts.empty()) {
        std::vector<std::string> files;
        std::vector<std::span<const std::uint8_t>> bytes;
        for (const fs::path& path : opts.fonts) {
            auto data = read_file(path);
            if (!data) {
                return std::unexpected("cannot read the font `" + path.generic_string() + "`");
            }
            files.push_back(std::move(*data));
        }
        for (const std::string& file : files) {
            bytes.emplace_back(reinterpret_cast<const std::uint8_t*>(file.data()), file.size());
        }
        auto stack = cli::PreviewTextStack::create_stack(bytes, *session->device_);
        if (!stack) {
            return std::unexpected("the font is unusable: " + stack.error().message);
        }
        session->text_ = std::move(*stack);
    }
    if (opts.state_dir.empty()) {
        opts.state_dir = opts.project / ".tessera" / "dev-state";
    }
    if (opts.persist && !session->host_.storage().open(opts.state_dir / "storage")) {
        return std::unexpected("cannot create the state directory `" +
                               opts.state_dir.generic_string() + "`");
    }
    session->host_.router().reset({opts.route});
    if (session->services_ != nullptr && session->services_->router() != nullptr) {
        if (opts.route != "/") {
            session->services_->router()->push(opts.route);
        }
        session->services_->pump();
        (void)session->sync_route();
        session->host_.router().reset({session->host_.router().history().back()});
    }
    const auto [width, height] = window_size(opts.project);
    session->width_ = opts.width > 0.0F ? opts.width : (width > 0.0F ? width : 800.0F);
    session->height_ = opts.height > 0.0F ? opts.height : (height > 0.0F ? height : 600.0F);
    session->reload();
    return session;
}

cli::CanvasSessionSource DevSession::source() const {
    cli::CanvasSessionSource source;
    source.width = width_;
    source.height = height_;
    source.dpi_scale = options_.scale;
    source.color_scheme =
        options_.dark ? ui::style::ColorScheme::Dark : ui::style::ColorScheme::Light;
    if (text_ != nullptr) {
        source.measurer = text_->measurer();
    }
    return source;
}

bool DevSession::reload() {
    signature_ = signature();
    build_.clear();
    watched_.clear();
    // The app's sheets first, then the command line's, as an app attaches them.
    std::vector<fs::path> sheets;
    for (const fs::path& sheet : style_.stylesheets) {
        sheets.push_back(sheet.is_absolute() ? sheet : options_.project / sheet);
    }
    sheets.insert(sheets.end(), options_.stylesheets.begin(), options_.stylesheets.end());
    fs::path theme_asset = options_.theme_asset;
    if (theme_asset.empty() && !style_.theme_asset.empty()) {
        theme_asset = style_.theme_asset.is_absolute() ? style_.theme_asset
                                                       : options_.project / style_.theme_asset;
    }
    watched_.insert(watched_.end(), sheets.begin(), sheets.end());
    watched_.insert(watched_.end(), options_.fonts.begin(), options_.fonts.end());
    if (!theme_asset.empty()) {
        watched_.push_back(theme_asset);
    }
    signature_ = signature();

    auto loaded = cli::load_project_folder(options_.project, {}, options_.packages_dir);
    if (!loaded) {
        build_.push_back({"error", loaded.error().code, loaded.error().message});
        return false;
    }
    std::vector<std::pair<std::string, std::string>> attached;
    for (const fs::path& path : sheets) {
        auto text = read_file(path);
        if (!text) {
            build_.push_back({"error", "TESSERA_DEV_FILE",
                              "cannot read the stylesheet `" + path.generic_string() + "`"});
            return false;
        }
        // Named as in the project when it is inside it, so diagnostics point at that file.
        const fs::path relative = path.lexically_relative(options_.project);
        const bool inside = !relative.empty() && *relative.begin() != "..";
        attached.emplace_back((inside ? relative : path).generic_string(), std::move(*text));
    }
    std::vector<cli::ProjectFile> attached_views;
    for (const auto& [path, text] : attached) {
        attached_views.push_back({path, text});
    }
    cli::ProjectInput project = loaded->input();
    project.host_stylesheets = attached_views;

    theme_file_ = theme_asset.generic_string();
    theme_text_ = loaded->theme_text;
    theme_id_ = loaded->theme_id;
    if (!theme_asset.empty()) {
        theme_text_ = read_file(theme_asset).value_or(std::string());
    }
    theme_applied_ = !options_.theme_id.empty() ? options_.theme_id : std::string();
    if (theme_applied_.empty() && services_ != nullptr) {
        theme_applied_ = services_->app().theme_id();
    }
    if (theme_applied_.empty()) {
        theme_applied_ = theme_id_;
    }
    const auto theme = canvas_->set_theme_asset(theme_file_, theme_text_, theme_applied_);
    if (!theme.accepted) {
        build_.push_back({"error", "TESSERA_DEV_THEME", theme.error});
    }

    const DevDiagnostics previous = host_.diagnostics();
    host_.diagnostics().clear();
    cli::CanvasSessionSource from = source();
    from.host = &host_;
    from.salt = loaded->salt;
    const std::string failure = canvas_->start(project, from);
    if (!failure.empty()) {
        host_.diagnostics() = previous;
        build_.push_back({"error", "TESSERA_DEV_COMPILE", failure});
        // The compiler's own document names the file, the line and every other error.
        const auto document = harness::parse_json(cli::diagnose_project(project));
        const harness::JsonValue* list =
            document && document->is_object() ? document->find("diagnostics") : nullptr;
        if (list != nullptr && list->is_array()) {
            for (const harness::JsonValue& item : *list->as_array()) {
                const harness::JsonValue* span = item.is_object() ? item.find("span") : nullptr;
                const auto field = [&](const char* name) {
                    const harness::JsonValue* node = item.is_object() ? item.find(name) : nullptr;
                    if (node == nullptr && span != nullptr && span->is_object()) {
                        node = span->find(name);
                    }
                    if (node == nullptr) {
                        return std::string();
                    }
                    if (const auto text = node->as_string()) {
                        return std::string(*text);
                    }
                    const auto number = node->as_integer();
                    return number ? std::to_string(*number) : std::string();
                };
                build_.push_back({field("severity"), field("code"),
                                  field("file") + ":" + field("line") + ": " + field("message")});
            }
        }
        return false;
    }
    // A sheet of the project that no file imports is usually one the app's C++ attaches.
    std::set<std::string> used;
    for (const cli::SheetUse& sheet : canvas_->used_sheets()) {
        used.insert(sheet.path);
    }
    for (const auto& [path, text] : loaded->owned.stylesheets) {
        if (!used.contains(path) && !path.starts_with("packages/")) {
            build_.push_back({"warning", "TESSERA_DEV_SHEET_UNUSED",
                              "`" + path +
                                  "` is not imported by any source, so it is not "
                                  "applied; if the app's C++ attaches it, pass --stylesheet " +
                                  path});
        }
    }
    settle();
    return true;
}

void DevSession::settle() {
    if (!canvas_->started()) {
        return;
    }
    cli::PreviewSession* preview = canvas_->preview();
    // A route change may itself redirect (`<Navigate>` in an effect); `sync_services` bounds it.
    sync_services();
    if (!options_.live) {
        clock_ += kSettleSeconds;
    }
    (void)canvas_->animate(clock_);
    if (!options_.live && canvas_->animating()) {
        clock_ += kSettleSeconds; // the first tick only starts a transition this input caused
        (void)canvas_->animate(clock_);
    }
    (void)preview->run_animation_handlers();
    preview->flush_persisted();
    for (const std::string& failure : preview->effect_failures()) {
        host_.diagnostics().add("warning", "TESSERA_DEV_EFFECT", failure);
    }
}

namespace {

std::string clicked(const cli::PreviewClickResult& result, DevHost& host) {
    if (!result.found) {
        return "no visible node has that id";
    }
    for (const std::string& handler : result.unrun) {
        host.diagnostics().add("warning", "TESSERA_DEV_UNRUN",
                               "the handler `" + handler + "` could not run in the interpreter");
    }
    return result.dispatched ? std::string() : "the press reached no target";
}

} // namespace

std::string DevSession::click(std::uint64_t automation_id) {
    if (!running()) {
        return "no tree is running";
    }
    const cli::PreviewClickResult result = canvas_->preview()->click(automation_id);
    settle();
    return clicked(result, host_);
}

std::string DevSession::click_at(float x, float y) {
    if (!running()) {
        return "no tree is running";
    }
    (void)canvas_->pointer(cli::PreviewInput::Kind::PointerMove, x, y);
    (void)canvas_->pointer(cli::PreviewInput::Kind::PointerDown, x, y);
    const auto up = canvas_->pointer(cli::PreviewInput::Kind::PointerUp, x, y);
    cli::PreviewClickResult result;
    result.found = true;
    result.dispatched = up.dispatched;
    result.unrun = up.unrun;
    settle();
    return clicked(result, host_);
}

std::string DevSession::click_text(std::string_view text) {
    const auto tree = snapshot();
    if (!tree) {
        return tree.error();
    }
    for (const auto& node : tree->nodes) {
        if (node.visible && (node.text == text || node.name == text)) {
            return click_at(node.bounds.x + node.bounds.width / 2.0F,
                            node.bounds.y + node.bounds.height / 2.0F);
        }
    }
    return "no visible node shows `" + std::string(text) + "`";
}

std::string DevSession::type(std::string_view text) {
    if (!running()) {
        return "no tree is running";
    }
    if (!canvas_->preview()->focused_text_field().focused) {
        return "no text field has focus; click one first";
    }
    (void)canvas_->text(cli::PreviewInput::Kind::Text, text);
    settle();
    return {};
}

std::string DevSession::key(std::string_view name, std::uint32_t modifiers) {
    if (!running()) {
        return "no tree is running";
    }
    const std::uint32_t code = cli::key_code_from_name(name);
    if (code == 0) {
        return "unknown key `" + std::string(name) + "` (use KeyboardEvent.key names)";
    }
    (void)canvas_->key(cli::PreviewInput::Kind::KeyDown, code, modifiers, false);
    (void)canvas_->key(cli::PreviewInput::Kind::KeyUp, code, modifiers, false);
    settle();
    return {};
}

std::string DevSession::navigate(std::string_view path) {
    if (!running()) {
        return "no tree is running";
    }
    if (host_.router().patterns().empty()) {
        return "this program has no `<Routes>` the interpreter can see";
    }
    if (services_ != nullptr && services_->router() != nullptr) {
        services_->router()->push(path);
    } else {
        host_.router().push(path);
    }
    canvas_->preview()->refresh();
    settle();
    return {};
}

std::string DevSession::back() {
    if (!running() || host_.router().history().size() < 2) {
        return "already at the root of the history";
    }
    if (services_ != nullptr && services_->router() != nullptr) {
        services_->router()->back();
    } else {
        (void)host_.router().back();
    }
    canvas_->preview()->refresh();
    settle();
    return {};
}

std::string DevSession::advance(std::uint64_t milliseconds) {
    if (!running()) {
        return "no tree is running";
    }
    if (milliseconds > 600'000) {
        return "advance at most 600000 ms at once";
    }
    if (services_ != nullptr) {
        services_->advance(static_cast<double>(milliseconds) / 1000.0);
    }
    canvas_->preview()->advance(milliseconds);
    clock_ += static_cast<double>(milliseconds) / 1000.0;
    settle();
    return {};
}

std::string DevSession::resize(float width, float height, float scale) {
    const auto bad = [](float value) {
        return !std::isfinite(value) || value < 1.0F || value > 8192.0F;
    };
    if (bad(width) || bad(height) || !std::isfinite(scale) || scale <= 0.0F || scale > 4.0F) {
        return "width and height are 1 to 8192, scale above 0 and at most 4";
    }
    width_ = width;
    height_ = height;
    options_.scale = scale;
    (void)canvas_->set_viewport(width_, height_, scale);
    settle();
    return {};
}

bool DevSession::set_scheme(bool dark) {
    options_.dark = dark;
    return reload();
}

bool DevSession::set_theme(std::string id) {
    options_.theme_id = std::move(id);
    return reload();
}

std::expected<ui::automation::UiSnapshot, std::string> DevSession::snapshot() const {
    const ui::Node* root = canvas_->root();
    if (root == nullptr) {
        return std::unexpected("no tree is running");
    }
    auto snapshot = ui::automation::snapshot_scene(*root);
    if (!snapshot) {
        return std::unexpected("the tree cannot be snapshotted");
    }
    return std::move(*snapshot);
}

std::string DevSession::screenshot(const fs::path& path) {
    if (!running()) {
        return "no tree is running";
    }
    const auto scaled = [this](float logical) {
        return static_cast<std::uint32_t>(std::ceil(logical * options_.scale));
    };
    cli::SceneFrame frame;
    std::size_t draw_calls = 0;
    std::string error;
    if (!cli::capture_session_frame(*canvas_, *device_, {scaled(width_), scaled(height_)},
                                    cli::preview_pipeline(*device_), text_.get(), clock_, frame,
                                    draw_calls, error)) {
        return error;
    }
    harness::RgbaImage image;
    image.width = frame.width;
    image.height = frame.height;
    image.rgba = std::move(frame.rgba);
    const auto encoded = harness::encode_png(image);
    if (!encoded) {
        return encoded.error().message;
    }
    std::error_code ignored;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ignored);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(encoded->data(), static_cast<std::streamsize>(encoded->size()));
    return out ? std::string() : "cannot write `" + path.generic_string() + "`";
}

std::vector<DevDiagnostic> DevSession::diagnostics() const {
    std::vector<DevDiagnostic> out = build_;
    for (const cli::PreviewCssDiagnostic& css : canvas_->css_diagnostics()) {
        out.push_back({css.warning ? "warning" : "error", css.code,
                       css.file + ":" + std::to_string(css.line) + ": " + css.message});
    }
    const auto& runtime = host_.diagnostics().entries();
    out.insert(out.end(), runtime.begin(), runtime.end());
    return out;
}

} // namespace tessera::dev
