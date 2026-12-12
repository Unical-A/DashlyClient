# DashlyClient changelog

## 2.5.6 — 2026-12-12

### Fixed
- **A never-claimed board never announced itself.** `pairStep()` (the 3-second
  `GET /api/device/pair` heartbeat) only ran after a successful `/api/bootstrap`,
  and bootstrap answers `ERR_MISSING_TOKEN` for a board that has no token yet. The
  board stayed in "pairing mode" and never touched the server, so claiming its QR
  always answered *"the device is not in setup mode"*. Pairing now runs before the
  bootstrap gate; the rest of the flow is unchanged.

## 2.5.5 — 2026-12-12

### Fixed
- **The dashboard never saw what the hardware did.** A relay sketch publishes
  nothing on its own, so after a tap the card kept the value the browser had
  optimistically written: it showed ON while the relay was off, the pending ring
  waited for its timeout, and the next tap started from a lie. The board now
  reports the pin's value right after the sketch takes a command — as telemetry
  (`queue=0`), which the gateway stores as state and never turns back into a
  command. `setStateEchoEnabled(false)` turns it off for a sketch that already
  reports the same pin itself.
- **A re-delivered queue row could actuate twice.** A row whose ack was still in
  flight came back on the next poll and was executed again (relay flipped twice
  per tap). Executed row ids are remembered and such a row is only acked.

## 2.5.4 — 2026-12-12

### Changed
- **A sketch no longer needs tuning defines.** Two things forced hand-written
  `#define`s into a working sketch, and both are now the library's job:
  - **Task stacks.** The defaults (10240 / 16384 bytes) were too small for a TLS
    handshake on an ESP32-C3, so a sketch had to raise them. Defaults are now
    16384 / 20480, and if the heap still cannot spare that the transport retries
    with halved stacks instead of failing to start — a failed start used to look
    like "the dashboard is slow", which is a symptom nobody can act on.
  - **Offline ring.** The replay ring now allocates on the first buffered reading
    rather than reserving 32 slots in every build. With
    `setOfflineBufferEnabled(false)` a relays-only board pays nothing, so
    `DASHLY_OFFLINE_BUFFER_CAPACITY 8` can be deleted from a sketch.

### Fixed
- **The ESP8266 build compiles again.** The idle-TLS release added in 2.4.4 was
  called from `httpStep()`, which also builds for the ESP8266 — where that
  function does not exist. Every ESP8266 sketch has failed to compile since
  2.4.4; the ESP32-only CI never compiled it, so nothing caught it. The call is
  now compiled only for ESP32, and CI builds both targets.
- A failed task start is retried on the next `run()` instead of leaving the
  transport half-started.

## 2.5.3 — 2026-12-12

### Fixed
- **A long queue poll can no longer be configured.** `setCommandPollIntervalMs()` now
  clamps to `[500, 3000]` ms. The poll is also the ack, so the 10 s value some sketches
  carried left commands pending on the server for up to 10 s and then delivered them in
  a burst — relays switched "by themselves" and the dashboard disagreed with the
  hardware. Asking for 10 s now yields 3 s, so the failure mode is unreachable instead
  of merely documented.

## 2.5.2 — 2026-12-12

### Fixed
- **The 10 s queue poll is gone: 1.5 s by default.** The poll is also what ACKS a
  command, so with a joined socket a 10 s cadence left queued rows pending for 30-45 s;
  the board then replayed them in a burst, relays switched "on their own" and the
  dashboard disagreed with the hardware. A sketch that called
  `setCommandPollIntervalMs(10000)` should drop that line (or set 1200-1500).

## 2.5.1 — 2026-12-11

### Fixed
- **A real second press is no longer swallowed.** The 1.5 s execution dedupe added in
  2.4.3 treated any identical pin+value inside its window as a duplicate delivery, so
  tapping a relay on → off → on quickly left the board on the wrong state while the
  dashboard showed the right one ("the buttons' state doesn't work"). The dashboard now
  sends a single realtime hint and the queue row is skipped once seen, so the window
  only has to cover a simultaneous burst: **250 ms** (the WS duplicate window drops from
  1.5 s to 400 ms for the same reason).

## 2.5.0 — 2026-12-10

### Added
- **QR onboarding: no token in a sketch.** `beginAuto(claimCode)` starts the board
  with the sticker code instead of an auth token. If NVS already holds a token the
  board just runs (a power cycle never loses a paired device); with no token it sits
  in **pairing mode**, polls `GET /api/device/pair` every 3 s, and the moment the
  code is claimed it stores the token in NVS and becomes a normal device.
- **`factoryReset()`** wipes the stored token and returns to pairing, so the SAME
  printed code works again (selling the device, or a physical reset button).
- **`hasToken()`, `pairing()`, `claimCode()`** so a sketch can show the state on its
  own LED/serial without guessing.
- **401 recovery:** if the project token is rotated remotely (device removed or
  reported), three consecutive 401s wipe the board's token and it becomes claimable
  again — a sold module never bricks itself.

## 2.4.4 — 2026-12-10

### Fixed
- **Install and it works — no sketch edits, no flags.** The realtime include was
  wrapped in `__has_include`, and Arduino only adds a library's headers to the
  compile path when it finds an `#include` for them, so the probe always evaluated
  to false: every board compiled *without* realtime and every command waited for
  the 1.2 s poll. The include is plain now and `depends=WebSockets` makes Library
  Manager install the dependency, so `#include <DashlyClient.h>` is the only line
  a customer needs. A board that genuinely cannot afford the socket can opt out
  with `-DDASHLY_NO_REALTIME`.
- **Regression from 2.4.3, and it mattered.** Releasing the idle HTTPS session after
  *every* request made each command poll and each ack pay a fresh TLS handshake
  (~250-400 ms). A poll cycle (1 GET + N acks) could no longer finish inside the
  1.2 s interval, the queue fell behind, acks landed 5-40 s late and the relay
  reacted in bursts — which reads as "one tap, many actions". The session is now
  released only after **5 s of HTTP silence**, so the socket still recovers the
  memory between telemetry bursts and the command path keeps its keep-alive.

## 2.4.3 — 2026-12-10

### Fixed
- **One command, one actuation.** A single tap could click a relay 2-4 times: the
  same command reaches the board up to three ways (the dashboard's own realtime
  broadcast, the gateway's broadcast, and the queued row the poll re-delivers while
  its ack is still in flight), and every copy was executed. `dispatchIncoming` now
  drops an identical pin+value delivered again within 1.5 s, the WS↔poll "already
  delivered" memory is no longer consumed by the first poll (a slow ack used to
  re-execute the same row), and the WS duplicate window widened to 1.5 s.

## 2.4.2 — 2026-12-10

2.4.1 exists in the Arduino index with the **older** header (the index picked the
tag up before the three fixes below landed), so this release is the same code as
the 2.4.1 tag *should* have been. Install 2.4.2, not 2.4.1.

Same content as the 2.4.1 notes that follow: the realtime join fix, the idle-HTTPS
release that keeps a small board's socket up, the ~1.2 s command poll floor, the
OTA opt-out and the heap logging.

## 2.4.1 — 2026-12-09

### Fixed
- **The socket gets the memory it needs on a small board.** The firmware kept two
  TLS sessions alive at once — the HTTP task's keep-alive and the WebSocket's own.
  On an ESP32-C3 that is why the socket flapped: every reconnect needed a fresh
  handshake on top of both. While the socket is **joined**, the idle HTTPS session
  is released (~30 KB back to the heap); telemetry pays one handshake per send (a
  few hundred ms, every 10-30 s) and the command path never pays it. Opt out with
  `setHttpKeepAliveWhenRealtime(false)`.
- **A dropped socket no longer costs 10 s per command.** The command-queue safety
  net polled every 10 s whenever realtime was merely *enabled*, so a board whose
  socket flapped switched the relay 10-15 s after the tap, and taps pressed in
  between trickled out one poll at a time. The relaxed cadence now requires an
  actually joined socket; until then the poll runs at ~1.2 s (a floor, never the
  happy path). A board with realtime off is therefore no slower than one with it on.
- **Realtime now actually joins, so commands are instant.** The WebSocket
  connected, but the channel join was refused by Supabase Realtime with
  `unmatched topic`: the wire topic must carry the `realtime:` prefix that
  supabase-js adds internally (`realtime:project:<id>`, was `project:<id>`).
  Every released version had this bug — no firmware ever received a broadcast, so
  commands silently fell back to the 10 s HTTP poll (measured 7-8 s from tap to
  relay). After this fix a tap reaches the relay in tens of milliseconds.
- **A WebSockets library vendored next to the sketch is detected.** The header
  only looked for an installed `WebSocketsClient.h`; a copy sitting beside the
  sketch was ignored, and a missing library degraded the board to poll-only
  *silently*. Both locations are checked now, and a missing library logs a warning
  under `DASHLY_DEBUG`.

### Added
- **`setOtaEnabled(false)`** — no boot-time OTA check, and a `$ota` command is
  acknowledged but ignored. For boards whose spare heap cannot afford the extra TLS
  session the OTA probe opens at boot (a small ESP32-C3 already running the
  realtime socket and the HTTP task).
- **`freeHeap()`**, plus the free heap in the `WS connected` / `WS joined` /
  `WS disconnected` log lines, so a memory-starved socket is visible instead of
  mysterious.
- **Debug visibility (`#define DASHLY_DEBUG`):** raw inbound WS frames, the join
  reply status, and whether each command arrived `via WS` (instant) or `via POLL`
  (the safety net).

### Notes
- No API change: sketches compile unchanged.
- ESP32-C3: the WebSocket and HTTP TLS sessions leave ~50 KB free. If a sketch is
  tight: `#define DASHLY_WS_TASK_STACK 20480`,
  `#define DASHLY_HTTP_TASK_STACK 24576`, `setOfflineBufferEnabled(false)`.


## 2.2.0 — 2026-07-23

### Added
- **Offline telemetry buffer** (default ON): failed `virtualWrite()` calls are
  held in a RAM ring buffer (32 readings on ESP32, 16 on ESP8266; override with
  `#define DASHLY_OFFLINE_BUFFER_CAPACITY N` before the include) and replayed
  by `run()` after reconnect, paced one reading per 400 ms.
- **Backdated history**: each replayed reading is sent with `&age_ms=<millis
  delta>`, so the gateway stores it at measurement time, not upload time — no
  RTC or NTP required on the device. Replayed readings are chart-history only:
  they never overwrite the current pin value and never trigger automations.
- `setOfflineBufferEnabled(bool)`, `offlineBufferedCount()`,
  `clearOfflineBuffer()`, `setOfflineReplayIntervalMs(unsigned long)`.

### Notes
- Buffer is RAM-only: readings do not survive reboot or deep sleep.
- When the buffer is full the OLDEST reading is evicted.
- Readings older than 30 days are dropped (matches the gateway limit).
- Requires gateway ≥ 2026-07 for `age_ms`; older gateways treat a replayed
  point as a live write of the same value (harmless, but timestamps will be
  upload-time).

## 2.1.0 — 2026-05-16

### Added
- **Command-queue polling**: `pollDeviceCommands()` in `run()` fetches pending dashboard commands when realtime broadcast is missed.
- `setCommandPollEnabled(bool)` — default `true`.
- `setCommandPollIntervalMs(unsigned long)` — default `1200` ms (min 500).
- `libraryVersion()` / `DASHLY_CLIENT_VERSION` for support and debugging.
- **Dedupe**: same pin+value within 400 ms is delivered once (WS + poll overlap).
- **Broadcast parse fallback**: accepts nested or flat `pin_update` payloads.

### Changed
- `virtualWrite()` URL-encodes pin/value (fixes `#` in RGB hex) and appends `&queue=0` so telemetry is not re-queued.
- Requires gateway with `GET /api/device/commands?pending=1` and `/api/update?queue=0`.

### Migration from pre-2.1.0
1. Replace `DashlyClient.h` in your project.
2. Rebuild and flash firmware.
3. Deploy backend (`server.ts` / Pages Functions) so `queue=0` and `pending=1` are supported.
4. No sketch API breaks — existing `onWrite`, `beginRealtimeAuto`, `run()` unchanged.

### Rollback
- Restore previous `DashlyClient.h` and redeploy, or call `dashly.setCommandPollEnabled(false)` without redeploying the server.

## Earlier versions

Pre-2.1.0 releases were distributed as a single header without semver; treat any copy without `DASHLY_CLIENT_VERSION` as legacy.
