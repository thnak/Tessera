// SPDX-License-Identifier: MIT

// The timer sugar of the shim pass (ADR-104 section 6, issue #1526): `useTimeout`, `useInterval`
// and `useDebouncedValue` are not new IR, they are the timer forms of an effect. `useNow` (issue
// #1611) is the same kind of rewrite around the `tesseraClock` intrinsic, the `now` timer.
//
//   useTimeout(fn, ms);              ->  useEffect(() => { tesseraTimeout(fn, ms); }, [ms]);
//   useInterval(fn, ms);             ->  useEffect(() => { tesseraInterval(fn, ms); }, [ms]);
//   const d = useDebouncedValue<T>(v, ms);
//     ->  const [d, tesseraDebounce_d] = useState<T>(v);
//         useEffect(() => { setTimeout(() => tesseraDebounce_d(v), ms); }, [v, ms]);
//   const now = useNow(ms);
//     ->  const [now, tesseraNow_now] = useState(1767225600000.0); // the preview instant
//         useEffect(() => { tesseraClock(tesseraNow_now, ms); }, [ms]);
//
// `tesseraTimeout` and `tesseraInterval` are `setTimeout` and `setInterval` that run the callback
// of the latest render when they fire (docs/specs/state-updates-v1.md section 4), so what `fn`
// reads is no dependency and never restarts the timer.
//
// The effect owns the timer, so a change of `ms` (or `v`) cancels the pending one and starts it
// again, which is the debounce, and unmount cancels it. `fn` is an arrow of setter, dispatch and
// service calls or the name of a declared handler; `ms` is a number literal or a name; `v` is a
// name.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

void rewrite_timer_hooks(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
