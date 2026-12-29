// Behaviour-test fixture: InfiniteScroll, PullToRefresh and QRCode. The page is the data source; its
// buttons stand in for the network.
import { useState } from "tessera";
import { InfiniteScroll } from "./InfiniteScroll";
import { PullToRefresh } from "./PullToRefresh";
import { QRCode } from "./QRCode";

export function FeedbackFixturePage() {
  const [log, setLog] = useState<string>("");
  const [rows, setRows] = useState<string[]>(["Row 1", "Row 2", "Row 3"]);
  const [loading, setLoading] = useState<bool>(false);
  const [refreshing, setRefreshing] = useState<bool>(false);
  const [value, setValue] = useState<string>("HELLO WORLD");
  return (
    <View>
      <View role="status" aria-label={log}></View>
      <InfiniteScroll
        label="Feed"
        hasMore={length(rows) < 24}
        loading={loading}
        threshold={40.0}
        endLabel="End of feed"
        onLoadMore={() => {
          setLoading(true);
          setLog(`${log}load;`);
        }}
      >
        {rows.map((row) => (
          <View key={row} className="row"><Text>{row}</Text></View>
        ))}
      </InfiniteScroll>
      <View
        role="button"
        tabIndex={0}
        aria-label="Deliver"
        onClick={() => {
          const n: int = length(rows);
          setRows([...rows, `Row ${n + 1}`, `Row ${n + 2}`, `Row ${n + 3}`, `Row ${n + 4}`,
            `Row ${n + 5}`, `Row ${n + 6}`, `Row ${n + 7}`]);
          setLoading(false);
        }}
      >
        <Text>Deliver</Text>
      </View>
      <View role="button" tabIndex={0} aria-label="Fail" onClick={() => setLoading(false)}>
        <Text>Fail</Text>
      </View>
      <PullToRefresh
        label="Inbox"
        refreshing={refreshing}
        onRefresh={() => {
          setRefreshing(true);
          setLog(`${log}refresh;`);
        }}
      >
        <View className="row"><Text>Mail 1</Text></View>
        <View className="row"><Text>Mail 2</Text></View>
        <View className="row"><Text>Mail 3</Text></View>
        <View className="row"><Text>Mail 4</Text></View>
        <View className="row"><Text>Mail 5</Text></View>
        <View className="row"><Text>Mail 6</Text></View>
        <View className="row"><Text>Mail 7</Text></View>
        <View className="row"><Text>Mail 8</Text></View>
      </PullToRefresh>
      <View role="button" tabIndex={0} aria-label="Done" onClick={() => setRefreshing(false)}>
        <Text>Done</Text>
      </View>
      <QRCode value={value} label="Invite code" />
      <View role="button" tabIndex={0} aria-label="Change" onClick={() => setValue("tessera")}>
        <Text>Change</Text>
      </View>
      <View role="button" tabIndex={0} aria-label="Clear" onClick={() => setValue("")}>
        <Text>Clear</Text>
      </View>
    </View>
  );
}
