// SPDX-License-Identifier: MIT
//
// One nav item of the sidebar. A component because an element of a list template cannot take a
// dynamic class (#1240): the active state is a prop here, so the class is computed inside.

export type NavRowProps = { label: string; active: bool; badge: int; onPick: () => void };

export function NavRow({ label, active, badge, onPick }: NavRowProps) {
  return (
    <View className={`nav ${active ? "nav-active" : "nav-idle"}`} role="link" aria-label={label} onClick={() => onPick()}>
      <View className="nav-icon"></View>
      <Text className="nav-label">{label}</Text>
      {badge > 0 && (
        <View className="badge">
          <Text className="badge-text">{badge}</Text>
        </View>
      )}
    </View>
  );
}
