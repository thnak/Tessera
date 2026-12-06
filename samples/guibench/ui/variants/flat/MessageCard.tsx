// SPDX-License-Identifier: MIT
//
// The --flat variant of MessageCard (#1298 slice 0): msg-avatar > msg-initials is one Text. The
// other wrappers carry layout of their own (a column, a row with a gap), so the by-hand upper bound
// keeps them.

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
      <Text className={`f-msg-avatar ${avatar}`}>{initials}</Text>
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
