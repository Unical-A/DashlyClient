// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 DashlyIoT
#include <WiFi.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <FastLED.h>
#include "DashlyClient.h"

// Կարգավորումներ — մի commit արա գաղտնաբառերով GitHub-ում
const char* ssid = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";
const char* token = "YOUR_DEVICE_AUTH_TOKEN";

const int relayPin = 5;
const char* commandPin = "v1";
const char* statusPin = "v0";
const char* temperaturePin = "v2";
const int ds18b20Pin = 4;

// --- LED լենտ (քո strip-ը աշխատում է BGR-ով) ---
#define LED_PIN 2
#define NUM_LEDS 8
#define LED_TYPE WS2812B
#define COLOR_ORDER BGR
CRGB leds[NUM_LEDS];
const char* rgbPin = "v3";

OneWire oneWire(ds18b20Pin);
DallasTemperature sensors(&oneWire);
DashlyClient dashly(token);

unsigned long lastTempPublishMs = 0;
const unsigned long tempPublishIntervalMs = 10000;
bool wasNetworkReady = false;

void applyRgbToStrip(uint8_t r, uint8_t g, uint8_t b) {
  CRGB c;
  c.r = dim8_video(r);
  c.g = dim8_video(g);
  c.b = dim8_video(b);
  fill_solid(leds, NUM_LEDS, c);
  FastLED.show();
}

void onDashlyUpdate(String pin, String value) {
  Serial.println("Pin: " + pin + " Value: " + value);

  if (pin == commandPin) {
    if (value == "1") {
      digitalWrite(relayPin, HIGH);
      dashly.virtualWrite(statusPin, "1");
      Serial.println("LED ON - Status sent to v0");
    } else {
      digitalWrite(relayPin, LOW);
      dashly.virtualWrite(statusPin, "0");
      Serial.println("LED OFF - Status sent to v0");
    }
    return;
  }

  if (pin == rgbPin) {
    uint8_t r, g, b;
    if (!DashlyClient::parseHexColor(value, r, g, b)) {
      fill_solid(leds, NUM_LEDS, CRGB::Black);
      FastLED.show();
      Serial.println("RGB Strip OFF");
      return;
    }
    applyRgbToStrip(r, g, b);
    Serial.printf("RGB Strip %s -> %u,%u,%u\n", value.c_str(), r, g, b);
  }
}

void restoreStateFromPinsIfEnabled() {
  if (!dashly.shouldRestoreOnReconnect()) return;

  String last = dashly.virtualRead(commandPin);
  if (last.length() > 0) onDashlyUpdate(commandPin, last);

  String lastColor = dashly.virtualRead(rgbPin);
  if (lastColor.length() > 0) onDashlyUpdate(rgbPin, lastColor);
}

float readTemperatureC() {
  sensors.requestTemperatures();
  delay(750); // DS18B20 max conversion time at 12-bit resolution.
  const float t = sensors.getTempCByIndex(0);
  if (t == DEVICE_DISCONNECTED_C || !isfinite(t)) return NAN;
  return t;
}

void publishTemperatureIfDue() {
  unsigned long now = millis();
  if (now - lastTempPublishMs < tempPublishIntervalMs) return;
  lastTempPublishMs = now;

  float tempC = readTemperatureC();
  if (!isfinite(tempC)) {
    // One quick retry helps after bus wakeup/noise without delaying loop too much.
    tempC = readTemperatureC();
  }
  if (!isfinite(tempC)) {
    Serial.println("DS18B20 read failed");
    return;
  }

  bool sent = dashly.virtualWrite(temperaturePin, String(tempC, 2));
  Serial.println("Temp C -> v2: " + String(tempC, 2) + "  api HTTP:" + String(dashly.lastHttpCode()) +
                 (sent ? " OK" : " FAIL"));
}

void setup() {
  Serial.begin(115200);
  pinMode(relayPin, OUTPUT);
  digitalWrite(relayPin, LOW);
  sensors.begin();

  FastLED.addLeds<LED_TYPE, LED_PIN, COLOR_ORDER>(leds, NUM_LEDS);
  FastLED.setCorrection(TypicalLEDStrip);
  FastLED.setTemperature(DirectSunlight);
  FastLED.setBrightness(180);
  fill_solid(leds, NUM_LEDS, CRGB::Black);
  FastLED.show();

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  // Wait a little for the router, but never forever: a wrong password must still
  // leave the board reachable (the library reconnects in the background).
  const unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 15000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println(WiFi.status() == WL_CONNECTED ? "\nWiFi Connected!" : "\nWiFi not connected yet (retrying)");
  Serial.print("DashlyClient ");
  Serial.println(DashlyClient::libraryVersion());

  dashly.onWrite(onDashlyUpdate);

  if (!dashly.beginRealtimeAuto("device")) {
    Serial.println("Realtime bootstrap failed. HTTP:" + String(dashly.lastHttpCode()));
  } else {
    Serial.println("Realtime bootstrap OK");
    restoreStateFromPinsIfEnabled();
    if (!dashly.shouldRestoreOnReconnect()) {
      dashly.virtualWrite(statusPin, "0");
    }
  }
}

void loop() {
  dashly.run();
  bool nowReady = dashly.networkReady();
  if (nowReady && !wasNetworkReady) {
    restoreStateFromPinsIfEnabled();
  }
  if (nowReady) publishTemperatureIfDue();
  wasNetworkReady = nowReady;
}
