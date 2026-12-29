// SPDX-License-Identifier: MIT

// The Settings starter template (issues #240, #527 and #1063, docs/design/component-library.md
// section 8, stage 1). It is built only from public library components (Card, Stack, Heading,
// Divider, Spacer, Switch, Checkbox, RadioGroup, Radio, Select, Tooltip,
// ProgressBar, Details, TextField, Button)
// and the intrinsic Text, which stays intrinsic: a text run needs no wrapper (#1063). The page
// keeps the state; every control is the controlled contract the library documents. The
// host picks theme, density, text scale and direction, so the page holds no appearance logic.

import { useState } from "tessera";
import { Button } from "./Button";
import { Switch } from "./Switch";
import { Checkbox } from "./Checkbox";
import { RadioGroup } from "./RadioGroup";
import { Radio } from "./Radio";
import { Select } from "./Select";
import { Tooltip } from "./Tooltip";
import { ProgressBar } from "./ProgressBar";
import { Details } from "./Details";
import { TextField } from "./TextField";
import { Card } from "./Card";
import { Divider } from "./Divider";
import { Heading } from "./Heading";
import { Spacer } from "./Spacer";
import { Stack } from "./Stack";

export function SettingsPage() {
  const [email, setEmail] = useState<boolean>(true);
  const [push, setPush] = useState<boolean>(false);
  const [digest, setDigest] = useState<boolean>(true);
  const [motion, setMotion] = useState<boolean>(false);
  const [density, setDensity] = useState<int>(0);
  const [telemetry, setTelemetry] = useState<boolean>(false);
  const [language, setLanguage] = useState<int>(1);
  const [edits, setEdits] = useState<int>(0);
  const [saves, setSaves] = useState<int>(0);
  return (
    <View className="s-page">
      <Card>
        <Stack gap="md">
          <Stack gap="sm">
            <Heading level={1}>Settings</Heading>
            <Text className="s-note">Changes apply when you save.</Text>
          </Stack>

          <Divider />

          <Stack>
            <Heading>Profile</Heading>
            <TextField
              label="Display name"
              defaultValue="Ada Lovelace"
              helper="Shown to other people."
              onChange={() => setEdits(edits + 1)}
            />
          </Stack>

          <Divider />

          <Stack>
            <Heading>Language and region</Heading>
            <Select
              label="Language"
              options={[
                "English (United States)",
                "English (United Kingdom)",
                "Deutsch (Deutschland)",
              ]}
              controlled={true}
              value={language}
              onChange={(value: int) => {
                setLanguage(value);
                setEdits(edits + 1);
              }}
            />
          </Stack>

          <Divider />

          <Stack>
            <Heading>Notifications</Heading>
            <Switch
              label="Email notifications"
              controlled={true}
              checked={email}
              onToggle={() => {
                setEmail(!email);
                setEdits(edits + 1);
              }}
            >
              <Text>Email notifications</Text>
            </Switch>
            <Switch
              label="Push notifications"
              controlled={true}
              checked={push}
              onToggle={() => {
                setPush(!push);
                setEdits(edits + 1);
              }}
            >
              <Text>Push notifications</Text>
            </Switch>
            <Checkbox
              label="Weekly digest"
              controlled={true}
              checked={digest}
              onToggle={() => {
                setDigest(!digest);
                setEdits(edits + 1);
              }}
            >
              <Text>Weekly digest</Text>
            </Checkbox>
          </Stack>

          <Divider />

          <Stack>
            <Heading>Appearance</Heading>
            <RadioGroup label="Density">
              <Radio
                label="Comfortable"
                selected={density === 0}
                onSelect={() => {
                  setDensity(0);
                  setEdits(edits + 1);
                }}
              >
                <Text>Comfortable</Text>
              </Radio>
              <Radio
                label="Compact"
                selected={density === 1}
                onSelect={() => {
                  setDensity(1);
                  setEdits(edits + 1);
                }}
              >
                <Text>Compact</Text>
              </Radio>
            </RadioGroup>
            <Switch
              label="Reduce motion"
              controlled={true}
              checked={motion}
              onToggle={() => {
                setMotion(!motion);
                setEdits(edits + 1);
              }}
            >
              <Text>Reduce motion</Text>
            </Switch>
          </Stack>

          <Divider />

          <Stack>
            <Heading>Storage</Heading>
            <ProgressBar label="Storage used" value={62} max={100} />
            <Text className="s-note">6.2 GB of 10 GB used</Text>
          </Stack>

          <Divider />

          <Details summary="Advanced">
            <Checkbox
              label="Share diagnostics"
              controlled={true}
              checked={telemetry}
              onToggle={() => {
                setTelemetry(!telemetry);
                setEdits(edits + 1);
              }}
            >
              <Text>Share anonymous diagnostics</Text>
            </Checkbox>
          </Details>

          <Stack direction="row" align="center">
            <Text className="s-note">
              {edits === saves ? "All changes saved" : "Unsaved changes"}
            </Text>
            <Spacer />
            <Tooltip text="Saves every change on this screen">
              <Button label="Save" variant="primary" onPress={() => setSaves(edits)}>
                <Text>Save</Text>
              </Button>
            </Tooltip>
          </Stack>
        </Stack>
      </Card>
    </View>
  );
}
