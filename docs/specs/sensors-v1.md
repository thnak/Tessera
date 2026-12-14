# Sensors v1

Status: draft, normative once accepted. This document owns the sensor seam and its value types
(slice 1: `sensor.hpp`, `sensor_ring.hpp`, `sensor_fake.hpp`; slice 2, the hub/service, is named
where it lands). Until now sensors were mentioned in [`mobile-integration.md`](../design/mobile-integration.md)
(the `Location` permission row) and in the permission module's kind table, and owned by none:
nothing said what a sample is, what units it is in, which thread it arrives on, or who starts and
stops the hardware. The permission module owns *whether* the user allowed access
([`permissions-v1.md`](permissions-v1.md)); this spec owns what flows once access is granted.

This spec fixes:

1. the closed kind set and the units of every payload (section 3);
2. the copy-in sample shapes and the rule that equality must work (section 4);
3. the threading seam and the contract every back end keeps (section 5);
4. rate negotiation: validation, clamp-down, and the error vocabulary (section 6);
5. the bounded ring between producer thread and UI thread (section 7);
6. power and lifecycle: start on first subscriber, stop on last, pause while `Suspended`
   (section 8);
7. capability honesty (section 9) and testing through the fake (section 10).

It does not fix any platform's call sequence (section 11 lists what a back end owes), and it does
not fix the geolocation privacy policy beyond "no coordinate ever enters a log or an error string"
(section 4).

## 1. Why a spec and not an implementation detail

A sensor stream is the one input that arrives continuously, on a thread the UI does not own, from
hardware the app does not control. Three consequences drive every rule below:

- **The producer's thread is not the UI thread.** A platform callback that touched a scene node
  would corrupt it. The seam therefore copies values in and posts wakes; it never calls up.
- **The hardware is a power and honesty budget.** A started accelerometer that nothing reads
  drains a battery; a sample fabricated to fill a gap is a lie a map will draw. The module starts
  on first use, stops on last, and never invents a value.
- **Rates are negotiations, not commands.** Asking for 250 Hz on a 100 Hz part is clamp-down, not
  failure; asking for `NaN` is a programming error the seam refuses loudly.

## 2. Terms

| Term | Meaning |
|---|---|
| Kind | One entry of section 3's closed set; the unit of start/stop |
| Sample | One measurement: a `SensorSample` value, copied in at the seam |
| Back end | The platform half (`SensorBackend`); one implementation per platform |
| Sink | The receiver a back end delivers to (`SensorSink`), on the back end's thread |
| Hub | The module half (slice 2): owns subscriber counts, rings and observables |
| Granted rate | What the back end agreed to deliver after negotiation; may be below the ask |

## 3. The closed kind set

`SensorKind` is a closed, append-only enumeration, and its enumerator values index the capability
table, so a kind is added by appending, never by renumbering:

| Kind | Payload | Units | Notes |
|---|---|---|---|
| `Accelerometer` | `vec3` | m/s² per axis | Whether gravity is included is the back end's platform mapping to document. |
| `Gyroscope` | `vec3` | rad/s per axis | Angular velocity around each device axis. |
| `Magnetometer` | `vec3` | µT per axis | Ambient magnetic field along each device axis. |
| `Orientation` | `vec3` | degrees | `(yaw, pitch, roll)`. Yaw is clockwise from north; pitch/roll are about the device's lateral/longitudinal axes, in `[-180, 180)`. A quaternion is deliberately not carried: it is derivable, and no platform reports one natively, so carrying it would force every back end to invent a handedness the seam would then have to legislate. |
| `Geolocation` | `GeoPosition` | see section 4 | The one kind whose payload is not `vec3`. |

A kind outside this set does not exist for the app. A platform capability with no kind here (a
barometer, a step counter) is added as a new kind with its own payload rule, not smuggled into
`vec3` with a comment.

## 4. Samples: copy-in values

Every back end delivers plain values (ADR-024: copy in, never borrow a platform object past the
call). `SensorSample` is the one delivered shape:

- `kind` says which payload is live. For the four motion kinds, `vec3` is the payload (SI units
  per section 3; an axis a platform does not fill is `0`). For `Geolocation`, `geo` is the
  payload and `vec3` is all zeros. Both fields are always present rather than a variant or a
  union, so every sample is equality-comparable (which `Observable<T>` requires), trivially
  copyable across the seam, and free of inactive-member undefined behaviour. The size cost is
  paid once per sample in the ring, not per frame.
- `t_seconds` is on the injected monotonic clock the module hands the back end — never a wall
  clock — so a replayed script in a test shows the times it scripted.
- `sequence` is per kind, stamped by the producer, starting at 1 and only increasing; 0 is never
  a delivered sequence. A gap in drained sequences is countable loss (section 7) without a side
  channel.

`GeoPosition` (section 3's geolocation payload):

- `latitude_deg`/`longitude_deg`: degrees, WGS 84.
- `altitude_m`: metres above the WGS 84 ellipsoid, or absent.
- `accuracy_m`: metres; `0` means "not reported" (the one field every platform reports, so the
  common case is not an `optional`).
- `heading_deg`: degrees clockwise from true north, or absent (a stationary device has no
  heading; `0` would mean north, which is a different fact).
- `speed_mps`: metres per second, or absent.

The three measurements a platform may not have are `std::optional`, so absence is a state the
type carries rather than a sentinel the next reader must remember.

**Privacy rule.** A coordinate is the most sensitive value this seam moves. No back end, hub or
diagnostic may put a latitude, longitude or accuracy into an error string, a log line or a metric
label. `SensorError::detail` is a stable token (`"unsupported"`, `"gone"`), never data from the
platform, and section 10's fake keeps that discipline because the fake's strings are what a
contract test will copy.

## 5. The threading seam and the back-end contract

A back end delivers on its own thread; the UI thread never calls into one except through
`start`/`stop`/`capabilities`/`last_known`, all of which return at once. The sink is called with
a `const SensorSample&` valid only for that call. The consumer copies what it needs synchronously
— the hub copies into its ring on the producer thread and posts a wake through the
`CompletionQueue`, so the frame (section 8's `latest` mode) runs on the UI thread. A back end
must never call UI code directly; `SensorSink` is as far up as it reaches.

Every back end keeps six rules (the header states them; this is the normative copy):

1. `start()` returns at once and never blocks the caller or delivers on the caller's stack.
2. The sink's sample reference is valid only inside the call; the back end touches nothing after
   the call returns.
3. Errors are values: `start()` refuses with `std::unexpected(SensorError)`, never by throwing
   across the seam. A failure that develops while running goes through `SensorSink::on_error`.
4. It reports what the platform resolved, not what was asked: the granted rate (section 6) and
   `last_known` (the last delivered sample, retained across `stop`, never fabricated).
5. `stop()` is idempotent and, once it returns, no new `on_sample` call for that kind starts.
6. `capabilities()` and `last_known()` are cheap, side-effect-free queries; the module calls them
   at start and on a permission/lifecycle change, never per sample.

The sink is a plain interface, not a `std::function`: the call rate is the one hot path this seam
has, and it must not type-erase or allocate per sample.

## 6. Rate negotiation and errors

A requested rate is a `double` in hertz. The one validity rule, shared by the module and every
back end (`sensor_rate_valid`): the rate is a positive finite number. Zero, negative, infinite
and `NaN` requests are refused with `SensorErrorKind::InvalidRate` — that is a programming error
the caller must hear about, not a negotiation outcome.

Asking for more than the platform maximum is *not* an error. The back end grants the maximum
(clamp-down only; it never grants more than asked, and never invents a rate it cannot keep), and
`start()` returns the granted rate so the caller learns the resolution. An event-driven kind
(`max_rate_hz == 0` in its capability — a geolocation push, a significant-motion event) has no
meaningful cap: the requested rate echoes back as granted.

`SensorErrorKind` is the closed refusal vocabulary:

| Kind | Meaning |
|---|---|
| `Unsupported` | This build or platform has no such sensor. A capability fact, distinct from a failure: a UI can say "this device has no gyroscope". |
| `Unavailable` | The sensor exists but is not usable right now (powered off, claimed elsewhere). |
| `PermissionDenied` | The matching permission is not granted. For geolocation that is `Permission::Location` ([`permissions-v1.md`](permissions-v1.md)); the module normally asks the permission service first (section 9), and this kind exists for back ends that check inline. |
| `InvalidRate` | The requested rate is not positive and finite. |
| `Busy` | The kind is already running with a different sink. Re-starting with the same sink is an idempotent success returning the current granted rate. |
| `Platform` | The platform call itself failed; `detail` is a stable, non-localised token and carries no coordinate, path or user data (section 4's privacy rule). |

`SensorError` is `{kind, detail}` and equality-comparable, like the permission module's error, so
a test can assert the exact refusal rather than a substring of a message.

## 7. The ring: bounded, counted, allocation-free after construction

Between "a sample arrived on the producer thread" and "the frame drains it" sits
`SensorSampleRing` (`sensor_ring.hpp`). It is preallocated at the capacity the hub chooses, holds
at most that many samples, and never allocates after construction — `push`, `drain` and
`peek_latest` move values and touch no heap.

- **Drop-oldest, counted.** Pushing into a full ring overwrites the oldest sample and increments
  `dropped`. The newest data is always the data kept (a live view cares about now, not about the
  backlog), and the loss is a number the consumer can read, not a silence. Combined with
  producer-stamped sequences, a drained gap equals the drops since the last drain.
- **Drain into the caller's span.** `drain(span)` copies up to the span's size, oldest first, and
  removes what it copied; a short span leaves the rest queued. A frame drains into a stack buffer
  and allocates nothing.
- **`peek_latest` for latest-value mode.** The newest retained sample, without removing it. This
  is the read behind section 8's `latest` mode, and it works whether or not a stream consumer is
  also draining.
- **`clear` is a discard, not a drop.** Emptying the ring deliberately (a lifecycle transition)
  does not increment `dropped`; conflating the two would make the counter lie about back
  pressure.
- **One producer thread, one consumer thread.** Head/tail are atomics (acquire/release), so the
  producer's copy-in happens-before the consumer reads it and vice versa, with no mutex. Two
  producers or two consumers is a contract violation, not a supported use — the hub has exactly
  one of each.
- **Capacity 0 clamps to 1.** A ring that holds nothing would silently drop everything, which is
  the one failure mode this type exists to make visible.

Ring capacity is the hub's sizing decision (slice 2), chosen from the granted rate and the frame
budget; this spec fixes the mechanism, not the number.

## 8. Modes, power and lifecycle

Two consumption modes sit over the ring (the hub exposes both in slice 2; the seam here supplies
what they need):

- **`latest`** — an `Observable<SensorSample>` (or `Observable<GeoPosition>` for geolocation)
  holding the newest sample. The hub's sink posts each sample to the `CompletionQueue` on the
  producer thread, and the UI thread's drain of that queue sets the observable; unchanged values
  coalesce in the observable exactly as they do for every other cell. This is the mode a compass,
  a tilt readout or a map's blue dot wants. Its read is `peek_latest` on the retained sample
  buffer the hub keeps alongside the ring, because a drained ring holds nothing.
- **`stream`** — the consumer drains the ring per frame and sees gaps as drops. This is the mode
  a chart or a gesture recogniser wants. Its read is `drain`.

Power rules (the module's, stated here so the hub in slice 2 implements one policy):

- **Start on first subscriber.** The first `latest` subscription or stream consumer for a kind
  starts the back end for that kind, at the negotiated rate. Additional subscribers share the one
  running stream; they do not re-start it.
- **Stop on last.** When the last subscriber for a kind goes away, the module stops the back end.
  A sensor with no reader is not left running.
- **Pause while `Suspended`.** When the application enters `AppState::Suspended` (the app
  lifecycle state in [`os-events-v1.md`](os-events-v1.md)), every running
  kind is stopped; on return to `Active` the kinds with subscribers restart at their last granted
  rates. `last_known` is retained across the pause, so a map reopening shows the pre-suspension
  fix labelled with its age rather than a blank.
- **Geolocation is permission-gated.** Before starting `Geolocation` the module asks the
  permission service for `Permission::Location` and only proceeds on `Granted`; a denial is
  surfaced as the permission state, not as a sensor error, and the hub does not start the back
  end. (Motion kinds may need a platform motion-permission on some OSes; those map to the same
  gate when a back end declares one — section 11.)
- **No mode fabricates:** a kind that has delivered nothing has no latest value, and the
  observable's initial state says so.

**The hub as built (slice 2).** `SensorHub` (`sensor_hub.hpp`; default `SensorBackendHub`) makes
two recorded decisions inside those rules:

- **Explicit holds share the need.** A component that wants `latest` without a stream callback
  calls `start(kind, rate_hz)` to take an explicit hold; `stop(kind)` releases one hold. A live
  stream subscription is a second kind of need, and the back end runs while *any* need stands —
  so `stop()` does not cancel a stream another consumer holds. Need is counted, never inferred
  from subscriptions the hub cannot see, and the start happens on the first need (an explicit
  hold included) at the last requested rate, or the config default (50 Hz motion, 1 Hz
  geolocation) when none was given.
- **The permission gate is composition-explicit.** When a `PermissionService` is injected, the
  hub refreshes it and starts `Geolocation` only on `Granted` (a refusal lands in the hub's
  `state`/`error` cells and no back-end call is made). A null permission service is the
  explicit "this platform needs no location permission" composition (the desktop rows of
  [`permissions-v1.md`](permissions-v1.md) section 3); the hub never silently assumes a grant it
  was configured to check.

`latest` is an `Observable<SensorSample>` per kind plus a retained newest sample per kind
(`latest_value(kind)`), so a drained ring still has a latest to publish and a pause keeps it.
`stream` is `subscribe_stream(kind, callback, context)` returning an RAII `StreamSubscription`:
one callback per drain carrying the batch in arrival order with producer sequences intact (a gap
is the ring's drops, also published as `dropped(kind)`/`accepted(kind)` cells). Unsubscribing
from inside a callback is safe and takes effect for the rest of the batch. All UI work runs in
the drain — the completion the sink posts (one coalesced wake per burst, carried by a
`shared_ptr` so a queued wake cannot dangle past hub destruction), or an explicit `pump()` in
tests and headless runs. `on_error` surfaces the same way, in the `error()` cell and the kind's
`state` (`"running" | "idle" | "paused" | "error" | "unsupported" | "permission-denied"`), never
thrown across threads. `request_fix()` seeds the latest cells from the back end's `last_known`
and starts the back end just long enough to deliver one live fix (unless a real subscriber
keeps it running).

**TSX surface.** `Observable<SensorSample>` cannot bind in TSX, so the builtin manifest
(`builtin_sensor_service()`, id `tessera.sensors`, name `SensorHub`) registers scalar cells only:
`latitude`/`longitude`/`altitude`/`accuracy`/`heading`/`speed` as `float` (an absent optional
field reads as `NaN`), `has_fix` (`bool`), `error` (`string`), `dropped_total` (`int`, summed
over kinds) and the keyed `state(kind)` string, with `start(kind, rate_hz)`, `stop(kind)` and
`request_fix()` as methods (kind names are the `sensor_name` spellings). Motion streams — the
gyroscope included — stay C++-only in this slice: a chart-shaped stream needs a list observable
typed per sample, which the manifest cannot yet express.

## 9. Capability honesty

`capabilities()` reports, per kind, whether the sensor exists and its rate bounds. The module
caches it at start and refreshes on a permission or lifecycle change; it never guesses a sensor
into existence, and it never calls `start` for a kind the table says is unsupported — `start`
refusing with `Unsupported` is a back-end bug the contract suite exists to catch, or a table that
went stale, and either way the honest answer is to re-read the table, not to retry blindly.

`max_rate_hz == 0` with `supported == true` means event-driven (section 6). `min_rate_hz` is
advisory for the UI ("below this the platform batches"); the hub does not enforce it in this
slice.

## 10. Testing: the fake is the contract

`FakeSensorBackend` (`sensor_fake.hpp`) is the in-tree back end the contract suite and an app's
own test run against, deterministic and thread-free by the same reasoning as
`FakePermissionBackend`:

- The test is the producer. `push_sample` stamps the sample from the injected `Clock` (a
  `ManualClock` in tests), assigns the per-kind sequence, records it as `last_known`, and delivers
  it to a running sink synchronously on the test's stack — the one deliberate deviation from
  section 5's "back end's own thread", invisible to a correct consumer (which only copies and
  posts, correct on any thread) and buying exact ordering.
- Pushing a kind that is not running still records `last_known` and counts `undelivered`, so a
  test that pushes before `start` sees the mistake as data.
- Every `start`/`stop` call is recorded (`calls()`, `starts_for`, `stops_for`), so the section 8
  power rules are proven by counting calls — including refused ones.
- Capability scripting (`set_supported`, `set_max_rate`, `set_capabilities`), refusal scripting
  (`fail_next_start`), a `last_known` preset (`set_last_known`), and a mid-stream failure
  (`fail_running`, delivered through `SensorSink::on_error`) cover every fact a test needs with
  data alone. No test in the suite starts a thread, reads a wall clock or touches a platform
  sensor.

The suite (`sensor_ring_tests.cpp`, `sensor_fake_tests.cpp` over `sensor_test_support.hpp`) pins:
ring FIFO order, drop-oldest with exact counters, wrap across many cycles, `clear` not counting
as a drop, capacity-0 clamping; fake capability negotiation (`Unsupported`, clamp-down,
`InvalidRate`, `Busy`, scripted refusals), stamped/sequenced delivery, pre-start pushes,
`last_known` preset/retention, and the sink-into-ring round trip the hub will depend on.

## 11. What a platform back end owes (and what is not in this slice)

A real back end (not built in this slice; the fake is the only one that ships, as with
permissions) must additionally document, per platform: whether `Accelerometer` includes gravity;
the `Orientation` handedness and angle ranges its platform reports; its motion-permission
requirements if any; and its rate caps. It must keep section 5's six rules and section 4's
privacy rule with platform constants in place of the fake's scripting.

Open, deliberately:

- The hub/service (slice 2): subscriber counting, the two modes, the `CompletionQueue` wake, the
  permission gate and the `Suspended` pause.
- A `Suspended`/`Active` observable the hub subscribes to, if the lifecycle module does not grow
  one first.
- Whether `min_rate_hz` becomes enforceable once a back end reports honest batching behaviour.
- Additional kinds (barometer, proximity) as append-only additions with payload rules.
