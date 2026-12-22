// SPDX-License-Identifier: MIT

// The overlays gallery page: the menus (DropdownMenu, MoreMenu, ContextMenu), the hover and help surfaces
// (HoverCard, InfoTip), the edge panels (Drawer, BottomSheet, BottomSheetSwitcher), the viewer (Lightbox),
// the Tour and the stacked toasts (ToastRegion, ToastRegionBottom). Every overlay opens on the window's
// overlay host; the page holds only state.

import { useState } from "tessera";
import { BottomSheet } from "./BottomSheet";
import { BottomSheetSwitcher } from "./BottomSheetSwitcher";
import { Button } from "./Button";
import { ContextMenu } from "./ContextMenu";
import { Drawer } from "./Drawer";
import { DropdownMenu } from "./DropdownMenu";
import { HoverCard } from "./HoverCard";
import { InfoTip } from "./InfoTip";
import { Lightbox } from "./Lightbox";
import { MenuItem } from "./MenuItem";
import { MoreMenu } from "./MoreMenu";
import { ToastCard } from "./ToastCard";
import { ToastRegion } from "./ToastRegion";
import { ToastRegionBottom } from "./ToastRegionBottom";
import { Tour } from "./Tour";

export function OverlaysPage() {
  const [picked, setPicked] = useState<string>("none");
  const [drawer, setDrawer] = useState<bool>(false);
  const [sheet, setSheet] = useState<bool>(false);
  const [checkout, setCheckout] = useState<bool>(false);
  const [step, setStep] = useState<int>(1);
  const [viewer, setViewer] = useState<bool>(false);
  const [photo, setPhoto] = useState<int>(1);
  const [tour, setTour] = useState<bool>(false);
  const [stop, setStop] = useState<int>(1);
  const [saved, setSaved] = useState<bool>(false);
  const [synced, setSynced] = useState<bool>(false);
  const [offline, setOffline] = useState<bool>(false);
  return (
    <View className="g-page">
      <Text className="g-title">DropdownMenu, MoreMenu, ContextMenu</Text>
      <View className="g-row">
        <DropdownMenu label="File" triggerLabel="File">
          <MenuItem label="New" shortcut="Ctrl+N" onSelect={() => setPicked("new")} />
          <MenuItem label="Open" shortcut="Ctrl+O" onSelect={() => setPicked("open")} />
        </DropdownMenu>
        <MoreMenu label="Row actions" align="start">
          <MenuItem label="Rename" onSelect={() => setPicked("rename")} />
          <MenuItem label="Delete" onSelect={() => setPicked("delete")} />
        </MoreMenu>
        <Text className="g-note">Picked {picked}</Text>
      </View>
      <ContextMenu
        label="Canvas"
        trigger={<View tabIndex={0} role="group" aria-label="Canvas area" className="g-drop">
          <Text>Right-click or long-press here</Text>
        </View>}
      >
        <MenuItem label="Paste" onSelect={() => setPicked("paste")} />
        <MenuItem label="Select all" onSelect={() => setPicked("all")} />
      </ContextMenu>
      <Text className="g-title">HoverCard, InfoTip</Text>
      <View className="g-row">
        <HoverCard triggerLabel="Tessera" actionLabel="Follow" onAction={() => setPicked("follow")}>
          <Text>Engine notes and releases.</Text>
        </HoverCard>
        <InfoTip label="About the quota" title="Quota" text="Resets on the first of each month." />
      </View>
      <Text className="g-title">Drawer, BottomSheet, BottomSheetSwitcher, Lightbox</Text>
      <View className="g-row">
        <Button label="Open drawer" onPress={() => setDrawer(true)}>
          <Text>Open drawer</Text>
        </Button>
        <Button label="Share" onPress={() => setSheet(true)}><Text>Share</Text></Button>
        <Button
          label="Check out"
          onPress={() => {
            setStep(1);
            setCheckout(true);
          }}
        >
          <Text>Check out</Text>
        </Button>
        <Button label="View photos" onPress={() => setViewer(true)}>
          <Text>View photos</Text>
        </Button>
      </View>
      <Drawer open={drawer} title="Filters" size="sm" onClose={() => setDrawer(false)}>
        <Text>Status: any</Text>
        <Text>Owner: me</Text>
      </Drawer>
      <BottomSheet open={sheet} label="Share" onClose={() => setSheet(false)}>
        <Button label="Copy link" variant="secondary" onPress={() => setSheet(false)}>
          <Text>Copy link</Text>
        </Button>
      </BottomSheet>
      <BottomSheetSwitcher
        open={checkout}
        label="Checkout"
        active={step}
        panelLabel={step === 1 ? "Address" : "Payment"}
        onClose={() => setCheckout(false)}
        panels={[
          <Button label="Continue to payment" onPress={() => setStep(2)}>
            <Text>Continue to payment</Text>
          </Button>,
          <Button label="Pay" onPress={() => setCheckout(false)}><Text>Pay</Text></Button>,
        ]}
      />
      <Lightbox
        open={viewer}
        label="Photos"
        index={photo}
        count={2}
        caption={photo === 1 ? "January" : "July"}
        onClose={() => setViewer(false)}
        onPrev={() => setPhoto(1)}
        onNext={() => setPhoto(2)}
      >
        <Image
          src={photo === 1 ? "assets/banners/banner-01.png" : "assets/banners/banner-07.png"}
          alt={photo === 1 ? "January banner" : "July banner"}
          fit="contain"
          className="g-photo"
        />
      </Lightbox>
      <Text className="g-title">Tour, ToastRegion, ToastRegionBottom</Text>
      <View className="g-row">
        <View id="ov-tour-start">
          <Button
            label="Start tour"
            onPress={() => {
              setStop(1);
              setTour(true);
            }}
          >
            <Text>Start tour</Text>
          </Button>
        </View>
        <View id="ov-tour-save">
          <Button
            label="Save and sync"
            onPress={() => {
              setSaved(true);
              setSynced(true);
            }}
          >
            <Text>Save and sync</Text>
          </Button>
        </View>
        <Button label="Go offline" variant="secondary" onPress={() => setOffline(true)}>
          <Text>Go offline</Text>
        </Button>
      </View>
      <Tour
        label="Getting started"
        open={tour}
        step={stop}
        steps={[
          { target: "ov-tour-start", title: "Tours", body: "This button starts the tour." },
          { target: "ov-tour-save", title: "Saving", body: "Stores the file and syncs it." },
        ]}
        onStep={(s: int) => setStop(s)}
        onClose={() => setTour(false)}
      />
      <ToastRegion open={saved || synced} label="Results">
        {saved && (
          <ToastCard title="Saved" variant="success" onDismiss={(r: int) => setSaved(false)} />
        )}
        {synced && <ToastCard title="Synced" onDismiss={(r: int) => setSynced(false)} />}
      </ToastRegion>
      <ToastRegionBottom open={offline} label="Connection">
        {offline && (
          <ToastCard
            title="You are offline"
            variant="danger"
            onDismiss={(r: int) => setOffline(false)}
          />
        )}
      </ToastRegionBottom>
    </View>
  );
}
