// SPDX-License-Identifier: MIT
//
// guibench: the Messages page. Its own component so it is a lazily mounted branch: the feed is
// built when the page is first shown, not at start-up.

import { useService, useObservable } from "tessera";
import { MessageCard } from "./variant/MessageCard";

export function MessagesPage() {
  const svc = useService<DashboardService>();
  const messages = useObservable(svc.messages);
  return (
    <View className="feed" windowing="off">
      {messages.map((m) => (
        <MessageCard
          key={m.id}
          author={m.author}
          initials={m.initials}
          avatar={m.avatar}
          time={m.time}
          body={m.body}
        />
      ))}
    </View>
  );
}
