import { useState } from "tessera";
import { Card } from "tessera-ui/Card";
import { Badge } from "tessera-ui/Badge";
import { Heading } from "tessera-ui/Heading";
import { Button } from "tessera-ui/Button";

export function WeeklyCard() {
  const [open, setOpen] = useState<bool>(false);
  return (
    <Card title="Weekly summary">
      <Heading level={3}>Revenue</Heading>
      <View className="row">
        <Text>Total</Text>
        <Text>$12,400</Text>
      </View>
      <Badge label="On track" tone="success" />
      {open && <Text>Orders grew 8 percent over last week.</Text>}
      <Button label="Toggle details" onPress={() => setOpen(!open)}>
        <Text>{open ? "Hide" : "Show"}</Text>
      </Button>
    </Card>
  );
}
