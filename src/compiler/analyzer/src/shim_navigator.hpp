// SPDX-License-Identifier: MIT

// The `<Navigator>` rewrite of the shim pass (ADR-152, docs/specs/navigation-v1.md section 7):
// the route-transition policy of a window, written next to its `<Routes>`.
//
//   <Navigator effect="slide" duration="normal" sharedElements={false}> <Routes>...</Routes>
//   </Navigator>
//     ->  const tesseraRouterNavigator = useService<RouterService>();
//         useEffect(() => { tesseraRouterNavigator.set_transition("slide", 200, "", false); }, []);
//         <Fragment> <Routes>...</Routes> </Fragment>
//
// The options are literals (the policy is a compile-time property of the call site, like a
// `startViewTransition` spec): `effect` one of none, crossfade, circle-reveal, wipe, slide;
// `duration` a number of milliseconds or fast/normal/slow; `easing` a CSS easing string;
// `sharedElements` a flag or boolean literal. `Navigator` is an intrinsic of the shim pass, not an
// import, and a component the module declares or imports under that name wins over it.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

void rewrite_navigator(Module& module, DiagnosticSink& sink);

} // namespace tessera::compiler::jsx::shim
