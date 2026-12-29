// SPDX-License-Identifier: MIT

// The choices gallery page: the inputs and selectors that hand their caller a string.
// RadioOptions (#1166, #1175), Link with LinkProvider, the query and free-text
// callbacks of Typeahead and Tokenizer, the row texts of ListInput and a controlled PowerSearch. The
// page keeps the state each callback builds and prints it, so the golden and the runtime test read
// what the library reported.

import { useState } from "tessera";
import { Card } from "./Card";
import { Link, LinkProvider } from "./Link";
import { ListInput } from "./ListInput";
import { PowerSearch } from "./PowerSearch";
import type { PowerSearchTokenRec } from "./PowerSearchToken";
import { RadioOptions } from "./RadioOptions";
import { Tokenizer } from "./Tokenizer";
import { Typeahead } from "./Typeahead";

export function ChoicesPage() {
  const [size, setSize] = useState<string>("Medium");
  const [billing, setBilling] = useState<string>("none");
  const [went, setWent] = useState<string>("nowhere");
  const [query, setQuery] = useState<string>("");
  const [labels, setLabels] = useState<string[]>(["Bug"]);
  const [draftLabel, setDraftLabel] = useState<string>("");
  const [hosts, setHosts] = useState<string[]>(["a.example", "b.example"]);
  const [host, setHost] = useState<int>(0);
  const [filters, setFilters] = useState<PowerSearchTokenRec[]>([
    { label: "status is open", field: "status", op: "is", value: "open" },
  ]);
  const [editing, setEditing] = useState<int>(0);
  const [field, setField] = useState<string>("");
  const [op, setOp] = useState<string>("");
  const [term, setTerm] = useState<string>("");
  return (
    <View className="g-page">
      <Text className="g-title">RadioOptions</Text>
      <RadioOptions
        label="Billing"
        options={["Monthly", "Yearly"]}
        defaultValue="Monthly"
        onChange={(v: string) => setBilling(v)}
      />
      <Text className="g-note">{`Billing ${billing}`}</Text>
      <RadioOptions
        label="Size"
        options={["Medium", "Large"]}
        controlled
        value={size}
        onChange={(v: string) => setSize(v)}
      />
      <Text className="g-note">{`Size ${size}`}</Text>

      <Text className="g-title">Link, LinkProvider</Text>
      <LinkProvider onNavigate={(href: string) => setWent(href)}>
        <View className="g-row">
          <Link label="Guide" href="/guide"><Text>Guide</Text></Link>
          <Card><Link label="Pricing" href="/pricing"><Text>Pricing</Text></Link></Card>
          <Link label="Help" href="/help" onFollow={() => setWent("help handler")}>
            <Text>Help</Text>
          </Link>
        </View>
      </LinkProvider>
      <View className="g-row">
        <Link label="Outside" href="/outside"><Text>Outside</Text></Link>
        <Text className="g-note">{`Went to ${went}`}</Text>
      </View>

      <Text className="g-title">Typeahead, Tokenizer</Text>
      <View className="g-columns">
        <View>
          <Typeahead
            label="City"
            options={["Hanoi", "Hue", "Oslo"]}
            placeholder="Search"
            onQueryChange={(q: string) => setQuery(q)}
          />
          <Text className="g-note">{`Query ${query}`}</Text>
        </View>
        <View>
          <Tokenizer
            label="Labels"
            tokens={labels}
            suggestions={["Docs", "Perf"]}
            placeholder="Add"
            onCreate={(text: string) => setLabels([...labels, text])}
            onQueryChange={(q: string) => setDraftLabel(q)}
            onRemove={(i: int) => setLabels(labels.filter((name) => name !== labels[i - 1]))}
          />
          <Text className="g-note">{`Typing ${draftLabel}`}</Text>
        </View>
      </View>

      <Text className="g-title">ListInput</Text>
      <ListInput
        label="Hosts"
        items={hosts}
        itemLabel="Host"
        addLabel="Add host"
        onItemFocus={(i: int) => setHost(i)}
        onItemText={(text: string) =>
          setHosts(hosts.map((name, i) => i + 1 === host ? text : name))}
      />
      <Text className="g-note">{`Hosts ${hosts.reduce((all, name) => `${all} ${name}`, "")}`}</Text>

      <Text className="g-title">PowerSearch, controlled</Text>
      <PowerSearch
        label="Filters"
        fields={["status", "owner"]}
        operators={["is", "not"]}
        values={["open", "closed"]}
        controlled
        value={filters}
        onOpenEditor={(position: int) => setEditing(position)}
        onDraftField={(next: string) => setField(next)}
        onDraftOperator={(next: string) => setOp(next)}
        onDraftValue={(next: string) => setTerm(next)}
        onSubmitText={(text: string) =>
          setFilters([...filters, { label: text, field: "", op: "", value: text }])}
        onSaveText={(label: string) => {
          if (editing > 0) {
            setFilters([
              ...filters.slice(0, editing - 1),
              { label: label, field: field, op: op, value: term },
              ...filters.slice(editing),
            ]);
          } else {
            setFilters([...filters, { label: label, field: field, op: op, value: term }]);
          }
        }}
        onRemove={(position: int) =>
          setFilters([...filters.slice(0, position - 1), ...filters.slice(position)])}
        onClear={() => setFilters([])}
      />
      <Text className="g-note">
        {`Filters ${filters.reduce((all, f) => `${all} [${f.label}]`, "")}`}
      </Text>
    </View>
  );
}
