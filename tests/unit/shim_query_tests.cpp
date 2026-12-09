// SPDX-License-Identifier: MIT
//
// `useQuery` over a typed service method (ADR-075 section 3, ADR-108, issue #1525): the shim pass
// rewrites it onto `useResource`, so the accepted form lowers to a `resources` entry, the
// `isPending`/`isFetching`/`isError` reads become comparisons of the resource's own members, and
// every form outside the coverage table is a diagnostic.

#include "shim_router_test_support.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <string>
#include <string_view>

namespace {

using namespace shim_test;
namespace services = tessera::compiler::services;

constexpr std::string_view kImports =
    "import { useState, useService, useQuery } from \"tessera\";\n";

constexpr std::string_view kApi = "  const api = useService<Api>();\n"
                                  "  const [query, setQuery] = useState<string>(\"\");\n";

void test_the_accepted_form_lowers_to_a_resource() {
    services::ManifestService api;
    api.id = "demo.api";
    api.name = "Api";
    api.cpp_type = "demo::Api";
    api.header = "demo/api.hpp";
    api.methods.push_back({"loadFeed", {{"query", "string"}}, "string"});
    api.methods.push_back({"ping", {}, "int"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(api));

    const std::string text =
        app(kImports,
            std::string(kApi) +
                "  const q = useQuery({ queryKey: [\"feed\", id, query], queryFn: () => "
                "api.loadFeed(query) });\n"
                "  const p = useQuery({ queryKey: [\"ping\", id], queryFn: () => api.ping() });\n",
            "<View onClick={() => setQuery(\"x\")}><Text>{q.data}</Text>"
            "<Text>{q.isPending ? \"loading\" : \"ready\"}</Text>"
            "<Text>{q.isFetching ? \"busy\" : \"idle\"}</Text>"
            "<Text>{q.isError ? q.error : p.status}</Text></View>");
    const std::string source = text;
    const jsx::ModuleParseResult parsed = jsx::parse_module(source);
    const jsx::SourceMap map(source);
    check(parsed.ok(), "the file parses");
    if (!parsed.root) {
        return;
    }
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    check(!sink.has_errors(), "the shim pass reports nothing");
    const rules::AnalyzedModule analyzed = rules::analyze_module(
        *parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites, &manifest);
    check(!analyzed.has_errors(),
          "the rewritten file analyses: " + (analyzed.diagnostics.empty()
                                                 ? std::string()
                                                 : std::string(analyzed.diagnostics.front().code)));
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Nav.tsx", parsed.root.get(), &analyzed, &map}};
    const auto lowered = lowering::lower_project(sources, "nav");
    check(lowered.has_value(), first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* nav = find_component(*lowered, "Nav");
    check(nav != nullptr && nav->resources.size() == 2, "each query is one resource");
    if (nav == nullptr || nav->resources.size() != 2) {
        return;
    }
    check(nav->resources[0].id == "res::q" && nav->resources[0].method == "loadFeed" &&
              nav->resources[0].service == "svc::api" && nav->resources[0].type == "string",
          "the first is the method's resource, typed from the manifest");
    check(nav->resources[0].key.kind == ir::ExprKind::Ref &&
              nav->resources[0].key.id == "state::query",
          "its key is the call's argument");
    check(nav->resources[1].id == "res::p" && nav->resources[1].type == "int",
          "a no-argument method is a resource with an empty key");
}

void test_forms_outside_the_coverage_table() {
    const auto query = [&](std::string_view options, std::string_view use) {
        return app(kImports,
                   std::string(kApi) + "  const q = useQuery(" + std::string(options) + ");\n",
                   "<Text>{" + std::string(use) + "}</Text>");
    };
    const std::string good_key = "queryKey: [\"feed\", id]";
    const std::string good_fn = "queryFn: () => api.loadFeed(query)";
    expect_code("an option not built (staleTime)",
                query("{ " + good_key + ", " + good_fn + ", staleTime: 1000 }", "q.data"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("a key with no scope", query("{ queryKey: [\"feed\"], " + good_fn + " }", "q.data"),
                "TESSERA_SHIM_FORM");
    expect_code("a key that is not a tuple",
                query("{ queryKey: \"feed\", " + good_fn + " }", "q.data"), "TESSERA_SHIM_FORM");
    expect_code("a query function that is not a service method",
                query("{ " + good_key + ", queryFn: () => loadIt(query) }", "q.data"),
                "TESSERA_SHIM_FORM");
    expect_code(
        "a query function with a block body",
        query("{ " + good_key + ", queryFn: () => { return api.loadFeed(query); } }", "q.data"),
        "TESSERA_SHIM_FORM");
    expect_code("two arguments",
                query("{ " + good_key + ", queryFn: () => api.loadFeed(query, id) }", "q.data"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("a member of the result that is not built",
                query("{ " + good_key + ", " + good_fn + " }", "q.refetch"),
                "TESSERA_SHIM_UNSUPPORTED");
    expect_code("not an options object", query("api", "q.data"), "TESSERA_SHIM_FORM");
}

} // namespace

int main() {
    test_the_accepted_form_lowers_to_a_resource();
    test_forms_outside_the_coverage_table();
    return failures == 0 ? 0 : 1;
}
