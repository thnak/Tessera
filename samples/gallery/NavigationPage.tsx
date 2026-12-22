// SPDX-License-Identifier: MIT

// The navigation gallery page: TopNav in its composed form (items, TopNavFlex, trailing control) and its
// data-driven form (a narrow bar whose tail moves to the More menu), MobileNav, NavHeadingMenu, NavIcon,
// Outline, ScrollSpy, Carousel with its PageControl dots, a bare PageControl and TabBarMoreList.

import { useState } from "tessera";
import { Carousel } from "./Carousel";
import { IconButton } from "./IconButton";
import { MobileNav } from "./MobileNav";
import { NavHeadingMenu } from "./NavHeadingMenu";
import { NavHeadingMenuItem } from "./NavHeadingMenuItem";
import { NavIcon } from "./NavIcon";
import { Outline } from "./Outline";
import { OutlineItem } from "./OutlineItem";
import { PageControl } from "./PageControl";
import { ScrollSpy } from "./ScrollSpy";
import { TabBarMoreItem } from "./TabBarMoreItem";
import { TabBarMoreList } from "./TabBarMoreList";
import { TopNav } from "./TopNav";
import { TopNavFlex } from "./TopNavFlex";
import { TopNavItem } from "./TopNavItem";

export function NavigationPage() {
  const [tab, setTab] = useState<string>("home");
  const [section, setSection] = useState<int>(5);
  const [heading, setHeading] = useState<int>(1);
  const [page, setPage] = useState<int>(2);
  const [more, setMore] = useState<int>(1);
  const [dest, setDest] = useState<string>("none");
  return (
    <View className="g-page">
      <Text className="g-title">TopNav, TopNavItem, TopNavFlex</Text>
      <TopNav
        label="Primary"
        productName="Tessera"
        productIcon="mdi:house"
        onProduct={() => setTab("home")}
      >
        <TopNavItem label="Home" selected={tab === "home"} onSelect={() => setTab("home")} />
        <TopNavItem label="Docs" selected={tab === "docs"} onSelect={() => setTab("docs")} />
        <TopNavItem label="Pricing" disabled={true} onSelect={() => setTab("pricing")} />
        <TopNavFlex />
        <IconButton label="Search" icon="tabler:search" onPress={() => setTab("search")} />
      </TopNav>
      <View className="g-narrow">
        <TopNav
          label="Sections"
          items={["Overview", "Activity", "Members", "Billing", "Settings"]}
          selectedItem={section}
          onSelect={(i: int) => setSection(i)}
        />
      </View>
      <Text className="g-title">MobileNav, NavHeadingMenu, NavIcon</Text>
      <View className="g-row">
        <MobileNav label="Main" title="Menu">
          <TabBarMoreItem label="Home" icon="tabler:home" onSelect={() => setDest("home")} />
          <TabBarMoreItem label="People" icon="mdi:account" onSelect={() => setDest("people")} />
        </MobileNav>
        <NavHeadingMenu heading="Products">
          <NavHeadingMenuItem
            label="Editor"
            description="Write and preview"
            icon="tabler:check"
            current={true}
            onSelect={() => setDest("editor")}
          />
          <NavHeadingMenuItem
            label="Charts"
            description="Dashboards and reports"
            icon="tabler:search"
            onSelect={() => setDest("charts")}
          />
          <NavHeadingMenuItem label="Archive" disabled={true} />
        </NavHeadingMenu>
        <NavIcon
          label="Home"
          icon="tabler:home"
          selected={tab === "home"}
          onSelect={() => setTab("home")}
        />
        <NavIcon
          label="Find"
          icon="tabler:search"
          selected={tab === "find"}
          onSelect={() => setTab("find")}
        />
        <NavIcon
          label="Trash"
          icon="tabler:trash"
          disabled={true}
          onSelect={() => setTab("trash")}
        />
        <Text className="g-note">Went to {dest}</Text>
      </View>
      <Text className="g-title">Outline, TabBarMoreList</Text>
      <View className="g-columns">
        <Outline label="Contents">
          <OutlineItem label="Install" active={heading === 1} onSelect={() => setHeading(1)} />
          <OutlineItem
            label="Windows"
            level={2}
            active={heading === 2}
            onSelect={() => setHeading(2)}
          />
          <OutlineItem
            label="Linux"
            level={2}
            active={heading === 3}
            onSelect={() => setHeading(3)}
          />
          <OutlineItem label="Usage" active={heading === 4} onSelect={() => setHeading(4)} />
        </Outline>
        <TabBarMoreList label="More destinations">
          <TabBarMoreItem
            label="People"
            icon="mdi:account"
            selected={more === 1}
            onSelect={() => setMore(1)}
          />
          <TabBarMoreItem
            label="Search"
            icon="tabler:search"
            selected={more === 2}
            onSelect={() => setMore(2)}
          />
          <TabBarMoreItem
            label="Trash"
            icon="tabler:trash"
            disabled={true}
            onSelect={() => setMore(3)}
          />
        </TabBarMoreList>
      </View>
      <Text className="g-title">ScrollSpy</Text>
      <View className="g-spy">
        <ScrollSpy
          label="On this page"
          sectionIds={["overview", "install", "usage"]}
          sectionLabels={["Overview", "Install", "Usage"]}
          sectionTops={[0, 160, 320]}
        >
          <View className="g-spy-section"><Text>Overview</Text></View>
          <View className="g-spy-section"><Text>Install</Text></View>
          <View className="g-spy-section"><Text>Usage</Text></View>
        </ScrollSpy>
      </View>
      <Text className="g-title">Carousel, PageControl</Text>
      <Carousel label="Seasons" pageCount={2}>
        <View className="g-slide"><Text>Winter</Text></View>
        <View className="g-slide"><Text>Spring</Text></View>
        <View className="g-slide"><Text>Summer</Text></View>
        <View className="g-slide"><Text>Autumn</Text></View>
      </Carousel>
      <PageControl label="Steps" count={5} current={page} onSelect={(p: int) => setPage(p)} />
    </View>
  );
}
