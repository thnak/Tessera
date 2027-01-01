# Notifications v1

Status: draft, normative once accepted (issue #452). Until now notifications existed as one rule
in [`platform-modules.md`](../design/services/platform-modules.md) section 6 ("no notification
without user consent") and a row in [`startup-api-v1.md`](startup-api-v1.md) section 5.1. This
spec owns the model; [`permissions-v1.md`](permissions-v1.md) owns consent and
[`deep-linking-v1.md`](deep-linking-v1.md) owns what a tap opens.

It fixes: the **request model** (section 3), **consent** (section 4), **activation** (section 5),
**push** events (section 6), the **platform mapping** (section 7) and the **seam and fake**
(section 8). It also says plainly what needs an OS or provider account and is not built (section 9).

## 1. Rules

1. Nothing is posted without a granted `notifications` permission. Refusal is a value.
2. The service never prompts. Asking is the app's call, through the permission service.
3. A tap never reaches the UI as an OS intent: it is one normalized activation, routed through the
   deep-link path, so auth gates and allowlists apply unchanged.
4. A notification link and a push payload are untrusted input, validated when used, not when
   scheduled.
5. Deterministic: no wall clock is read; delivery time is a number on the app's injected clock.
6. Push registration and delivery are provider-neutral normalized events; a provider token is a
   secret and never appears in a log or a deep link.

## 2. Terms

| Term | Meaning |
|---|---|
| **channel** | a user-silenceable category the app declares up front (Android channel, iOS category) |
| **dedup id** | the app's id for one notification; reuse replaces |
| **armed** | scheduled for a future time, not yet shown |
| **activation** | a tap on a notification body or one of its actions, normalized |
| **push token** | opaque provider token (FCM, APNs, WNS) an app server targets a device with |
| **push payload** | a remote message normalized to one notification request and a message id |

## 3. Request model

```cpp
struct NotificationRequest {
    std::string id;                 // dedup id, required
    std::string channel;            // must be configured
    std::string title, body;        // at least one non-empty
    std::uint64_t deliver_at_ms;    // 0 = now
    std::vector<NotificationAction> actions;
    std::string link;               // deep link opened by a tap
};
```

Outcomes are `NotificationStatus` values: `Scheduled`, `Replaced`, `PermissionNotGranted`,
`InvalidRequest`, `UnknownChannel`, `TooManyPending`, `Unsupported`; `Registered` is the push-token
outcome of section 6.

1. Channels come from `NotificationConfig` and are checked on every request; an unknown channel is
   `UnknownChannel`, never a silent default.
2. The same id replaces the earlier notification, armed or shown (`Replaced`).
3. Armed notifications are bounded (`max_pending`, default 64); an immediate one is not tracked in
   the armed set, but its id is remembered so a later reuse still reports `Replaced`.
4. `cancel(id)`, `cancel_all()` and `on_delivered(id)` maintain the armed set; the platform adapter
   calls `on_delivered` when an armed notification is shown.
5. Badge: `set_badge(count)` needs consent too and is `Unsupported` where the back end has none.
   Zero clears the badge; the count is a `uint32_t` and is not allowed to go negative.

## 4. Consent

1. `schedule`, `on_push_payload` and `set_badge` read the cached
   `PermissionService::status(Notifications)`. Not `Granted` (or not declared in the project
   config) is `PermissionNotGranted`, and the result carries the permission state so an app can
   offer Settings for `PermanentlyDenied`.
2. Consent is checked before arguments, so a denied app learns nothing about them and the back end
   is never called.
3. Revocation: `sync_consent()` (called after a permission `refresh()`, i.e. on `Resume`) cancels
   pending notifications once the permission is no longer granted, returns how many armed ones were
   removed, and clears the back end's shown list through `cancel_all`.
4. A desktop platform with no permission model reports `Granted` (permissions-v1.md section 3), so
   the same code path posts there.
5. Token registration is not a notification: `register_push_token` displays nothing and never
   prompts, so it is not gated by consent. The platform applies its own entitlement rules.

## 5. Activation

1. The platform adapter reports a tap with `on_activation`. The service sets `cold_start`, not the
   platform: no handler installed means the app was launched by the tap.
2. **Cold start.** The activation is held (bounded by `max_held_activations`, default 4, oldest
   dropped) and delivered with `cold_start = true` when the app installs its handler, which is the
   "wait for readiness; preserve the pending link" rule of navigation-v1.md section 5.
3. **Hot resume.** With a handler installed the activation is delivered immediately,
   `cold_start = false`.
4. `route_notification_activation` parses the link with `ActivationSource::Notification` through
   `install_deep_link`: a cold tap synthesizes a stack below the target, a hot tap pushes. An empty
   link is `NotFound` (open the app and stop); a link outside the scheme/host allowlists is refused.
5. Action buttons carry `action_id`; an action with sensitive parameters follows deep-linking-v1.md
   section 8 and is confirmed by the host.

## 6. Push and normalized events

Push is provider-neutral. The platform adapter owns the provider (FCM, APNs, WNS) and its
credentials; the service owns validation, consent and normalization. The events below ride the one
OS-event path named in [`os-events-v1.md`](os-events-v1.md) section 2.4
(`NotificationActivated`, `NotificationDelivered`, `PushTokenRegistered`, `PushPayloadDelivered`),
not a second event path.

1. **Token registration.** The platform adapter hands the service a `PushToken { provider, token }`
   through `register_push_token`. Both fields must be non-empty and the token is bounded (4096
   bytes); a bad value is `InvalidRequest`. A back end without push support is `Unsupported`. On
   success the service emits `PushTokenRegistered` (provider, token) to its push event handler and
   returns `Registered`. Re-registering the same provider is a refresh, not a second registration:
   it is accepted and emits the new token again.
2. **Held events.** Push events reported before a handler is installed are held FIFO up to
   `max_held_events` (default 16, oldest dropped) and delivered when `set_push_event_handler`
   installs one; with a handler they are delivered immediately. They are not activations and carry
   no `cold_start`.
3. **Payload delivery.** The platform adapter hands the service a
   `PushPayload { message_id, notification }` through `on_push_payload`. `message_id` is required;
   an empty `notification.id` falls back to `message_id`. The payload then goes through the same
   consent (section 4), request validation, channel, capability, deduplication and pending-bound
   rules as `schedule`; a denied payload returns `PermissionNotGranted` without calling the back
   end or emitting an event. A back end with `push = false` returns `Unsupported`.
4. On `Scheduled` or `Replaced` the service emits `PushPayloadDelivered` (message id and the
   normalized `NotificationRequest`) after posting; validation failures, denials, bound overflow
   and back-end refusals emit nothing.
5. A tap on a push notification is `NotificationActivated` and follows section 5 unchanged. A push
   payload's link is validated only when activated, against the deep-link allowlists.
6. The service does not persist or log tokens; the app receives the event and owns server
   registration. Provider selection, credentials and real provider adapters are tracked in #1036.

## 7. Platform mapping

| Concern | Windows | macOS / iOS | Android | Linux desktop |
|---|---|---|---|---|
| Post | toast (`ToastNotificationManager`) | `UNUserNotificationCenter` | `NotificationManagerCompat` | `org.freedesktop.Notifications` D-Bus |
| Schedule | scheduled toast | `UNTimeIntervalNotificationTrigger` | `AlarmManager` + post | no-op: `Unsupported` (app timer) |
| Channel | no-op (tag) | category / thread id | `NotificationChannel` (required, API 26+) | no-op (category hint) |
| Actions | toast buttons | `UNNotificationAction` | `addAction` | server capability, else no-op |
| Badge | taskbar overlay | app badge | launcher-dependent, else `Unsupported` | `Unsupported` |
| Consent | none: `Granted` | request | `POST_NOTIFICATIONS` (13+) | none: `Granted` |
| Push token | WNS channel URI (packaged identity; else `Unsupported`) | APNs device token | FCM registration token | no-op: `Unsupported` |
| Push delivery | WNS push -> toast | APNs -> `UNNotificationRequest` | FCM -> `NotificationManagerCompat` / `onMessageReceived` | no-op: `Unsupported` |
| Tap, cold | activation argument | launch options | launch intent | activation action / argv |
| Tap, hot | activation callback | delegate callback | `onNewIntent` | D-Bus `ActionInvoked` |

## 8. Seam and fake

`NotificationBackend` (`include/tessera/appfw/notification.hpp`) is the whole platform boundary:
`post`, `cancel`, `cancel_all`, `set_badge` and `capabilities` (`scheduling`, `actions`, `badge`,
`push`). `FakeNotificationBackend` is the in-tree back end (armed list, shown list, `fire(id)`,
badge, call counter, refuse switch, capability switch). `NotificationService`
(`notification_service.hpp`) owns sections 3 to 6 once: scheduling, consent, activation,
`register_push_token`, `on_push_payload` and `set_push_event_handler`. The module is
`tessera_appfw_notification`, over the permission and navigation modules.

### 8.1 Linux desktop back end

`FreedesktopNotificationBackend` (`notification_freedesktop.hpp`, library
`tessera_appfw_notification_freedesktop`) speaks `org.freedesktop.Notifications` over the in-tree
D-Bus client.

1. `post`, `cancel` and `cancel_all` queue work for one joined worker thread, so the UI thread
   never waits on the bus. `post` returns false once there is no bus or no server; a queued post
   that fails later is counted in `failed_posts()`.
2. A tap is queued, announced through `wake` (called on the worker) and handed out by `drain` on
   the UI thread; pass each one to `NotificationService::on_activation`.
3. Replies and signals count only from the name's current owner (or the bus daemon); an id or action
   key the back end did not send is dropped.
4. Server capabilities: no `actions` means no buttons and no body tap; `body-markup` means the body
   is escaped. Text is made valid UTF-8 and cut to the codec's 512-byte string bound. At most 8
   actions are sent, and the action id `default` is the body tap.
5. `cancel` and replacement work only for notifications sent by this process to the current server.
   A lost bus connection is final; a server that leaves and returns is picked up.
6. The destructor drops work not yet sent.

### 8.2 Windows back end

`Win32NotificationBackend` (`notification_win32.hpp`, library `tessera_appfw_notification_win32`)
shows a notification-area balloon (`Shell_NotifyIconW`), which Windows 10 and 11 present as a
toast and which needs no package identity, AppUserModelID or shortcut. One notification shows at a
time, and it has no actions, scheduling, badge or push (`Unsupported`). It is UI-thread only and
needs that thread's message loop for taps; `Shell_NotifyIconW` is a synchronous call into Explorer.
The icon stays until the back end is destroyed. WinRT toasts (buttons, history, scheduled delivery,
cold activation) are not built.

## 9. What needs OS delivery and is not built

- **Per-platform back ends** (section 7): macOS, iOS and Android; Windows WinRT toasts (section 8.2
  ships the balloon); cold activation from a tap after the app has exited on either desktop. Each
  needs its OS and a device or CI lane. Wiring a back end into an app host is the app's code.
- **Push provider adapters** (FCM, APNs, WNS) and credentials: the provider-neutral token and
  payload normalization, held-event bound and fake capability ship; real provider back ends and
  credential handling are tracked in #1036. A provider implementation also needs its ADR first.
- iOS provisional authorization (permissions-v1.md section 11 item 3) and notification history
  (live-capsule-v1.md non-goal).

## 10. Tests

`tests/unit/appfw_notification_*` (ctest `appfw_notification`, split into the local cases and the
push cases with a shared fixture;
the OS back ends are `appfw_notification_freedesktop`, `_freedesktop_bus` and `_win32`): schedule then cancel and delivery; deduplication for armed and
shown ids; channel, bound and capability rules; denied, permanently denied and undeclared
permission return a value and never call the back end; revocation; a cold tap held then routed to a
synthesized stack; a hot tap pushed onto the live stack; hostile and empty links; the
held-activation bound; push token registration, payload delivery with consent and deduplication,
unsupported push capability and the held-event bound. All fakes, no clock, no OS, no provider
account.
