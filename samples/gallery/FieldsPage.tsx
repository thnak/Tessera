// SPDX-License-Identifier: MIT

// The fields gallery page: the form container (Form, Field), the text fields TextField has siblings for
// (InputGroup, NumberInput, PasswordInput, SearchInput), the pickers that open on the overlay host (Selector,
// Typeahead, Tokenizer), the list and file fields (ListInput, FileInput) and the choice controls
// (CheckboxList, ToggleButton, ClickableCard, SelectableCard, SelectableCardGroup). Its FileInput is
// `manual`, so the page plays the host: a press "picks" a file (the files page has the real dialog).
// The Form shows its fields and the page checks them: the submit controller binds only to a `tessera-ui` package Form, not to the gallery's flat
// copy of the library (samples/forms-rhf submits one).

import { TextChangeEvent, useState } from "tessera";
import { Button } from "./Button";
import { CheckboxList } from "./CheckboxList";
import { ClickableCard } from "./ClickableCard";
import { Field } from "./Field";
import { FileInput } from "./FileInput";
import { Form } from "./Form";
import { InputGroup } from "./InputGroup";
import { ListInput } from "./ListInput";
import { NumberInput } from "./NumberInput";
import { PasswordInput } from "./PasswordInput";
import { SearchInput } from "./SearchInput";
import { SelectableCard } from "./SelectableCard";
import { SelectableCardGroup } from "./SelectableCardGroup";
import { Selector } from "./Selector";
import { ToggleButton } from "./ToggleButton";
import { Tokenizer } from "./Tokenizer";
import { Typeahead } from "./Typeahead";

export function FieldsPage() {
  const [email, setEmail] = useState<string>("");
  const [checked, setChecked] = useState<bool>(false);
  const [amount, setAmount] = useState<int>(3);
  const [size, setSize] = useState<int>(2);
  const [city, setCity] = useState<int>(0);
  const [plan, setPlan] = useState<int>(1);
  const [opened, setOpened] = useState<int>(0);
  const [toggled, setToggled] = useState<int>(-1);
  const [bold, setBold] = useState<bool>(true);
  const [starred, setStarred] = useState<bool>(true);
  const [picked, setPicked] = useState<bool>(false);
  const [added, setAdded] = useState<int>(1);
  const [hosts, setHosts] = useState<string[]>(["a.example", "b.example"]);
  const [labels, setLabels] = useState<string[]>(["Bug", "Docs"]);
  const [known, setKnown] = useState<string[]>(["Bug", "Docs", "Perf", "Design"]);
  return (
    <View className="g-page">
      <Text className="g-title">Form, Field</Text>
      <View className="g-form">
        <Form>
          <Field label="Email" error={checked && email === "" ? "Enter an address" : ""}>
            <TextInput
              className="ttf-input"
              aria-label="Email"
              value={email}
              onChange={(e: TextChangeEvent) => setEmail(e.value)}
            />
          </Field>
          <Field label="Workspace" value="tessera">
            <Text className="g-note">Set by your administrator</Text>
          </Field>
          <View className="g-row">
            <Button label="Check form" onPress={() => setChecked(true)}>
              <Text>Check form</Text>
            </Button>
          </View>
        </Form>
      </View>
      <Text className="g-title">InputGroup, NumberInput, PasswordInput, SearchInput</Text>
      <View className="g-columns">
        <View>
          <InputGroup label="Site" prefixText="https://" suffixText=".com" defaultValue="tessera" />
        </View>
        <View>
          <NumberInput
            label="Seats"
            min={1}
            max={10}
            defaultValue={3}
            helper={`${amount} of 10`}
            onChange={(v: int) => setAmount(v)}
          />
        </View>
      </View>
      <View className="g-columns">
        <View><PasswordInput label="Token" placeholder="Paste the token" required={true} /></View>
        <View><SearchInput label="Search" placeholder="Find a project" /></View>
      </View>
      <Text className="g-title">Selector, Typeahead, Tokenizer</Text>
      <View className="g-row">
        <Selector label="Small" size="sm" options={["One", "Two"]} defaultValue={1} />
        <Selector
          label="Size"
          options={["Small", "Medium", "Large"]}
          controlled
          value={size}
          onChange={(v: int) => setSize(v)}
        />
        <Selector label="Large" size="lg" options={["One", "Two"]} placeholder="Pick" />
      </View>
      <View className="g-columns">
        <View>
          <Typeahead
            label="City"
            options={["Hanoi", "Hue", "Oslo", "Lisbon"]}
            groups={["Asia", "Asia", "Europe", "Europe"]}
            placeholder="Search"
            onChange={(v: int) => setCity(v)}
            onClear={() => setCity(0)}
          />
        </View>
        <View>
          <Tokenizer
            label="Labels"
            tokens={labels}
            suggestions={known}
            placeholder="Add"
            onAdd={(i: int) => setLabels([...labels, known[i - 1]])}
            onRemove={(i: int) => setLabels(labels.filter((name) => name !== labels[i - 1]))}
            onClear={() => setLabels([])}
            endContent={<Text>Optional</Text>}
          />
        </View>
      </View>
      <Text className="g-note">City {city}</Text>
      <Text className="g-title">ListInput, FileInput</Text>
      <ListInput
        label="Hosts"
        description="Tried in order"
        items={hosts}
        itemLabel="Host"
        addLabel="Add host"
        max={3}
        onAdd={() => {
          setHosts([...hosts, `host-${added}.example`]);
          setAdded(added + 1);
        }}
        onRemove={(i: int) => setHosts(hosts.filter((name) => name !== hosts[i - 1]))}
      />
      <View className="g-columns">
        <View>
          <FileInput
            label="Resume"
            description="PDF only"
            manual={true}
            fileName={picked ? "resume.pdf" : ""}
            onBrowse={() => setPicked(true)}
            onClear={() => setPicked(false)}
          />
        </View>
        <View><FileInput label="Photo" fileName="photo.raw" error="Use PNG or JPEG" /></View>
      </View>
      <Text className="g-title">CheckboxList, ToggleButton</Text>
      <View className="g-row">
        <CheckboxList
          label="Notify by"
          options={["Email", "Push", "Text message"]}
          checkedIndex={1}
          onToggle={(i: int) => setToggled(i)}
        />
        <Text className="g-note">Last {toggled}</Text>
        <ToggleButton label="Bold" controlled pressed={bold} onChange={(on: bool) => setBold(on)}>
          <Text>Bold</Text>
        </ToggleButton>
        <ToggleButton label="Mute"><Text>Mute</Text></ToggleButton>
        <ToggleButton label="Locked" disabled={true}><Text>Locked</Text></ToggleButton>
      </View>
      <Text className="g-title">ClickableCard, SelectableCard, SelectableCardGroup</Text>
      <View className="g-columns">
        <ClickableCard label="Open report" onPress={() => setOpened(opened + 1)}>
          <Text>Open report</Text>
          <Text className="g-note">Opened {opened}</Text>
        </ClickableCard>
        <SelectableCard
          label="Star"
          controlled
          selected={starred}
          onChange={(on: bool) => setStarred(on)}
        >
          <Text>Starred</Text>
        </SelectableCard>
        <SelectableCard label="Beta" disabled={true}><Text>Not available</Text></SelectableCard>
      </View>
      <SelectableCardGroup
        label="Plan"
        options={["Free", "Team", "Company"]}
        value={plan}
        onChange={(i: int) => setPlan(i)}
      />
    </View>
  );
}
