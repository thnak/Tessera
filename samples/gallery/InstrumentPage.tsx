// SPDX-License-Identifier: MIT

// The Instrument Controls screen (#1885), ported from
// tools/reference/instrument-mock/src/screens/Controls.tsx on top of the material theme
// (packages/tessera-ui/themes/instrument-material.theme.json) and samples/gallery/material.css.
// The page is assembled from four modules: this shell with panel 01 (Button) and panel 05 (type),
// InstrumentInputPanels (02 text input, 03 selection), InstrumentPartsPanel (04 instrument parts)
// and InstrumentTokenPanel (06 colour tokens), the last two side by side as in the mock's columns.
// Engine gaps found while porting are recorded on the tracker (#1885) and in each module's header.
//
// The forced-state matrix is display-only: the library Button has no force-state prop, so each cell
// is the same View shape the Button renders (`tbtn tbtn-<variant> tbtn-md` + the state class) with
// the state painted by instrument.css. The unforced `size sm` row uses real library Buttons; the
// unknown `dark` variant passes through as the `tbtn-dark` class (the Button's documented fallback),
// so the page's own stylesheet paints it without a library API. The cells are inlined rather than
// built by a child component so the engine's component-host wrappers stay limited to the Buttons
// and Badges, matching tools/parity/instrument.html element for element.

import { Badge } from "./Badge";
import { Button } from "./Button";
import { InstrumentInputPanels } from "./InstrumentInputPanels";
import { InstrumentPartsPanel } from "./InstrumentPartsPanel";
import { InstrumentTokenPanel } from "./InstrumentTokenPanel";

export function InstrumentPage() {
  return (
    <View className="ip-page">
      <View className="ip-header">
        <View className="ip-heading">
          <Text className="m-micro">Reference</Text>
          <Text className="ip-title m-display">Controls</Text>
          <Text className="ip-subtitle">
            Every control and state on the active theme. Hover, active and focus are forced.
          </Text>
        </View>
      </View>

      <View className="tpanel m-plate">
        <View className="tpanel-header">
          <Text className="tpanel-index m-index">01</Text>
          <Text className="tpanel-title m-display">Button</Text>
          <View className="tpanel-rule m-engrave"></View>
          <Text className="tpanel-meta m-micro">button.css + material</Text>
        </View>
        <View className="tpanel-body">
          <View className="matrix">
            <View className="matrix-row">
              <Text className="matrix-head">variant</Text>
              <Text className="matrix-head">default</Text>
              <Text className="matrix-head">hover</Text>
              <Text className="matrix-head">active</Text>
              <Text className="matrix-head">focus</Text>
              <Text className="matrix-head">disabled</Text>
            </View>
            <View className="matrix-row">
              <Text className="matrix-name mono">primary</Text>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-primary tbtn-md tbtn-idle"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-primary tbtn-md is-hover"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-primary tbtn-md is-active"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-primary tbtn-md is-focus"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={true}
                  className="tbtn tbtn-primary tbtn-md tbtn-disabled"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
            </View>
            <View className="matrix-row">
              <Text className="matrix-name mono">secondary</Text>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-secondary tbtn-md tbtn-idle"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-secondary tbtn-md is-hover"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-secondary tbtn-md is-active"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-secondary tbtn-md is-focus"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={true}
                  className="tbtn tbtn-secondary tbtn-md tbtn-disabled"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
            </View>
            <View className="matrix-row">
              <Text className="matrix-name mono">ghost</Text>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-ghost tbtn-md tbtn-idle"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-ghost tbtn-md is-hover"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-ghost tbtn-md is-active"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-ghost tbtn-md is-focus"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={true}
                  className="tbtn tbtn-ghost tbtn-md tbtn-disabled"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
            </View>
            <View className="matrix-row">
              <Text className="matrix-name mono">danger</Text>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-danger tbtn-md tbtn-idle"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-danger tbtn-md is-hover"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-danger tbtn-md is-active"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-danger tbtn-md is-focus"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={true}
                  className="tbtn tbtn-danger tbtn-md tbtn-disabled"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
            </View>
            <View className="matrix-row">
              <Text className="matrix-name mono">dark</Text>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-dark tbtn-md tbtn-idle"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-dark tbtn-md is-hover"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-dark tbtn-md is-active"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={false}
                  className="tbtn tbtn-dark tbtn-md is-focus"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
              <View className="matrix-cell">
                <View
                  role="button"
                  tabIndex={0}
                  aria-label="Apply"
                  aria-disabled={true}
                  className="tbtn tbtn-dark tbtn-md tbtn-disabled"
                >
                  <View className="tbtn-content"><Text>Apply</Text></View>
                </View>
              </View>
            </View>
          </View>
          <View className="row">
            <Text className="note mono">size sm</Text>
            <View className="matrix-cell">
              <Button label="Apply" variant="primary" size="sm" onPress={() => {}}>
                <Text>Apply</Text>
              </Button>
            </View>
            <View className="matrix-cell">
              <Button label="Apply" variant="secondary" size="sm" onPress={() => {}}>
                <Text>Apply</Text>
              </Button>
            </View>
            <View className="matrix-cell">
              <Button label="Apply" variant="danger" size="sm" onPress={() => {}}>
                <Text>Apply</Text>
              </Button>
            </View>
            <View className="matrix-cell">
              <Button label="Apply" variant="dark" size="sm" onPress={() => {}}>
                <Text>Apply</Text>
              </Button>
            </View>
          </View>
        </View>
      </View>

      <InstrumentInputPanels />

      <InstrumentPartsPanel />

      <View className="columns">
        <View className="tpanel m-plate">
          <View className="tpanel-header">
            <Text className="tpanel-index m-index">05</Text>
            <Text className="tpanel-title m-display">Type</Text>
            <View className="tpanel-rule m-engrave"></View>
          </View>
          <View className="tpanel-body">
            <Text className="type-display m-display">
              Display 26/32 Plex Sans 600 (synthesized)
            </Text>
            <Text className="type-title">Title 18/24 IBM Plex Sans</Text>
            <Text>Body 14/20 IBM Plex Sans, the quick brown fox</Text>
            <Text className="m-micro">Micro label 11/16 mono uppercase</Text>
            <Text className="mono">Mono 0123456789 48.20 MB/s</Text>
            <View className="row">
              <Badge label="neutral" tone="neutral" />
              <Badge label="accent" tone="accent" />
              <Badge label="success" tone="success" />
              <Badge label="warning" tone="warning" />
              <Badge label="danger" tone="danger" />
            </View>
          </View>
        </View>

        <InstrumentTokenPanel />
      </View>
    </View>
  );
}
