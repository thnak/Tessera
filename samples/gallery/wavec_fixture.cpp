// SPDX-License-Identifier: MIT

#include "wavec_fixture.hpp"

#include <algorithm>
#include <iostream>

namespace wavec {

int failures = 0;

namespace {

// What the last `FixtureBase::focused()` saw, printed with a failure so a focus check says where
// focus was.
std::string last_focus = "<none read>";

std::string describe(const ui::Node* node) {
    if (node == nullptr) {
        return "<no focus>";
    }
    return std::string(node->role()) + " '" + aria(*node, "aria-label") + "' ." +
           std::string(node->class_name());
}

} // namespace

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "  [focus: " << last_focus << "]\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

bool has_class(const ui::Node& node, std::string_view name) {
    std::string_view rest = node.class_name();
    while (!rest.empty()) {
        const std::size_t end = rest.find(' ');
        if (rest.substr(0, end) == name) {
            return true;
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    return false;
}

bool is_within(const ui::Node* node, const ui::Node* ancestor) {
    for (; node != nullptr; node = node->parent()) {
        if (node == ancestor) {
            return true;
        }
    }
    return false;
}

bool FixtureBase::start(ui::Node& root, ui::UpdateScheduler& scheduler, float height) {
    root_ = &root;
    resources_ = gallery::load_resources();
    if (!resources_) {
        return false;
    }
    gallery::Args args;
    classes_ = gallery::root_classes(args);
    root.set_class_name(classes_);
    tessera::app::HostConfig config;
    config.width = 800.0f;
    config.height = height;
    host_ = std::make_unique<tessera::app::AppHost>(root, gallery::make_sheet(*resources_), loop_,
                                                    config);
    host_->register_embedded_theme(resources_->theme_blob);
    if (!host_->set_theme(args.theme)) {
        std::cerr << "wavec: unknown theme\n";
        host_.reset();
        return false;
    }
    behavior_host_.set_app_host(host_.get());
    host_->set_update_scheduler(&scheduler);
    host_->attach_input_router(pump_.router());
    pump_.set_input_filter(
        [](void* user, ui::Node&, const ui::InputEvent& event) {
            return static_cast<tessera::app::AppHost*>(user)->handle_overlay_input(event);
        },
        host_.get());
    return true;
}

void FixtureBase::frame(double dt) {
    now_ += dt;
    clock_.advance(dt);
    behavior_host_.tick(now_);
    // What the window loop does every frame: `focusTrap` scopes (the modal content) follow the
    // tree, so opening one moves focus in and closing it restores focus.
    ui::FocusManager& focus = pump_.router().focus_manager();
    focus.set_root(*root_);
    focus.sync_focus_trap(*root_);
    (void)host_->begin_frame(dt, 1.0);
    host_->end_frame();
}

void FixtureBase::advance(double seconds) {
    constexpr double kStep = 1.0 / 60.0;
    double remaining = seconds;
    while (remaining > 1e-9) {
        const double step = remaining < kStep ? remaining : kStep;
        frame(step);
        remaining -= step;
    }
}

void FixtureBase::pump() {
    (void)pump_.pump(*root_, loop_);
    // The first frame applies the handler's state change (the overlay binding records its request),
    // the second mounts or removes what that decided, and the third is the first to see the new
    // focus trap, which is when focus moves in or is restored.
    frame(0.0);
    frame(0.0);
    frame(0.0);
}

ui::InputEvent FixtureBase::pointer(ui::InputEventType type, float x, float y) const {
    ui::InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 0;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button =
        type == ui::InputEventType::PointerMove ? ui::PointerButton::None : ui::PointerButton::Left;
    event.is_primary = true;
    event.timestamp_s = now_;
    return event;
}

void FixtureBase::key(ui::KeyCode code, ui::Modifier modifiers) {
    ui::InputEvent down;
    down.type = ui::InputEventType::KeyDown;
    down.key = code;
    down.modifiers = modifiers;
    down.timestamp_s = now_;
    ui::InputEvent up = down;
    up.type = ui::InputEventType::KeyUp;
    (void)pump_.queue().push(down);
    (void)pump_.queue().push(up);
    pump();
}

void FixtureBase::text(std::uint32_t codepoint) {
    ui::InputEvent event;
    event.type = ui::InputEventType::Text;
    event.text_codepoint = codepoint;
    event.timestamp_s = now_;
    (void)pump_.queue().push(event);
    pump();
}

void FixtureBase::edit_text(std::string_view committed) {
    ui::InputEvent event;
    event.type = ui::InputEventType::EditText;
    const std::size_t size = std::min(committed.size(), event.text.size());
    std::copy_n(committed.data(), size, event.text.begin());
    event.text_size = static_cast<std::uint32_t>(size);
    event.timestamp_s = now_;
    (void)pump_.queue().push(event);
    pump();
}

void FixtureBase::hover_at(float x, float y) {
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerMove, x, y));
    pump();
}

void FixtureBase::hover(ui::Node& node) {
    const tessera::rendering::rhi::Rect box = node.world_bounds();
    hover_at(box.x + box.width * 0.5f, box.y + box.height * 0.5f);
}

void FixtureBase::drag_files(float x, float y) {
    (void)pump_.queue().push(pointer(ui::InputEventType::FileDragMove, x, y));
    pump();
}

void FixtureBase::drop_files(float x, float y, std::initializer_list<std::string_view> paths) {
    ui::FileList files;
    for (const std::string_view path : paths) {
        ui::add_dropped_path(files, path);
    }
    ui::InputEvent event = pointer(ui::InputEventType::FileDrop, x, y);
    event.device_id = pump_.queue().stage_files(std::move(files));
    (void)pump_.queue().push(event);
    pump();
}

void FixtureBase::press_at(float x, float y) {
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerMove, x, y));
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerDown, x, y));
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerUp, x, y));
    pump();
}

void FixtureBase::secondary_press_at(float x, float y) {
    for (const ui::InputEventType type :
         {ui::InputEventType::PointerMove, ui::InputEventType::PointerDown,
          ui::InputEventType::PointerUp}) {
        ui::InputEvent event = pointer(type, x, y);
        if (type != ui::InputEventType::PointerMove) {
            event.button = ui::PointerButton::Right;
        }
        (void)pump_.queue().push(event);
    }
    pump();
}

void FixtureBase::drag(float from_x, float from_y, float to_x, float to_y) {
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerMove, from_x, from_y));
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerDown, from_x, from_y));
    pump();
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerMove, to_x, to_y));
    (void)pump_.queue().push(pointer(ui::InputEventType::PointerUp, to_x, to_y));
    pump();
}

void FixtureBase::click_at(float x, float y) {
    press_at(x, y);
}

void FixtureBase::click(ui::Node& node) {
    const tessera::rendering::rhi::Rect box = node.world_bounds();
    press_at(box.x + box.width * 0.5f, box.y + box.height * 0.5f);
}

ui::Node* FixtureBase::focused() {
    ui::Node* node = pump_.router().focus_manager().focused();
    last_focus = describe(node);
    return node;
}

void FixtureBase::focus(ui::Node& node) {
    pump_.router().focus_manager().request_focus(&node);
    frame(0.0);
}

namespace {

void walk(ui::Node& node, const std::function<bool(const ui::Node&)>& predicate,
          std::vector<ui::Node*>& out, bool first_only) {
    if (first_only && !out.empty()) {
        return;
    }
    if (predicate(node)) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        walk(*child, predicate, out, first_only);
    }
}

} // namespace

std::vector<ui::Node*> FixtureBase::all(const std::function<bool(const ui::Node&)>& predicate,
                                        ui::Node* within) {
    std::vector<ui::Node*> out;
    walk(within != nullptr ? *within : *root_, predicate, out, false);
    return out;
}

ui::Node* FixtureBase::find(const std::function<bool(const ui::Node&)>& predicate,
                            ui::Node* within) {
    std::vector<ui::Node*> out;
    walk(within != nullptr ? *within : *root_, predicate, out, true);
    return out.empty() ? nullptr : out.front();
}

ui::Node* FixtureBase::by_role(std::string_view role, std::string_view label, ui::Node* within) {
    return find(
        [&](const ui::Node& node) {
            return node.role() == role && aria(node, "aria-label") == label;
        },
        within);
}

ui::Node* FixtureBase::by_class(std::string_view name, ui::Node* within) {
    return find([&](const ui::Node& node) { return has_class(node, name); }, within);
}

} // namespace wavec
