// SPDX-License-Identifier: MIT
//
// What a window lends to an element that paints its own content (`<Lottie>`): its paint slot, its
// device and its embedded assets. The behavior binding of the window fills it, so such an element
// needs no wiring by the application. A plain table of function pointers: the element's library is
// the only code that pays for it.

#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace tessera::rendering::rhi {
class Device;
} // namespace tessera::rendering::rhi

namespace tessera::runtime {
class IoTaskExecutor;
} // namespace tessera::runtime

namespace tessera::ui {
class Node;
} // namespace tessera::ui

namespace tessera::ui::paint {
class NodePaintHook;
} // namespace tessera::ui::paint

namespace tessera::ui::behavior {

struct ContentHost {
    void* context = nullptr;
    bool (*add_paint_hook)(void* context, paint::NodePaintHook& hook) = nullptr;
    void (*remove_paint_hook)(void* context, paint::NodePaintHook& hook) = nullptr;
    // Asked again for every upload: a device-loss recovery replaces the device. May answer null.
    rendering::rhi::Device* (*device)(void* context) = nullptr;
    // The bytes of an embedded asset (`assets.images`); empty when there is none of that name.
    std::span<const std::byte> (*asset)(void* context, std::string_view name) = nullptr;
    bool (*reduced_motion)(void* context) = nullptr;
    // The root of the window's scene: an element that is not under it is not on screen.
    const Node* (*root)(void* context) = nullptr;
    // Where an element prepares its content off the UI thread. Its interactive lane is one thread
    // and its completions run on the UI thread. May answer null.
    runtime::IoTaskExecutor* (*executor)(void* context) = nullptr;
    // Called from such a completion: a frame should follow.
    void (*content_ready)(void* context) = nullptr;
};

} // namespace tessera::ui::behavior
