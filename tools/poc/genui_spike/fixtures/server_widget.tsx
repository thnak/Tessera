import { useState } from "tessera";
import { Card } from "tessera-ui/Card";
import { Heading } from "tessera-ui/Heading";
import { Stack } from "tessera-ui/Stack";
import { Meter } from "tessera-ui/Meter";
import { ProgressBar } from "tessera-ui/ProgressBar";
import { Badge } from "tessera-ui/Badge";
import { Button } from "tessera-ui/Button";

// Reference-corpus sample (ADR-140 section 5, issue #1802): a trusted server-shipped widget. A
// server fetches it by version and the app evaluates it locally; it displays a compact service
// health snapshot, derives hot counts and window load, and reacts to refresh/pause controls.
type Reading = { service: string; load: int };

export function ServiceStatus() {
  const [readings, setReadings] = useState<Reading[]>([
    { service: "API", load: 42 },
    { service: "Auth", load: 61 },
    { service: "Billing", load: 78 },
    { service: "Search", load: 55 },
    { service: "Notify", load: 37 },
  ]);
  const [window, setWindow] = useState<int>(1);
  const [paused, setPaused] = useState<bool>(false);
  const hot = readings.filter((r) => r.load > 60).length;
  const span = window * 15;
  const policy = span < 40 ? "calm" : span < 70 ? "busy" : "saturated";
  return (
    <Card title="Service status">
      <Stack direction="column" gap="sm">
        <Heading level={2}>{paused ? "Paused" : "Live"}</Heading>
        {readings.map((r) => (
          <View key={r.service} className="reading">
            <Text>{r.service}</Text>
            <Meter label={r.service} value={r.load} min={0} max={100} low={30} high={80} optimum={20} />
          </View>
        ))}
        <ProgressBar label="Window load" value={span} max={100} />
        <Badge label={`${hot} hot`} tone={hot > 1 ? "warning" : "success"} />
        <Text>{`window ${window}, ${policy}`}</Text>
        <View className="actions">
          <Button label="Refresh" onPress={() => setWindow(window < 6 ? window + 1 : 1)}>
            <Text>Refresh</Text>
          </Button>
          <Button label="Pause" onPress={() => setPaused(!paused)}>
            <Text>{paused ? "Resume" : "Pause"}</Text>
          </Button>
        </View>
      </Stack>
    </Card>
  );
}
