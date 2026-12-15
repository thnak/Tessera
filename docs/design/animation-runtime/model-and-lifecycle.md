# Animation runtime: Data model and entry lifecycle

Part of the [animation runtime design](README.md). Sections 3 to 8; the heading numbers, levels and order are the original ones. Status and scope are in the
[index](README.md).

## 3. Data model

```cpp
struct AnimationInput {
    std::uint64_t target;
    style::KeyframeBlock keyframes;
    KeyframeTiming timing;
    AnimationCallback on_complete;
    std::string property;
    bool paused;
};

struct AnimationEntry {
    AnimationId id;
    std::uint64_t target;
    style::KeyframeBlock keyframes;
    KeyframeTiming timing;
    double elapsed;
    AnimationCallback on_complete;
    std::string property;
    bool paused;
};
```

An entry lives in exactly one of two collections:

- `entries_` — active animations. Paused entries are still active.
- `fills_` — retained `forwards`/`both` final samples after completion.

`active()` counts `entries_`; `settled()` counts `fills_`; `empty()` means no active entries.
A runtime can therefore be "empty" while still holding settled style state.

Ids start at `1` and are never reused. `0` is always invalid.

## 4. Starting an animation

`AnimationRuntime::start(AnimationInput)`:

1. Applies reduced-motion timing if enabled.
2. Allocates a fresh id.
3. Removes an existing retained fill for the same target when either the new keyframes name
   matches or the new non-empty property matches.
4. Appends the new active entry.

Starting the same target/name replaces the old fill instead of stacking two final states.
Starting a different name or property leaves unrelated fills intact.

`start_animations`/`start_style_animations` resolve keyframes first. `none`, empty names, missing
blocks, and non-positive iteration counts produce no entry.

## 5. Tick ordering

`AnimationRuntime::tick(dt)` has a deliberate order:

1. Reject non-finite or negative `dt`. The runtime reports `keep_awake` if any unpaused entry
   exists and changes no state.
2. Advance every unpaused entry by `dt`.
3. Move entries that reached their end into the finished set.
4. For `forwards`/`both`, clamp the elapsed time to the final sample and retain the entry in
   `fills_`.
5. Remove finished entries from the active list.
6. Invoke completion callbacks in finished-entry order, with the original ids.
7. Sample every entry still active, then every retained fill.
8. Accumulate dirty domains from those samples.
9. Set `keep_awake` from the post-callback active entries.

The post-callback phase is important. A callback may clear, stop, restart, or start animations,
and the tick result must describe the runtime after those changes:

- `clear()` in a callback produces no samples and no dirty domains.
- Stopping a sibling drops that sibling's sample.
- Restarting a finished fill produces a zero-time sample, not the old final sample.
- Starting a new animation produces its zero-time sample.

Callbacks never run for entries removed by `stop`/`clear` without finishing.

## 6. Pausing and resuming

- `pause(id)` holds the entry where it is; `resume(id)` continues from that elapsed time.
- Target and target/name variants apply the same operation to matching active entries and return
  the number of matches, including already-paused or already-running entries.
- Empty or case-mismatched names match nothing.
- Retained fills are ignored by pause/resume.
- Paused entries still emit their held sample on each tick for stable overlay rendering, but do not
  advance, finish, fire callbacks, or keep the loop awake.
- A runtime with only paused entries sleeps.

## 7. Retained fills

`forwards` and `both` fills are replayed every tick:

- They contribute samples and dirty domains.
- They do not wake the loop and do not repeat completion callbacks.
- `target_name_state(target, name)` counts them in `settled`, not `active`.
- Starting a replacement for the same target/name or target/property removes the old fill.
- `stop`, `stop_target`, `stop_target_name`, `stop_target_property`, and `clear` remove fills.
- `restart_target_name` and `restart(id)` revive a fill from time zero, preserving its id,
  property, and callback.

## 8. Stopping and restarting

| Operation | Active entries | Retained fills | Callbacks |
|---|---|---|---|
| `stop(id)` | Removes the id | Removes the id | Not fired |
| `stop_target(target)` | Removes all for target | Removes all for target | Not fired |
| `stop_target_name(target, name)` | Exact target/name | Exact target/name | Not fired |
| `stop_target_property(target, property)` | Exact target/property | Exact target/property | Not fired |
| `clear()` | All | All | Not fired |
| `restart_target_name(target, name)` | Reset and unpause | Revive at zero | Later finish fires again |
| `restart(id)` | Reset and unpause | Revive at zero | Later finish fires again |

Name matching is exact and case-sensitive. Unknown targets, names, properties, ids, and `id == 0`
leave state unchanged.
