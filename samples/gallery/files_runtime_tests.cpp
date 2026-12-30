// SPDX-License-Identifier: MIT

// Headless behavior test of Dropzone and FileInput (docs/specs/components/{Dropzone,FileInput}.md)
// through the generated `FilesPage`: names and states, drag over, drop, the accept list, and the
// file dialog a press or a key opens. Input goes through the real `InputRouter`; the dialog is the
// scripted fake. No GPU.

#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "wavec_fixture.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

namespace ui = wavec::ui;
namespace key = tessera::ui::key;
using wavec::aria;
using wavec::check;
using wavec::has_class;
using Fixture = wavec::PageFixture<gallery::FilesPage>;

bool shows(Fixture& f, std::string_view text) {
    return f.find([&](const ui::Node& n) {
        return n.paint_data().has_value() && n.paint_data()->text == text;
    }) != nullptr;
}

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

// The centre of the named button, or a point outside the page with a failure recorded.
Point centre(Fixture& f, std::string_view name) {
    ui::Node* const node = f.by_role("button", name);
    check(node != nullptr, "a button named " + std::string(name));
    if (node == nullptr) {
        return {-1.0f, -1.0f};
    }
    const auto box = node->world_bounds();
    return {box.x + box.width / 2.0f, box.y + box.height / 2.0f};
}

// The component root around the named zone, which carries the state classes.
bool root_has(Fixture& f, std::string_view name, std::string_view token) {
    for (ui::Node* node = f.by_role("button", name); node != nullptr; node = node->parent()) {
        if (has_class(*node, token)) {
            return true;
        }
    }
    return false;
}

void test_drop(Fixture& f) {
    const std::string_view zone = "Add photos Browse files";
    const Point at = centre(f, zone);
    check(!root_has(f, zone, "tdzn-over"), "at rest");
    f.drag_files(at.x, at.y);
    check(root_has(f, zone, "tdzn-over"), "files over the area mark it");
    check(shows(f, "Release to add"), "and say what a release does");
    f.drop_files(at.x, at.y, {"/home/a/one.PNG", "/home/a/notes.txt", "/home/a/two.jpg"});
    check(!root_has(f, zone, "tdzn-over"), "a drop ends the mark");
    check(shows(f, "Added: one.PNG, two.jpg"), "the accepted files, in order");
    check(shows(f, "Refused 1"), "the other one is refused");

    const Point locked = centre(f, "Locked Browse files");
    f.drag_files(locked.x, locked.y);
    check(!root_has(f, "Locked Browse files", "tdzn-over"), "a disabled area takes no drag");
    f.drop_files(locked.x, locked.y, {"/home/a/three.png"});
    check(shows(f, "Added: one.PNG, two.jpg"), "and no drop");

    const Point resume = centre(f, "Resume Browse");
    f.drop_files(resume.x, resume.y, {"/home/a/cv.pdf", "/home/a/other.pdf"});
    check(shows(f, "cv.pdf"), "FileInput takes a drop and shows the first file");
    check(!shows(f, "other.pdf"), "and only the first");
}

void test_dialog(Fixture& f) {
    auto& dialogs = f.file_dialogs();
    const Point at = centre(f, "Add photos Browse files");
    f.click_at(at.x, at.y);
    check(dialogs.showing() && dialogs.requests.size() == 1, "a press opens the dialog");
    if (dialogs.requests.empty()) {
        return;
    }
    check(dialogs.requests.back().multiple && dialogs.requests.back().title == "Add photos" &&
              dialogs.requests.back().accept == "png,jpg,jpeg",
          "with the component's options");
    f.click_at(at.x, at.y);
    check(dialogs.requests.size() == 1, "no second dialog while one is up");
    check(dialogs.choose({"/home/b/cat.png", "/home/b/dog.png"}), "the user picks");
    f.frame();
    check(shows(f, "Added: cat.png, dog.png"), "the chosen files are reported");

    // The keyboard is the way to what a drop does.
    ui::Node* const zone = f.by_role("button", "Add photos Browse files");
    if (zone != nullptr) {
        f.focus(*zone);
        f.key(key::kEnter);
    }
    check(dialogs.requests.size() == 2, "Enter opens it again");
    check(dialogs.choose({}), "a cancel");
    f.frame();
    check(shows(f, "Added: cat.png, dog.png"), "changes nothing");

    const Point resume = centre(f, "Resume Browse");
    f.click_at(resume.x, resume.y);
    check(dialogs.requests.size() == 3 && !dialogs.requests.back().multiple &&
              dialogs.requests.back().accept == "pdf",
          "FileInput opens a single-file dialog");
    check(dialogs.choose({"/home/b/new.pdf"}), "picks");
    f.frame();
    check(shows(f, "new.pdf"), "and shows the name");

    const Point locked = centre(f, "Locked Browse files");
    f.click_at(locked.x, locked.y);
    check(dialogs.requests.size() == 3, "a disabled area opens nothing");

    dialogs.available = false;
    f.click_at(at.x, at.y);
    check(shows(f, "Could not choose a file"), "no dialog on this platform is said in text");
}

} // namespace

int main() {
    {
        Fixture f(1000.0f);
        check(f.ok(), "the page mounts");
        if (f.ok()) {
            test_drop(f);
            test_dialog(f);
        }
    }
    if (wavec::failures != 0) {
        std::cerr << wavec::failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
