// SPDX-License-Identifier: MIT
//
// The structure journal (ADR-089 slice 1): every add, insert and remove of a child is recorded with
// its parent, child and index; the structure epoch is the journal's head; a cursor that fell out of
// the window or never existed is refused so the caller rebuilds; concurrent writers lose nothing.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/scene/structure_journal.hpp"

#include <memory>
#include <thread>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::scene_structure_epoch;
using tessera::ui::scene_structure_journal;
using tessera::ui::StructureChange;
using tessera::ui::StructureJournal;
using tessera::ui::StructureOp;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "structure_journal: " << message << "\n";
    }
    return condition;
}

bool records_in_order() {
    const StructureJournal& journal = scene_structure_journal();
    Node root(1);
    const auto cursor = journal.head();
    const auto epoch = scene_structure_epoch();
    Node& a = root.add_child(std::make_unique<Node>(10));
    root.add_child(std::make_unique<Node>(11));
    root.insert_child(0, std::make_unique<Node>(12));
    (void)root.remove_child(a);
    // A node that is not a child of the parent changes nothing and records nothing.
    Node stranger(99);
    (void)root.remove_child(stranger);

    std::vector<StructureChange> changes;
    if (!expect(journal.read_since(cursor, changes), "a fresh cursor is readable") ||
        !expect(changes.size() == 4, "four changes recorded") ||
        !expect(scene_structure_epoch() == epoch + 4, "the epoch moved once per change") ||
        !expect(journal.head() == cursor + 4, "the head is the epoch")) {
        return false;
    }
    const StructureChange expected[] = {
        {1, 10, 0, StructureOp::Insert},
        {1, 11, 1, StructureOp::Insert},
        {1, 12, 0, StructureOp::Insert},
        {1, 10, 1, StructureOp::Remove},
    };
    for (std::size_t i = 0; i < 4; ++i) {
        const StructureChange& got = changes[i];
        if (!expect(got.parent == expected[i].parent && got.child == expected[i].child &&
                        got.index == expected[i].index && got.op == expected[i].op,
                    "record fields in order")) {
            return false;
        }
    }
    return true;
}

bool cursor_semantics() {
    const StructureJournal& journal = scene_structure_journal();
    std::vector<StructureChange> changes;
    Node root(2);
    const auto head = journal.head();
    if (!expect(journal.read_since(head, changes) && changes.empty(),
                "an up-to-date cursor reads an empty batch")) {
        return false;
    }
    root.add_child(std::make_unique<Node>(20));
    const auto mid = journal.head();
    root.add_child(std::make_unique<Node>(21));
    if (!expect(journal.read_since(mid, changes) && changes.size() == 1 && changes[0].child == 21,
                "a cursor reads only what came after it")) {
        return false;
    }
    if (!expect(!journal.read_since(journal.head() + 1, changes) && changes.empty(),
                "a cursor from the future is refused")) {
        return false;
    }
    return true;
}

bool overflow_falls_back() {
    const StructureJournal& journal = scene_structure_journal();
    std::vector<StructureChange> changes;
    Node root(3);
    const auto stale = journal.head();
    const auto dropped_before = journal.dropped();
    for (std::size_t i = 0; i < StructureJournal::kCapacity + 1; ++i) {
        root.add_child(std::make_unique<Node>(1000 + i));
    }
    if (!expect(!journal.read_since(stale, changes) && changes.empty(),
                "a cursor older than the window is refused") ||
        !expect(journal.dropped() > dropped_before, "the window dropped records")) {
        return false;
    }
    // The newest kCapacity records are still readable.
    const auto edge = journal.head() - StructureJournal::kCapacity;
    if (!expect(journal.read_since(edge, changes) && changes.size() == StructureJournal::kCapacity,
                "the full window is readable") ||
        !expect(changes.back().child == 1000 + StructureJournal::kCapacity,
                "the window ends at the newest record")) {
        return false;
    }
    return true;
}

bool concurrent_writers_lose_nothing() {
    const StructureJournal& journal = scene_structure_journal();
    constexpr int kThreads = 4;
    constexpr int kPerThread = 500;
    const auto before = journal.head();
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t] {
            Node root(static_cast<tessera::ui::NodeId>(5000 + t));
            for (int i = 0; i < kPerThread; ++i) {
                root.add_child(std::make_unique<Node>(static_cast<tessera::ui::NodeId>(i)));
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    std::vector<StructureChange> changes;
    return expect(journal.head() == before + kThreads * kPerThread, "no change was lost") &&
           expect(journal.read_since(before, changes) && changes.size() == kThreads * kPerThread,
                  "every change is in the window");
}

} // namespace

int main() {
    if (!records_in_order() || !cursor_semantics() || !overflow_falls_back() ||
        !concurrent_writers_lose_nothing()) {
        return 1;
    }
    return 0;
}
