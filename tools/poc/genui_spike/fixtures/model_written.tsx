import { useState } from "tessera";
import { Card } from "tessera-ui/Card";
import { Heading } from "tessera-ui/Heading";
import { Stack } from "tessera-ui/Stack";
import { Badge } from "tessera-ui/Badge";
import { Chip } from "tessera-ui/Chip";
import { Button } from "tessera-ui/Button";

// Reference-corpus sample (ADR-140 section 5, issue #1802): a model-written triage board. It uses
// the common subset the compiled tier also accepts (typed state, records in state, derived list
// filter and map, conditional rendering, template text and handlers), so the benchmark's cost is
// the evaluator's on realistic generated UI rather than on a synthetic loop.
type Ticket = { id: int; title: string; priority: int; open: bool };

export function TriageBoard() {
  const [tickets, setTickets] = useState<Ticket[]>([
    { id: 1, title: "Login loop", priority: 2, open: true },
    { id: 2, title: "Export stalls", priority: 1, open: true },
    { id: 3, title: "Colour contrast", priority: 3, open: false },
    { id: 4, title: "Billing retry", priority: 2, open: true },
    { id: 5, title: "Sync conflict", priority: 1, open: true },
  ]);
  const [filter, setFilter] = useState<int>(0);
  const [expanded, setExpanded] = useState<bool>(false);
  const open = tickets.filter((t) => t.open).length;
  const urgent = tickets.filter((t) => t.priority === 1).length;
  const visible = tickets.filter((t) => (filter === 0 ? t.open : t.priority === filter));
  const heading = expanded ? "All tickets" : "Open tickets";
  return (
    <Card title="Support queue">
      <Stack direction="column" gap="md">
        <Heading level={2}>{heading}</Heading>
        <View className="filters">
          <Chip label="All" selected={filter === 0} onToggle={() => setFilter(0)}>
            <Text>All</Text>
          </Chip>
          <Chip label="Urgent" selected={filter === 1} onToggle={() => setFilter(1)}>
            <Text>Urgent</Text>
          </Chip>
          <Chip label="High" selected={filter === 2} onToggle={() => setFilter(2)}>
            <Text>High</Text>
          </Chip>
        </View>
        {visible.map((t) => (
          <View key={t.id} className="row">
            <Badge label={t.priority === 1 ? "P1" : t.priority === 2 ? "P2" : "P3"} tone="info" />
            <Text>{`${t.title} (#${t.id})`}</Text>
          </View>
        ))}
        <Text>{`${open} open, ${urgent} urgent`}</Text>
        <Button label="Clear closed" onPress={() => setTickets(tickets.filter((t) => t.open))}>
          <Text>Clear closed</Text>
        </Button>
        <Button label="Toggle detail" onPress={() => setExpanded(!expanded)}>
          <Text>{expanded ? "Hide" : "Show"}</Text>
        </Button>
        {expanded && <Text>{`Showing ${visible.length} of ${tickets.length}`}</Text>}
      </Stack>
    </Card>
  );
}
