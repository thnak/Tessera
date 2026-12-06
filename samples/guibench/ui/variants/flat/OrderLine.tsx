// SPDX-License-Identifier: MIT
//
// The --flat variant of OrderLine (#1298 slice 0): the same row with the wrappers the three fusible
// patterns would remove already removed by hand, so a row is 10 physical nodes instead of 15. The
// box styles of each removed wrapper moved onto the surviving node (variants/flat/rows.css). It must
// render pixel-identical to variants/nested/OrderLine.tsx; samples/guibench/flat-compare.sh checks it.
//
//   c-order > num            -> one Text (BoxText: the wrapper only gave width and padding)
//   avatar > avatar-text     -> one Text (BoxText)
//   pill > pill-text         -> one Text (BoxText); c-status stays, it fixes the 160px cell
//   c-progress > track       -> track carries the 128px of cell width as a margin
//   c-amount > amount        -> one Text (BoxText)

export type OrderLineProps = {
  number: string;
  customer: string;
  initials: string;
  avatar: string;
  tone: string;
  status: string;
  fill: float;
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
      <Text className="f-order">{number}</Text>
      <View className="c-customer">
        <Text className={`f-avatar ${avatar}`}>{initials}</Text>
        <Text className="name">{customer}</Text>
      </View>
      <View className="c-status">
        <Text className={`f-pill ${tone}`}>{status}</Text>
      </View>
      <View className="f-track"><View className="fill" style={{ width: fill }}></View></View>
      <Text className="f-amount">{amount}</Text>
    </View>
  );
}
