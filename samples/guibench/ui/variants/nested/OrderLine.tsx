// SPDX-License-Identifier: MIT
//
// One row of the orders table: the row, five cells, the avatar, the name, the pill, the track and its
// fill. A component because the avatar color, the pill tone and the fill width are per-row data.

export type OrderLineProps = {
  number: string;
  customer: string;
  initials: string;
  avatar: string;
  tone: string;
  status: string;
  fill: double;
  amount: string;
};

export function OrderLine({
  number,
  customer,
  initials,
  avatar,
  tone,
  status,
  fill,
  amount,
}: OrderLineProps) {
  return (
    <View className="orow" role="row">
      <View className="c-order"><Text className="num">{number}</Text></View>
      <View className="c-customer">
        <View className={`avatar ${avatar}`}><Text className="avatar-text">{initials}</Text></View>
        <Text className="name">{customer}</Text>
      </View>
      <View className="c-status">
        <View className={`pill ${tone}`}><Text className="pill-text">{status}</Text></View>
      </View>
      <View className="c-progress">
        <View className="track"><View className="fill" style={{ width: fill }}></View></View>
      </View>
      <View className="c-amount"><Text className="amount">{amount}</Text></View>
    </View>
  );
}
