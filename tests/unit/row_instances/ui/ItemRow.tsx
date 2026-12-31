// SPDX-License-Identifier: MIT

import { useState } from "tessera";

type ItemRowProps = {
  title: string;
  onRemove: () => void;
};

export function ItemRow({ title, onRemove }: ItemRowProps) {
  const [draft, setDraft] = useState<string>(title);
  const [taps, setTaps] = useState<int>(0);
  return (
    <View>
      <Text automationId="3100">{title}</Text>
      <TextInput automationId="3101" value={draft} onChange={(e) => setDraft(e.value)} />
      <Text automationId="3102">{draft}</Text>
      <button automationId="3103" onClick={() => setTaps(taps + 1)}>
        tap
      </button>
      <Text automationId="3104">{`${taps}`}</Text>
      <button automationId="3105" onClick={onRemove}>
        remove
      </button>
    </View>
  );
}
