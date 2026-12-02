// SPDX-License-Identifier: MIT
//
// One card of the messages feed (a component for the per-row avatar color, see NavRow).

export type MessageCardProps = {
  author: string;
  initials: string;
  avatar: string;
  time: string;
  body: string;
};

export function MessageCard({ author, initials, avatar, time, body }: MessageCardProps) {
  return (
    <View className="card message">
      <View className={`msg-avatar ${avatar}`}>
        <Text className="msg-initials">{initials}</Text>
      </View>
      <View className="msg-body">
        <View className="msg-head">
          <Text className="msg-author">{author}</Text>
          <Text className="msg-time">{time}</Text>
        </View>
        <Text className="msg-text">{body}</Text>
      </View>
    </View>
  );
}
