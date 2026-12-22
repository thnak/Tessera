// SPDX-License-Identifier: MIT

// The `settings` template of `tessera new` (issue #1062, docs/guides/project-generator.md): the
// Settings starter page built from the bundled library components (Heading, Divider, Spacer, Stack,
// Switch, RadioGroup, Radio, Button of packages/tessera-ui) instead of plain Views and per-app
// copies. The generated project resolves them through the `packages` entry of its tessera.json
// (PackageRoots, issue #70); the CMake file stages the package into `packages/tessera-ui` from the
// Tessera checkout at configure time, because a package root is project-relative by contract.
//
// Pure text, like the rest of the generator: the output depends on `Options` alone.

#include "new_project_internal.hpp"

#include <string>
#include <vector>

namespace tessera::generator::internal {

const std::vector<std::string>& settings_components() {
    // Button renders a Spinner while loading, so the Spinner sources must be in the build too.
    static const std::vector<std::string> kNames{"Heading",    "Divider", "Spacer",
                                                 "Stack",      "Switch",  "Spinner",
                                                 "RadioGroup", "Radio",   "Button"};
    return kNames;
}

std::string settings_tsx() {
    return R"TSX(// SPDX-License-Identifier: MIT
//
// The Settings starter: library components only (imports resolve through the `packages` entry of
// tessera.json). `tessera_codegen` turns this file into App.g.hpp (ADR-040); the developer half is
// src/App.hpp. Replace the labels and state with your own.

import { useState } from "tessera";
import { Heading } from "tessera-ui/Heading";
import { Divider } from "tessera-ui/Divider";
import { Spacer } from "tessera-ui/Spacer";
import { Stack } from "tessera-ui/Stack";
import { Switch } from "tessera-ui/Switch";
import { RadioGroup } from "tessera-ui/RadioGroup";
import { Radio } from "tessera-ui/Radio";
import { Button } from "tessera-ui/Button";

export function App() {
  const [notifications, setNotifications] = useState<boolean>(true);
  const [sound, setSound] = useState<boolean>(false);
  const [density, setDensity] = useState<int>(0);
  const [saves, setSaves] = useState<int>(0);

  return (
    <View className="settings">
      <Stack gap="lg">
        <Heading level={1}>Settings</Heading>
        <Divider />
        <Stack>
          <Heading>Notifications</Heading>
          <Switch
            label="Notifications"
            controlled={true}
            checked={notifications}
            onToggle={() => setNotifications(!notifications)}
          >
            <Text>Show notifications</Text>
          </Switch>
          <Switch label="Sound" controlled={true} checked={sound} onToggle={() => setSound(!sound)}>
            <Text>Play a sound</Text>
          </Switch>
        </Stack>
        <Divider />
        <Stack>
          <Heading>Density</Heading>
          <RadioGroup label="Density">
            <Radio label="Comfortable" selected={density === 0} onSelect={() => setDensity(0)}>
              <Text>Comfortable</Text>
            </Radio>
            <Radio label="Compact" selected={density === 1} onSelect={() => setDensity(1)}>
              <Text>Compact</Text>
            </Radio>
          </RadioGroup>
        </Stack>
        <Spacer />
        <Stack direction="row">
          <Spacer />
          <Button label="Save" onPress={() => setSaves(saves + 1)}>
            <Text>Save ({saves})</Text>
          </Button>
        </Stack>
      </Stack>
    </View>
  );
}
)TSX";
}

// The page frame only: every control's look is the library sheet, which main.cpp loads ahead of
// this file together with the Instrument theme tokens it reads.
std::string settings_css() {
    return R"CSS(/* SPDX-License-Identifier: MIT */

/* The page frame; the controls are styled by the library sheets and theme tokens. */

.settings {
  display: flex;
  flex-direction: column;
  flex-grow: 1;
  padding: var(--space-6);
  background-color: var(--surface);
  color: var(--on-surface);
}
)CSS";
}

} // namespace tessera::generator::internal
