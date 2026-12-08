// Typings of the react-router-dom shim (docs/specs/router-shim-v1.md). Only the names of the
// coverage table are declared, so an editor flags the rest before the compiler does. `@status` is the
// table's status column: `supported` lowers today.

/** @status supported. Call in a handler or an effect; never while rendering. */
export type NavigateFunction = {
  (to: string, options?: { replace?: boolean }): void;
  (delta: -1): void;
};

/** @status supported. Lowers to `useService<RouterService>()`. */
export function useNavigate(): NavigateFunction;

/** @status supported. Destructure only: `const { id } = useParams();`, strings, one keyed read per name. */
export function useParams(): Record<string, string>;
/**
 * @status supported. `const ctx = useOutletContext<Row>();` in a screen; `Row` is declared in the
 * same file and the layout passes `<Outlet context={ctx} />` with `const ctx: Row = ...`.
 */
export function useOutletContext<T>(): T;
/** @status supported. `const outlet = useOutlet();` in a layout that declares `children: Children`; `{outlet}` is its children slot. */
export function useOutlet(): unknown;
/** @status supported. Destructure only: `const { pathname, search, hash } = useLocation();`. */
export function useLocation(): { pathname: string; search: string; hash: string };
/** @status supported. Holds only `Route` elements; the app root owns the RouteTable. */
export function Routes(props: { children: unknown }): unknown;
/**
 * @status supported. `path` is a static pattern of the table (absolute at the top, relative or
 * absolute-under-parent when nested); `index` marks a parent's own pattern; a Route holding Routes
 * is a layout whose element declares `children: Children` and places `<Outlet />`.
 */
export function Route(props: {
  path?: string;
  index?: boolean;
  element: unknown;
  children?: unknown;
}): unknown;
/**
 * @status supported. In an element of a layout component that declares `children: Children`; the
 * only prop is `context={name}`, a typed const of the layout (see `useOutletContext`).
 */
export function Outlet(props?: { context?: unknown }): unknown;
/** @status supported. Lowers to `a href`; `to` is a static string, no `replace`/`state`. */
export function Link(props: { to: string; className?: string; children?: unknown }): unknown;
/** @status supported. `isActive` is the only state; the function is one expression. */
export function NavLink(props: {
  to: string;
  end?: boolean;
  className?: string | ((state: { isActive: boolean }) => string);
  children?: unknown;
}): unknown;

/**
 * @status supported. `const blocker = useBlocker(dirty);` with a name as the condition;
 * `blocker.state === "blocked"`, `blocker.proceed()`, `blocker.reset()`. No function condition, no `location`.
 */
export function useBlocker(when: boolean): { state: "unblocked" | "blocked"; proceed(): void; reset(): void };
/**
 * @status supported. `const [searchParams, setSearchParams] = useSearchParams();`, `searchParams.get("k")` with
 * a literal key (`""` when absent), `setSearchParams({ k: v })` one key per call (merges; `""` removes).
 */
export function useSearchParams(): [
  { get(key: string): string },
  (next: Record<string, string>) => void,
];
/** @status supported. Navigates when it mounts; `replace` is a flag or a boolean literal. */
export function Navigate(props: { to: string; replace?: boolean }): unknown;
