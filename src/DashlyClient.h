// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 DashlyIoT
#pragma once

/**
 * DashlyClient — official ESP8266 / ESP32 transport for DashlyIoT.
 *
 * Versioning (semver):
 *   - MAJOR: breaking API or default transport behavior changes
 *   - MINOR: backward-compatible features (new setters, optional query params)
 *   - PATCH: bug fixes only
 *
 * v2.5.6 (2026-12): QR pairing actually talks to the server.
 *   - FIXED: pairStep() ran only after a successful /api/bootstrap, but bootstrap
 *     requires a token a pairing board does not have yet (ERR_MISSING_TOKEN). The
 *     board therefore never called /api/device/pair, and the dashboard's claim
 *     answered "the device is not in setup mode" forever. Pairing now runs first.
 *
 * v2.5.5 (2026-12): the dashboard finally sees what the hardware did.
 *   - ADDED: after a command reaches the sketch, the board reports the pin's new
 *     value back (telemetry, `queue=0`, so the gateway never re-issues it). A relay
 *     sketch publishes nothing itself, so the tile kept the value the browser had
 *     optimistically written — "the dashboard shows nothing, the relay switches".
 *     Now the card settles on hardware truth within a poll interval.
 *   - FIXED: a command row re-delivered while its ack was in flight could execute
 *     twice; executed row ids are remembered and only acked.
 *
 * v2.5.4 (2026-12): nothing to tune, and the ESP8266 build works again.
 *   - FIXED: the idle-TLS release added in 2.4.4 was called from a function that
 *     also builds for the ESP8266, where it does not exist — so every ESP8266
 *     sketch failed to compile from 2.4.4 on. Nobody noticed because only the
 *     ESP32 target was ever compiled; CI now builds both.
 *   - Task stacks default to 16384/20480 bytes (was 10240/16384, too small for a
 *     TLS handshake on a C3) and the transport retries with a smaller stack when
 *     the heap cannot spare them, instead of failing to start and acting "slow".
 *   - The offline replay ring is allocated on the first buffered reading, so a
 *     board with the buffer turned off pays no RAM for it. `#define
 *     DASHLY_OFFLINE_BUFFER_CAPACITY` is no longer needed in a sketch.
 *
 * v2.5.3 (2026-12): the queue poll cannot be set slower than 3 s any more.
 *   - `setCommandPollIntervalMs()` is clamped to [500, 3000] ms. A sketch that asked
 *     for 10 s brought the multi-second lag back (a queued command was acked up to
 *     10 s late, then replayed in a burst, so relays switched "on their own"). The
 *     ceiling makes that unrepresentable: slow settings cost accuracy, not just speed.
 *
 * v2.5.2 (2026-12): a 1.5 s queue poll (was 10 s) so acks cannot pile up.
 *
 * v2.5.1 (2026-12): duplicate suppression that does not eat real taps.
 *   - FIXED: the 1.5 s execution dedupe (2.4.3) swallowed a legitimate second command
 *     for the same pin+value inside its window. Tapping a relay on → off → on quickly
 *     left the board on the wrong state while the dashboard showed the right one
 *     ("the buttons' state doesn't work"). Duplicate DELIVERY of one command is now
 *     prevented at its sources (the dashboard sends a single hint, the queue row is
 *     skipped once seen), so the window only has to cover a burst: 250 ms.
 *
 * v2.5.0 (2026-12): QR onboarding — no token in a sketch.
 *   - ADDED `beginAuto(claimCode)`: the board reads its token from NVS. With none it
 *     sits in pairing mode and polls GET /api/device/pair every 3 s; the moment the
 *     printed code is claimed, the token is stored in NVS and the device is live.
 *     A power cycle never loses a paired device.
 *   - ADDED `factoryReset()` (wipe the token, back to pairing with the SAME printed
 *     code) and `hasToken()/pairing()/claimCode()` for sketch feedback.
 *   - ADDED 401 recovery: a board whose project token was rotated (device sold or
 *     removed) wipes itself after three consecutive 401s and becomes claimable again.
 *
 * v2.4.4 (2026-12): keep the HTTP connection alive while the command queue drains.
 *   - FIXED (regression from 2.4.3): releasing the idle HTTPS session *after every
 *     request* made each command poll and each ack pay a fresh TLS handshake
 *     (~250-400 ms). A poll cycle of 1 GET + N acks could not finish inside the
 *     1.2 s interval, so the queue fell behind, acks landed 5-40 s late and the
 *     relay reacted in bursts — read by users as "one tap, many actions". The
 *     session is now released only after 5 s of HTTP silence: the socket still
 *     gets its memory back between telemetry bursts, and the command path keeps
 *     its keep-alive.
 *
 * v2.4.3 (2026-12): one command, one actuation.
 *   - FIXED: a single tap could click a relay 2-4 times. The same command reaches
 *     the board up to three ways (the dashboard's own broadcast, the gateway's
 *     broadcast, and the queued row the poll re-delivers while its ack is behind),
 *     and every copy was actuated. `dispatchIncoming` now drops an identical
 *     pin+value delivered again within 1.5 s, and the WS→poll "already delivered"
 *     memory is no longer consumed by the first poll (so a slow ack cannot make
 *     the same row execute again).
 *
 * v2.4.2 (2026-12): the fixes below are actually installable.
 *   (2.4.1 was ingested by the Arduino index before these landed, so that version
 *   number ships the older header — 2.4.2 is the same code the repo has now.)
 *
 * v2.4.1 (2026-12): Realtime actually joins — commands become instant.
 *   - FIXED: the board held TWO TLS sessions at once (the HTTP task's keep-alive
 *     and the WebSocket's own). On an ESP32-C3 that is what made the socket flap:
 *     every reconnect needed a fresh handshake on top of both, and a flapping
 *     socket fell back to the command poll. While the socket is joined the idle
 *     HTTPS session is now released (~30 KB back); telemetry pays one handshake
 *     per send instead. `setHttpKeepAliveWhenRealtime(false)` restores the old
 *     behaviour.
 *   - FIXED: the command-queue safety net polled every 10 s whenever realtime was
 *     merely *enabled*, so a socket that flapped made the relay switch 10-15 s
 *     after the tap and taps pressed in between trickled out one poll at a time.
 *     The relaxed cadence now requires an ACTUALLY JOINED socket; until then the
 *     poll runs at ~1.2 s, which is a floor and never the happy path.
 *   - ADDED: `setOtaEnabled(false)` — no boot-time OTA check and `$ota` ignored
 *     (still acknowledged). For boards whose spare heap cannot afford the extra
 *     TLS session the OTA probe opens at boot.
 *   - ADDED: `freeHeap()` and the free heap in the WS connect/join/disconnect
 *     logs, so a memory-starved socket is visible instead of mysterious.
 *   - The `realtime:` wire-topic fix this release is named for stays first:
 *   - FIXED (the big one): the WebSocket connected, but the channel join was
 *     refused by Supabase Realtime with "unmatched topic", so the board sat
 *     connected-but-unsubscribed and every command arrived over the 10 s HTTP
 *     poll instead (measured: 7-8 s from tap to relay). The wire topic must carry
 *     the `realtime:` prefix that supabase-js adds internally:
 *     `realtime:project:<id>` (was `project:<id>`). Every released version had
 *     this bug — no firmware ever received a broadcast.
 *   - FIXED: a WebSockets library vendored next to the sketch (quote include) is
 *     detected too, not only one installed via Library Manager. A missing library
 *     still degrades to poll-only, but is now logged with DASHLY_DEBUG instead of
 *     failing silently.
 *   - ADDED (DASHLY_DEBUG): the raw inbound WS frames, the join status, and
 *     whether each command arrived `via WS` (instant) or `via POLL` (safety net).
 *
 * v2.4.0 (2026-10): OTA firmware updates (ESP32).
 *   - The device checks `<base>/api/ota/check` once per boot and whenever the
 *     dashboard sends the reserved `$ota` command, and installs the image the
 *     owner asked for — no USB cable.
 *   - The command row carries only a version, never a URL: the device fetches
 *     the manifest from its own authenticated endpoint, so a stolen command can
 *     never point a device at an attacker's binary.
 *   - The download streams straight into the inactive OTA partition WHILE the
 *     SHA-256 is computed; the boot partition is switched only when the hash
 *     matches. A truncated or corrupt download leaves the running firmware
 *     untouched, and the device reports the failure instead of looping.
 *   - The board must be flashed once with an OTA partition scheme; without one
 *     the device reports `no_ota_partition` and keeps working as before.
 *   - ESP8266 has no OTA path here (reports `unsupported_device`).
 *
 * v2.3.0 (2026-10): Non-blocking transport (ESP32) — merged with the v2.2.0
 *   offline buffer and firmware reporting:
 *   - All network I/O runs in background FreeRTOS tasks. loop() never waits for
 *     the network: virtualWrite() only queues the value, run() only delivers
 *     received commands to the onWrite() callback (called from the task that
 *     calls run()).
 *   - The Realtime WebSocket has its own task, so commands are received
 *     instantly, even while telemetry is being uploaded.
 *   - HTTPS connection is kept alive and reused (no new TLS handshake per
 *     request).
 *   - Commands that were already delivered over WebSocket are NOT executed a
 *     second time when the command-queue poll returns them (they are only
 *     acknowledged).
 *   - Command backlog that is still pending when the device boots is discarded
 *     (acknowledged without executing), so old commands never replay after a
 *     reboot.
 *   - Command-queue poll is only a safety net: default interval 10 s (was
 *     1.2 s — ~50 requests/minute per device), and an extra poll runs right
 *     after every WebSocket (re)connect so nothing issued during an outage is
 *     missed.
 *   - Reconnect uses exponential backoff (1 s → 2 → 4 → 8 → 15 s cap) instead
 *     of hammering a fixed 1 s loop; the WS heartbeat (15 s ping, 3 s pong
 *     timeout, 2 retries) detects a half-open socket.
 *   - beginRealtimeAuto() is non-blocking: it starts the tasks and returns
 *     true; the bootstrap is retried in the background until it succeeds.
 *   - ESP8266 keeps working in the old cooperative mode (everything runs
 *     inside run()).
 *   - Kept from 2.2.0: offline telemetry buffer (readings that cannot be sent
 *     are held and replayed with &age_ms so history keeps their measurement
 *     time) and firmware version reporting (&fw/&client/&st on the presence
 *     heartbeat).
 *   - Optional debug logging: define DASHLY_DEBUG before including this header.
 *
 * v2.2.0 (2026-07): Offline telemetry buffer. Failed virtualWrite() calls are
 *   held in a RAM ring buffer and replayed after reconnect with the reading's
 *   age (&age_ms=<millis delta>), so the gateway backdates the history point to
 *   when it was measured — no RTC/NTP needed. Replayed points are chart-history
 *   only; they never become current pin state and never trigger automations.
 *   Requires gateway >= 2026-07 (age_ms support); older gateways treat the
 *   param as a normal live write of the same value, which is harmless.
 *
 * v2.1.0 (2026-05): Command-queue poll fallback for dashboard → device pin writes
 *   when Realtime WebSocket broadcast is missed. Device virtualWrite uses queue=0
 *   so telemetry/status does not echo back through the command queue.
 */
#define DASHLY_CLIENT_VERSION "2.5.6"

// Offline ring-buffer capacity (readings held across an outage). Oldest are
// evicted first when full, and the ring is allocated only once something is
// actually buffered — a board with setOfflineBufferEnabled(false) never pays.
// Each slot costs ~40 bytes plus the buffered pin/value string heap.
#ifndef DASHLY_OFFLINE_BUFFER_CAPACITY
#if defined(ESP8266)
#define DASHLY_OFFLINE_BUFFER_CAPACITY 16
#else
#define DASHLY_OFFLINE_BUFFER_CAPACITY 32
#endif
#endif
// Ring indices are uint8_t; a larger capacity would silently corrupt the ring.
static_assert(DASHLY_OFFLINE_BUFFER_CAPACITY >= 1 && DASHLY_OFFLINE_BUFFER_CAPACITY <= 255,
              "DASHLY_OFFLINE_BUFFER_CAPACITY must be 1..255");

// Firmware build string reported to the Dashly fleet dashboard (TASK-044).
// This is YOUR sketch's version — override it in your sketch before including
// DashlyClient.h, or with a -DDASHLY_FIRMWARE_VERSION="\"1.2.3\"" build flag, so
// each build is identifiable in the Devices tab. Reported on the presence
// heartbeat; purely informational (no OTA/trust behavior).
#ifndef DASHLY_FIRMWARE_VERSION
#define DASHLY_FIRMWARE_VERSION "1.0.0"
#endif

// FreeRTOS task stacks (ESP32 only), in bytes. These defaults fit the smallest
// board we support (an ESP32-C3 with two TLS sessions): a TLS handshake and the
// OTA download run inside the HTTP task, which is why it gets the larger stack.
// They are sized so a sketch never has to tune them; if the heap cannot spare
// them anyway, the transport retries with smaller stacks instead of failing.
// Override only for a specific board, and let us know so the default can follow.
#ifndef DASHLY_WS_TASK_STACK
#define DASHLY_WS_TASK_STACK 16384
#endif
#ifndef DASHLY_HTTP_TASK_STACK
#define DASHLY_HTTP_TASK_STACK 20480
#endif

#include <ArduinoJson.h>
#include <new>  // std::nothrow: a tight heap must fail, not reboot
#include <string.h>

#ifdef DASHLY_DEBUG
#define DASHLY_LOG(msg) Serial.println(F(msg))
#define DASHLY_LOGF(...) Serial.printf(__VA_ARGS__)
#else
#define DASHLY_LOG(msg) ((void)0)
#define DASHLY_LOGF(...) ((void)0)
#endif

#if defined(ESP8266)
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
typedef BearSSL::WiFiClientSecure DashlySecureClient;
#define DASHLY_HAS_HTTPS 1
#define DASHLY_USE_TASKS 0
#elif defined(ESP32)
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>   // NVS: the paired device token survives reboots
#include <Update.h>
#include <mbedtls/md.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
typedef WiFiClientSecure DashlySecureClient;
#define DASHLY_HAS_HTTPS 1
#define DASHLY_USE_TASKS 1
#define DASHLY_HAS_OTA 1
#else
#define DASHLY_HAS_HTTPS 0
#define DASHLY_USE_TASKS 0
#endif

// OTA exists only on ESP32 here (the ESP8266 flash layout makes an interrupted
// update far riskier, and the partition rules differ). The check endpoint still
// answers, and the device reports `unsupported_device` so the dashboard is
// honest instead of silently doing nothing.
#ifndef DASHLY_HAS_OTA
#define DASHLY_HAS_OTA 0
#endif

// Realtime needs the WebSockets library (Links2004/arduinoWebSockets). The
// include below is PLAIN and unconditional on purpose — do not wrap it in
// __has_include: Arduino only puts a library's headers on the compile path when it
// finds an #include for them while building, so a probe always evaluated to false
// and every board silently compiled WITHOUT realtime ("commands take a second").
// `library.properties` declares depends=WebSockets, so Library Manager installs it
// with this library; nothing has to be added to a sketch by hand.
// Opt out explicitly with -DDASHLY_NO_REALTIME (a board that genuinely cannot
// afford the socket's RAM).
#ifndef DASHLY_NO_REALTIME
#include <WebSocketsClient.h>
#define DASHLY_HAS_REALTIME 1
#else
#define DASHLY_HAS_REALTIME 0
typedef int WStype_t;
#endif

#if DASHLY_USE_TASKS
typedef SemaphoreHandle_t DashlyMutex;
#define DASHLY_TAKE(m) do { if (m) xSemaphoreTake((m), portMAX_DELAY); } while (0)
#define DASHLY_GIVE(m) do { if (m) xSemaphoreGive((m)); } while (0)
#else
typedef int DashlyMutex;
#define DASHLY_TAKE(m) ((void)0)
#define DASHLY_GIVE(m) ((void)0)
#endif

static inline void dashlyCopy(char* dst, const char* src, size_t n) {
  if (!src) src = "";
  strncpy(dst, src, n - 1);
  dst[n - 1] = '\0';
}

class DashlyClient {
public:
  typedef void (*PinUpdateCallback)(String pin, String value);
  static constexpr const char* DEFAULT_BASE_URL = "https://dashlyiot.com";
  static constexpr const char* LIBRARY_VERSION = DASHLY_CLIENT_VERSION;

  enum ConnectionMode { WIFI_MODE };
  enum TransportMode { AUTO_TRANSPORT, REALTIME_TRANSPORT, QUEUE_TRANSPORT, PIN_POLL_TRANSPORT };

  DashlyClient(const char* token, const char* appBaseUrl = DEFAULT_BASE_URL)
    : _token(token ? token : ""), _baseUrl(appBaseUrl ? appBaseUrl : DEFAULT_BASE_URL) {}

  /** Last HTTP status from the gateway (-1 = connect/begin failed). */
  int lastHttpCode() const { return _lastHttpCode; }

  /** True while the Realtime WebSocket is connected. */
  bool isConnected() const { return _wsConnected; }

  static const char* libraryVersion() { return LIBRARY_VERSION; }

  /**
   * Parse `#RRGGBB`, `RRGGBB`, or `#RGB` for WS2812B / dashboard pin values.
   * Returns false for off/empty/invalid (use before treating value as a color).
   */
  static bool parseHexColor(const String& in, uint8_t& r, uint8_t& g, uint8_t& b) {
    String s = in;
    s.trim();
    if (s.length() == 0 || s == "0") return false;
    if (s.startsWith("%23")) s = s.substring(3);
    while (s.startsWith("#")) s = s.substring(1);
    if (s.length() == 3) {
      s = String(s[0]) + String(s[0]) + String(s[1]) + String(s[1]) + String(s[2]) + String(s[2]);
    }
    if (s.length() != 6) return false;
    char buf[8];
    s.toCharArray(buf, sizeof(buf));
    char* end = nullptr;
    unsigned long n = strtoul(buf, &end, 16);
    if (end == nullptr || *end != '\0') return false;
    r = static_cast<uint8_t>((n >> 16) & 0xFF);
    g = static_cast<uint8_t>((n >> 8) & 0xFF);
    b = static_cast<uint8_t>(n & 0xFF);
    return true;
  }

  void setConnectionMode(ConnectionMode mode) { (void)mode; }
  void onWrite(PinUpdateCallback callback) { _callback = callback; }
  void setTransportMode(TransportMode mode) { _transportMode = mode; }
  void setQueuePollIntervalMs(unsigned long intervalMs) { _pollIntervalMs = intervalMs < 500 ? 500 : intervalMs; }
  /** Floor for the command-queue poll: below this the board spends its life in HTTP. */
  static constexpr unsigned long kCommandPollMinMs = 500;
  /**
   * Ceiling for the command-queue poll. The poll is what ACKS a queued command, so a
   * long interval does not just delay the next check — it leaves rows pending on the
   * server, and they land in a burst afterwards (relays switching "on their own", the
   * dashboard disagreeing with the hardware). A sketch asking for 10 s therefore gets
   * 3 s: still cheap, and the slowest possible ack stays inside a human's patience.
   */
  static constexpr unsigned long kCommandPollMaxMs = 3000;
  /**
   * Safety-net poll interval for the dashboard command queue (default 1500 ms),
   * clamped to [500, 3000] ms — see kCommandPollMaxMs for why the ceiling exists.
   */
  void setCommandPollIntervalMs(unsigned long intervalMs) {
    _commandPollIntervalMs = intervalMs < kCommandPollMinMs
                                 ? kCommandPollMinMs
                                 : (intervalMs > kCommandPollMaxMs ? kCommandPollMaxMs : intervalMs);
  }
  /** Enable/disable HTTP command-queue polling (default on). Disable only if you rely solely on WS. */
  void setCommandPollEnabled(bool enabled) { _commandPollEnabled = enabled; }
  /**
   * Report the pin's state back to the dashboard after a command (default ON).
   *
   * The dashboard otherwise keeps whatever it optimistically wrote, because a
   * relay sketch never publishes anything itself: the tile stayed "ON" with a
   * pending ring while the hardware was off, and the next tap started from a lie.
   * The report is telemetry (`queue=0`), so the gateway stores it as state and
   * never re-issues it as a command. Turn it off only if your sketch reports the
   * same pin itself and you do not want both.
   */
  void setStateEchoEnabled(bool enabled) { _echoOnCommand = enabled; }
  /**
   * Enable/disable firmware updates (default ON). Off = no boot-time OTA check, and
   * a `$ota` command is acknowledged but ignored.
   *
   * Turn it off on a board whose spare heap cannot afford the extra TLS session the
   * OTA check opens at boot (a small ESP32-C3 already running the realtime socket
   * and the HTTP task). The board behaves exactly as before — it just cannot be
   * updated over the air until it is flashed by cable again.
   */
  void setOtaEnabled(bool enabled) { _otaEnabled = enabled; }
  /**
   * Release the idle HTTPS connection while the realtime socket is joined
   * (default ON, ESP32).
   *
   * The board otherwise holds TWO TLS sessions: the long-lived one behind the HTTP
   * task's keep-alive and the WebSocket's own. On a small-heap chip that is what
   * makes the socket flap — every reconnect needs a fresh handshake on top of both
   * — and a flapping socket is a 10 s command delay. Releasing the HTTP session
   * frees ~30 KB for the socket; the cost is one handshake per telemetry send
   * (a few hundred ms, every 10-30 s), never on the command path.
   */
  void setHttpKeepAliveWhenRealtime(bool enabled) { _httpKeepAliveWithWs = enabled; }
  bool otaEnabled() const { return _otaEnabled; }
  /** Free heap in bytes (ESP32/ESP8266); 0 on platforms without a heap API. */
  uint32_t freeHeap() const {
#if defined(ESP32) || defined(ESP8266)
    return static_cast<uint32_t>(ESP.getFreeHeap());
#else
    return 0;
#endif
  }
  void setQueueFallbackPin(const char* pin) { if (pin && *pin) _fallbackPin = String(pin); }

  // ── QR onboarding (2.5.0) ───────────────────────────────────────────────────
  /**
   * Start the transport with a printed claim code instead of a token.
   *
   * If NVS already holds a token (this board was paired before) it is used and the
   * claim code is ignored — a power cycle must never lose a working device. With no
   * token the board sits in PAIRING mode: every 3 s it asks the server "has anyone
   * claimed my code yet?", and the moment it is claimed it stores the token in NVS
   * and becomes a normal device. No token is ever typed into a sketch.
   *
   * `claimCode` is the sticker code (dashes/spaces are ignored, case-insensitive).
   */
  bool beginAuto(const char* claimCode) {
    _claimCode = normalizeClaimCodeLocal(claimCode);
    if (loadTokenFromNvs()) {
      DASHLY_LOG(">>> Dashly: paired already, using the saved token");
    } else {
      _pairingMode = _claimCode.length() > 0;
      DASHLY_LOGF(">>> Dashly: pairing mode for %s\n", _claimCode.c_str());
    }
    return beginRealtimeAuto(_presenceKey.c_str());
  }

  /** True once a token is known (from NVS or the constructor). */
  bool hasToken() const { return _token && *_token; }
  /** The sticker code this board pairs with (empty when it was given a token). */
  String claimCode() const { return _claimCode; }
  /** True while the board is waiting to be claimed. */
  bool pairing() const { return _pairingMode; }

  /**
   * Forget the pairing and wipe the stored token. Call it from a physical reset
   * (button held for a few seconds) or before giving the device to someone else:
   * the board returns to pairing mode and the SAME printed code works again.
   */
  void factoryReset() {
    clearTokenNvs();
    _savedToken = "";
    _token = "";
    _authFailCount = 0;
    _pairingMode = _claimCode.length() > 0;
    DASHLY_LOG(">>> Dashly: factory reset, back to pairing");
  }

  // ── Offline buffer controls (v2.2.0 semantics, kept in 2.3.0) ────────────
  /** Enable/disable the offline ring buffer (default on). */
  void setOfflineBufferEnabled(bool enabled) {
    _offlineBufferEnabled = enabled;
    if (!enabled) clearOfflineBuffer();
  }
  /** How many readings are currently held for replay. */
  uint8_t offlineBufferedCount() const { return _offlineCount; }
  /** Drop everything held for replay (e.g. after a sensor reset). */
  void clearOfflineBuffer() {
    DASHLY_TAKE(_qLock);
    if (_offlineBuf) {
      for (uint8_t i = 0; i < _offlineCapacity; i++) {
        _offlineBuf[i].pin = "";
        _offlineBuf[i].value = "";
        _offlineBuf[i].capturedMs = 0;
      }
    }
    _offlineHead = 0;
    _offlineCount = 0;
    DASHLY_GIVE(_qLock);
  }
  /** Pace of replay while an outage backlog drains (default 400 ms, min 200). */
  void setOfflineReplayIntervalMs(unsigned long intervalMs) {
    _offlineReplayIntervalMs = intervalMs < 200 ? 200 : intervalMs;
  }

  bool networkReady() { return isNetworkReady(); }
  bool shouldRestoreOnReconnect() const { return _restoreOnReconnect; }

  /**
   * Starts the background transport. Non-blocking: returns true right away; the
   * bootstrap/WebSocket connection is established (and retried) in the background.
   */
  bool beginRealtimeAuto(const char* presenceKey = "device") {
#if !DASHLY_HAS_HTTPS
    return false;
#else
    if (_started) return true;
#if !DASHLY_HAS_REALTIME
    DASHLY_LOG(">>> Dashly: WebSockets library missing — realtime disabled, command poll only");
#endif
    _presenceKey = String(presenceKey ? presenceKey : "device");
#if DASHLY_USE_TASKS
    if (!_qLock) _qLock = xSemaphoreCreateMutex();
    if (!_httpLock) _httpLock = xSemaphoreCreateMutex();
    _started = true;
    if (!startTasks()) {
      DASHLY_LOG(">>> Dashly: task start failed");
      // Let run() retry instead of leaving a half-started transport behind.
      _started = false;
      return false;
    }
#else
    _started = true;
#endif
    return true;
#endif
  }

  /** Call from loop(). Delivers received commands to the onWrite() callback. Never blocks on the network (ESP32). */
  void run() {
    if (!_started) beginRealtimeAuto(_presenceKey.c_str());
#if !DASHLY_USE_TASKS
    netStep();  // ESP8266: cooperative mode
#endif
    dispatchIncoming();
  }

  /** Synchronous read (blocks until the server answers). Avoid in time-critical code. */
  String virtualRead(const char* pin) {
    if (!isNetworkReady()) return "";
    String body;
    int code = doGet((normalizeBase(_baseUrl) + "/api/pins?pin=" + String(pin)).c_str(), body);
    return code == 200 ? body : "";
  }

  /** Queues the value for sending and returns immediately (ESP32). Latest value per pin wins. */
  bool virtualWrite(const char* pin, const String& value) {
    if (!pin || !*pin) return false;
    // Legacy use without beginRealtimeAuto(): send synchronously, as before.
    if (!_started) return sendUpdate(pin, value.c_str());
    // A value longer than a queue slot is sent straight through instead of
    // being silently truncated (LCD text / long status strings are rare).
    if (value.length() > MAX_QUEUED_VALUE_LEN) {
      bool sent = sendUpdate(pin, value.c_str());
      if (!sent) bufferOfflineReading(pin, value.c_str());
      return sent;
    }
    if (!isNetworkReady()) {
      // Offline: hold the reading for replay WITH its age, so history keeps the
      // measurement time instead of the reconnect time.
      bufferOfflineReading(pin, value.c_str());
      return false;
    }
    DASHLY_TAKE(_qLock);
    bool ok = _out.push(pin, value.c_str(), true);
    DASHLY_GIVE(_qLock);
    if (!ok) bufferOfflineReading(pin, value.c_str());  // queue full: keep it as history
    return ok;
  }
  bool virtualWrite(const char* pin, int value) { return virtualWrite(pin, String(value)); }
  bool virtualWrite(const char* pin, float value) { return virtualWrite(pin, String(value, 2)); }

private:
  static constexpr unsigned long WS_DEDUPE_MS = 400;
  /**
   * Same pin+value executed again inside this window is a duplicate DELIVERY.
   * Deliberately tiny: it covers the burst where one command arrives twice at once
   * (a realtime hint plus a queue row), and must never be longer than a human's
   * fastest double tap — a 1.5 s window ate real presses.
   */
  static constexpr unsigned long EXEC_DEDUPE_MS = 250;
  /** HTTP silence after which the idle TLS session is handed back to the socket. */
  static constexpr unsigned long DASHLY_IDLE_RELEASE_MS = 5000;
  static constexpr unsigned long SEEN_TTL_MS = 600000UL;  // WS-delivered commands are remembered for 10 min
  /** Longest value that fits one queue slot (`Msg::value` minus the terminator). */
  static constexpr size_t MAX_QUEUED_VALUE_LEN = 47;
  /** Replayed readings older than this are dropped (matches the gateway's backfill limit). */
  static constexpr unsigned long OFFLINE_MAX_AGE_MS = 2592000000UL;  // 30 days
  static constexpr unsigned long WS_RECONNECT_MIN_MS = 1000;
  static constexpr unsigned long WS_RECONNECT_MAX_MS = 15000;
  /** Reserved pin label the dashboard uses to say "check for a firmware update". */
  static constexpr const char* OTA_COMMAND_PIN = "$ota";

  // ---------- small fixed-size message queue ----------
  struct Msg {
    char pin[16];
    char value[48];
  };
  struct MsgQueue {
    static const uint8_t CAP = 16;
    Msg items[CAP];
    uint8_t head = 0;
    uint8_t count = 0;
    bool push(const char* pin, const char* value, bool coalesce) {
      if (coalesce) {
        char p[16];
        dashlyCopy(p, pin, sizeof(p));
        for (uint8_t i = 0; i < count; i++) {
          Msg& m = items[(head + i) % CAP];
          if (strcmp(m.pin, p) == 0) {
            dashlyCopy(m.value, value, sizeof(m.value));
            return true;
          }
        }
      }
      if (count >= CAP) return false;
      Msg& m = items[(head + count) % CAP];
      dashlyCopy(m.pin, pin, sizeof(m.pin));
      dashlyCopy(m.value, value, sizeof(m.value));
      count++;
      return true;
    }
    bool pop(Msg& out) {
      if (count == 0) return false;
      out = items[head];
      head = (head + 1) % CAP;
      count--;
      return true;
    }
  };

  struct Seen {
    char pin[16];
    char value[48];
    unsigned long at;
    bool used;
  };

  struct OfflineReading {
    String pin;
    String value;
    unsigned long capturedMs;
  };

  const char* _token;
  const char* _baseUrl;
  PinUpdateCallback _callback = nullptr;
  TransportMode _transportMode = AUTO_TRANSPORT;

  volatile bool _started = false;
  volatile bool _bootstrapped = false;
  volatile bool _realtimeMode = false;
  volatile bool _wsConnected = false;
  volatile bool _wsJoined = false;
  volatile bool _pollNow = false;
  volatile bool _needPresence = false;
  bool _wsBegun = false;
  bool _restoreOnReconnect = false;
  bool _commandPollEnabled = true;
  bool _presenceOnlineSent = false;
  bool _syncDone = false;  // false until the boot-time command backlog has been discarded
  bool _lastPollOk = true;
  /** A `$ota` command asked for a check (set from either task). */
  volatile bool _otaRequested = false;
  /** The once-per-boot check has run (success or not); avoids a request loop. */
  bool _otaBootChecked = false;
  /** Firmware updates allowed (setOtaEnabled); off on boards without spare heap. */
  bool _otaEnabled = true;
  /** Keep the HTTP TLS session alive while the WS is joined (see
   *  setHttpKeepAliveWhenRealtime). Default true = release it. */
  bool _httpKeepAliveWithWs = true;
  /** Last time the HTTP task touched the network (the idle-release clock). */
  unsigned long _lastHttpActivityMs = 0;
  /** QR onboarding state (see beginAuto). */
  String _claimCode;
  String _savedToken;
  bool _pairingMode = false;
  unsigned long _lastPairTryMs = 0;
  uint8_t _authFailCount = 0;

  String _projectId, _sbUrl, _sbAnon, _topic, _presenceKey = "device";
  String _wsHost, _wsPath;
  unsigned long _presenceIntervalMs = 30000, _lastPresenceMs = 0, _presenceRetryAt = 0;
  unsigned long _pollIntervalMs = 900, _lastPollMs = 0;
  /**
   * Queue-poll cadence while the socket is joined. 1.5 s, not 10 s: the poll is also
   * what ACKS commands, so a slow poll leaves rows pending for tens of seconds and
   * the board then replays them in bursts (relays switching "on their own", UI and
   * hardware disagreeing — 2026-12-12). A joined socket still delivers the command
   * itself instantly; this only keeps the queue clean.
   */
  unsigned long _commandPollIntervalMs = 1500, _lastCommandPollMs = 0;
  unsigned long _lastBootstrapTry = 0, _sendRetryAt = 0, _lastHeartbeatMs = 0;
  unsigned long _wsReconnectMs = WS_RECONNECT_MIN_MS;
  uint32_t _lastCommandId = 0;
  unsigned long _ref = 1;
  String _fallbackPin = "v1", _lastFallbackValue;
  bool _fallbackDisabledByPolicy = false;
  volatile int _lastHttpCode = 0;

  MsgQueue _out;
  MsgQueue _in;
  Seen _seen[32] = {};
  uint8_t _seenNext = 0;
  char _lastExecPin[16] = "";
  char _lastExecValue[24] = "";
  unsigned long _lastExecAt = 0;
  char _lastWsPin[16] = "";
  char _lastWsValue[48] = "";
  unsigned long _lastWsAt = 0;

  // Offline telemetry buffer (v2.2.0). Allocated on the first buffered reading:
  // a board that has it turned off (relays, switches) pays nothing for it, which
  // is why a sketch no longer has to shrink the capacity by hand.
  OfflineReading* _offlineBuf = nullptr;
  uint8_t _offlineCapacity = 0;

  // State echo: after the sketch is told a command, report the pin's state back so
  // the dashboard shows what the hardware actually did. Without it a relay sketch
  // looks dead in the UI (the card keeps the value it optimistically wrote) and the
  // pending ring has to wait for its timeout. Sent as telemetry (`queue=0`), which
  // the gateway never turns into a command, so it cannot feed back into a loop.
  static constexpr uint8_t ECHO_QUEUE_SLOTS = 8;
  struct EchoEntry {
    char pin[16];
    char value[48];
  };
  EchoEntry _echoQueue[ECHO_QUEUE_SLOTS];
  uint8_t _echoHead = 0;
  uint8_t _echoCount = 0;
  bool _echoOnCommand = true;
  unsigned long _echoRetryAt = 0;
  uint32_t _recentCommandIds[16] = {0};
  uint8_t _recentCommandIdNext = 0;
  uint8_t _offlineHead = 0;
  uint8_t _offlineCount = 0;
  bool _offlineBufferEnabled = true;
  unsigned long _offlineReplayIntervalMs = 400, _lastOfflineReplayMs = 0;

  DashlyMutex _qLock = 0;
  DashlyMutex _httpLock = 0;

#if DASHLY_USE_TASKS
  TaskHandle_t _wsTask = nullptr;
  TaskHandle_t _httpTask = nullptr;
  DashlySecureClient _secure;
  HTTPClient _http;
  bool _secureInit = false;
#endif

#if DASHLY_HAS_REALTIME
  WebSocketsClient _ws;
#endif

  // ---------- tasks ----------
#if DASHLY_USE_TASKS
  static TickType_t msToTicks(uint32_t ms) {
    TickType_t t = pdMS_TO_TICKS(ms);
    return t ? t : 1;
  }
  static void wsTaskEntry(void* p) {
    DashlyClient* self = static_cast<DashlyClient*>(p);
    for (;;) {
      self->wsStep();
      vTaskDelay(msToTicks(5));
    }
  }
  static void httpTaskEntry(void* p) {
    DashlyClient* self = static_cast<DashlyClient*>(p);
    for (;;) {
      self->httpStep();
      vTaskDelay(msToTicks(20));
    }
  }

  /**
   * Starts both transport tasks, shrinking the stacks if the heap cannot spare
   * them. Without this a small board (a C3 that already spent its RAM on TLS)
   * failed the start silently and then looked like "the dashboard is slow",
   * which is exactly the symptom that used to need hand-written -D defines.
   */
  bool startTasks() {
    unsigned long wsBs = DASHLY_WS_TASK_STACK;
    unsigned long httpBs = DASHLY_HTTP_TASK_STACK;
    for (int attempt = 0; attempt < 4; attempt++) {
      BaseType_t a = xTaskCreate(wsTaskEntry, "dashly_ws", wsBs, this, 2, &_wsTask);
      BaseType_t b = xTaskCreate(httpTaskEntry, "dashly_http", httpBs, this, 1, &_httpTask);
      if (a == pdPASS && b == pdPASS) {
        if (attempt > 0) DASHLY_LOGF(">>> Dashly: reduced stacks ws=%lu http=%lu\n", wsBs, httpBs);
        return true;
      }
      // Undo a half-start before retrying, or the retry stacks a second task.
      if (a == pdPASS && _wsTask) {
        vTaskDelete(_wsTask);
        _wsTask = nullptr;
      }
      if (b == pdPASS && _httpTask) {
        vTaskDelete(_httpTask);
        _httpTask = nullptr;
      }
      wsBs /= 2;
      httpBs /= 2;
      if (wsBs < 8192 || httpBs < 12288) break;  // below this, TLS cannot run
    }
    return false;
  }
#endif

  void netStep() {
    httpStep();
    wsStep();
  }

  bool isNetworkReady() {
#if defined(ESP8266) || defined(ESP32)
    return WiFi.status() == WL_CONNECTED;
#else
    return false;
#endif
  }

  // ---------- QR onboarding: pairing + NVS token ----------
  static String normalizeClaimCodeLocal(const char* raw) {
    String out;
    if (!raw) return out;
    for (const char* p = raw; *p; ++p) {
      char c = *p;
      if (c == ' ' || c == '-' || c == '_') continue;
      if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
      out += c;
    }
    return out;
  }

  String hardwareId() const {
#if defined(ESP32) || defined(ESP8266)
    return WiFi.macAddress();
#else
    return String("unknown");
#endif
  }

  bool loadTokenFromNvs() {
#if defined(ESP32)
    Preferences prefs;
    if (!prefs.begin("dashly", true)) return false;
    String saved = prefs.getString("token", "");
    prefs.end();
    if (saved.length() == 0) return false;
    _savedToken = saved;
    _token = _savedToken.c_str();
    return true;
#else
    return false;
#endif
  }

  void saveTokenToNvs(const String& token) {
    _savedToken = token;
    _token = _savedToken.c_str();
#if defined(ESP32)
    Preferences prefs;
    if (prefs.begin("dashly", false)) {
      prefs.putString("token", token);
      prefs.end();
    }
#endif
  }

  void clearTokenNvs() {
#if defined(ESP32)
    Preferences prefs;
    if (prefs.begin("dashly", false)) {
      prefs.remove("token");
      prefs.end();
    }
#endif
  }

  /** One pairing poll (throttled to 3 s by the caller); runs in the HTTP task. */
  void pairStep(unsigned long now) {
    if (!_pairingMode) return;
    if (_lastPairTryMs != 0 && (now - _lastPairTryMs) < 3000) return;
    _lastPairTryMs = now;

    String body;
    String url = normalizeBase(_baseUrl) + "/api/device/pair?code=" + urlEncode(_claimCode) +
                 "&hw=" + urlEncode(hardwareId());
    int code = doGet(url.c_str(), body);
    if (code == 200 && body.length() > 0) {
      JsonDocument doc;
      if (deserializeJson(doc, body) == DeserializationError::Ok) {
        String status = doc["status"] | "";
        if (status == "paired") {
          String token = doc["token"] | "";
          if (token.length() > 0) {
            saveTokenToNvs(token);
            _pairingMode = false;
            _needPresence = true;
            DASHLY_LOG(">>> Dashly: claimed — token saved, device is live");
          } else {
            DASHLY_LOG(">>> Dashly: claimed, but this board already used its token (re-issue needed)");
          }
        } else if (status == "revoked") {
          _pairingMode = false;
          DASHLY_LOG(">>> Dashly: this device was reported stolen; pairing refused");
        }
      }
      return;
    }
    if (code == 404) {
      _pairingMode = false;
      DASHLY_LOG(">>> Dashly: claim code unknown to the server (production error)");
    }
  }

  // ---------- delivering commands to the sketch ----------
  void dispatchIncoming() {
    for (uint8_t n = 0; n < 8; n++) {
      Msg m;
      DASHLY_TAKE(_qLock);
      bool ok = _in.pop(m);
      DASHLY_GIVE(_qLock);
      if (!ok) break;
      // One command, one actuation. The same pin+value can arrive several times
      // (dashboard broadcast + gateway broadcast + a poll re-delivering a row whose
      // ack is still in flight); executing every copy clicked a relay 2-4 times per
      // tap. A repeat inside the window is the same intent.
      unsigned long nowMs = millis();
      if (strcmp(_lastExecPin, m.pin) == 0 && strcmp(_lastExecValue, m.value) == 0 &&
          (nowMs - _lastExecAt) < EXEC_DEDUPE_MS) {
        DASHLY_LOGF(">>> cmd duplicate skipped: %s=%s\n", m.pin, m.value);
        continue;
      }
      dashlyCopy(_lastExecPin, m.pin, sizeof(_lastExecPin));
      dashlyCopy(_lastExecValue, m.value, sizeof(_lastExecValue));
      _lastExecAt = nowMs;
      if (_callback) _callback(String(m.pin), String(m.value));
      if (_echoOnCommand) queueStateEcho(m.pin, m.value);
    }
  }

  // Command that arrived over the WebSocket: remember it, then queue it for the sketch.
  void acceptWsCommand(const String& pin, const String& value) {
    if (pin.length() == 0) return;
    // Reserved firmware-update command: never delivered to the sketch.
    if (pin == OTA_COMMAND_PIN) {
      // A build with OTA switched off (setOtaEnabled(false)) still ignores the pin
      // itself — it just never schedules an update for it.
      if (_otaEnabled) _otaRequested = true;
      return;
    }
    unsigned long now = millis();
    DASHLY_TAKE(_qLock);
    bool dup = (strcmp(_lastWsPin, pin.c_str()) == 0 && strcmp(_lastWsValue, value.c_str()) == 0 &&
                (now - _lastWsAt) < WS_DEDUPE_MS);
    if (!dup) {
      dashlyCopy(_lastWsPin, pin.c_str(), sizeof(_lastWsPin));
      dashlyCopy(_lastWsValue, value.c_str(), sizeof(_lastWsValue));
      _lastWsAt = now;
      Seen& s = _seen[_seenNext];
      _seenNext = (_seenNext + 1) % 32;
      dashlyCopy(s.pin, pin.c_str(), sizeof(s.pin));
      dashlyCopy(s.value, value.c_str(), sizeof(s.value));
      s.at = now;
      s.used = true;
      _in.push(pin.c_str(), value.c_str(), false);
      DASHLY_LOGF(">>> cmd via WS: %s=%s\n", pin.c_str(), value.c_str());
    }
    DASHLY_GIVE(_qLock);
  }

  // True (and forgets the entry) if this command was already delivered over the WebSocket.
  bool consumeSeen(const String& pin, const String& value, unsigned long now) {
    bool found = false;
    DASHLY_TAKE(_qLock);
    for (uint8_t i = 0; i < 32; i++) {
      Seen& s = _seen[i];
      if (!s.used) continue;
      if ((now - s.at) >= SEEN_TTL_MS) {
        s.used = false;
        continue;
      }
      if (strcmp(s.pin, pin.c_str()) == 0 && strcmp(s.value, value.c_str()) == 0) {
        // NOT consumed here: while the ack is in flight the same row is returned by
        // several polls, and clearing the memory let each poll actuate it again.
        // The entry expires on its own TTL.
        found = true;
        break;
      }
    }
    DASHLY_GIVE(_qLock);
    return found;
  }

  // Command found only in the HTTP queue (the WebSocket missed it): deliver it.
  /** Remember the value the hardware just took, so the UI shows the truth. */
  void queueStateEcho(const char* pin, const char* value) {
    if (!_echoOnCommand || !pin || !*pin) return;
    DASHLY_TAKE(_qLock);
    // Latest value per pin wins: an older echo for the same pin is pointless.
    for (uint8_t i = 0; i < _echoCount; i++) {
      const uint8_t idx = (uint8_t)((_echoHead + i) % ECHO_QUEUE_SLOTS);
      if (strcmp(_echoQueue[idx].pin, pin) == 0) {
        dashlyCopy(_echoQueue[idx].value, value, sizeof(_echoQueue[idx].value));
        DASHLY_GIVE(_qLock);
        return;
      }
    }
    if (_echoCount == ECHO_QUEUE_SLOTS) {
      _echoHead = (uint8_t)((_echoHead + 1) % ECHO_QUEUE_SLOTS);
      _echoCount--;
    }
    const uint8_t slot = (uint8_t)((_echoHead + _echoCount) % ECHO_QUEUE_SLOTS);
    dashlyCopy(_echoQueue[slot].pin, pin, sizeof(_echoQueue[slot].pin));
    dashlyCopy(_echoQueue[slot].value, value, sizeof(_echoQueue[slot].value));
    _echoCount++;
    DASHLY_GIVE(_qLock);
  }

  /** Send the oldest queued state report. Returns true when one was attempted. */
  bool sendOldestStateEcho() {
    EchoEntry entry;
    DASHLY_TAKE(_qLock);
    if (_echoCount == 0) {
      DASHLY_GIVE(_qLock);
      return false;
    }
    entry = _echoQueue[_echoHead];
    DASHLY_GIVE(_qLock);

    String body;
    const String url = normalizeBase(_baseUrl) + "/api/update?pin=" + urlEncode(entry.pin) + "&value=" +
                       urlEncode(entry.value) + "&queue=0";
    const bool sent = doGet(url.c_str(), body) == 200;
    if (sent) {
      DASHLY_TAKE(_qLock);
      if (_echoCount > 0) {
        _echoHead = (uint8_t)((_echoHead + 1) % ECHO_QUEUE_SLOTS);
        _echoCount--;
      }
      DASHLY_GIVE(_qLock);
      DASHLY_LOGF(">>> state echo: %s=%s\n", entry.pin, entry.value);
    } else {
      // Do not hammer a failing gateway: the HTTP task ticks every 20 ms.
      _echoRetryAt = millis() + 2000;
    }
    return true;
  }

  /** True when this queue row has already been executed (it may be re-delivered). */
  bool commandIdSeen(uint32_t id) {
    if (id == 0) return false;
    for (uint8_t i = 0; i < 16; i++) {
      if (_recentCommandIds[i] == id) return true;
    }
    return false;
  }

  void rememberCommandId(uint32_t id) {
    if (id == 0) return;
    _recentCommandIds[_recentCommandIdNext] = id;
    _recentCommandIdNext = (uint8_t)((_recentCommandIdNext + 1) % 16);
  }

  void pushPolledCommand(const String& pin, const String& value) {
    DASHLY_TAKE(_qLock);
    _in.push(pin.c_str(), value.c_str(), false);
    DASHLY_GIVE(_qLock);
    DASHLY_LOGF(">>> cmd via POLL: %s=%s\n", pin.c_str(), value.c_str());
  }

  // ---------- offline buffer (v2.2.0) ----------
  /** Allocates the replay ring on first use. Call while holding _qLock. */
  bool ensureOfflineRing() {
    _offlineBuf = new (std::nothrow) OfflineReading[DASHLY_OFFLINE_BUFFER_CAPACITY];
    if (!_offlineBuf) return false;
    _offlineCapacity = DASHLY_OFFLINE_BUFFER_CAPACITY;
    return true;
  }

  // Called WITHOUT holding _qLock (the mutex is not recursive).
  void bufferOfflineReading(const char* pin, const char* value) {
    if (!_offlineBufferEnabled || !pin || !*pin) return;
    DASHLY_TAKE(_qLock);
    if (!_offlineBuf && !ensureOfflineRing()) {  // out of heap: drop, never crash
      DASHLY_GIVE(_qLock);
      return;
    }
    if (_offlineCount == _offlineCapacity) {
      // Full: evict the oldest so the buffer always holds the most recent window.
      _offlineBuf[_offlineHead].pin = "";
      _offlineBuf[_offlineHead].value = "";
      _offlineBuf[_offlineHead].capturedMs = 0;
      _offlineHead = (uint8_t)((_offlineHead + 1) % _offlineCapacity);
      _offlineCount--;
    }
    uint8_t slot = (uint8_t)((_offlineHead + _offlineCount) % _offlineCapacity);
    _offlineBuf[slot].pin = String(pin);
    _offlineBuf[slot].value = String(value);
    _offlineBuf[slot].capturedMs = millis();
    _offlineCount++;
    DASHLY_GIVE(_qLock);
  }

  /**
   * Send the oldest buffered reading with its age (&age_ms), so the gateway
   * backdates the history point. Returns true when a request was attempted.
   */
  bool replayOldestOfflineReading() {
    OfflineReading r;
    DASHLY_TAKE(_qLock);
    if (!_offlineBuf || _offlineCount == 0) {
      DASHLY_GIVE(_qLock);
      return false;
    }
    r = _offlineBuf[_offlineHead];
    DASHLY_GIVE(_qLock);

    // Unsigned subtraction stays correct across the millis() rollover.
    unsigned long age = millis() - r.capturedMs;
    bool pop = false;
    if (age > OFFLINE_MAX_AGE_MS) {
      pop = true;  // gateway would skip it anyway
    } else {
      String body;
      String url = normalizeBase(_baseUrl) + "/api/update?pin=" + urlEncode(r.pin) + "&value=" +
                   urlEncode(r.value) + "&queue=0&age_ms=" + String(age);
      // Any 2xx pops (the gateway answers 200 for both stored and skipped
      // points); network/5xx keeps the reading for the next replay tick.
      pop = doGet(url.c_str(), body) == 200;
    }
    if (pop) {
      DASHLY_TAKE(_qLock);
      // The head may have moved (clearOfflineBuffer / eviction) while we were
      // in the network: only pop when it is still the reading we just sent.
      if (_offlineBuf && _offlineCount > 0 && _offlineBuf[_offlineHead].capturedMs == r.capturedMs &&
          _offlineBuf[_offlineHead].pin == r.pin && _offlineBuf[_offlineHead].value == r.value) {
        _offlineBuf[_offlineHead].pin = "";
        _offlineBuf[_offlineHead].value = "";
        _offlineBuf[_offlineHead].capturedMs = 0;
        _offlineHead = (uint8_t)((_offlineHead + 1) % _offlineCapacity);
        _offlineCount--;
      }
      DASHLY_GIVE(_qLock);
    }
    return true;
  }

  // ---------- WebSocket side ----------
  void sendPhoenixHeartbeat() {
#if DASHLY_HAS_REALTIME
    String out = String("{\"topic\":\"phoenix\",\"event\":\"heartbeat\",\"payload\":{},\"ref\":\"") +
                 String(_ref++) + "\"}";
    _ws.sendTXT(out);
#endif
  }

  void joinTopic() {
#if DASHLY_HAS_REALTIME
    JsonDocument doc;
    doc["topic"] = _topic;
    doc["event"] = "phx_join";
    doc["ref"] = String(_ref++);

    JsonObject cfg = doc["payload"]["config"].to<JsonObject>();
    cfg["broadcast"]["self"] = true;
    cfg["presence"]["key"] = _presenceKey;
    cfg["postgres_changes"].to<JsonArray>();

    String out;
    serializeJson(doc, out);
    _ws.sendTXT(out);
#endif
  }

  void trackPresence() {
#if DASHLY_HAS_REALTIME
    JsonDocument doc;
    doc["topic"] = _topic;
    doc["event"] = "track";
    doc["ref"] = String(_ref++);
    doc["payload"]["online_at"] = millis();
    doc["payload"]["type"] = "device";
    doc["payload"]["user_type"] = "device";
    doc["payload"]["source"] = "arduino";
    String out;
    serializeJson(doc, out);
    _ws.sendTXT(out);
#endif
  }

  void wsStep() {
#if DASHLY_HAS_REALTIME
    if (!_bootstrapped || !_realtimeMode) return;
    if (!_wsBegun) {
      _ws.beginSSL(_wsHost.c_str(), 443, _wsPath.c_str());
      _ws.onEvent([this](WStype_t type, uint8_t* payload, size_t length) { this->handleWs(type, payload, length); });
      _ws.enableHeartbeat(15000, 3000, 2);
      _ws.setReconnectInterval(_wsReconnectMs);
      _wsBegun = true;
    }
    _ws.loop();
    unsigned long now = millis();
    if (now - _lastHeartbeatMs >= 20000) {
      _lastHeartbeatMs = now;
      if (_wsConnected) sendPhoenixHeartbeat();
    }
#endif
  }

  void handleWs(WStype_t type, uint8_t* payload, size_t length) {
#if DASHLY_HAS_REALTIME
    (void)length;
    if (type == WStype_CONNECTED) {
      DASHLY_LOGF(">>> WS connected (heap=%lu)\n", (unsigned long)freeHeap());
      _wsConnected = true;
      _wsJoined = false;
      _wsReconnectMs = WS_RECONNECT_MIN_MS;          // healthy again: reset the backoff
      _ws.setReconnectInterval(_wsReconnectMs);
      joinTopic();
      return;
    }
    if (type == WStype_DISCONNECTED || type == WStype_ERROR) {
      if (_wsConnected) DASHLY_LOGF(">>> WS disconnected (heap=%lu)\n", (unsigned long)freeHeap());
      _wsConnected = false;
      _wsJoined = false;
      // Exponential backoff: a server/network outage must not become a TLS
      // handshake every second (CPU, battery — and noise on both ends).
      _wsReconnectMs = (_wsReconnectMs * 2 > WS_RECONNECT_MAX_MS) ? WS_RECONNECT_MAX_MS : (_wsReconnectMs * 2);
      _ws.setReconnectInterval(_wsReconnectMs);
      return;
    }
    if (type != WStype_TEXT) return;

    // What the server actually says. Without this a rejected join looks exactly
    // like "connected but never subscribed" (which is what it was).
    DASHLY_LOGF(">>> WS raw: %.220s\n", payload ? (const char*)payload : "");

    JsonDocument doc;
    if (deserializeJson(doc, (char*)payload) != DeserializationError::Ok) return;
    String event = doc["event"] | "";

    if (event == "phx_reply") {
      String topic = doc["topic"] | "";
      if (topic != _topic) {
        // Not our channel (heartbeat replies live here too): ignore, but say so.
        DASHLY_LOGF(">>> WS reply for other topic: %s (ours: %s)\n", topic.c_str(), _topic.c_str());
        return;
      }
      String status = doc["payload"]["status"] | "";
      if (status.length() == 0) status = doc["payload"]["response"]["status"] | "";
      if (status != "ok" && !_wsJoined) {
        DASHLY_LOGF(">>> WS join NOT ok: status='%s'\n", status.c_str());
      }
      if (status == "ok" && !_wsJoined) {
        _wsJoined = true;
        DASHLY_LOGF(">>> WS joined %s (heap=%lu)\n", topic.c_str(), (unsigned long)freeHeap());
        trackPresence();
        _needPresence = true;  // HTTP task sends presence
        _pollNow = true;       // HTTP task re-syncs the command queue after (re)connect
      }
      return;
    }

    if (event == "broadcast") {
      String sub = doc["payload"]["event"] | "";
      if (sub == "pin_update") {
        String pin = doc["payload"]["payload"]["pin"] | "";
        String value = doc["payload"]["payload"]["value"] | "";
        if (pin.length() == 0) {
          pin = doc["payload"]["pin"] | "";
          value = doc["payload"]["value"] | "";
        }
        acceptWsCommand(pin, value);
      }
      return;
    }

    if (event == "postgres_changes") {
      String pin = doc["payload"]["data"]["new"]["pin_label"] | "";
      String value = doc["payload"]["data"]["new"]["value"] | "";
      if (pin.length() == 0) pin = doc["payload"]["data"]["record"]["pin_label"] | "";
      if (value.length() == 0) value = doc["payload"]["data"]["record"]["value"] | "";
      acceptWsCommand(pin, value);
    }
#else
    (void)type;
    (void)payload;
    (void)length;
#endif
  }

  // ---------- HTTP side ----------
  void httpStep() {
    if (!isNetworkReady()) {
      _presenceOnlineSent = false;
      return;
    }
    unsigned long now = millis();

    // 0. Pairing comes FIRST, before bootstrap.
    //    A board with no token cannot bootstrap — /api/bootstrap answers
    //    ERR_MISSING_TOKEN — and the old order returned early on every tick, so
    //    pairStep() was unreachable: the board sat in "pairing mode" forever, never
    //    called /api/device/pair, and the dashboard's claim answered "the device is
    //    not in setup mode". The pairing call needs nothing but the base URL.
    if (_pairingMode && !hasToken()) {
      pairStep(now);
      return;
    }

    if (!_bootstrapped) {
      if (_lastBootstrapTry != 0 && (now - _lastBootstrapTry) < 3000) return;
      _lastBootstrapTry = now;
      doBootstrap();
      return;
    }

    // 1. Outgoing values (highest priority)
    if (now >= _sendRetryAt) {
      Msg m;
      DASHLY_TAKE(_qLock);
      bool have = _out.pop(m);
      DASHLY_GIVE(_qLock);
      if (have) {
        if (!sendUpdate(m.pin, m.value)) {
          if (_offlineBufferEnabled) {
            // Keep it as a backdated history point instead of retrying it as a
            // live write: a stale "live" value is a lie the chart cannot undo.
            bufferOfflineReading(m.pin, m.value);
          } else {
            DASHLY_TAKE(_qLock);
            _out.push(m.pin, m.value, true);  // keep it, newer value for the same pin wins
            DASHLY_GIVE(_qLock);
            _sendRetryAt = now + 1000;
          }
        }
        return;
      }
    }

    // 2. Presence (carries the firmware/client version report, TASK-044)
    bool presenceDue = !_presenceOnlineSent || _needPresence || (now - _lastPresenceMs >= _presenceIntervalMs);
    if (presenceDue && now >= _presenceRetryAt) {
      if (sendPresence(true)) {
        _presenceOnlineSent = true;
        _needPresence = false;
        _lastPresenceMs = now;
      } else {
        _presenceRetryAt = now + 3000;
      }
      return;
    }

    // 2b. Firmware update: once per boot, or when the dashboard asked for one.
    //     Runs here (HTTP task) because it needs the network; a running update
    //     owns this tick, and a successful one restarts the board.
    if (_otaEnabled && (!_otaBootChecked || _otaRequested)) {
      _otaBootChecked = true;   // set first: a failed check must not retry in a loop
      _otaRequested = false;
      if (runOtaUpdate()) return;
    }

    // 3. Offline replay: oldest reading first, paced by _offlineReplayIntervalMs.
    //    Each request carries the reading's age so history keeps its timestamp.
    if (_offlineBufferEnabled && _offlineCount > 0 &&
        (now - _lastOfflineReplayMs >= _offlineReplayIntervalMs)) {
      _lastOfflineReplayMs = now;
      if (replayOldestOfflineReading()) return;
    }

    // 4. Fallback pin polling (only when the Realtime transport is not in use)
    if (!_realtimeMode) runHttpFallback();

    // 4a. State echo: the dashboard must see what the hardware did. Ahead of the
    //     queue poll so a command is confirmed before the next poll goes out.
    if (_echoCount > 0 && now >= _echoRetryAt && sendOldestStateEcho()) return;

#if defined(ESP32)
    // 4b. Idle TLS release (see releaseIdleHttpSession). ESP32 only: the ESP8266
    // transport opens one connection per request and has nothing to release.
    releaseIdleHttpSession(now);
#endif

    // 5. Command-queue poll: safety net + re-sync after every WebSocket (re)connect
    if (_commandPollEnabled && _presenceOnlineSent) {
      // Realtime is a bonus, never a promise. This socket can flap (a TLS
      // handshake on a small-heap chip, a router hop), and taking the relaxed
      // cadence merely because realtime is *enabled* turned every flap into a
      // 10 s command delay: the relay switched 10-15 s after the tap, and taps
      // pressed meanwhile trickled out one poll at a time. Poll fast until the
      // join is real; only a joined socket earns the relaxed interval.
      const unsigned long fastMs = _commandPollIntervalMs < 1200 ? _commandPollIntervalMs : 1200;
      unsigned long interval = _wsJoined ? _commandPollIntervalMs : fastMs;
      bool fast = (_pollNow || !_syncDone) && _lastPollOk;  // re-sync / backlog drain: quick, but never a hot loop
      bool due = (now - _lastCommandPollMs >= interval) || (fast && (now - _lastCommandPollMs >= 300));
      if (due) {
        _pollNow = false;
        pollDeviceCommands(now);
      }
    }
  }

  void doBootstrap() {
#if !DASHLY_HAS_HTTPS
    return;
#else
    String body;
    int code = doGet((normalizeBase(_baseUrl) + "/api/bootstrap").c_str(), body);
    if (code != 200 || body.length() == 0) return;

    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) return;

    String projectId = doc["project_id"] | "";
    String sbUrl = doc["supabase_url"] | "";
    String sbAnon = doc["supabase_anon_key"] | "";
    _restoreOnReconnect = doc["restore_on_reconnect"] | false;
    if (projectId.length() == 0 || sbUrl.length() == 0 || sbAnon.length() == 0) return;

    _projectId = projectId;
    _sbUrl = sbUrl;
    _sbAnon = sbAnon;
    // supabase-js prefixes EVERY channel with `realtime:` on the wire
    // (@supabase/realtime-js → `realtime:${topic}`). Joining the bare
    // `project:<id>` is refused by the server with "unmatched topic" — the socket
    // stays connected but never subscribes, so commands silently fell back to the
    // 10 s HTTP poll (measured: 7-8 s relay lag). The DB's realtime.send() topic
    // stays `project:<id>`; only the WIRE topic carries the prefix.
    _topic = "realtime:project:" + _projectId;

    String host = _sbUrl;
    host.replace("https://", "");
    host.replace("http://", "");
    int slash = host.indexOf("/");
    if (slash > 0) host = host.substring(0, slash);
    _wsHost = host;
    _wsPath = "/realtime/v1/websocket?apikey=" + _sbAnon + "&vsn=1.0.0";

    bool wantRealtime = (_transportMode == AUTO_TRANSPORT || _transportMode == REALTIME_TRANSPORT);
    _realtimeMode = wantRealtime && (DASHLY_HAS_REALTIME == 1);
    _bootstrapped = true;  // set last: the WebSocket task starts using the values above
    DASHLY_LOG(">>> Dashly bootstrap OK");
#endif
  }

  void runHttpFallback() {
    unsigned long now = millis();
    if (now - _lastPollMs < _pollIntervalMs) return;
    _lastPollMs = now;
    pollPin();
  }

  void pollPin() {
    if (_fallbackDisabledByPolicy || _fallbackPin.length() == 0) return;
    String body;
    int code = doGet((normalizeBase(_baseUrl) + "/api/pins?pin=" + _fallbackPin + "&live=1").c_str(), body);
    if (code == 403) {
      _fallbackDisabledByPolicy = true;
      return;
    }
    if (code != 200 || body.length() == 0) return;
    if (_lastFallbackValue.length() == 0) {
      _lastFallbackValue = body;
      return;
    }
    if (body != _lastFallbackValue) {
      _lastFallbackValue = body;
      pushPolledCommand(_fallbackPin, body);
    }
  }

  /**
   * Poll pending dashboard/automation commands (GET /api/device/commands).
   *  - boot-time backlog: acknowledged and discarded (never executed)
   *  - command already received over WebSocket: acknowledged only (no second execution)
   *  - command the WebSocket missed: delivered to the sketch, then acknowledged
   */
  void pollDeviceCommands(unsigned long now) {
    _lastCommandPollMs = now;

    String body;
    String url = normalizeBase(_baseUrl) + "/api/device/commands?pending=1&limit=5";
    int code = doGet(url.c_str(), body);
    _lastPollOk = (code == 200);
    if (code != 200 || body.length() == 0) return;

    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) return;
    JsonArray arr = doc["commands"].as<JsonArray>();
    if (arr.isNull() || arr.size() == 0) {
      _syncDone = true;
      return;
    }

    for (JsonObject cmd : arr) {
      uint32_t id = cmd["id"] | 0;
      String pin = cmd["pin_label"] | "";
      String value = cmd["value"] | "";
      if (id == 0) continue;
      if (id > _lastCommandId) _lastCommandId = id;
      if (pin.length() > 0 && _syncDone) {
        if (pin == OTA_COMMAND_PIN) {
          // Reserved: a firmware-update nudge, never a sketch pin write.
          if (_otaEnabled) _otaRequested = true;
        } else if (commandIdSeen(id)) {
          // Same ROW again (the ack was still in flight when the next poll ran).
          // Ack it, but never actuate it twice — the relay would flip twice.
          DASHLY_LOGF(">>> row %lu already executed, skipping\n", (unsigned long)id);
        } else {
          bool alreadyDelivered = consumeSeen(pin, value, millis());
          if (!alreadyDelivered) {
            rememberCommandId(id);
            pushPolledCommand(pin, value);
          }
        }
      }
      ackDeviceCommand(id);
    }
    if (!_syncDone) _pollNow = true;  // keep draining the boot-time backlog quickly
  }

  bool ackDeviceCommand(uint32_t id) {
    String payload = String("{\"id\":") + String(id) + "}";
    String resp;
    String url = normalizeBase(_baseUrl) + "/api/device/ack";
    return httpRequest("POST", url.c_str(), payload.c_str(), resp) == 200;
  }

  // ---------- OTA firmware updates (ESP32) ----------
  /** The chip family label the OTA endpoint expects (silicon, not the board). */
  String otaChipFamily() const {
#if defined(ESP32)
    String model = ESP.getChipModel();  // e.g. "ESP32-S3", "ESP32-C3", "ESP32"
    model.toUpperCase();
    if (model.indexOf("S3") >= 0) return "ESP32-S3";
    if (model.indexOf("C3") >= 0) return "ESP32-C3";
    return "ESP32";
#else
    return "ESP8266";
#endif
  }

  bool otaAck(const char* status, const char* version, const char* error) {
    String payload = String("{\"status\":\"") + status + "\"";
    if (version && *version) payload += String(",\"version\":\"") + version + "\"";
    if (error && *error) payload += String(",\"error\":\"") + error + "\"";
    payload += "}";
    String resp;
    String url = normalizeBase(_baseUrl) + "/api/ota/ack";
    return httpRequest("POST", url.c_str(), payload.c_str(), resp) == 200;
  }

  /**
   * Ask the gateway whether this device should install something, and if so
   * download + verify + flash it. Returns true when this tick is spent (an
   * update ran, or a check was made that should not be repeated this boot).
   */
  bool runOtaUpdate() {
#if !DASHLY_HAS_OTA
    // ESP8266 (and any non-ESP32 build): no OTA path here. The dashboard says so
    // instead of queueing an update the board can never install.
    return false;
#else
    String body;
    String url = normalizeBase(_baseUrl) + "/api/ota/check?version=" +
                 urlEncode(DASHLY_FIRMWARE_VERSION) + "&chip=" + urlEncode(otaChipFamily());
    if (doGet(url.c_str(), body) != 200 || body.length() == 0) return true;

    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) return true;
    if (!(doc["update"] | false)) return true;

    String version = doc["version"] | "";
    String imageUrl = doc["url"] | "";
    String sha = doc["sha256"] | "";
    size_t size = (size_t)(doc["size"] | 0);
    if (imageUrl.length() == 0) return true;

    String err;
    if (downloadAndFlash(imageUrl, sha, size, err)) {
      otaAck("ok", version.c_str(), "");
      delay(200);
      ESP.restart();
    }
    otaAck("failed", version.c_str(), err.length() ? err.c_str() : "aborted");
    return true;
#endif
  }

#if DASHLY_HAS_OTA
  static String hexDigest(const uint8_t* digest, size_t len) {
    static const char* hex = "0123456789abcdef";
    String out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; i++) {
      out += hex[(digest[i] >> 4) & 0xF];
      out += hex[digest[i] & 0xF];
    }
    return out;
  }

  /**
   * Stream the image into the INACTIVE OTA partition while hashing it, and only
   * mark it bootable when the SHA-256 matches. A truncated/corrupt download
   * therefore never replaces the running firmware.
   */
  bool downloadAndFlash(const String& imageUrl, const String& expectedSha, size_t expectedSize, String& err) {
    const bool https = imageUrl.startsWith("https://");
    String rest = imageUrl.substring(https ? 8 : 7);
    const int slash = rest.indexOf('/');
    String host = slash < 0 ? rest : rest.substring(0, slash);
    String path = slash < 0 ? "/" : rest.substring(slash);
    if (host.length() == 0 || !path.startsWith("/")) {
      err = "download_failed";
      return false;
    }

    DashlySecureClient client;
    if (https) client.setInsecure();
    HTTPClient http;
    if (!http.begin(client, host, https ? 443 : 80, path, https)) {
      err = "download_failed";
      return false;
    }
    http.setTimeout(20000);
    // Release hosts (GitHub release assets, many CDNs) answer with a 302 to the
    // real object URL. Without this the download would "fail" on a perfectly
    // valid link.
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    const int code = http.GET();
    if (code != 200) {
      http.end();
      err = "download_failed";
      return false;
    }

    const int len = http.getSize();  // -1 when the server uses chunked encoding
    if (expectedSize > 0 && len > 0 && (size_t)len != expectedSize) {
      http.end();
      err = "bad_size";
      return false;
    }
    const size_t total = len > 0 ? (size_t)len : expectedSize;

    if (!Update.begin(total > 0 ? total : UPDATE_SIZE_UNKNOWN)) {
      http.end();
      err = "no_ota_partition";
      return false;
    }

    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    const bool hashed =
      mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 0) == 0;
    if (hashed) mbedtls_md_starts(&ctx);

    WiFiClient* stream = http.getStreamPtr();
    uint8_t buf[1024];
    size_t written = 0;
    bool ioOk = true;
    unsigned long lastData = millis();
    while (total == 0 || written < total) {
      const size_t avail = stream ? stream->available() : 0;
      if (avail == 0) {
        // No bytes for 20 s, or the peer closed early: stop instead of hanging.
        if (!http.connected() || (millis() - lastData) > 20000) {
          ioOk = false;
          break;
        }
        delay(1);
        continue;
      }
      const size_t n = stream->readBytes(buf, avail < sizeof(buf) ? avail : sizeof(buf));
      if (n == 0) {
        ioOk = false;
        break;
      }
      lastData = millis();
      if (hashed) mbedtls_md_update(&ctx, buf, n);
      if (Update.write(buf, n) != n) {
        ioOk = false;
        break;
      }
      written += n;
    }
    http.end();

    uint8_t digest[32];
    String got;
    if (hashed) {
      mbedtls_md_finish(&ctx, digest);
      got = hexDigest(digest, sizeof(digest));
    }
    mbedtls_md_free(&ctx);

    if (!ioOk || (total > 0 && written != total)) {
      Update.abort();
      err = "download_failed";
      return false;
    }
    // Only trust the image when the published hash was verified. (If the
    // release row has no hash the endpoint would not have offered it.)
    if (hashed && expectedSha.length() == 64 && got != expectedSha) {
      Update.abort();
      err = "hash_mismatch";
      return false;
    }
    if (!Update.end(true) || Update.hasError()) {
      Update.abort();
      err = "flash_failed";
      return false;
    }
    return true;
  }
#endif

  bool sendUpdate(const char* pin, const char* value) {
    if (!isNetworkReady()) return false;
    String body;
    // queue=0: device telemetry/status must not re-enter the dashboard command queue.
    String url = normalizeBase(_baseUrl) + "/api/update?pin=" + urlEncode(String(pin)) + "&value=" +
                 urlEncode(String(value)) + "&queue=0";
    return doGet(url.c_str(), body) == 200;
  }

  // Presence heartbeat. Carries the firmware build (fw), the library version
  // (client) and the last update status (st) — the Devices tab reads these from
  // `device_firmware` (TASK-044). Older gateways ignore unknown params.
  bool sendPresence(bool online) {
    if (!isNetworkReady()) return false;
    String body;
    String url = normalizeBase(_baseUrl) + "/api/presence?online=" + String(online ? 1 : 0) +
                 "&fw=" + urlEncode(DASHLY_FIRMWARE_VERSION) +
                 "&client=" + urlEncode(DASHLY_CLIENT_VERSION) +
                 "&st=ok";
    return doGet(url.c_str(), body) == 200;
  }

  int doGet(const char* fullUrl, String& outBody) { return httpRequest("GET", fullUrl, nullptr, outBody); }

#if defined(ESP32)
  // ESP32: one persistent TLS connection, reused by every request (no handshake per request).
  int httpRequest(const char* method, const char* fullUrl, const char* payload, String& outBody) {
    outBody = "";
    _lastHttpActivityMs = millis();
    DASHLY_TAKE(_httpLock);
    int code = -1;
    for (int attempt = 0; attempt < 2; ++attempt) {
      if (!_secureInit) {
        _secure.setInsecure();
        _secureInit = true;
      }
      if (!_http.begin(_secure, String(fullUrl))) {
        code = -1;
        _secure.stop();
        continue;
      }
      _http.setReuse(true);
      _http.setTimeout(8000);
      _http.addHeader("Authorization", String("Bearer ") + String(_token));
      if (String(method) == "POST") {
        _http.addHeader("Content-Type", "application/json");
        code = _http.POST(payload ? payload : "{}");
      } else {
        code = _http.GET();
      }
      if (code > 0) outBody = _http.getString();
      _http.end();
      // The TLS session is released by httpStep() once the queue has been quiet
      // for a while — never here: a poll + its acks would each pay a handshake,
      // which is exactly what made the queue fall behind (2.4.3 regression).
      if (code > 0) {
        _lastHttpCode = code;
        DASHLY_GIVE(_httpLock);
        return code;
      }
      _secure.stop();  // stale/broken connection: the next attempt reconnects
    }
    _lastHttpCode = code;
    // Sold / removed device: the gateway rotates the project token, so a board whose
    // token is unknown answers 401 everywhere. Three consecutive ones mean "you are
    // no longer owned": wipe the token and go back to pairing, where the printed code
    // can be claimed again. Transient auth blips are absorbed by the counter.
    if (code == 401 && !_pairingMode && _claimCode.length() > 0) {
      if (++_authFailCount >= 3) factoryReset();
    } else if (code > 0 && code != 401) {
      _authFailCount = 0;
    }
    DASHLY_GIVE(_httpLock);
    return code;
  }

  /** Free the idle HTTPS session once the command queue has been quiet for a
   *  while. Called from the HTTP task; the lock keeps it away from live requests. */
  void releaseIdleHttpSession(unsigned long now) {
    if (!_httpKeepAliveWithWs || !_wsJoined || !_secureInit) return;
    if (now - _lastHttpActivityMs < DASHLY_IDLE_RELEASE_MS) return;
    DASHLY_TAKE(_httpLock);
    _secure.stop();
    _lastHttpActivityMs = now;  // don't spin on stop() while nothing happens
    DASHLY_GIVE(_httpLock);
    DASHLY_LOGF(">>> http: released idle TLS (heap=%lu)\n", (unsigned long)freeHeap());
  }
#else
  // ESP8266 / other: one connection per request (low memory use).
  int httpRequest(const char* method, const char* fullUrl, const char* payload, String& outBody) {
    outBody = "";
#if !DASHLY_HAS_HTTPS
    (void)method;
    (void)fullUrl;
    (void)payload;
    _lastHttpCode = -1;
    return -1;
#else
    int code = -1;
    for (int attempt = 0; attempt < 2; ++attempt) {
      DashlySecureClient client;
      client.setBufferSizes(512, 512);
      client.setInsecure();
      HTTPClient http;
      bool started = http.begin(client, String(fullUrl));
      http.useHTTP10(true);
      if (!started) {
        _lastHttpCode = -1;
        code = -1;
        continue;
      }
      http.setTimeout(15000);
      http.setReuse(false);
      http.addHeader("Authorization", String("Bearer ") + String(_token));
      if (String(method) == "POST") {
        http.addHeader("Content-Type", "application/json");
        code = http.POST(payload ? payload : "{}");
      } else {
        code = http.GET();
      }
      if (code > 0) outBody = http.getString();
      http.end();
      if (code > 0) {
        _lastHttpCode = code;
        return code;
      }
      delay(250);
    }
    _lastHttpCode = code;
    return code;
#endif
  }
#endif

  String normalizeBase(const char* in) {
    String s = String(in ? in : DEFAULT_BASE_URL);
    if (s.endsWith("/")) s.remove(s.length() - 1, 1);
    return s;
  }

  static String urlEncode(const String& in) {
    String out;
    out.reserve(in.length() + 8);
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < in.length(); ++i) {
      const char c = in[i];
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
          c == '.' || c == '~') {
        out += c;
      } else if (c == ' ') {
        out += '+';
      } else {
        out += '%';
        out += hex[(c >> 4) & 0xF];
        out += hex[c & 0xF];
      }
    }
    return out;
  }
};
