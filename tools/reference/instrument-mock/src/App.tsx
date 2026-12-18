// SPDX-License-Identifier: MIT

// The mock app: shell, three screens, two dialogs and the theme switch.
// Port note: the URL hash route (#/dashboard, #/settings, #/controls) and ?theme=<id> query live in
// the browser (`window.location`, `history.replaceState`, `hashchange`, `document.documentElement
// .dataset`), which are DOM APIs and not in the subset. The mock starts on Dashboard with the light
// theme and switches in memory; a Tessera port reads routes and themes from its own router/settings.
import { useState, type TextChangeEvent } from "react";
import { Button } from "./components/Button";
import { Dialog } from "./components/Dialog";
import { Segmented } from "./components/Segmented";
import { Select } from "./components/Select";
import { TextField } from "./components/TextField";
import { AppBar } from "./components/shell/AppBar";
import { Sidebar } from "./components/shell/Sidebar";
import { StatusBar } from "./components/shell/StatusBar";
import { Controls } from "./screens/Controls";
import { Dashboard } from "./screens/Dashboard";
import { Settings } from "./screens/Settings";

export function App() {
  const [screen, setScreen] = useState("dashboard");
  const [theme, setTheme] = useState("instrument-light");
  const [dialog, setDialog] = useState("none");
  const [channel, setChannel] = useState("bus-a/pressure");
  const [message, setMessage] = useState("Ready");

  return (
    <div className="tshell">
      <span className="m-screw m-screw-tl" aria-hidden="true" />
      <span className="m-screw m-screw-tr" aria-hidden="true" />
      <span className="m-screw m-screw-bl" aria-hidden="true" />
      <span className="m-screw m-screw-br" aria-hidden="true" />
      <AppBar
        title="Telemetry Bench"
        subtitle={`Bench 3 · 48 kHz · ${screen}`}
        leds={[
          { label: "Link", state: "ok" },
          { label: "Rec", state: "warn" },
          { label: "Cal", state: "off" },
        ]}
        actions={
          <Segmented
            inverse
            label="Theme"
            value={theme}
            options={[
              { value: "instrument-light", label: "LT", title: "Light" },
              { value: "instrument-dark", label: "DK", title: "Dark" },
              { value: "instrument-high-contrast", label: "HC", title: "High contrast" },
            ]}
            onChange={(i: int) =>
              setTheme(i === 0 ? "instrument-light" : i === 1 ? "instrument-dark" : "instrument-high-contrast")
            }
          />
        }
      />
      <div className="tshell-middle">
        <Sidebar
          items={[
            { id: "dashboard", label: "Dashboard", count: 2, target: 0, ordinal: "01", group: "Monitor" },
            { id: "settings", label: "Settings", target: 1, ordinal: "02", group: "Configure" },
            { id: "controls", label: "Controls", target: 2, ordinal: "03", group: "Reference" },
          ]}
          current={screen}
          onNavigate={(target: int) =>
            setScreen(target === 0 ? "dashboard" : target === 1 ? "settings" : "controls")
          }
        />
        <main className="tshell-main">
          {screen === "dashboard" ? <Dashboard onNewCapture={() => setDialog("capture")} /> : null}
          {screen === "settings" ? (
            <Settings onReset={() => setDialog("reset")} onSaved={() => setMessage("Settings saved")} />
          ) : null}
          {screen === "controls" ? <Controls /> : null}
        </main>
      </div>
      <StatusBar
        items={[
          { text: "Connected 10.0.4.17", dot: "ok" },
          { text: "2 running · 1 stalled", dot: "warn", secondary: true },
          { text: message, end: true },
          { text: theme, end: true, secondary: true },
        ]}
      />

      <Dialog
        open={dialog === "capture"}
        title="New capture"
        index="06"
        onClose={() => setDialog("none")}
        actions={
          <>
            <Button variant="secondary" onClick={() => setDialog("none")}>
              Cancel
            </Button>
            <Button
              onClick={() => {
                setMessage(`Started ${channel}`);
                setDialog("none");
              }}
            >
              Start capture
            </Button>
          </>
        }
      >
        <p>Records the channel into the ring buffer until you stop it or the buffer fills.</p>
        <TextField
          label="Channel"
          value={channel}
          onChange={(e: TextChangeEvent) => setChannel(e.target.value)}
          mono
        />
        <Select
          label="Duration"
          value="until-stop"
          options={[
            { value: "until-stop", label: "Until stopped" },
            { value: "60", label: "1 minute" },
          ]}
        />
      </Dialog>

      <Dialog
        open={dialog === "reset"}
        title="Reset bench?"
        index="03"
        onClose={() => setDialog("none")}
        actions={
          <>
            <Button variant="secondary" onClick={() => setDialog("none")}>
              Keep settings
            </Button>
            <Button
              variant="danger"
              onClick={() => {
                setMessage("Bench reset");
                setDialog("none");
              }}
            >
              Reset bench
            </Button>
          </>
        }
      >
        <p>Channel maps and calibration for Bench 3 are cleared. Recorded captures are kept. This cannot be undone.</p>
      </Dialog>
    </div>
  );
}
