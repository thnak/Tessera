// SPDX-License-Identifier: MIT

// The shell gallery page: MenuBar, SplitButton, FloatingActionButton and StatusBar laid out as an
// application window. The page keeps what each callback reports and prints it, so the goldens and
// the runtime test (shell_runtime_tests.cpp) read what the library reported.

import { useState } from "tessera";
import { FloatingActionButton } from "./FloatingActionButton";
import { MenuBar } from "./MenuBar";
import { MenuItem } from "./MenuItem";
import { SplitButton } from "./SplitButton";
import { StatusBar } from "./StatusBar";
import { StatusBarItem } from "./StatusBarItem";

export function ShellPage() {
  const [command, setCommand] = useState<int>(0);
  const [saves, setSaves] = useState<int>(0);
  const [choice, setChoice] = useState<string>("none");
  const [added, setAdded] = useState<int>(0);
  const [picks, setPicks] = useState<int>(0);
  return (
    <View className="g-page">
      <Text className="g-title">MenuBar, SplitButton, FloatingActionButton, StatusBar</Text>
      <View className="g-window">
        <MenuBar
          label="Application"
          menus={[
            {
              label: "File",
              items: [
                { label: "New", shortcut: "Ctrl+N", disabled: false },
                { label: "Open", shortcut: "Ctrl+O", disabled: false },
                { label: "Revert", shortcut: "", disabled: true },
              ],
            },
            {
              label: "Edit",
              items: [
                { label: "Undo", shortcut: "Ctrl+Z", disabled: false },
                { label: "Redo", shortcut: "Ctrl+Y", disabled: false },
                {
                  label: "Find",
                  shortcut: "",
                  disabled: false,
                  items: [
                    { label: "Find next", shortcut: "F3", disabled: false },
                    { label: "Replace", shortcut: "", disabled: false },
                  ],
                },
              ],
            },
            { label: "View", items: [{ label: "Zoom in", shortcut: "", disabled: false }] },
          ]}
          onSelect={(menu: int, item: int) => setCommand(menu * 10 + item)}
          onSelectSub={(menu: int, item: int, sub: int) => setCommand(menu * 100 + item * 10 + sub)}
        />
        <View className="g-stage">
          <Text className="g-note">{`Command ${command}`}</Text>
          <View className="g-row">
            <SplitButton label="Save" menuLabel="Save options" onPress={() => setSaves(saves + 1)}>
              <MenuItem label="Save as" onSelect={() => setChoice("save as")} />
              <MenuItem label="Save all" onSelect={() => setChoice("save all")} />
            </SplitButton>
            <SplitButton label="Export" variant="secondary" onPress={() => setChoice("export")}>
              <MenuItem label="Export PDF" onSelect={() => setChoice("pdf")} />
            </SplitButton>
            <SplitButton label="Publish" disabled onPress={() => setChoice("publish")}>
              <MenuItem label="Publish later" onSelect={() => setChoice("later")} />
            </SplitButton>
          </View>
          <Text className="g-note">{`Saves ${saves}, choice ${choice}`}</Text>
          <View className="g-row">
            <FloatingActionButton
              label="Pin"
              icon="tabler:star-filled"
              size="sm"
              variant="secondary"
              placement="inline"
              onPress={() => setAdded(added + 10)}
            />
            <FloatingActionButton
              label="Upload"
              icon="tabler:upload"
              extended
              placement="inline"
              onPress={() => setAdded(added + 100)}
            />
            <FloatingActionButton
              label="Delete"
              icon="tabler:trash"
              disabled
              placement="inline"
              onPress={() => setAdded(added + 1000)}
            />
          </View>
          <Text className="g-note">{`Added ${added}`}</Text>
          <FloatingActionButton
            label="Find"
            icon="tabler:search"
            size="lg"
            onPress={() => setAdded(added + 1)}
          />
        </View>
        <StatusBar label="Editor status" message={command === 0 ? "Ready" : `Ran ${command}`}>
          <StatusBarItem text="Ln 3, Col 7" label="Line 3, column 7" />
          <StatusBarItem text="2 problems" tone="warning" icon="tabler:info-circle" />
          <StatusBarItem
            text="main"
            label="Branch main"
            pressable
            onPress={() => setPicks(picks + 1)}
          />
          <StatusBarItem text="UTF-8" pressable disabled onPress={() => setPicks(picks + 100)} />
        </StatusBar>
      </View>
      <Text className="g-note">{`Picks ${picks}`}</Text>
    </View>
  );
}
