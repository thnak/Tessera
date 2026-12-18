// SPDX-License-Identifier: MIT

// The wave C gallery page: the overlay components (Dialog, Popover, Tooltip, Menu, Select, ComboBox,
// MultiSelector, ComplexSelector, CommandPalette, Toast) and the date components (Calendar,
// DatePicker). Every overlay opens on the window's overlay host; the page holds only state, no
// appearance logic. It is `--page wavec`: the gallery's `Scene` mounts it over the window's
// OverlayHost (`Scene::mount_overlays`, page_table.hpp), and `wavec_runtime_tests` runs it headless.

import { Button } from "./Button";
import { Dialog } from "./Dialog";
import { DialogHeroHeader } from "./DialogHeroHeader";
import { AlertDialog } from "./AlertDialog";
import { Popover } from "./Popover";
import { Tooltip } from "./Tooltip";
import { Menu } from "./Menu";
import { MenuItem } from "./MenuItem";
import { MenuGroup } from "./MenuGroup";
import { MenuSeparator } from "./MenuSeparator";
import { Select } from "./Select";
import { ComboBox } from "./ComboBox";
import { MultiSelector } from "./MultiSelector";
import { PowerSearch } from "./PowerSearch";
import type { PowerSearchTokenRec } from "./PowerSearchToken";
import { TransferList } from "./TransferList";
import { TransferListSelector } from "./TransferListSelector";
import { ComplexSelector } from "./ComplexSelector";
import { CommandPalette } from "./CommandPalette";
import { Toast } from "./Toast";
import { Calendar } from "./Calendar";
import { DatePicker } from "./DatePicker";

export function WaveCPage() {
  const [dialogOpen, setDialogOpen] = useState<bool>(false);
  const [heroOpen, setHeroOpen] = useState<bool>(false);
  const [alertOpen, setAlertOpen] = useState<bool>(false);
  const [lockOpen, setLockOpen] = useState<bool>(false);
  const [infoOpen, setInfoOpen] = useState<bool>(false);
  const [dismissOpen, setDismissOpen] = useState<bool>(false);
  const [compactOpen, setCompactOpen] = useState<bool>(false);
  const [dialogLog, setDialogLog] = useState<string>("none");
  const [dismissLog, setDismissLog] = useState<string>("none");
  const [alertLog, setAlertLog] = useState<string>("none");
  const [picked, setPicked] = useState<string>("none");
  const [fruit, setFruit] = useState<int>(2);
  const [tags, setTags] = useState<int>(-1);
  const [sheetTags, setSheetTags] = useState<int>(-1);
  const [filters, setFilters] = useState<int>(0);
  const [quickFilters, setQuickFilters] = useState<int>(-1);
  const [members, setMembers] = useState<int>(0);
  const [seededMembers, setSeededMembers] = useState<int>(-1);
  const [rolePos, setRolePos] = useState<int>(-1);
  const [roleCount, setRoleCount] = useState<int>(-1);
  const [roleCancel, setRoleCancel] = useState<int>(0);
  const [plan, setPlan] = useState<int>(0);
  const [paletteOpen, setPaletteOpen] = useState<bool>(false);
  const [command, setCommand] = useState<int>(0);
  const [saved, setSaved] = useState<bool>(false);
  const [day, setDay] = useState<int>(20261208);
  const [searchTags, setSearchTags] = useState<int>(-1);
  const [controlledLast, setControlledLast] = useState<int>(-1);
  const [ownedCount, setOwnedCount] = useState<int>(-1);
  const [ownedPos, setOwnedPos] = useState<int>(-1);
  const [ownedRolesApplied, setOwnedRolesApplied] = useState<int>(-1);
  const [ownedFilters, setOwnedFilters] = useState<PowerSearchTokenRec[]>([
    { label: "archived", field: "", op: "", value: "archived" },
  ]);
  return (
    <View className="g-page">
      <Text className="g-title">Wave C components</Text>
      <Button
        label="Delete project"
        onPress={() => {
          setDialogLog("opened");
          setDialogOpen(true);
        }}
      >
        <Text>Delete project</Text>
      </Button>
      <Dialog
        open={dialogOpen}
        title="Delete project?"
        description="This cannot be undone."
        primaryLabel="Delete"
        secondaryLabel="Cancel"
        onClose={() => {
          setDialogLog("close");
          setDialogOpen(false);
        }}
        onPrimary={() => {
          setDialogLog("primary");
          setDialogOpen(false);
        }}
        onSecondary={() => {
          setDialogLog("secondary");
          setDialogOpen(false);
        }}
      >
        <Text>All files in the project are removed.</Text>
      </Dialog>
      <Button
        label="Configure"
        onPress={() => {
          setDismissLog("opened");
          setDismissOpen(true);
        }}
      >
        <Text>Configure</Text>
      </Button>
      <Dialog
        open={dismissOpen}
        title="Configure workspace"
        description="Escape is disabled; an outside press dismisses."
        dismissOnEscape={false}
        dismissOnOutside={true}
        primaryLabel="Done"
        onClose={() => {
          setDismissLog("close");
          setDismissOpen(false);
        }}
        onPrimary={() => {
          setDismissLog("primary");
          setDismissOpen(false);
        }}
      >
        <Text>Settings are saved when you choose Done.</Text>
      </Dialog>
      <Button label="Notice" onPress={() => setCompactOpen(true)}><Text>Notice</Text></Button>
      <Dialog
        open={compactOpen}
        title="Notice"
        size="sm"
        closeLabel=""
        onClose={() => setCompactOpen(false)}
      >
        <Text>A notice with no close control and no footer.</Text>
      </Dialog>
      <Button label="Welcome" onPress={() => setHeroOpen(true)}><Text>Welcome</Text></Button>
      <Dialog
        open={heroOpen}
        title="Welcome"
        size="lg"
        flush
        primaryLabel="Start"
        onClose={() => setHeroOpen(false)}
        onPrimary={() => setHeroOpen(false)}
      >
        <DialogHeroHeader title="Welcome" description="Set up your workspace." tone="accent">
          <Text>Art</Text>
        </DialogHeroHeader>
      </Dialog>
      <Popover label="Filters" triggerLabel="Filters" showArrow>
        <Text>Status: any</Text>
        <Text>Owner: me</Text>
      </Popover>
      <Tooltip text="Save the file">
        <Button label="Save" onPress={() => setSaved(true)}><Text>Save</Text></Button>
      </Tooltip>
      <Toast
        open={saved}
        title="Saved"
        description="Your changes are stored."
        variant="success"
        duration={4.0}
        actionLabel="Undo"
        onAction={() => setSaved(false)}
        onDismiss={(r: int) => setSaved(false)}
      />
      <Menu label="Actions" triggerLabel="Actions">
        <MenuItem label="Open" shortcut="Ctrl+O" onSelect={() => setPicked("open")} />
        <MenuItem label="Save" shortcut="Ctrl+S" onSelect={() => setPicked("save")} />
        <MenuSeparator />
        <MenuGroup label="Danger">
          <MenuItem label="Delete" disabled />
          <MenuItem label="Archive" onSelect={() => setPicked("archive")} />
        </MenuGroup>
      </Menu>
      <Text>{picked}</Text>
      <Select
        label="Fruit"
        options={["Apple", "Banana", "Cherry", "Date"]}
        disabledOptions={[3]}
        controlled
        value={fruit}
        onChange={(v: int) => setFruit(v)}
      />
      <ComboBox
        label="City"
        options={["Hanoi", "Hue", "Da Nang", "Hoi An"]}
        disabledOptions={[4]}
        placeholder="Type or pick"
      />
      <MultiSelector
        label="Tags"
        options={["Bug", "Idea", "Docs"]}
        disabledOptions={[3]}
        clearable
        onChange={(p: int) => setTags(p)}
      />
      <Text>{tags}</Text>
      <MultiSelector
        label="Touch tags"
        options={["Bug", "Idea", "Docs"]}
        sheet
        clearable
        onChange={(p: int) => setSheetTags(p)}
      />
      <Text>{sheetTags}</Text>
      <PowerSearch
        label="Touch filters"
        fields={["status", "owner"]}
        operators={["is", "is not"]}
        values={["open", "closed"]}
        sheet
        onChange={(c: int) => setFilters(c)}
      />
      <Text>{filters}</Text>
      <TransferListSelector
        label="Touch members"
        items={["Ann", "Bao", "Chi"]}
        sheet
        onApply={(n: int) => setMembers(n)}
      />
      <Text>{members}</Text>
      <ComplexSelector
        label="Plan"
        options={[
          { label: "Free", description: "For one person" },
          { label: "Pro", description: "For teams" },
          { label: "Enterprise", description: "" },
        ]}
        disabledOptions={[3]}
        onChange={(v: int) => setPlan(v)}
      />
      <Text>{plan}</Text>
      <Button label="Open commands" onPress={() => setPaletteOpen(true)}>
        <Text>Open commands</Text>
      </Button>
      <CommandPalette
        open={paletteOpen}
        label="Commands"
        items={["Open file", "Save file", "Close tab", "Quit"]}
        shortcuts={["Ctrl+O", "Ctrl+S", "Ctrl+W"]}
        groups={["File", "File", "File", "App"]}
        disabledItems={[4]}
        footer="Arrows move, Enter runs"
        onClose={() => setPaletteOpen(false)}
        onSelect={(i: int) => {
          setCommand(i);
          setPaletteOpen(false);
        }}
      />
      <Text>{command}</Text>
      <Calendar
        label="Pick a date"
        controlled
        value={day}
        today={20261208}
        min={20261201}
        max={20270131}
        onChange={(k: int) => setDay(k)}
      />
      <DatePicker
        label="Departure"
        today={20261208}
        min={20261208}
        defaultValue={0}
        onChange={(k: int) => setDay(k)}
      />
      <Button label="Delete notebook" onPress={() => setAlertOpen(true)}>
        <Text>Delete notebook</Text>
      </Button>
      <AlertDialog
        open={alertOpen}
        title="Delete notebook?"
        description="The notes inside are removed."
        variant="danger"
        acknowledgeLabel="Delete"
        cancelLabel="Keep"
        onAcknowledge={() => {
          setAlertLog("ack");
          setAlertOpen(false);
        }}
        onCancel={() => {
          setAlertLog("cancel");
          setAlertOpen(false);
        }}
      >
        <Text>This cannot be undone.</Text>
      </AlertDialog>
      <Button label="Session expired" onPress={() => setLockOpen(true)}>
        <Text>Session expired</Text>
      </Button>
      <AlertDialog
        open={lockOpen}
        title="Session expired"
        acknowledgeLabel="Sign in"
        onAcknowledge={() => setLockOpen(false)}
      >
        <Text>Sign in again to continue.</Text>
      </AlertDialog>
      <Button label="Backup ready" onPress={() => setInfoOpen(true)}>
        <Text>Backup ready</Text>
      </Button>
      <AlertDialog
        open={infoOpen}
        title="Backup ready"
        variant="info"
        acknowledgeLabel="OK"
        onAcknowledge={() => setInfoOpen(false)}
      >
        <Text>Your notes are backed up.</Text>
      </AlertDialog>
      <Text>{alertLog}</Text>
      <Text>{dialogLog}</Text>
      <Text>{dismissLog}</Text>
      <PowerSearch
        label="Inline filters"
        fields={["status", "owner"]}
        operators={["is", "is not"]}
        values={["open", "closed"]}
        defaultValue={["archived"]}
        endContent={<Text>Saved</Text>}
        onChange={(c: int) => setQuickFilters(c)}
      />
      <Text>{quickFilters}</Text>
      <TransferList
        label="Team roles"
        items={["Admin", "Editor", "Viewer"]}
        defaultValue={["Viewer", "Admin"]}
        footer
        onChange={(p: int) => setRolePos(p)}
        onApply={(n: int) => setRoleCount(n)}
        onCancel={() => setRoleCancel(1)}
      />
      <Text>{rolePos}</Text>
      <Text>{roleCount}</Text>
      <Text>{roleCancel}</Text>
      <TransferListSelector
        label="Seeded members"
        items={["Ann", "Bao", "Chi"]}
        defaultValue={["Bao", "Ann"]}
        onApply={(n: int) => setSeededMembers(n)}
      />
      <Text>{seededMembers}</Text>
      <MultiSelector
        label="Seeded tags"
        options={["Bug", "Idea"]}
        defaultValue={[1, 99]}
        clearable
      />
      <MultiSelector
        label="Search tags"
        options={["Bug", "Idea", "Docs"]}
        search
        clearable
        onChange={(p: int) => setSearchTags(p)}
      />
      <Text>{searchTags}</Text>
      <MultiSelector
        label="Controlled tags"
        options={["Bug", "Idea", "Docs"]}
        controlled
        value={[1]}
        clearable
        onChange={(p: int) => setControlledLast(p)}
      />
      <Text>{controlledLast}</Text>
      <PowerSearch
        label="Owned filters"
        fields={["status"]}
        operators={["is"]}
        values={["open"]}
        controlled
        value={ownedFilters}
        onChange={(c: int) => setOwnedCount(c)}
        onRemove={(p: int) => {
          setOwnedPos(p);
          setOwnedFilters([...ownedFilters.slice(0, p - 1), ...ownedFilters.slice(p)]);
        }}
        onClear={() => setOwnedFilters([])}
      />
      <Text>{ownedCount}</Text>
      <Text>{ownedPos}</Text>
      <TransferList
        label="Locked roles"
        items={["Admin", "Editor", "Viewer"]}
        defaultValue={["Viewer", "Admin"]}
        disabledItems={[1, 3]}
        footer
      />
      <TransferList
        label="Controlled roles"
        items={["Admin", "Editor", "Viewer"]}
        value={["Viewer"]}
        controlled
        footer
        onApply={(n: int) => setOwnedRolesApplied(n)}
      />
      <Text>{ownedRolesApplied}</Text>
      <TransferList
        label="Icon roles"
        items={["Admin", "Editor", "Viewer"]}
        defaultValue={["Editor"]}
        addIcon="tabler:check"
        removeIcon="tabler:trash"
        moveUpIcon="tabler:chevron-right"
        moveDownIcon="tabler:check"
      />
    </View>
  );
}
