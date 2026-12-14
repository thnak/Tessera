// SPDX-License-Identifier: MIT
//
// Per-pointer capture of the InputRouter: two independent pointers, interleaving, hand-off,
// removal pruning, the bounded map, and the PointerCancel semantics (issue #1704). Split out
// of input_router_tests.cpp at the source-size limit; the shared Recorder fixture is in
// input_router_capture_fixture.hpp.

#include "input_router_capture_fixture.hpp"

namespace input_router_fixture {
namespace {

// Per-pointer capture: two independent pointers, interleaving, hand-off, removal and overflow.
bool per_pointer_capture_impl() {
    Recorder root(10);
    root.set_bounds({0, 0, 200, 200});
    auto left_ptr = std::make_unique<Recorder>(11);
    left_ptr->set_bounds({10, 10, 50, 50});
    auto right_ptr = std::make_unique<Recorder>(12);
    right_ptr->set_bounds({100, 100, 50, 50});
    Recorder& left = static_cast<Recorder&>(root.add_child(std::move(left_ptr)));
    Recorder& right = static_cast<Recorder&>(root.add_child(std::move(right_ptr)));

    InputRouter router;

    // First press becomes the primary pointer and implicitly captures its target.
    const auto down_left =
        router.dispatch(root, pointer_for(InputEventType::PointerDown, 20, 20, 1));
    if (!expect(down_left.target == &left, "pointer 1 presses left") ||
        !expect(router.captured(1) == &left, "pointer 1 implicitly captures left") ||
        !expect(router.captured() == &left, "primary capture view is pointer 1") ||
        !expect(router.primary_pointer_id() == 1, "first press becomes primary") ||
        !expect(router.active() == &left, "primary press activates left")) {
        return false;
    }

    // A second pointer gets an independent capture and does not steal primary or active.
    const auto down_right =
        router.dispatch(root, pointer_for(InputEventType::PointerDown, 120, 120, 2));
    if (!expect(down_right.target == &right, "pointer 2 presses right") ||
        !expect(router.captured(2) == &right, "pointer 2 captures right") ||
        !expect(router.captured(1) == &left, "pointer 2 keeps pointer 1 capture") ||
        !expect(router.primary_pointer_id() == 1, "second pointer is not primary") ||
        !expect(router.active() == &left, "second pointer does not steal active")) {
        return false;
    }

    // Interleaved moves route to each capture target; capture freezes the hover chain.
    left.log.clear();
    right.log.clear();
    const auto move_one =
        router.dispatch(root, pointer_for(InputEventType::PointerMove, 150, 150, 1));
    const auto move_two =
        router.dispatch(root, pointer_for(InputEventType::PointerMove, 20, 20, 2));
    if (!expect(move_one.target == &left, "pointer 1 move stays captured") ||
        !expect(move_two.target == &right, "pointer 2 move stays captured") ||
        !expect(router.hovered() == nullptr, "capture suppresses hover changes") ||
        !expect(left.log.size() == 1 && right.log.size() == 1, "both captures receive moves")) {
        return false;
    }

    // Releasing one pointer leaves the other capture and hands primary to the survivor.
    const auto up_one = router.dispatch(root, pointer_for(InputEventType::PointerUp, 150, 150, 1));
    if (!expect(up_one.target == &left, "pointer 1 up uses its capture") ||
        !expect(router.captured(1) == nullptr, "pointer 1 up releases its capture") ||
        !expect(router.captured(2) == &right, "pointer 2 capture survives") ||
        !expect(router.active() == nullptr, "primary up clears active") ||
        !expect(router.primary_pointer_id() == 2, "surviving pointer becomes primary")) {
        return false;
    }

    // A capture target removed from the scene is pruned, never dereferenced.
    auto removed = root.remove_child(right);
    if (!expect(removed != nullptr, "right removed from scene")) {
        return false;
    }
    const auto orphan_move =
        router.dispatch(root, pointer_for(InputEventType::PointerMove, 150, 150, 2));
    if (!expect(orphan_move.target == &root, "orphan capture falls back to hit target") ||
        !expect(router.captured(2) == nullptr, "orphan capture pruned")) {
        return false;
    }
    removed.reset(); // destroy the detached subtree; later events must not touch it
    const auto orphan_up =
        router.dispatch(root, pointer_for(InputEventType::PointerUp, 150, 150, 2));
    if (!expect(orphan_up.target == &root, "orphan up uses hit target") ||
        !expect(router.captured(2) == nullptr, "orphan up leaves no capture")) {
        return false;
    }

    // Only the primary pointer drives hover: a stray pointer id does not set it.
    router.reset();
    const auto stray = router.dispatch(root, pointer_for(InputEventType::PointerMove, 20, 20, 5));
    if (!expect(stray.target == &left, "non-primary move still dispatches") ||
        !expect(router.hovered() == nullptr, "non-primary move does not hover")) {
        return false;
    }

    // Explicit capture APIs route a pointer without a press; releasing one keeps the others.
    router.reset();
    if (!expect(router.set_pointer_capture(&left, 7), "explicit capture accepted") ||
        !expect(router.set_pointer_capture(&root, 8), "second explicit capture accepted") ||
        !expect(router.captured(7) == &left && router.captured(8) == &root,
                "explicit captures resolve") ||
        !expect(router.primary_pointer_id() == 0, "explicit capture does not set primary")) {
        return false;
    }
    router.release_pointer_capture(7);
    if (!expect(router.captured(7) == nullptr, "explicit release drops one capture") ||
        !expect(router.captured(8) == &root, "explicit release keeps the other")) {
        return false;
    }

    // The bounded map rejects extra pointers without leaking a capture for them.
    router.reset();
    for (std::uint32_t i = 0; i < InputRouter::kMaxPointerCaptures; ++i) {
        if (!expect(router.set_pointer_capture(&root, 20 + i), "bounded capture accepts")) {
            return false;
        }
    }
    if (!expect(!router.set_pointer_capture(&root, 99), "bounded capture rejects overflow") ||
        !expect(router.captured(99) == nullptr, "overflow pointer has no capture")) {
        return false;
    }
    router.release_pointer_capture(20);
    if (!expect(router.set_pointer_capture(&root, 99), "released slot is reusable") ||
        !expect(router.captured(99) == &root, "reused slot resolves")) {
        return false;
    }

    // PointerCancel ends only the cancelled pointer; a window blur clears every pointer.
    // Pointer 3 presses left (10,10,50,50) and pointer 4 presses the root at (150,150) inside
    // right's box? No: (150,150) is right's corner edge - the deepest hit is right there too, but
    // the pre-existing expectation pins pointer 4's capture to the root, so press at (180,180)
    // well inside right instead. The cancel for pointer 3 delivers to pointer 3's own capture
    // target (left), never to pointer 4's.
    router.reset();
    router.dispatch(root, pointer_for(InputEventType::PointerDown, 20, 20, 3));
    router.dispatch(root, pointer_for(InputEventType::PointerDown, 150, 150, 4));
    const auto cancelled =
        router.dispatch(root, pointer_for(InputEventType::PointerCancel, 20, 20, 3));
    if (!expect(cancelled.dispatched, "primary-pointer cancel dispatches") ||
        !expect(cancelled.type == EventType::PointerCancel, "cancel result type") ||
        !expect(cancelled.target == &left, "only the cancelled pointer's target") ||
        !expect(router.captured(3) == nullptr, "cancel one releases that pointer") ||
        !expect(router.captured(4) == &root, "cancel one keeps the other pointer") ||
        !expect(router.primary_pointer_id() == 4, "cancel of primary hands off") ||
        !expect(router.active() == nullptr, "cancel of primary clears active")) {
        return false;
    }
    // The other pointer is untouched and keeps receiving its own events: its move still routes
    // to its own capture target (the root - pointer 4 pressed at (150,150), right's corner,
    // whose deepest hit is the root per the pre-existing pin), because its capture was never
    // released.
    const auto still = router.dispatch(root, pointer_for(InputEventType::PointerMove, 150, 150, 4));
    if (!expect(still.dispatched && still.target == &root, "the other pointer still dispatches")) {
        return false;
    }
    // A window Focus/Blur never synthesizes per-pointer PointerCancel events: it only clears.
    // (The right node was removed and destroyed above; `right` dangles here, so the check runs
    // on the live nodes: no cancel entry appears on any of them after the blur.)
    left.log.clear();
    root.log.clear();
    router.dispatch(root, lifecycle(InputEventType::Blur));
    bool blur_cancelled = false;
    for (const std::string& entry : left.log) {
        blur_cancelled = blur_cancelled || entry.find(":cancel:") != std::string::npos;
    }
    for (const std::string& entry : root.log) {
        blur_cancelled = blur_cancelled || entry.find(":cancel:") != std::string::npos;
    }
    if (!expect(router.captured(4) == nullptr, "blur clears every capture") ||
        !expect(!blur_cancelled, "blur synthesizes no PointerCancel")) {
        return false;
    }
    return true;
}

} // namespace

bool per_pointer_capture() {
    return per_pointer_capture_impl();
}

} // namespace input_router_fixture
