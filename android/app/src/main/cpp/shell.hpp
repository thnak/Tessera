// SPDX-License-Identifier: MIT
//
// The shell instance the Android JNI bridges share (issue #189).
//
// Why this header exists: `jni_bridge.cpp` owns the surface, metrics, touch and IME seams, and
// `a11y_bridge.cpp` owns the accessibility seam. Both need the same `Shell`, and neither may
// include the other's translation unit. The type is one struct of borrowed handles, so it lives
// here rather than being duplicated or reached through a getter.

#pragma once

#include "android_motion_translation.hpp"
#include "android_selection_gesture.hpp"
#include "scene.hpp"
#include "shell_services.hpp"
#include "tessera/app/window.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/ui/accessibility/snapshot_provider.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/freetype_metrics.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <android/native_window.h>
#include <atomic>
#include <jni.h>
#include <memory>
#include <thread>

namespace tessera::android_shell {

// One shell instance: the scene, the host, the window it owns, and the accessibility provider the
// platform's UI thread queries. It is created when the Java view is created and destroyed when the
// view is destroyed, so its lifetime is the view's.
struct Shell {
    std::unique_ptr<ShellScene> scene;
    std::unique_ptr<tessera::app::WindowHost> host;
    tessera::hal::Window* window = nullptr;
    ANativeWindow* native_window = nullptr;
    float dpi_scale = 1.0f;
    // The gesture state the Java motion translation needs: the pointer id is fixed at DOWN because
    // Android renumbers indices as fingers lift.
    tessera::hal::android::MotionGesture gesture;
    // What a press MEANS: a tap places the caret, a held press starts a selection and a drag
    // extends it. Kept apart from `gesture` because that one tracks pointer identity for the input
    // queue, and a change to the selection thresholds must not affect the queue's bookkeeping.
    tessera::hal::android::SelectionGesture selection_gesture;
    // The press point, in logical pixels, kept so the long-press tick can place the anchor without
    // a MotionEvent: a finger that holds still produces no samples at all.
    float selection_press_x = 0.0f;
    float selection_press_y = 0.0f;
    // Whether the IME has an active composition, so a composing update becomes Start then Update.
    bool composing = false;
    // The frame loop runs on its own thread. `WindowHost` is single-threaded and must be created,
    // run and destroyed on the thread that owns the window, so the render thread owns the host and
    // the Java thread only signals it.
    std::thread render_thread;
    std::atomic<bool> running{false};
    // The pull-side semantics provider the platform's `AccessibilityNodeProvider` reads. It has its
    // own internal mutex, so the platform thread may query it while the render thread publishes.
    // Created with the shell rather than with the surface: a screen reader can ask for the tree
    // before the first frame, and an empty tree is a truthful answer.
    std::unique_ptr<tessera::ui::a11y::SnapshotProvider> a11y =
        std::make_unique<tessera::ui::a11y::SnapshotProvider>();
    // The text field's edit state. The engine owns the buffer, the undo history and the selection,
    // so the Java `InputConnection` must not keep a copy: it forwards callbacks here and asks here
    // for the text around the caret. Created with the shell because the platform can open an input
    // connection before the first frame.
    tessera::ui::text::EditController editor;
    // Turns the controller's committed edits into the scene's `TextChange` events and publishes the
    // caret/selection into the node's paint data. Attached to the shell's text field once the scene
    // exists.
    tessera::ui::text::TextInputRuntime editor_runtime{editor};
    // The face the field paints with, and its baseline metrics. A tap has to resolve to the caret
    // under the finger, which means the hit test must measure the same glyphs paint does - so the
    // shell loads the face once and keeps the provider, rather than letting the bridge guess.
    tessera::ui::text::FontFace field_face;
    std::unique_ptr<tessera::ui::text::FreeTypeFontMetricsProvider> field_metrics;
    // The advance source paint measures with (FreeType metrics + HarfBuzz shaping). The hit test
    // must use the SAME advances, or a tap in the middle of a word resolves to the end of the line
    // and a drag selects nothing.
    std::unique_ptr<tessera::ui::paint::FontPaintTextMetrics> field_advance;
    // The field's text style and baseline metrics, resolved once from the stylesheet the shell
    // installs (`TextInput { font-size: 16px }`) and the face above. The hit test needs both, and
    // the scene does not expose a node's computed style, so the shell keeps the values it authored.
    tessera::ui::text::TextStyle field_text_style;
    tessera::ui::text::FontMetrics field_font_metrics;
    // The field's padding in logical pixels, from the same stylesheet (`padding: 12px`). The text
    // starts inside it, so a tap in the padding must clamp to the nearest caret.
    float field_pad = 12.0f;
    // The platform clipboard. `hal::Clipboard` is a synchronous seam, so the Android backend keeps
    // a cache the UI thread refreshes; the engine never waits on the UI thread. Created with the
    // shell because a paste can arrive before the first frame.
    std::unique_ptr<tessera::hal::Clipboard> clipboard = tessera::hal::create_native_clipboard();
    // The app-framework shell (issue #1160): `OpenUrl` through an `ACTION_VIEW` intent. Created
    // with the shell, not the host, so it survives a surface being recreated; `start_host` hands
    // its completion queue to each new host's loop, which drains it on the render thread, so every
    // `submit_open_url` callback runs there and never on a worker or the Java UI thread.
    std::unique_ptr<ShellServices> services = std::make_unique<ShellServices>();
};

// The shell behind a Java `long` handle, or null for a zero handle.
[[nodiscard]] inline Shell* shell_from(jlong handle) {
    return reinterpret_cast<Shell*>(static_cast<std::intptr_t>(handle));
}

// The frame-loop lifecycle.
//
// `pause_host` marks the window minimized, which makes the loop idle with zero presents: nothing is
// torn down, so nothing has to be joined. `resume_host` shows it again and requests a full repaint.
// Those two are what the app going to the background uses.
//
// `start_host` builds the host and starts the thread (idempotent, needs the borrowed surface);
// `stop_host` is for teardown only, where the surface is already gone and a bounded join is safe.
//
// Defined in `host_lifecycle.cpp` and declared here so the JNI entry points can reach them.
void start_host(Shell& shell);
void pause_host(Shell& shell);
void resume_host(Shell& shell);
void stop_host(Shell& shell);

} // namespace tessera::android_shell
