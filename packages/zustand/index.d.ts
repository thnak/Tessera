// Typings of the zustand-shaped store shim (docs/specs/store-i18n-shims-v1.md section 3).
// `@status supported` (front end): lowers to a generated store service; the C++ class is a follow-up.

type SetState<T> = (partial: Partial<T> | ((state: T) => Partial<T>)) => void;
type GetState<T> = () => T;

/** @status supported (#1045, front end). Curried form only: `create<State>()((set, get) => ({ ... }))`. */
export function create<T>(): (
  initializer: (set: SetState<T>, get: GetState<T>) => T,
) => <U>(selector: (state: T) => U) => U;
