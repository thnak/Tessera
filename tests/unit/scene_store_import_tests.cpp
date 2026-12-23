// SPDX-License-Identifier: MIT
//
// A store used from another file, in the whole-project in-memory path (issue #1121, #1113): the
// designer's diagnostics (`diagnose_project`) walk the entry's import closure, and the walk binds
// each imported store (`import_stores`) before the importer's hooks are rewritten, as the code
// generator driver does. Pins:
//   * a component importing `useCart` from another file is clean, and so is an aliased import;
//   * the declaring file may come after the importer in the source list (the walk, not the list
//     order, decides what is finished first);
//   * without the declaring file in the project nothing binds, so the store hook stays an unknown
//     hook, and a store hook the imported file does not declare is still refused;
//   * an import cycle between two component files terminates and does not duplicate a unit.

#include "diagnose.hpp"
#include "project_walk.hpp"
#include "scene_project.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>

namespace {

namespace cli = tessera::compiler::codegen::cli;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_store_import: " << message << "\n";
        ++g_failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

constexpr std::string_view kCart = R"tsx(import { create } from "zustand";
type Cart = { count: int; label: string };
export const useCart = create<Cart>()((set) => ({
  count: 0,
  label: "cart",
  add: (n: int) => set((s) => ({ count: s.count + n })),
}));
)tsx";

constexpr std::string_view kBadge = R"tsx(import { useCart } from "./cart";
export function Badge(): Node {
  const count = useCart((s) => s.count);
  const add = useCart((s) => s.add);
  return <Button onClick={() => add(1)}><Text>{count}</Text></Button>;
}
)tsx";

constexpr std::string_view kAliased = R"tsx(import { useCart as useBag } from "./cart";
export function Badge(): Node {
  const count = useBag((s) => s.count);
  return <Text>{count}</Text>;
}
)tsx";

std::string diagnose(std::span<const cli::ProjectFile> sources, std::string_view entry) {
    return cli::diagnose_project(cli::ProjectInput{sources, {}, entry});
}

void test_a_store_import_is_bound() {
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/Badge.tsx", kBadge}, {"ui/cart.tsx", kCart}}};
    const std::string document = diagnose(sources, "ui/Badge.tsx");
    expect(contains(document, "\"diagnostics\": []"),
           "a component that imports a store from another file is clean: " + document);
}

void test_an_aliased_import_is_bound() {
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/Badge.tsx", kAliased}, {"ui/cart.tsx", kCart}}};
    const std::string document = diagnose(sources, "ui/Badge.tsx");
    expect(contains(document, "\"diagnostics\": []"),
           "an aliased store import is clean: " + document);
}

void test_the_source_list_order_does_not_matter() {
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/cart.tsx", kCart}, {"ui/Badge.tsx", kBadge}}};
    expect(contains(diagnose(sources, "ui/Badge.tsx"), "\"diagnostics\": []"),
           "the declaring file listed first is the same project");
}

void test_the_declaring_file_is_a_unit_once() {
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/Badge.tsx", kBadge}, {"ui/cart.tsx", kCart}}};
    const cli::ProjectInput input{sources, {}, "ui/Badge.tsx"}; // the walk borrows it
    cli::ProjectWalk walk(input);
    expect(walk.run(), "the walk succeeds");
    expect(walk.units().size() == 2, "the importer and the declaring file are one unit each");
}

void test_a_missing_declaring_file_leaves_the_hook_unknown() {
    const std::array<cli::ProjectFile, 1> sources{{{"ui/Badge.tsx", kBadge}}};
    const std::string document = diagnose(sources, "ui/Badge.tsx");
    // Nothing binds the store, so the hook is the unknown one the analysis already reported before
    // this slice; the import's own "not a file" report comes from a file that analyses.
    expect(contains(document, "TESSERA_REACT_UNKNOWN_HOOK") && contains(document, "useCart"),
           "an import of a file the project lacks leaves the hook unknown: " + document);
}

void test_an_undeclared_store_hook_is_still_refused() {
    // The import resolves to a real file, but that file declares no store.
    constexpr std::string_view kPlain = "export const label = \"x\";\n";
    const std::array<cli::ProjectFile, 2> sources{
        {{"ui/Badge.tsx", kBadge}, {"ui/cart.tsx", kPlain}}};
    expect(!contains(diagnose(sources, "ui/Badge.tsx"), "\"diagnostics\": []"),
           "a store hook the imported file does not declare is not silently accepted");
}

void test_an_import_cycle_terminates() {
    constexpr std::string_view kA = R"tsx(import { B } from "./B";
export function A(): Node { return <View><B /></View>; }
)tsx";
    constexpr std::string_view kB = R"tsx(import { A } from "./A";
export function B(): Node { return <Text>b</Text>; }
export function Unused(): Node { return <View />; }
)tsx";
    const std::array<cli::ProjectFile, 2> sources{{{"ui/A.tsx", kA}, {"ui/B.tsx", kB}}};
    const cli::ProjectInput input{sources, {}, "ui/A.tsx"}; // the walk borrows it
    cli::ProjectWalk walk(input);
    (void)walk.run();
    expect(walk.units().size() <= 2, "a cycle does not duplicate a unit");
}

} // namespace

int main() {
    test_a_store_import_is_bound();
    test_an_aliased_import_is_bound();
    test_the_source_list_order_does_not_matter();
    test_the_declaring_file_is_a_unit_once();
    test_a_missing_declaring_file_leaves_the_hook_unknown();
    test_an_undeclared_store_hook_is_still_refused();
    test_an_import_cycle_terminates();
    if (g_failures != 0) {
        tessera::testing::err() << "scene_store_import: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "scene_store_import: ok\n";
    return 0;
}
