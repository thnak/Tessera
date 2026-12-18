// SPDX-License-Identifier: MIT

// The widgets gallery page (issue #240, ADR-047 item 10; vertical Tabs and the danger Banner,
// #1077): horizontal and vertical Tabs, IconButton, Link, Chip (one removable), Banner (warning,
// danger and success) and EmptyState. The page keeps the state a caller keeps (selected tabs, chip
// flags, counters, whether the banner shows), so the controlled contract the library documents is
// the one the golden and the runtime test exercise. The host switches theme, density and
// direction; the page holds no appearance logic.

import { useState } from "tessera";
import { Tabs } from "./Tabs";
import { Tab } from "./Tab";
import { TabPanel } from "./TabPanel";
import { IconButton } from "./IconButton";
import { Link } from "./Link";
import { Chip } from "./Chip";
import { Banner } from "./Banner";
import { EmptyState } from "./EmptyState";
import { Button } from "./Button";

export function WidgetsPage() {
  const [tab, setTab] = useState<int>(0);
  const [vtab, setVtab] = useState<int>(0);
  const [presses, setPresses] = useState<int>(0);
  const [follows, setFollows] = useState<int>(0);
  const [bug, setBug] = useState<boolean>(true);
  const [idea, setIdea] = useState<boolean>(false);
  const [tag, setTag] = useState<boolean>(true);
  const [open, setOpen] = useState<boolean>(true);
  return (
    <View className="g-page">
      <Text className="g-title">Tabs, IconButton, Link, Chip, Banner, EmptyState</Text>
      <Tabs label="Sections">
        <Tab label="General" selected={tab === 0} onSelect={() => setTab(0)}>
          <Text>General</Text>
        </Tab>
        <Tab label="Network" selected={tab === 1} onSelect={() => setTab(1)}>
          <Text>Network</Text>
        </Tab>
        <Tab label="Archived" disabled={true} onSelect={() => setTab(2)}><Text>Archived</Text></Tab>
      </Tabs>
      <TabPanel label="Section"><Text>Panel {tab}</Text></TabPanel>
      <View className="g-row">
        <Tabs label="Vertical sections" orientation="vertical">
          <Tab label="First" selected={vtab === 0} onSelect={() => setVtab(0)}>
            <Text>First</Text>
          </Tab>
          <Tab label="Second" selected={vtab === 1} onSelect={() => setVtab(1)}>
            <Text>Second</Text>
          </Tab>
        </Tabs>
        <TabPanel label="Vertical panel"><Text>Vertical panel {vtab}</Text></TabPanel>
      </View>
      <View className="g-row">
        <IconButton label="Delete" icon="tabler:trash" onPress={() => setPresses(presses + 1)} />
        <IconButton
          label="Search"
          icon="tabler:search"
          variant="secondary"
          onPress={() => setPresses(presses + 1)}
        />
        <IconButton
          label="Confirm"
          icon="tabler:check"
          variant="primary"
          size="sm"
          onPress={() => setPresses(presses + 1)}
        />
        <IconButton
          label="Home"
          icon="tabler:home"
          disabled={true}
          onPress={() => setPresses(presses + 1)}
        />
        <Link label="Read the docs" onFollow={() => setFollows(follows + 1)}>
          <Text>Read the docs</Text>
        </Link>
        <Link label="Archived notes" disabled={true} onFollow={() => setFollows(follows + 1)}>
          <Text>Archived notes</Text>
        </Link>
      </View>
      <View className="g-row">
        <Chip label="Bug" selected={bug} onToggle={() => setBug(!bug)}><Text>Bug</Text></Chip>
        <Chip label="Idea" selected={idea} onToggle={() => setIdea(!idea)}><Text>Idea</Text></Chip>
        <Chip label="Locked" selected={true} disabled={true} onToggle={() => setIdea(!idea)}>
          <Text>Locked</Text>
        </Chip>
        {tag && (
          <Chip
            label="Tag"
            selected={true}
            removable={true}
            removeLabel="Remove Tag"
            onToggle={() => setIdea(!idea)}
            onRemove={() => setTag(false)}
          >
            <Text>Tag</Text>
          </Chip>
        )}
      </View>
      {open && (
        <Banner
          label="Update"
          variant="warning"
          dismissible={true}
          onDismiss={() => setOpen(false)}
        >
          <Text>An update is available.</Text>
        </Banner>
      )}
      <Banner label="Error" variant="danger" onDismiss={() => setOpen(false)}>
        <Text>Something failed.</Text>
      </Banner>
      <Banner label="Saved" variant="success" onDismiss={() => setOpen(false)}>
        <Text>Settings saved.</Text>
      </Banner>
      <EmptyState title="No results" icon="tabler:search">
        <Text>Try a different search.</Text>
        <Button label="Clear filters" variant="secondary" onPress={() => setBug(false)}>
          <Text>Clear filters</Text>
        </Button>
      </EmptyState>
      <Text className="g-note">Pressed {presses}, followed {follows}</Text>
    </View>
  );
}
