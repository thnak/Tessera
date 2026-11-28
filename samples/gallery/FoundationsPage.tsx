// SPDX-License-Identifier: MIT

// The foundations gallery page (issue #240, ADR-047 item 10): Heading at every level,
// VisuallyHidden next to an icon-only mark, and Stack as column and
// row at several gaps and alignments. Nothing here keeps state; the host switches theme, density
// and direction.

import { Heading } from "./Heading";
import { VisuallyHidden } from "./VisuallyHidden";
import { Stack } from "./Stack";
import { Badge } from "./Badge";
import { Divider } from "./Divider";

export function FoundationsPage() {
  return (
    <View className="g-page">
      <Text className="g-title">Heading, VisuallyHidden, Stack</Text>
      <Heading level={1}>Level one</Heading>
      <Heading>Level two</Heading>
      <Heading level={3}>Level three</Heading>
      <Divider />
      <Stack direction="row" gap="md" align="center">
        <Badge label="Left" />
        <Badge label="Right" tone="accent" />
      </Stack>
      <Stack direction="row" gap="lg" align="start">
        <Badge label="Gap lg" tone="success" />
        <Badge label="Next" tone="warning" />
        <View className="g-mark">
          <VisuallyHidden><Text>Hidden text only a screen reader hears</Text></VisuallyHidden>
        </View>
      </Stack>
      <Stack gap="sm" align="center">
        <Badge label="Column, center" />
        <Badge label="Gap sm" tone="danger" />
      </Stack>
    </View>
  );
}
