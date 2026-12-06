Leftovers of #656 after the pending-UI landing (ADR-067 Accepted 2026-11-28). Recorded in docs/specs/pending-ui-v1.md decisions 10 to 15.

- [ ] `.error` has a generated form (only `.status` and typed scalar `.data` generate).
- [ ] The data-store adapter (`StoreResource`) publishes typed `.data`; automatic store-to-`ResourceView` binding (today the host binds one per resource).
- [ ] A resource in an effect dependency list.
- [ ] `useDeferredValue` over a prop (today a `useState` name only).
- [ ] Check the resource key against the service method's parameters.
- [ ] Bindings that read `res::`, `isPending` or a deferred value refresh without the host calling `update()` after `pending_sync()` (dirty masks do not track `res::`).
- [ ] `useHotkeys`-style target-less behaviors cannot attach through `Instance::attach`.
- Preview support stays #657 (V1-M4).