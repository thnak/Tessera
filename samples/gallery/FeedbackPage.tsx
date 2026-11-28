// SPDX-License-Identifier: MIT

// The feedback gallery page (issue #240, ADR-047 item 10): Spinner and Skeleton, the two looping
// animations of the library. The goldens capture it at fixed times (`--advance-ms`), so the turn
// of the ring and the pulse of the placeholders are pinned at known phases. The host switches
// theme; the page holds no appearance logic.

import { Spinner } from "./Spinner";
import { Skeleton } from "./Skeleton";

export function FeedbackPage() {
  return (
    <View className="g-page">
      <Text className="g-title">Spinner and Skeleton</Text>
      <View className="g-row">
        <Spinner label="Loading" />
        <Text>Loading</Text>
      </View>
      <View className="g-row">
        <Skeleton circle={true} />
        <View>
          <Skeleton />
          <Skeleton />
        </View>
      </View>
      <Skeleton block={true} />
    </View>
  );
}
