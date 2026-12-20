// SPDX-License-Identifier: MIT
//
// End-to-end Windows Telex (issue #1894): a visible Tessera window with the generated Demo's
// TextInput, the system Vietnamese Telex keyboard activated for the UI thread, and real keystrokes
// from SendInput. Proves the keyboard composes through the window's TSF text store into the field:
// the committed value is the accented word, with no stray preedit letters. It needs an interactive
// desktop, so it only runs when TESSERA_TELEX_E2E=1; otherwise (and on a machine without the
// Vietnamese keyboard) it reports "skipped".

#include "Demo.hpp"
#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <msctf.h>
#include <windows.h>
#endif

#include <array>
#include <chrono>
#include <string>
#include <string_view>
#include <thread>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

Node* find_kind(Node& node, std::string_view kind) {
    if (node.element_kind() == kind) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_kind(*child, kind)) {
            return found;
        }
    }
    return nullptr;
}

InputEvent pointer(InputEventType type, float x, float y) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.button = tessera::ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

#ifdef _WIN32
bool activate_vietnamese_keyboard() {
    ITfInputProcessorProfileMgr* manager = nullptr;
    if (FAILED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                IID_ITfInputProcessorProfileMgr,
                                reinterpret_cast<void**>(&manager)))) {
        return false;
    }
    IEnumTfInputProcessorProfiles* profiles = nullptr;
    bool activated = false;
    if (SUCCEEDED(manager->EnumProfiles(0x042A, &profiles))) {
        TF_INPUTPROCESSORPROFILE profile{};
        ULONG fetched = 0;
        while (!activated && profiles->Next(1, &profile, &fetched) == S_OK && fetched == 1) {
            if ((profile.dwFlags & TF_IPP_FLAG_ENABLED) != 0 &&
                profile.catid == GUID_TFCAT_TIP_KEYBOARD) {
                activated = SUCCEEDED(manager->ActivateProfile(
                    profile.dwProfileType, profile.langid, profile.clsid, profile.guidProfile,
                    profile.hkl, TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE));
            }
        }
        profiles->Release();
    }
    manager->Release();
    return activated;
}

void type_key(tessera::app::WindowHost& host, WORD key) {
    INPUT keys[2]{};
    keys[0].type = INPUT_KEYBOARD;
    keys[0].ki.wVk = key;
    keys[1] = keys[0];
    keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, keys, sizeof(INPUT));
    for (int i = 0; i < 12; ++i) {
        (void)host.run(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
#endif

} // namespace

int main() {
#ifndef _WIN32
    tessera::testing::out() << "app_window_ime_telex: skipped (Windows only)\n";
    return 0;
#else
    char enabled[8] = {};
    const DWORD length = GetEnvironmentVariableA("TESSERA_TELEX_E2E", enabled, sizeof(enabled));
    if (length != 1 || std::string_view(enabled) != "1") {
        tessera::testing::out() << "app_window_ime_telex: skipped (set TESSERA_TELEX_E2E=1)\n";
        return 0;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Node root(900);
    demo::Demo demo;
    demo.build(root);
    demo.mount();
    tessera::ui::UpdateScheduler scheduler;
    demo.attach_scheduler(scheduler);

    tessera::app::WindowOptions options;
    options.title = "Tessera Telex e2e";
    options.width = 360;
    options.height = 260;
    options.visible = true;
    options.font_path = TESSERA_TEST_FONT;
    tessera::app::WindowHost host(root, compile_stylesheet(R"(
View { padding: 16px; background-color: #1e293b; }
Text { font-size: 14px; color: #e2e8f0; margin-bottom: 6px; }
Button { width: 100px; height: 30px; margin-bottom: 8px; background-color: #2563eb; }
TextInput { width: 180px; height: 28px; background-color: #0f172a; }
)"),
                                  options, &scheduler);
    if (!host.available()) {
        tessera::testing::out() << "app_window_ime_telex: skipped (no window backend)\n";
        return 0;
    }
    (void)host.run(3);
    Node* input = find_kind(root, "TextInput");
    if (input == nullptr) {
        tessera::testing::err() << "app_window_ime_telex: no TextInput\n";
        return 1;
    }
    if (!activate_vietnamese_keyboard()) {
        tessera::testing::out() << "app_window_ime_telex: skipped (no Vietnamese keyboard)\n";
        return 0;
    }
    const auto box = input->world_bounds();
    host.post_input(pointer(InputEventType::PointerDown, box.x + 8.0f, box.y + 8.0f));
    host.post_input(pointer(InputEventType::PointerUp, box.x + 8.0f, box.y + 8.0f));
    (void)host.run(3);

    for (const WORD key : std::array<WORD, 7>{'V', 'I', 'E', 'E', 'T', 'S', VK_SPACE}) {
        type_key(host, key);
    }
    (void)host.run(3);
    const std::string expected = "vi\xE1\xBA\xBFt "; // "viết " (ê plus sắc is U+1EBF)
    tessera::testing::out() << "app_window_ime_telex: field value is [" << demo.name() << "]\n";
    if (demo.name() != expected) {
        tessera::testing::err() << "app_window_ime_telex: expected the Telex word \"viết \"\n";
        return 1;
    }
    tessera::testing::out() << "app_window_ime_telex: ok\n";
    return 0;
#endif
}
