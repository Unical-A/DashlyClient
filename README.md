# Dashly Arduino library

Official ESP32 / ESP8266 transport for the [DashlyIoT](https://dashlyiot.com) dashboard:
virtual pins, real-time WebSocket sync with a command-queue polling fallback, and
bidirectional device control. **Your devices are yours** — the library is open source
and the base URL is configurable, so the same firmware runs against hosted
`dashlyiot.com` or a self-hosted Dashly deployment.

**Author:** Arsen Vardanyan (DashlyIoT)
**License:** Apache-2.0 — see [`LICENSE`](./LICENSE). This is the open edge of an open-core
product: the device library is Apache-2.0, the hosted cloud is proprietary.

**Current version:** `2.4.1` (`DashlyClient::libraryVersion()` / `DASHLY_CLIENT_VERSION`)

## The smallest working sketch

`examples/Dashly_relay/Dashly_relay.ino` is the whole relay client: Wi-Fi, a
token, one pin, and `dashly.run()` in the loop. Nothing else is required — the
library sizes its own tasks, reports the pin's state back to the dashboard so
the card shows what the hardware did, and never applies the same command twice.


## Install

- **Arduino Library Manager** *(once published)*: Tools → Manage Libraries → search
  **DashlyIoT** → Install. Also install its dependencies (**ArduinoJson**, and
  **WebSockets** by Markus Sattler / Links2004 for ESP32 realtime).
- **Manual**: copy `DashlyClient.h` into your sketch folder, or into an
  `Arduino/libraries/DashlyIoT/` directory, then `#include "DashlyClient.h"`.

## Minimal usage

```cpp
#include "DashlyClient.h"

// Hosted Dashly (default base URL is https://dashlyiot.com):
DashlyClient dashly("YOUR_DEVICE_TOKEN");

// Self-hosted or custom deployment — pass your own base URL:
// DashlyClient dashly("YOUR_DEVICE_TOKEN", "https://dashly.example.com");

void setup() {
  WiFi.begin("YOUR_WIFI_SSID", "YOUR_WIFI_PASSWORD");
  dashly.onWrite([](String pin, String value) {
    // Dashboard → device: react to a widget write here.
  });
  dashly.beginRealtimeAuto();
}

void loop() {
  dashly.run();  // keep the transport alive (handles realtime + command poll)

  // Push telemetry on an interval — never call virtualWrite every loop().
  static unsigned long last = 0;
  if (millis() - last > 5000) {
    last = millis();
    dashly.virtualWrite("v2", 21.5);  // device → dashboard telemetry
  }
}
```

Get a device token from the dashboard (Devices → your device → token). Full docs:
[dashlyiot.com/docs](https://dashlyiot.com/docs). See the `dashly_esp32.ino` /
`dashly_esp8266.ino` sketches in this folder for complete relay + DS18B20 examples.

## Version policy

| Change | Version bump |
|--------|----------------|
| Breaking API, removed methods, default transport behavior | **MAJOR** |
| New optional methods, new query params (backward compatible) | **MINOR** |
| Bug fixes only | **PATCH** |

Always check [CHANGELOG.md](./CHANGELOG.md) before upgrading production firmware.

## Quick start

1. Install: **ArduinoJson**, **WebSockets** (Links2004) for realtime on ESP32.
2. Copy `DashlyClient.h` + example `dashly_esp32.ino`.
3. Set WiFi, device auth token, and `onWrite` handler.
4. `dashly.beginRealtimeAuto()` then `dashly.run()` in `loop()`.

## Dashboard → device commands (v2.1.0+)

Firmware polls `GET /api/device/commands?pending=1` about every **1.2 s** so RGB/switch writes reach the device even when Supabase WebSocket broadcast is missed.

- **Disable polling** (WS-only): `dashly.setCommandPollEnabled(false);`
- **Poll interval**: `dashly.setCommandPollIntervalMs(1500);` (default; clamped to 500-3000 ms)

Device **telemetry** (`virtualWrite` for sensors/status) uses `queue=0` so readings are not echoed back through the command queue.

## Offline buffering (v2.2.0+)

If WiFi or the gateway is unreachable, failed `virtualWrite()` readings are kept
in a RAM ring buffer (32 on ESP32, 16 on ESP8266) and replayed automatically by
`run()` once the connection returns — **with their original timing**, so charts
show what the sensor measured during the outage instead of a gap. The device
needs no clock: each reading is sent with its age and the server backdates it.

Replayed readings are history-only. The dashboard's *current* value always
comes from live writes, and stale readings never trigger automations.

```cpp
dashly.setOfflineBufferEnabled(false);        // opt out (default on)
dashly.offlineBufferedCount();                // readings waiting for replay
dashly.setOfflineReplayIntervalMs(400);       // replay pacing (min 200 ms)
#define DASHLY_OFFLINE_BUFFER_CAPACITY 64     // before the include, to resize
```

Limits worth knowing: the buffer is RAM-only (does not survive reboot or deep
sleep), the oldest reading is evicted when it fills, and readings older than
30 days are dropped.

## Transport

Nothing to pick: realtime is used when the socket joins, and the command queue is
polled as the safety net either way (1.5 s, never slower than 3 s). The two
`setTransportMode` / `setQueueFallbackPin` calls from older sketches are no-ops
now and can be deleted.

```cpp
// Optional, rarely needed:
dashly.setStateEchoEnabled(false);   // if your sketch reports the same pin itself
```

A board is ready with three lines — see `examples/Dashly_relay`:

```cpp
#include <WiFi.h>
#include "DashlyClient.h"

DashlyClient dashly("YOUR_DEVICE_AUTH_TOKEN");

void setup() {
  WiFi.begin("SSID", "PASSWORD");
  dashly.onWrite([](String pin, String value) { /* switch the relay */ });
}

void loop() { dashly.run(); }
```

## RGB / WS2812B colors

Dashboard sends **`#RRGGBB`** (red, green, blue). In `onWrite` for your strip pin:

```cpp
if (pin == "v3") {
  uint8_t r, g, b;
  if (!DashlyClient::parseHexColor(value, r, g, b)) {
    fill_solid(leds, NUM_LEDS, CRGB::Black);
    FastLED.show();
    return;
  }
  fill_solid(leds, NUM_LEDS, CRGB(r, g, b));
  FastLED.show();
}
```

### Primary colors OK, mixed hues look wrong

Pure red/green/blue/yellow often look right, but orange/purple/teal from the picker look “off”. That is normal on many strips without correction — the hex is still correct.

In `setup()` after `FastLED.addLeds`:

```cpp
FastLED.setCorrection(TypicalLEDStrip);   // RGB mix matrix for WS2812-class LEDs
FastLED.setTemperature(DirectSunlight);   // or Tungsten40W — try what looks best
FastLED.setBrightness(180);             // very high brightness skews mixed colors
```

Optional per-channel gamma (improves blends at mid brightness):

```cpp
CRGB c(r, g, b);
c.r = dim8_video(r);
c.g = dim8_video(g);
c.b = dim8_video(b);
fill_solid(leds, NUM_LEDS, c);
```

Debug: log `r,g,b` in Serial and compare to the hex (e.g. `#FF8800` → 255, 136, 0). If Serial matches but the strip does not, tune `setCorrection` / `setTemperature`, not the dashboard.

### Wire order

If **red and blue are swapped** on primaries, change `COLOR_ORDER` (e.g. `BRG`, `RGB`) — you already found what works for your module.

## Production checklist

- [ ] Pin `DashlyClient.h` version in sketch comments (`2.1.0`)
- [ ] Gateway deployed with `queue=0` + `pending=1` API support
- [ ] Do not commit WiFi passwords or device tokens to git
- [ ] Test dashboard write → serial `Pin: v3 Value: #......` within ~2 s
