// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_helpers` runtime test (ADR-128): it compiles a two-file project,
// a `utils/format.ts` of pure helpers and a component that imports them, through the real front end
// and writes `Report.g.hpp` into argv[1]. The runtime test compiles that header and checks that the
// generated C++ computes what the TypeScript source computes.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr const char* kHelpers = R"tsx(
import { toFloat } from "tessera";

const CENTS = 100.0;

export function formatPrice(cents: int, currency: string): string {
  const amount = toFloat(cents) / CENTS;
  return currency + amount.toFixed(2);
}

export const ratio = (a: float, b: float): float => a / b;

export function quotient(a: int, b: int): float {
  return a / b;
}

export function clampCount(n: int): int {
  if (n < 0) { return 0; }
  else if (n > 10) { return 10; }
  return n;
}

export function plural(count: int, noun: string): string {
  if (count === 1) {
    return "one " + noun;
  }
  const many = noun + "s";
  return count === 0 ? "no " + many : "some " + many;
}

function letter(name: string): string {
  return name.trim().slice(0, 1).toUpperCase();
}

export function initials(first: string, last: string): string {
  return letter(first) + letter(last);
}

export function shout(text: string): string {
  return text + "!";
}

export function countLong(words: string[]): int {
  return words.filter((w) => w.length > 2).length;
}

export function twice(value: int): int {
  return value + value;
}
)tsx";

constexpr const char* kComponent = R"tsx(
import { useState } from "tessera";
import { clampCount, countLong, formatPrice, initials, plural, quotient, ratio,
         shout as yell, twice } from "../utils/format";

export function Report() {
  const [count, setCount] = useState<int>(7);
  const [price, setPrice] = useState<string>("");
  const [half, setHalf] = useState<float>(0.0);
  const [whole, setWhole] = useState<float>(0.0);
  const [clamped, setClamped] = useState<int>(0);
  const [noun, setNoun] = useState<string>("");
  const [who, setWho] = useState<string>("");
  const [words, setWords] = useState<string[]>(["a", "bee", "cedar", "to"]);
  const [longest, setLongest] = useState<int>(0);
  const [nested, setNested] = useState<int>(0);
  const banner = yell(plural(count, "file"));
  return (
    <View aria-label={banner}>
      <View onClick={() => setPrice(formatPrice(count * 1234, "$"))} />
      <View onClick={() => setHalf(ratio(count, 2))} />
      <View onClick={() => setWhole(quotient(count, 2))} />
      <View onClick={() => setClamped(clampCount(count - 20) + clampCount(count) * 100
                                      + clampCount(count + 20) * 10000)} />
      <View onClick={() => setNoun(plural(count - 6, "file") + "," + plural(count - 7, "dir"))} />
      <View onClick={() => setWho(initials("  ada", "lovelace"))} />
      <View onClick={() => setLongest(countLong(words))} />
      <View onClick={() => setNested(twice(twice(twice(count + 1))))} />
      <View onClick={() => setCount(count + 1)} />
      <Text>{plural(count, "row")}</Text>
      <Text>{price}</Text>
      <Text>{half.toFixed(1) + whole.toFixed(1) + who + noun}</Text>
      <Text>{clamped.toFixed(0) + longest.toFixed(0) + nested.toFixed(0)}</Text>
    </View>
  );
}
)tsx";

struct Unit {
    std::string path;
    std::string text;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    rules::AnalyzedModule analyzed;

    Unit(std::string file, std::string source)
        : path(std::move(file)),
          text(std::move(source)),
          parsed(jsx::parse_module(text)),
          map(text) {}

    bool finish() {
        if (!parsed.ok()) {
            tessera::testing::err()
                << path << " does not parse: " << parsed.diagnostics.front().message << "\n";
            return false;
        }
        jsx::DiagnosticSink sink(map, jsx::Limits{});
        const jsx::ExpansionMetrics metrics =
            jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
        if (sink.has_errors()) {
            tessera::testing::err() << path << ": " << sink.diagnostics().front().message << "\n";
            return false;
        }
        analyzed =
            rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
        if (analyzed.has_errors()) {
            tessera::testing::err() << path << ": " << analyzed.diagnostics.front().message << "\n";
            return false;
        }
        return true;
    }
};

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_helpers_emit <out-dir>\n";
        return 2;
    }
    Unit helpers("utils/format.ts", kHelpers);
    Unit component("ui/Report.tsx", kComponent);
    if (!helpers.finish() || !component.parsed.ok()) {
        return 1;
    }
    jsx::import_helpers(*component.parsed.root, *helpers.parsed.root, "../utils/format");
    if (!component.finish()) {
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{component.path, component.parsed.root.get(), &component.analyzed,
                               &component.map},
        lowering::ModuleSource{helpers.path, helpers.parsed.root.get(), &helpers.analyzed,
                               &helpers.map}};
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    if (!lowered) {
        tessera::testing::err() << "lowering: " << lowered.error().front().code << ": "
                                << lowered.error().front().message << "\n";
        return 1;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}
