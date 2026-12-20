// SPDX-License-Identifier: MIT

// The spike's measurement executable (never registered with ctest; timings do not belong in
// assertions). Modes: `bench` (per-stage medians), `cache` (first build vs wake vs recompile),
// `memory` (heap bytes of IR, state and scene), `package` (embedded sources versus the whole
// package lowered), `coverage` (every tessera-ui component) and `probe FILE`.

#include "genui_cache.hpp"
#include "genui_fixtures.hpp"
#include "genui_gaps.hpp"
#include "genui_instance.hpp"
#include "tessera/compiler/ir/ir_json.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace {

using namespace tessera::genui_spike;

std::uint64_t steady_ns() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

double median_us(std::vector<std::uint64_t> values) {
    std::ranges::sort(values);
    return values.empty() ? 0.0 : static_cast<double>(values[values.size() / 2]) / 1000.0;
}

std::size_t heap_bytes() {
#if defined(__GLIBC__)
    return mallinfo2().uordblks + mallinfo2().hblkhd;
#else
    return 0;
#endif
}

struct Sources {
    std::string name;
    std::string text;
};

std::vector<Sources> sources() {
    return {
        {"card", fixture("card")}, {"form", fixture("form")}, {"dashboard", fixture("dashboard")}};
}

std::size_t lines_of(const std::string& text) {
    return static_cast<std::size_t>(std::ranges::count(text, '\n'));
}

std::shared_ptr<const HostStyle> builtin_style() {
    return HostStyle::create({}, 320.0f, 240.0f);
}

std::shared_ptr<const HostStyle> package_style() {
    std::vector<tessera::compiler::codegen::cli::SheetUse> sheets;
    const std::string dir = TESSERA_GENUI_PACKAGE_DIR;
    for (const char* name :
         {"layout.css",  "button.css",    "card.css",    "badge.css", "checkbox.css",
          "switch.css",  "stat.css",      "tabs.css",    "table.css", "progress.css",
          "stepper.css", "chip.css",      "avatar.css",  "list.css",  "empty-state.css",
          "divider.css", "textfield.css", "section.css", "gauge.css", "label.css"}) {
        if (auto text = read_text_file(dir + "/" + name)) {
            sheets.push_back({std::string("packages/tessera-ui/") + name, std::move(*text)});
        }
    }
    return HostStyle::create(sheets, 320.0f, 240.0f);
}

CompileOptions timed_options() {
    CompileOptions options;
    options.clock = steady_ns;
    return options;
}

int run_bench(int runs) {
    const PackageSources& package = repository_package();
    std::printf("package: %zu files, %zu bytes\n", package.count(), package.bytes());
    std::printf("runs: %d, median of microseconds\n", runs);
    for (const char* style_name : {"builtin sheet", "tessera-ui sheets"}) {
        const auto style =
            std::strcmp(style_name, "builtin sheet") == 0 ? builtin_style() : package_style();
        std::printf("\n== host style: %s\n", style_name);
        std::printf("%-10s %5s %7s %7s %7s %7s %7s %7s %7s %7s %8s %7s %5s\n", "source", "lines",
                    "parse", "analyze", "pkgPrs", "pkgAna", "lower", "ident", "build", "layout",
                    "total", "files", "nodes");
        for (const Sources& source : sources()) {
            std::vector<std::uint64_t> parse, analyze, pkg_parse, pkg_analyze, lower, identity,
                build, layout, total;
            std::size_t files = 0;
            std::size_t nodes = 0;
            for (int run = 0; run < runs; ++run) {
                auto unit = compile(source.text, package, timed_options());
                if (!unit) {
                    std::printf("%s: %s: %s\n", source.name.c_str(), unit.error().code.c_str(),
                                unit.error().detail.c_str());
                    return 1;
                }
                Instance::Options timed;
                timed.clock = steady_ns;
                Instance instance(*unit, style, timed);
                if (auto failed = instance.build()) {
                    std::printf("%s: %s: %s\n", source.name.c_str(), failed->code.c_str(),
                                failed->detail.c_str());
                    return 1;
                }
                const StageTimes& c = (*unit)->times;
                const StageTimes& i = instance.times();
                parse.push_back(c.parse_ns);
                analyze.push_back(c.analyze_ns);
                pkg_parse.push_back(c.package_parse_ns);
                pkg_analyze.push_back(c.package_analyze_ns);
                lower.push_back(c.lower_ns);
                identity.push_back(c.identity_ns);
                build.push_back(i.build_ns);
                layout.push_back(i.layout_ns);
                total.push_back(c.compile_ns() + i.build_ns + i.layout_ns);
                files = c.package_files;
                nodes = instance.node_count();
            }
            std::printf(
                "%-10s %5zu %7.0f %7.0f %7.0f %7.0f %7.0f %7.0f %7.0f %7.0f %8.0f %7zu %5zu\n",
                source.name.c_str(), lines_of(source.text), median_us(parse), median_us(analyze),
                median_us(pkg_parse), median_us(pkg_analyze), median_us(lower), median_us(identity),
                median_us(build), median_us(layout), median_us(total), files, nodes);
        }
    }
    return 0;
}

int run_cache(int runs) {
    const PackageSources& package = repository_package();
    const auto style = package_style();
    std::printf("runs: %d, median of microseconds\n", runs);
    std::printf("%-10s %12s %12s %12s %12s\n", "source", "first build", "wake", "rebuild",
                "recompile");
    for (const Sources& source : sources()) {
        std::vector<std::uint64_t> first, wake, rebuild, recompile;
        for (int run = 0; run < runs; ++run) {
            CompileCache compiled(64u << 20);
            StateCache states(64u << 20);
            Host host(package, style, compiled, states);
            CompileOptions options;
            WakeReport report;
            // First build: nothing cached, so compile and build.
            std::uint64_t t0 = steady_ns();
            auto instance = host.wake("m1", source.text, options, Instance::Options{}, report);
            first.push_back(steady_ns() - t0);
            if (!instance) {
                std::printf("%s: %s\n", source.name.c_str(),
                            report.error ? report.error->detail.c_str() : "?");
                return 1;
            }
            // Same instance, same scope: just the tree again (a state change or a published value).
            t0 = steady_ns();
            (void)instance->build();
            rebuild.push_back(steady_ns() - t0);
            // Sleep, then wake from the caches: no parse, analyze or lower.
            host.sleep("m1", Host::key_for(source.text, options), std::move(instance));
            t0 = steady_ns();
            auto woken = host.wake("m1", source.text, options, Instance::Options{}, report);
            wake.push_back(steady_ns() - t0);
            // Full recompile of the same source into a fresh unit (a cold cache).
            t0 = steady_ns();
            auto unit = compile(source.text, package, options);
            Instance cold(*unit, style, Instance::Options{});
            (void)cold.build();
            recompile.push_back(steady_ns() - t0);
        }
        std::printf("%-10s %12.0f %12.0f %12.0f %12.0f   speedup wake vs recompile: %.1fx\n",
                    source.name.c_str(), median_us(first), median_us(wake), median_us(rebuild),
                    median_us(recompile), median_us(recompile) / std::max(1.0, median_us(wake)));
    }
    return 0;
}

int run_memory() {
    const PackageSources& package = repository_package();
    const auto style = package_style();
    std::printf("heap bytes (mallinfo2 deltas, one instance each)\n");
    std::printf("%-10s %10s %10s %10s %10s %10s %7s\n", "source", "src", "IR", "scope", "scene",
                "total", "nodes");
    for (const Sources& source : sources()) {
        const std::size_t base = heap_bytes();
        auto unit = compile(source.text, package, CompileOptions{});
        const std::size_t after_ir = heap_bytes();
        // A first instance is built and kept so lazily created process-wide state (layout, the text
        // stub, style tables) is paid before the one that is measured.
        Instance warm(*unit, style, Instance::Options{});
        (void)warm.build();
        const std::size_t before_instance = heap_bytes();
        Instance instance(*unit, style, Instance::Options{});
        (void)instance.build();
        const std::size_t after_build = heap_bytes();
        const State state = instance.capture();
        std::printf("%-10s IR JSON bytes: %zu\n", source.name.c_str(),
                    tessera::compiler::ir::write_ir_json((*unit)->module).size());
        std::printf("%-10s %10zu %10zd %10zu %10zd %10zd %7zu   (scene estimate by sizeof: %zu)\n",
                    source.name.c_str(), source.text.size(),
                    static_cast<std::ptrdiff_t>(after_ir - base), state.bytes(),
                    static_cast<std::ptrdiff_t>(after_build - before_instance),
                    static_cast<std::ptrdiff_t>(after_ir - base) +
                        static_cast<std::ptrdiff_t>(after_build - before_instance) +
                        static_cast<std::ptrdiff_t>(state.bytes()),
                    instance.node_count(), instance.scene_bytes_estimate());
    }
    return 0;
}

// Embedded sources versus the whole package lowered once.
int run_package(int runs) {
    const PackageSources& package = repository_package();
    std::string all = "import { useState } from \"tessera\";\n";
    std::vector<std::string> names;
    for (const std::string& name : component_names(package)) {
        if (package.find("packages/tessera-ui/" + name + ".tsx") != nullptr &&
            component_case(package, name)) {
            names.push_back(name);
            all += "import { " + name + " } from \"tessera-ui/" + name + "\";\n";
        }
    }
    all += "export function Probe() { return <View />; }\n";
    CompileOptions options = timed_options();
    options.limits.max_source_bytes = 1 << 20;
    options.limits.max_components = 1024;
    std::vector<std::uint64_t> total;
    std::size_t files = 0;
    std::size_t components = 0;
    StageTimes times;
    for (int run = 0; run < runs; ++run) {
        auto unit = compile(all, package, options);
        if (!unit) {
            std::printf("whole package: %s: %s\n", unit.error().code.c_str(),
                        unit.error().detail.c_str());
            return 1;
        }
        total.push_back((*unit)->times.compile_ns());
        files = (*unit)->times.package_files;
        components = (*unit)->module.components.size();
        times = (*unit)->times;
    }
    const std::size_t base = heap_bytes();
    auto unit = compile(all, package, options);
    const std::size_t held = heap_bytes() - base;
    std::printf(
        "whole package: %zu imports, %zu files, %zu bytes of source, %zu components lowered\n",
        names.size(), files, package.bytes(), components);
    std::printf("  compile median %.0f us (parse %.0f, analyze %.0f, lower %.0f); IR held on the "
                "heap: %zu bytes\n",
                median_us(total), static_cast<double>(times.package_parse_ns) / 1000.0,
                static_cast<double>(times.package_analyze_ns) / 1000.0,
                static_cast<double>(times.lower_ns) / 1000.0, held);
    std::printf("  embedded sources resident: %zu bytes (all %zu files)\n", package.bytes(),
                package.count());
    if (unit) {
        std::printf("  the whole package as IR JSON: %zu bytes\n",
                    tessera::compiler::ir::write_ir_json((*unit)->module).size());
    }
    return 0;
}

int run_coverage() {
    const PackageSources& package = repository_package();
    const auto style = builtin_style();
    std::size_t ok = 0;
    std::size_t total = 0;
    for (const std::string& name : component_names(package)) {
        const auto probe = component_case(package, name);
        if (!probe) {
            std::printf("%-24s SKIP   no Props type\n", name.c_str());
            continue;
        }
        ++total;
        std::string verdict = "OK";
        std::string detail;
        auto unit = compile(probe->source, package, CompileOptions{});
        if (!unit) {
            verdict = "FAIL " + unit.error().code;
            detail = unit.error().detail;
        } else {
            Instance::Options instance_options;
            instance_options.clock = steady_ns;
            Instance instance(*unit, style, instance_options);
            if (auto failed = instance.build()) {
                verdict = "FAIL " + failed->code;
                detail = failed->detail;
            } else {
                ++ok;
                detail = std::to_string(instance.node_count()) + " nodes";
            }
        }
        std::printf("%-24s %s   %s\n", name.c_str(), verdict.c_str(),
                    detail.substr(0, 150).c_str());
    }
    std::printf("evaluate to a scene: %zu of %zu\n", ok, total);
    return 0;
}

int run_gaps() {
    for (const Gap& gap : kGaps) {
        std::printf("%-24s %s\n    %s\n", std::string(gap.id).c_str(), gap_outcome(gap).c_str(),
                    std::string(gap.title).c_str());
    }
    return 0;
}

int run_probe(const char* path) {
    const auto text = read_text_file(path);
    if (!text) {
        std::printf("cannot read %s\n", path);
        return 2;
    }
    auto unit = compile(*text, repository_package(), CompileOptions{});
    if (!unit) {
        std::printf("%s (%s): %s\n", unit.error().code.c_str(), unit.error().stage.c_str(),
                    unit.error().detail.c_str());
        return 1;
    }
    Instance instance(*unit, builtin_style(), Instance::Options{});
    if (auto failed = instance.build()) {
        std::printf("%s (%s): %s\n", failed->code.c_str(), failed->stage.c_str(),
                    failed->detail.c_str());
        return 1;
    }
    std::printf("ok: %zu nodes, %zu IR nodes, %zu package files\n", instance.node_count(),
                (*unit)->ir_nodes, (*unit)->times.package_files);
    std::size_t shown = 0;
    for (const auto& node : instance.snapshot().nodes) {
        if (shown++ < 40) {
            std::printf("  %*s%s name='%s' text='%s' [%.0f %.0f %.0f %.0f]\n",
                        static_cast<int>(node.depth) * 2, "", node.kind.c_str(), node.name.c_str(),
                        node.text.c_str(), static_cast<double>(node.bounds.x),
                        static_cast<double>(node.bounds.y), static_cast<double>(node.bounds.width),
                        static_cast<double>(node.bounds.height));
        }
    }
    return 0;
}

// The compiled-component registry versus the interpret-everything path (ADR-140 section 4, issue
// #1800): the same `registry_dashboard` source compiled under both profiles. The registry profile
// reads no package source; the trusted profile lowers the package TSX. Reported as medians, in
// microseconds, with the package files each path parsed.
int run_registry(int runs) {
    const std::string source = fixture("registry_dashboard");
    const auto style = package_style();
    std::printf("compiled registry vs source lowering: registry_dashboard, median of %d runs\n",
                runs);
    std::printf("%-10s %9s %9s %9s %9s %7s %6s\n", "profile", "compile", "build", "layout", "total",
                "files", "nodes");
    double last_compile = 0.0;
    for (const TrustProfile profile : {TrustProfile::Untrusted, TrustProfile::Trusted}) {
        std::vector<std::uint64_t> compile_ns;
        std::vector<std::uint64_t> build_ns;
        std::vector<std::uint64_t> layout_ns;
        std::vector<std::uint64_t> total_ns;
        std::size_t files = 0;
        std::size_t nodes = 0;
        for (int run = 0; run < runs; ++run) {
            CompileOptions options;
            options.profile = profile;
            options.clock = steady_ns;
            auto unit = compile(source, repository_package(), options);
            if (!unit) {
                std::printf("%s: %s: %s\n",
                            profile == TrustProfile::Untrusted ? "untrusted" : "trusted",
                            unit.error().code.c_str(), unit.error().detail.c_str());
                return 1;
            }
            Instance::Options instance_options;
            instance_options.clock = steady_ns;
            Instance instance(*unit, style, instance_options);
            if (auto failed = instance.build()) {
                std::printf("build: %s: %s\n", failed->code.c_str(), failed->detail.c_str());
                return 1;
            }
            const std::uint64_t compile_time = (*unit)->times.compile_ns();
            const std::uint64_t build_time = instance.times().build_ns;
            const std::uint64_t layout_time = instance.times().layout_ns;
            compile_ns.push_back(compile_time);
            build_ns.push_back(build_time);
            layout_ns.push_back(layout_time);
            total_ns.push_back(compile_time + build_time + layout_time);
            files = (*unit)->times.package_files;
            nodes = instance.node_count();
        }
        const double compile_us = median_us(std::move(compile_ns));
        std::printf("%-10s %9.1f %9.1f %9.1f %9.1f %7zu %6zu\n",
                    profile == TrustProfile::Untrusted ? "registry" : "sources", compile_us,
                    median_us(std::move(build_ns)), median_us(std::move(layout_ns)),
                    median_us(std::move(total_ns)), static_cast<std::size_t>(files),
                    static_cast<std::size_t>(nodes));
        if (profile == TrustProfile::Trusted && last_compile > 0.0 && compile_us > 0.0) {
            std::printf("source lowering costs %.2fx the registry compile (%.1f us -> %.1f us)\n",
                        compile_us / last_compile, last_compile, compile_us);
        }
        last_compile = compile_us;
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "bench";
    const int runs = argc > 2 && std::atoi(argv[2]) > 0 ? std::atoi(argv[2]) : 200;
    if (mode == "bench") {
        return run_bench(runs);
    }
    if (mode == "cache") {
        return run_cache(runs);
    }
    if (mode == "memory") {
        return run_memory();
    }
    if (mode == "package") {
        return run_package(std::min(runs, 20));
    }
    if (mode == "gaps") {
        return run_gaps();
    }
    if (mode == "coverage") {
        return run_coverage();
    }
    if (mode == "registry") {
        return run_registry(runs);
    }
    if (mode == "probe" && argc > 2) {
        return run_probe(argv[2]);
    }
    std::printf("usage: genui_spike_bench bench|cache|memory|package|coverage|registry [runs] | "
                "probe FILE\n");
    return 2;
}
