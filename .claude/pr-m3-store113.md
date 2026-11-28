## Zustand shim: cross-file stores, aliased create, per-field dirty bits

- #1113: a store declared in one file (`export const useCart = create<Cart>()(...)`) is used from another (`import { useCart } from "./cart"`, also `as` aliases). `jsx::import_stores` records the declaring module's `StoreDecl` in `Module::imported_stores`; the hook rewrite, derived service requirement and dropped import names follow. The codegen driver parses the import closure first, then finishes files in import order (`finish_sources`). Single-source tools are tracked in #1121.
- #1115: the parser records the local name of the `zustand` `create` import and accepts type arguments on a call of it.
- #1114: a record-typed observable splits into one dirty bit per leaf (reusing `cell_bit_ids`); `obs::x.field` reads depend on that leaf only. The subscription keeps the previous value and marks changed leaves (scalars compared; list/optional leaves always marked). Non-record observables are unchanged byte for byte.

Tests: `shim_store_import` (new), `shim_store` (per-field bit and diff), `codegen_cli` (cross-file store through the driver). Verified on Windows (vs2026 release, 239 related ctest cases) and Linux GCC 15 (shim_store*, codegen CLI).

Closes #1113
Closes #1114
Closes #1115

🤖 Generated with [Claude Code](https://claude.com/claude-code)
