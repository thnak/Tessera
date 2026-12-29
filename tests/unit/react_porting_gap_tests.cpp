// SPDX-License-Identifier: MIT

// React porting gaps (#1533): TypeScript a real app writes, run through the front end, lowering
// and code generation from source text.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <string>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;

// The codegen errors of a one-file project, joined; empty when it generates.
std::string generate_errors(const std::string& source, bool expand = false) {
    Project project;
    project.add(expand ? parse_file_expanded("ui/Page.tsx", source)
                       : parse_file("ui/Page.tsx", source));
    auto lowered = project.lower("demo");
    check(lowered.has_value(), "the module lowers: " + source);
    if (!lowered) {
        return "not lowered";
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.types = std::move(lowered->types);
    module.stylesheets = std::move(lowered->stylesheets);
    module.stores = std::move(lowered->stores);
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    std::string text;
    if (!result) {
        for (const std::string& error : result.error()) {
            text += error + "\n";
        }
    }
    return text;
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

void test_cpp_keyword_names_are_refused() {
    const std::string state =
        generate_errors("function Page() {\n  const [long, setLong] = useState<int>(0);\n"
                        "  return <div onClick={() => setLong(long + 1)}>{long}</div>;\n}\n");
    check(contains(state, "state `long` of `Page`"), "a keyword state is named: " + state);
    const std::string field = generate_errors(
        "type Row = { short: string };\n"
        "function Page({ row }: { row: Row }) {\n  return <div>{row.short}</div>;\n}\n");
    check(contains(field, "record field `short` of `Row`"), "a keyword field: " + field);
    check_eq(generate_errors("function Page({ register }: { register: () => void }) {\n"
                             "  return <div onClick={register}>x</div>;\n}\n"),
             "", "a callback prop is stored under a prefixed name");
}

void test_optional_chain_over_non_optional_bases() {
    const std::string required = "type U = { name: string };\n"
                                 "function Page({ u }: { u: U }) {\n"
                                 "  return <div>{u?.name}</div>;\n}\n";
    check_eq(generate_errors(required), "", "`?.` over a required record generates");
    const std::string omittable = "type U = { name: string };\n"
                                  "function Page({ u }: { u?: U }) {\n"
                                  "  return <div>{u?.name}</div>;\n}\n";
    check_eq(generate_errors(omittable), "", "`?.` over an omittable record prop generates");
    const std::string plain =
        generate_errors("type U = { name: string };\n"
                        "function Page({ u }: { u?: U }) {\n  return <div>{u.name}</div>;\n}\n");
    check(contains(plain, "may be null") && contains(plain, "u?.name"),
          "a plain field read of a nullable record names the fix: " + plain);
    const std::string passed =
        generate_errors("type U = { name: string };\n"
                        "function Show({ u }: { u: U }) { return <div>{u.name}</div>; }\n"
                        "function Page({ u }: { u?: U }) { return <Show u={u} />; }\n");
    check(contains(passed, "may be null"), "a nullable record for a required prop: " + passed);
}

void test_function_type_aliases() {
    const std::string source =
        "type Nav = (href: string) => void;\n"
        "type Actions = { go: Nav };\n"
        "const C = createContext<Nav>(null);\n"
        "const R = createContext<Actions>({ go: null });\n"
        "function Child() {\n"
        "  const nav = useContext(C);\n  const a = useContext(R);\n"
        "  return <div onClick={() => { nav(\"x\"); a.go(\"y\"); }}>go</div>;\n}\n"
        "function Page() {\n"
        "  const [v, setV] = useState<string>(\"\");\n"
        "  const pick = (href: string) => setV(href);\n"
        "  return <C.Provider value={pick}><R.Provider value={{ go: pick }}>"
        "<Child /><span>{v}</span></R.Provider></C.Provider>;\n}\n";
    check_eq(generate_errors(source), "", "a handler type alias names a context and a member");
}

void test_context_imported_from_another_file() {
    Project project;
    project.add(parse_file(
        "ui/theme.tsx", "export type Theme = { accent: string };\n"
                        "export const ThemeContext = createContext<Theme>({ accent: \"b\" });\n"));
    auto page = parse_file_raw(
        "ui/Page.tsx",
        "import { ThemeContext } from \"./theme\";\n"
        "function Child() { const t = useContext(ThemeContext); return <span>{t.accent}</span>; }\n"
        "function Page() {\n"
        "  return <ThemeContext.Provider value={{ accent: \"r\" }}><Child />"
        "</ThemeContext.Provider>;\n}\n");
    jsx::import_contexts(*page->parsed.root, *project.fixtures.front()->parsed.root, "./theme");
    page->analyzed = rules::analyze_module(*page->parsed.root, page->map);
    check(!page->analyzed.has_errors(), "the importer resolves the context");
    project.add(std::move(page));
    check(project.lower("demo").has_value(),
          "a provider and consumer of an imported context lower");
}

void test_zod_inferred_types_and_coercion() {
    const std::string source =
        "import { useForm } from \"react-hook-form\";\n"
        "import { zodResolver } from \"@hookform/resolvers/zod\";\n"
        "import { z } from \"zod\";\n"
        "const schema = z.object({ name: z.string().min(1), age: z.coerce.number().int() });\n"
        "type Values = z.infer<typeof schema>;\n"
        "function Page() {\n"
        "  const [saved, setSaved] = useState<string>(\"\");\n"
        "  const { register, handleSubmit } = useForm<Values>({ resolver: zodResolver(schema) });\n"
        "  const submit = (data: Values) => setSaved(data.name);\n"
        "  return <form onSubmit={handleSubmit(submit)}><input {...register(\"name\")} />"
        "<input {...register(\"age\")} /><span>{saved}</span></form>;\n}\n";
    check_eq(generate_errors(source, true), "", "a z.infer form type and z.coerce generate");
}

void test_constant_record_rows() {
    const std::string types = "type Tab = { id: string; n: int };\n";
    const std::string page =
        "function Bar({ tabs }: { tabs: Tab[] }) {\n"
        "  return <div>{tabs.map((t) => <span key={t.id}>{t.id}</span>)}</div>;\n}\n"
        "function Page() {\n  return <div>{TABS.map((t) => <span key={t.id}>{t.n}</span>)}"
        "{TABS.filter((t) => t.n > 0).map((t) => <span key={t.id}>{t.id}</span>)}"
        "<Bar tabs={TABS} /></div>;\n}\n";
    check_eq(generate_errors(types + "const TABS: Tab[] = [{ id: \"a\", n: -1 }];\n" + page), "",
             "a typed constant table is a list source and a list prop");
}

void test_watch_and_get_values_read_a_field() {
    const std::string source =
        "import { useForm } from \"react-hook-form\";\n"
        "function Page() {\n"
        "  const [sent, setSent] = useState<string>(\"\");\n"
        "  const { register, handleSubmit, watch, getValues } = useForm();\n"
        "  const name = watch(\"name\");\n"
        "  const show = () => setSent(getValues(\"name\"));\n"
        "  return <form onSubmit={handleSubmit((d) => setSent(d.name))}>"
        "<input {...register(\"name\")} /><span onClick={show}>{name}{sent}</span></form>;\n}\n";
    check_eq(generate_errors(source, true), "", "watch and getValues read the field's mirror");
}

} // namespace

int main() {
    test_cpp_keyword_names_are_refused();
    test_optional_chain_over_non_optional_bases();
    test_function_type_aliases();
    test_context_imported_from_another_file();
    test_zod_inferred_types_and_coercion();
    test_constant_record_rows();
    test_watch_and_get_values_read_a_field();
    return failures == 0 ? 0 : 1;
}
