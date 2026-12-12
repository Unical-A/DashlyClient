// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 DashlyIoT
//
// One relay, driven by one dashboard widget. This is the whole sketch: no
// timing settings, no stack sizes, no duplicate handling in your code — the
// library owns all of it.
//
// ESP32: keep `#include <WiFi.h>`. ESP8266: swap it for
// `#include <ESP8266WiFi.h>` and change RELAY_PIN to a pin your board exposes.

#include <WiFi.h>
#include "DashlyClient.h"

const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
// Dashboard → your device → token. Copy it as-is.
const char* TOKEN = "YOUR_DEVICE_TOKEN";

const int RELAY_PIN = 5;           // the pin your relay is wired to
const char* RELAY_CHANNEL = "v1";  // the widget that drives it

DashlyClient dashly(TOKEN);

// Called once per command, in your loop. "1"/"ON"/"true" mean on.
void onCommand(String pin, String value) {
  if (pin != RELAY_CHANNEL) return;
  const bool on = (value == "1" || value == "ON" || value == "true");
  digitalWrite(RELAY_PIN, on ? HIGH : LOW);
}

void setup() {
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);  // off on boot

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  dashly.onWrite(onCommand);
  // The library reports this pin's state back to the dashboard by itself, sizes
  // its own tasks for this board, and never applies the same command twice.
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) dashly.run();
  delay(2);
}
