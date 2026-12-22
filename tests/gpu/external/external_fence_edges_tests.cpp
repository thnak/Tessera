// SPDX-License-Identifier: MIT
//
// The fence edges one submitted list carries for an external texture (RHI 1.37, issue #1302).

#include "tessera/rendering/rhi/external_fence_edges.hpp"
#include "tessera/testing/err_stream.hpp"

namespace {

using tessera::rendering::rhi::ExternalFenceEdges;

int failures = 0;

void expect(bool condition, const char* what) {
    if (!condition) {
        tessera::testing::err() << "external_fence_edges: FAIL " << what << "\n";
        ++failures;
    }
}

void test_one_pair() {
    ExternalFenceEdges edges;
    expect(edges.release() == 0 && !edges.take().signal, "nothing to release before an acquire");
    edges.acquire(5);
    expect(edges.release() == 6, "release promises the next value");
    const ExternalFenceEdges::Pending carried = edges.take();
    expect(carried.wait == 5 && carried.signal == 6, "the list waits for 5 and signals 6");
    const ExternalFenceEdges::Pending again = edges.take();
    expect(!again.wait && !again.signal, "the edges are carried once");
}

// Two quads of one list: a wait for 6 would block the list on the signal it makes itself.
void test_repeated_pair_in_one_list() {
    ExternalFenceEdges edges;
    edges.acquire(5);
    edges.acquire(edges.release());
    expect(edges.release() == 7, "the second quad promises one more");
    const ExternalFenceEdges::Pending carried = edges.take();
    expect(carried.wait == 5 && carried.signal == 7, "one wait, one signal past both quads");
}

void test_next_list_waits_for_the_last_release() {
    ExternalFenceEdges edges;
    edges.acquire(5);
    const std::uint64_t released = edges.release();
    (void)edges.take();
    edges.acquire(released);
    expect(edges.release() == 7, "the repeated picture goes on from the last value");
    const ExternalFenceEdges::Pending carried = edges.take();
    expect(carried.wait == 6 && carried.signal == 7, "a later list does wait for the earlier one");
}

// A frame that was recorded and never submitted leaves its pair; a newer picture replaces it.
void test_newer_picture_replaces_an_uncarried_pair() {
    ExternalFenceEdges edges;
    edges.acquire(5);
    (void)edges.release();
    edges.acquire(9);
    expect(edges.release() == 10, "the newer picture's value");
    const ExternalFenceEdges::Pending carried = edges.take();
    expect(carried.wait == 9 && carried.signal == 10, "waits for the newer picture");
}

} // namespace

int main() {
    test_one_pair();
    test_repeated_pair_in_one_list();
    test_next_list_waits_for_the_last_release();
    test_newer_picture_replaces_an_uncarried_pair();
    return failures == 0 ? 0 : 1;
}
