import { useState } from "tessera";
import { Card } from "tessera-ui/Card";
import { Heading } from "tessera-ui/Heading";
import { Stack } from "tessera-ui/Stack";
import { Label } from "tessera-ui/Label";
import { Checkbox } from "tessera-ui/Checkbox";
import { Switch } from "tessera-ui/Switch";
import { Chip } from "tessera-ui/Chip";
import { Badge } from "tessera-ui/Badge";
import { Divider } from "tessera-ui/Divider";
import { ProgressBar } from "tessera-ui/ProgressBar";
import { Button } from "tessera-ui/Button";

// A signup preferences form: toggles, a plan picker made of chips, a step counter and a submit
// button that reveals a confirmation. State only; nothing here touches the outside world.
export function Preferences() {
  const [news, setNews] = useState<bool>(true);
  const [digest, setDigest] = useState<bool>(false);
  const [terms, setTerms] = useState<bool>(false);
  const [dark, setDark] = useState<bool>(false);
  const [compact, setCompact] = useState<bool>(false);
  const [plan, setPlan] = useState<int>(0);
  const [seats, setSeats] = useState<int>(1);
  const [step, setStep] = useState<int>(1);
  const [submitted, setSubmitted] = useState<bool>(false);
  const [attempts, setAttempts] = useState<int>(0);

  const ready = terms && seats > 0;
  const planName = plan === 0 ? "Free" : plan === 1 ? "Team" : "Business";
  const price = plan === 0 ? 0 : plan === 1 ? seats * 8 : seats * 20;

  return (
    <Card title="Account preferences">
      <Stack direction="column" gap="md">
        <Heading level={2}>Notifications</Heading>
        <Checkbox label="Product news" checked={news} controlled={true} onChange={(v: bool) => setNews(v)}>
          <Text>Product news</Text>
        </Checkbox>
        <Checkbox label="Weekly digest" checked={digest} controlled={true} onChange={(v: bool) => setDigest(v)}>
          <Text>Weekly digest</Text>
        </Checkbox>
        <Divider />
        <Heading level={2}>Appearance</Heading>
        <Switch label="Dark mode" checked={dark} controlled={true} onChange={(v: bool) => setDark(v)}>
          <Text>Dark mode</Text>
        </Switch>
        <Switch label="Compact density" checked={compact} controlled={true} onChange={(v: bool) => setCompact(v)}>
          <Text>Compact density</Text>
        </Switch>
        <Divider />
        <Heading level={2}>Plan</Heading>
        <View className="plans">
          <Chip label="Free" selected={plan === 0} onToggle={() => setPlan(0)}>
            <Text>Free</Text>
          </Chip>
          <Chip label="Team" selected={plan === 1} onToggle={() => setPlan(1)}>
            <Text>Team</Text>
          </Chip>
          <Chip label="Business" selected={plan === 2} onToggle={() => setPlan(2)}>
            <Text>Business</Text>
          </Chip>
        </View>
        <View className="seats">
          <Label label="Seats" required={true} />
          <Button label="Fewer seats" onPress={() => setSeats(seats > 1 ? seats - 1 : 1)}>
            <Text>-</Text>
          </Button>
          <Text>{seats}</Text>
          <Button label="More seats" onPress={() => setSeats(seats < 50 ? seats + 1 : 50)}>
            <Text>+</Text>
          </Button>
        </View>
        <View className="summary">
          <Badge label={planName} tone="info" />
          <Text>{`${seats} seats, ${price} per month`}</Text>
        </View>
        <ProgressBar label="Setup progress" value={step * 25} max={100} />
        <Checkbox label="I accept the terms" checked={terms} controlled={true} onChange={(v: bool) => setTerms(v)}>
          <Text>I accept the terms</Text>
        </Checkbox>
        <View className="actions">
          <Button label="Previous step" onPress={() => setStep(step > 1 ? step - 1 : 1)}>
            <Text>Back</Text>
          </Button>
          <Button label="Next step" onPress={() => setStep(step < 4 ? step + 1 : 4)}>
            <Text>Next</Text>
          </Button>
          <Button
            label="Save preferences"
            variant="primary"
            disabled={!ready}
            onPress={() => {
              setAttempts(attempts + 1);
              setSubmitted(ready);
            }}
          >
            <Text>Save</Text>
          </Button>
        </View>
        {submitted && <Badge label="Saved" tone="success" />}
        {!ready && attempts > 0 && <Text>Accept the terms to continue.</Text>}
      </Stack>
    </Card>
  );
}
