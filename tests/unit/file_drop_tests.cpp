// SPDX-License-Identifier: MIT
//
// Files dragged in from the operating system (docs/specs/drag-and-drop-v1.md section 9): the
// `text/uri-list` reader and its bounds, the queue's side slots, the drag session's targeting and
// the `drop_target` behavior's callbacks, all from injected input events. No window, no file I/O.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/drop_target.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace behavior = tessera::ui::behavior;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void test_uri_list() {
    const ui::FileList list = ui::parse_uri_list("# a comment\r\n"
                                                 "file:///home/a/one%20two.txt\r\n"
                                                 "file://localhost/tmp/b.png\r\n"
                                                 "file:/c.bin\n"
                                                 "http://example.com/x\r\n"
                                                 "file://otherhost/share/y\r\n"
                                                 "file:///bad%zz\r\n"
                                                 "file:///truncated%2\r\n"
                                                 "file:///nul%00byte\r\n"
                                                 "file:relative/path\r\n");
    check(list.paths == std::vector<std::string>{"/home/a/one two.txt", "/tmp/b.png", "/c.bin"},
          "local file URIs are decoded");
    check(list.rejected == 6, "remote, malformed and relative URIs are rejected");
    check(ui::parse_uri_list(std::string("file:///a\r\n\0", 12)).paths.size() == 1,
          "a NUL terminator is not part of the last path");
    check(ui::parse_uri_list("").empty(), "an empty payload is an empty list");
    const std::string huge(ui::kMaxUriListBytes + 1, 'a');
    check(ui::parse_uri_list(huge).rejected == 1, "an over-long payload is refused whole");
}

void test_bounds() {
    ui::FileList list;
    for (std::size_t i = 0; i < ui::kMaxDropFiles + 3; ++i) {
        ui::add_dropped_path(list, "/f" + std::to_string(i));
    }
    check(list.paths.size() == ui::kMaxDropFiles && list.rejected == 3, "the count is bounded");
    ui::FileList other;
    ui::add_dropped_path(other, "/" + std::string(ui::kMaxDropPathBytes, 'a'));
    ui::add_dropped_path(other, "relative");
    ui::add_dropped_path(other, "/line\nbreak");
    ui::add_dropped_path(other, "");
    check(other.paths.empty() && other.rejected == 4, "length, shape and characters are checked");
    ui::add_dropped_path(other, "C:\\Users\\a.txt");
    ui::add_dropped_path(other, "\\\\server\\share\\a.txt");
    check(other.paths.size() == 2, "drive and UNC paths are absolute");
    check(ui::dropped_file_name("C:\\Users\\a.txt") == "a.txt" &&
              ui::dropped_file_name("/x/y.z") == "y.z",
          "the name is the last component");
}

void test_accept() {
    check(ui::accept_extensions(" png, .JPG,image/*,") == std::vector<std::string>{".png", ".jpg"},
          "accept: extensions in lower case, a MIME type skipped");
    ui::FileList list;
    for (const char* path : {"/a/one.PNG", "/a/two.jpg", "/a/three.gif", "/a/.png", "/a.png/x"}) {
        ui::add_dropped_path(list, path);
    }
    ui::FileList any = list;
    ui::filter_by_accept(any, "image/*");
    check(any.paths.size() == 5 && any.rejected == 0, "accept: no extension keeps everything");
    ui::filter_by_accept(list, "png,jpg");
    check(list.paths.size() == 2 && list.rejected == 3, "accept: the others are refused");
}

void test_queue_slots() {
    ui::InputQueue queue;
    ui::FileList one;
    one.paths = {"/a"};
    const std::uint32_t token = queue.stage_files(one);
    check(token != 0 && queue.take_files(token).paths.size() == 1, "files come back once");
    check(queue.take_files(token).empty(), "a token is taken only once");
    check(queue.take_files(0).empty() && queue.take_files(12345).empty(), "unknown tokens");
    const std::uint32_t old = queue.stage_files(one);
    for (std::size_t i = 0; i < ui::InputQueue::kFileSlots; ++i) {
        (void)queue.stage_files(one);
    }
    check(queue.take_files(old).empty(), "only the last drops are kept");
}

// Two 100x100 boxes side by side: a file target on the left, a disabled one on the right.
struct Zones {
    Zones() {
        root.set_bounds({0, 0, 400, 100});
        left = &root.add_child(std::make_unique<ui::Node>(1));
        left->set_bounds({0, 0, 100, 100});
        right = &root.add_child(std::make_unique<ui::Node>(2));
        right->set_bounds({100, 0, 100, 100});
    }

    void attach(behavior::DropTargetBehavior& target, ui::Node& node, bool disabled,
                bool files = true) {
        ui::Node* nodes[] = {&node};
        const behavior::Services services{&pump.router()};
        std::vector<behavior::ArgValue> args{behavior::make_arg("g"), behavior::make_arg(disabled),
                                             behavior::make_arg(""), behavior::make_handler_arg(1)};
        if (files) {
            for (std::uint32_t handler = 2; handler <= 5; ++handler) {
                args.push_back(behavior::make_handler_arg(handler));
            }
        }
        target.attach(behavior::Targets{nodes}, services, behavior::ArgsView{args});
    }

    void send(ui::InputEventType type, float x, float y, std::vector<std::string> paths = {}) {
        ui::InputEvent event;
        event.type = type;
        event.x = x;
        event.y = y;
        if (type == ui::InputEventType::FileDrop) {
            ui::FileList files;
            for (const std::string& path : paths) {
                ui::add_dropped_path(files, path);
            }
            event.device_id = pump.queue().stage_files(std::move(files));
        }
        (void)pump.queue().push(event);
        (void)pump.pump(root, loop);
    }

    // The handler ids the fired bindings map to, with each payload printed.
    std::string calls(const behavior::DropTargetBehavior& target) const {
        std::string out;
        for (const ui::BindingId id : pump.fired_accelerators()) {
            const std::uint32_t handler = target.handler_for_binding(id);
            if (handler == 0) {
                continue;
            }
            out += std::to_string(handler);
            const behavior::CallbackPayload payload = target.payload_for_binding(id);
            for (std::size_t i = 0; i < payload.count; ++i) {
                const behavior::OutputValue& value = payload.values[i];
                out += ',';
                out += value.kind == behavior::OutputValue::Kind::String
                           ? std::string(value.text)
                           : std::to_string(static_cast<int>(value.number));
            }
            out += ';';
        }
        return out;
    }

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    ui::InputPump pump;
    ui::Node root{100};
    ui::Node* left = nullptr;
    ui::Node* right = nullptr;
};

bool over(const behavior::DropTargetBehavior& target) {
    return target.outputs()[0].boolean;
}

void refresh(behavior::DropTargetBehavior& target) {
    const std::vector<behavior::ArgValue> args{
        behavior::make_arg("g"),       behavior::make_arg(false),     behavior::make_arg(""),
        behavior::make_handler_arg(1), behavior::make_handler_arg(2), behavior::make_handler_arg(3),
        behavior::make_handler_arg(4), behavior::make_handler_arg(5)};
    target.update(behavior::ArgsView{args});
}

void test_session() {
    Zones zones;
    behavior::DropTargetBehavior target;
    behavior::DropTargetBehavior disabled;
    zones.attach(target, *zones.left, false);
    zones.attach(disabled, *zones.right, true);

    zones.send(ui::InputEventType::FileDragMove, 50, 50);
    check(zones.calls(target) == "4;", "the first move enters");
    refresh(target);
    check(over(target), "the target reports over");
    zones.send(ui::InputEventType::FileDragMove, 60, 50);
    check(zones.calls(target).empty(), "moving inside says nothing");
    zones.send(ui::InputEventType::FileDragMove, 150, 50);
    check(zones.calls(target) == "5;", "a disabled target is not entered and the other is left");
    zones.send(ui::InputEventType::FileDragMove, 50, 50);
    zones.send(ui::InputEventType::FileDragLeave, 0, 0);
    check(zones.calls(target) == "5;", "leaving the window leaves the target");
    refresh(target);
    check(!over(target) && !zones.pump.router().drag().files_over(), "the session ended");

    zones.send(ui::InputEventType::FileDrop, 50, 50, {"/a/x.txt", "/b/y.png", "nope"});
    check(zones.calls(target) == "4;2,/a/x.txt,x.txt,0,2;2,/b/y.png,y.png,1,2;3,1;",
          "a drop enters, reports each file and then the rejected count");
    refresh(target);
    check(!over(target), "nothing stays over after a drop");

    zones.send(ui::InputEventType::FileDrop, 150, 50, {"/a"});
    check(zones.calls(target).empty() && zones.calls(disabled).empty(),
          "a drop on a disabled target goes nowhere");
    zones.send(ui::InputEventType::FileDrop, 300, 50, {"/a"});
    check(zones.calls(target).empty(), "a drop on nothing goes nowhere");
}

void test_group_only_target_ignores_files() {
    Zones zones;
    behavior::DropTargetBehavior target;
    zones.attach(target, *zones.left, false, false);
    zones.send(ui::InputEventType::FileDrop, 50, 50, {"/a"});
    check(zones.calls(target).empty(), "a target without a file callback takes no files");
}

void test_owner_filter_and_stale_session() {
    Zones zones;
    behavior::DropTargetBehavior target;
    zones.attach(target, *zones.left, false);
    zones.pump.set_file_filter([](std::string_view path) { return !path.ends_with(".exe"); });
    zones.send(ui::InputEventType::FileDrop, 50, 50, {"/a.exe", "/b.txt"});
    check(zones.calls(target) == "4;2,/b.txt,b.txt,0,1;3,1;",
          "the owner's rule rejects a path and it is counted");

    // A backend that lost the leave: a press ends the file drag.
    zones.send(ui::InputEventType::FileDragMove, 50, 50);
    zones.send(ui::InputEventType::PointerDown, 300, 50);
    check(!zones.pump.router().drag().files_over(), "a press ends a stale file drag");
    zones.send(ui::InputEventType::FileDragMove, 50, 50);
    zones.pump.reset();
    check(!zones.pump.router().drag().files_over(), "reset drops the file drag");
}

// Removing the target during a file drag leaves no dangling session.
void test_detach_while_over() {
    Zones zones;
    auto target = std::make_unique<behavior::DropTargetBehavior>();
    zones.attach(*target, *zones.left, false);
    zones.send(ui::InputEventType::FileDragMove, 50, 50);
    target.reset();
    check(zones.pump.router().drag().over() == nullptr, "a removed target is forgotten");
    zones.send(ui::InputEventType::FileDragMove, 55, 50);
    zones.send(ui::InputEventType::FileDrop, 50, 50, {"/a"});
    check(zones.pump.fired_accelerators().empty(), "and takes nothing");
}

} // namespace

int main() {
    test_uri_list();
    test_bounds();
    test_accept();
    test_queue_slots();
    test_session();
    test_group_only_target_ignores_files();
    test_owner_filter_and_stale_session();
    test_detach_while_over();
    return failures == 0 ? 0 : 1;
}
