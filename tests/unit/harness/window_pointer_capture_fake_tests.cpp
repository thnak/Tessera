// SPDX-License-Identifier: MIT
//
// The pointer-capture seam on the fake window (issue #1096,
// include/tessera/hal/pointer_capture.hpp): the request/refusal contract and the resolved mode a
// caller reads from the metrics. A real platform maps the mode onto ClipCursor, XGrabPointer or
// zwp_pointer_constraints_v1; the fake resolves it synchronously. Pure CPU: no OS window.

#include "tessera/testing/err_stream.hpp"
#include "fake_hal.hpp"
#include "tessera/hal/pointer_capture.hpp"

#include <string_view>

namespace {

using namespace tessera;
using harness::testing::FakeWindow;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "window_pointer_capture_fake: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    {
        FakeWindow window;
        expect(window.supports_pointer_capture(), "the fake supports capture by default");
        expect(window.metrics().pointer_capture == hal::PointerCaptureMode::None,
               "a fresh window is not captured");
    }
    {
        FakeWindow window;
        expect(window.set_pointer_capture(hal::PointerCaptureMode::Confine), "confine honored");
        expect(window.metrics().pointer_capture == hal::PointerCaptureMode::Confine,
               "confine is reported as the resolved mode");
        expect(window.set_pointer_capture(hal::PointerCaptureMode::Lock), "lock honored");
        expect(window.metrics().pointer_capture == hal::PointerCaptureMode::Lock,
               "lock replaces confine");
        expect(window.set_pointer_capture(hal::PointerCaptureMode::None), "release honored");
        expect(window.metrics().pointer_capture == hal::PointerCaptureMode::None,
               "None releases the capture");
    }
    {
        FakeWindow window;
        window.set_pointer_capture_supported(false);
        expect(!window.supports_pointer_capture(), "the scripted capability is reported");
        expect(!window.set_pointer_capture(hal::PointerCaptureMode::Lock),
               "a refusal returns false");
        expect(window.metrics().pointer_capture == hal::PointerCaptureMode::None,
               "a refusal leaves the pointer as it was");
    }
    expect(hal::to_string(hal::PointerCaptureMode::Confine) == std::string_view("confine"),
           "to_string names confine");
    expect(hal::to_string(hal::PointerCaptureMode::Lock) == std::string_view("lock"),
           "to_string names lock");
    expect(hal::to_string(hal::PointerCaptureMode::None) == std::string_view("none"),
           "to_string names none");
    return failures == 0 ? 0 : 1;
}
