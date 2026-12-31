// SPDX-License-Identifier: MIT

#include "shim_table.hpp"

#include <iterator>

namespace tessera::compiler::jsx::shim {
namespace {

using enum Status;

constexpr std::string_view kRouter = "react-router-dom";
constexpr std::string_view kRouterCore = "react-router";
constexpr std::string_view kZustand = "zustand";
constexpr std::string_view kReactI18next = "react-i18next";
constexpr std::string_view kI18next = "i18next";
constexpr std::string_view kHookForm = "react-hook-form";
constexpr std::string_view kHookResolvers = "@hookform/resolvers/zod";
constexpr std::string_view kZod = "zod";

constexpr std::string_view kRootHint =
    "there is no router component: the app root provides the NavController (navigation-v1.md); "
    "delete the wrapper";

// `react-router` is the same table as `react-router-dom`; `find_row` folds the two.
constexpr Row kRows[] = {
    {kRouter, "useNavigate", Supported, "const navigate = useNavigate(); navigate(\"/path\")"},
    {kRouter, "Routes", Supported,
     "<Routes><Route path=\"/orders/:id\" element={<Order />} /></Routes>, patterns of the "
     "app root's RouteTable"},
    {kRouter, "Route", Supported,
     "a child of Routes or of another Route: path, element, index and nested Routes"},
    {kRouter, "Outlet", Supported,
     "<Outlet /> in a layout component that declares children: Children (the nested route's slot)"},
    {kRouter, "Link", Supported, "<Link to=\"/path\">text</Link>"},
    {kRouter, "NavLink", Supported,
     "<NavLink to=\"/path\" end className={(s) => s.isActive ? \"on\" : \"off\"}>text</NavLink>"},
    {kRouter, "useParams", Supported,
     "const { id } = useParams(); (destructured, the names the route's pattern declares)"},
    {kRouter, "useOutletContext", Supported,
     "const ctx = useOutletContext<Row>(); with <Outlet context={ctx} /> in the layout, ctx a "
     "typed "
     "const (a synthesized static context per value type)"},
    {kRouter, "useOutlet", Supported,
     "const outlet = useOutlet(); with {outlet} placed in the layout (the same slot as <Outlet "
     "/>)"},
    {kRouter, "useSearchParams", Supported,
     "const [searchParams, setSearchParams] = useSearchParams(); searchParams.get(\"page\"), "
     "setSearchParams({ page: next })"},
    {kRouter, "Navigate", Supported, "<Navigate to=\"/login\" replace />"},
    {kRouter, "useBlocker", Supported,
     "const blocker = useBlocker(dirty); blocker.state === \"blocked\", blocker.proceed(), "
     "blocker.reset()"},
    {kRouter, "useLocation", Supported,
     "const { pathname, search, hash } = useLocation(); (destructured, three members only)"},
    {kRouter, "BrowserRouter", Unsupported, kRootHint},
    {kRouter, "HashRouter", Unsupported, kRootHint},
    {kRouter, "MemoryRouter", Unsupported, kRootHint},
    {kRouter, "RouterProvider", Unsupported, kRootHint},
    {kRouter, "createBrowserRouter", Unsupported, kRootHint},
    {kRouter, "useLoaderData", Unsupported,
     "load data with useResource (pending-ui-v1.md), not a route loader"},
    {kRouter, "useNavigation", Unsupported, "read isPending from useTransition (pending-ui-v1.md)"},
    {kRouter, "Form", Unsupported,
     "use the library Form (forms-and-validation-v1.md), not a routed form"},
    {kRouter, "ScrollRestoration", Unsupported,
     "scroll restoration is the restore snapshot (state-restoration-v1.md)"},

    {kZustand, "create", Supported,
     "const useCart = create<Cart>()((set, get) => ({ count: 0, add: () => set((s) => ({ count: "
     "s.count + 1 })) })); const count = useCart((s) => s.count)"},
    {kZustand, "createStore", Unsupported, "use create; a vanilla store has no TSX reader"},
    {kZustand, "useStore", Unsupported, "use the hook create returned"},
    {kZustand, "shallow", Unsupported,
     "selectors compare by value already (store-i18n-shims-v1.md section 3)"},
    {kZustand, "useShallow", Unsupported,
     "selectors compare by value already (store-i18n-shims-v1.md section 3)"},

    {kReactI18next, "useTranslation", Supported,
     "const { t } = useTranslation(); t(\"key\", { n })"},
    {kReactI18next, "Trans", Unsupported,
     "write the message with t() and interpolation values; rich-text children have no form"},
    {kReactI18next, "withTranslation", Unsupported, "use the useTranslation hook"},
    {kReactI18next, "I18nextProvider", Unsupported,
     "the app root provides the LocaleService; delete the wrapper"},
    {kReactI18next, "initReactI18next", Unsupported,
     "configure the catalog on the LocaleService in C++ (i18n-v1.md)"},
    {kI18next, "t", Supported, "t(\"key\", { n }) with a literal key, while rendering"},
    {kI18next, "changeLanguage", Supported, "changeLanguage(\"fr\") in a handler or an effect"},
    {kI18next, "init", Unsupported,
     "configure the catalog on the LocaleService in C++ (i18n-v1.md)"},
    {kI18next, "use", Unsupported, "plugins are not run: no JS runtime (ADR-024)"},
    {kI18next, "createInstance", Unsupported, "there is one LocaleService per app scope"},

    {kHookForm, "useForm", Supported,
     "const { register, handleSubmit, reset, setValue, trigger, formState: { errors } } = "
     "useForm({ "
     "resolver: "
     "zodResolver(schema), defaultValues: { name: \"\" } })"},
    {kHookForm, "Controller", Supported,
     "<Controller name=\"x\" control={control} render={({ field }) => <input {...field} />} />"},
    {kHookForm, "useFieldArray", Unsupported,
     "the list editor lowering is not in this slice; model the rows with a list state"},
    {kHookForm, "useWatch", Supported, "const x = useWatch({ control, name: \"x\" })"},
    {kHookForm, "useFormContext", Unsupported, "pass the values and callbacks as props"},
    {kHookForm, "FormProvider", Unsupported, "pass the values and callbacks as props"},
    {kHookForm, "useController", Unsupported, "use <Controller> or register"},
    {kHookResolvers, "zodResolver", Supported,
     "resolver: zodResolver(schema) of a z.object in the file"},
    {kZod, "z", Supported,
     "z.object({ name: z.string().min(2), age: z.number().int().min(18), role: z.enum([\"a\", "
     "\"b\"]) })"},
};

constexpr std::string_view fold(std::string_view package) noexcept {
    return package == kRouterCore ? kRouter : package;
}

} // namespace

const Row* find_row(std::string_view package, std::string_view name) noexcept {
    for (const Row& row : kRows) {
        if (row.package == fold(package) && row.name == name) {
            return &row;
        }
    }
    return nullptr;
}

bool is_known_package(std::string_view package) noexcept {
    const std::string_view folded = fold(package);
    return folded == kRouter || folded == kZustand || folded == kReactI18next ||
           folded == kI18next || folded == kHookForm || folded == kHookResolvers || folded == kZod;
}

std::string_view unlisted_hint(std::string_view package) noexcept {
    const std::string_view folded = fold(package);
    if (folded == kRouter) {
        return "see docs/specs/router-shim-v1.md section 3 for the covered names";
    }
    if (folded == kZustand) {
        return "see docs/specs/store-i18n-shims-v1.md section 3 for the covered names";
    }
    if (folded == kHookForm || folded == kHookResolvers || folded == kZod) {
        return "see docs/specs/forms-and-validation-v1.md section 10.4 for the covered names";
    }
    return "see docs/specs/store-i18n-shims-v1.md section 5 for the covered names";
}

} // namespace tessera::compiler::jsx::shim
