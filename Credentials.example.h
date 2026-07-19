#pragma once

#include <stdint.h>

// Copy this file to Credentials.h and fill in the values for your local test setup.
// Credentials.h is ignored by git and must not be committed.

constexpr const char* AUTOTERRA_WIFI_SSID = "your-wifi-ssid";
constexpr const char* AUTOTERRA_WIFI_PASSWORD = "your-wifi-password";

constexpr const char* AUTOTERRA_MQTT_HOST = "homeassistant.local";
constexpr uint16_t AUTOTERRA_MQTT_PORT = 1883;
constexpr const char* AUTOTERRA_MQTT_USERNAME = "";
constexpr const char* AUTOTERRA_MQTT_PASSWORD = "";

constexpr const char* AUTOTERRA_HA_DEVICE_NAME = "AutoTerra HA Test";
constexpr const char* AUTOTERRA_HA_UNIQUE_ID = "autoterra_ha_test";
constexpr const char* AUTOTERRA_HA_MANUFACTURER = "AutoTerra";
constexpr const char* AUTOTERRA_HA_MODEL = "Nano 33 IoT hardware test";

constexpr const char* AUTOTERRA_OTA_HOSTNAME = "autoterra-ha-test";
constexpr const char* AUTOTERRA_OTA_PASSWORD = "change-me";

// Test 4 converts NTP UTC to fixed UTC+02:00 (CEST).
constexpr const char* AUTOTERRA_NTP_SERVER = "pool.ntp.org";

constexpr unsigned long AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS = 1500UL;
constexpr unsigned long AUTOTERRA_WIFI_RECONNECT_INTERVAL_MS = 10000UL;
constexpr unsigned long AUTOTERRA_UPTIME_PUBLISH_INTERVAL_MS = 10000UL;
