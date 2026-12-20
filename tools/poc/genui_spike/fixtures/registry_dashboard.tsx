import { useState } from "tessera";
import { Card } from "tessera-ui/Card";
import { Stack } from "tessera-ui/Stack";
import { Heading } from "tessera-ui/Heading";
import { Stat } from "tessera-ui/Stat";
import { Badge } from "tessera-ui/Badge";
import { Button } from "tessera-ui/Button";
import { Chip } from "tessera-ui/Chip";
import { Divider } from "tessera-ui/Divider";
import { ProgressBar } from "tessera-ui/ProgressBar";

// The compiled-component registry reference source (ADR-140 section 4, issue #1800). Every import
// is a linked component of the build-generated registry, so the same text compiles two ways: under
// the untrusted profile it instantiates the compiled declarations without reading a package source;
// under the trusted profile it lowers the package TSX (the interpret-everything baseline).
export function Dashboard() {
  const [level, setLevel] = useState<int>(0);
  return (
    <Card title="Operations">
      <Stack direction="column" gap="md">
        <Heading level={2}>Overview</Heading>
        <Stat label="Revenue" value="$48,200" delta="+4.2%" trend="up" tone="success" />
        <Badge label={level === 0 ? "All regions" : "Europe"} tone="success" />
        <ProgressBar value={40 + level * 25} />
        <Divider />
        <Button label="Refresh" onPress={() => setLevel(level + 1)}>
          <Text>Refresh</Text>
        </Button>
        <Chip label="Filter" selected={level > 0} onToggle={() => setLevel(level + 1)}>
          <Text>Filter</Text>
        </Chip>
      </Stack>
    </Card>
  );
}
