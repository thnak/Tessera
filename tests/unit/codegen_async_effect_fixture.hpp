// SPDX-License-Identifier: MIT

// The TSX of the async-effect golden fixture (ADR-104 decision 2, issue #1524), lowered end to end
// by `codegen_async_effect_tests` into the committed
// `tests/golden/codegen/async_effect/Pulse.g.hpp`:
//
// - the first effect uses `useAsyncEffect` with `await sleep(ms)` and an `onError` callback;
//   `sleep(ms)` with an `int` argument.
// - the second uses the `useEffect(() => { void run(); async function run() { ... } }, [deps],
//   onError)` spelling, so both front-end forms and the `try` wrapper `onError` lowers to are
//   pinned in the generated C++.

#pragma once

namespace codegen_async_effect_fixture {

inline constexpr const char* kPulse =
    R"(import { useState, useEffect, useAsyncEffect } from "tessera";
export function Pulse() {
  const [stage, setStage] = useState<int>(0);
  const [delay, setDelay] = useState<int>(500);
  useAsyncEffect(async () => {
    setStage(1);
    await sleep(delay);
    setStage(2);
  }, [delay], (e) => { setStage(3); });
  useEffect(() => {
    void tick();
    async function tick() {
      setStage(stage + 1);
      await sleep(delay);
    }
  }, [stage, delay], () => { setStage(4); });
  return (
    <View onClick={() => { setDelay(1000); }}>
      <Text>{stage}</Text>
    </View>
  );
}
)";

} // namespace codegen_async_effect_fixture
