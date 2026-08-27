#include <Arduino.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include <ArduinoOTA.h>
#include <ArduinoHA.h>
#include <string.h>

#if __has_include("Credentials.h")
#include "Credentials.h"
#else
#include "../../../Credentials.example.h"
#define AUTOTERRA_USING_EXAMPLE_CREDENTIALS 1
#endif

WiFiClient wifiClient;
HADevice device(AUTOTERRA_HA_UNIQUE_ID);
HAMqtt mqtt(wifiClient, device);
HASensorNumber uptimeSensor("uptime_seconds");

bool wifiModuleAvailable = true;
bool mqttStarted = false;
bool otaStarted = false;
bool pendingUptimeRepublish = true;
int lastWifiStatus = WL_IDLE_STATUS;
unsigned long lastWifiAttemptMs = 0;
unsigned long lastUptimePublishMs = 0;
unsigned long lastSerialStatusMs = 0;

const char* optionalCredential(const char* value) {
  return value != nullptr && strlen(value) > 0 ? value : nullptr;
}

void printWifiStatus() {
  Serial.print(F("WiFi status="));
  Serial.print(WiFi.status());
  Serial.print(F(", ip="));
  Serial.print(WiFi.localIP());
  Serial.print(F(", rssi="));
  Serial.print(WiFi.RSSI());
  Serial.println(F(" dBm"));
}

void publishUptime(bool force) {
  unsigned long uptimeSeconds = millis() / 1000UL;
  uptimeSensor.setValue(static_cast<uint32_t>(uptimeSeconds), force);

  if (Serial) {
    Serial.print(F("UPTIME,seconds="));
    Serial.print(uptimeSeconds);
    Serial.print(F(",wifi="));
    Serial.print(WiFi.status() == WL_CONNECTED ? F("connected") : F("not_connected"));
    Serial.print(F(",mqtt="));
    Serial.println(mqtt.isConnected() ? F("connected") : F("not_connected"));
  }
}

void onMqttConnected() {
  device.setAvailability(true);
  pendingUptimeRepublish = true;

  if (Serial) {
    Serial.println(F("MQTT connected; queued uptime republish."));
  }
}

void onMqttDisconnected() {
  if (Serial) {
    Serial.println(F("MQTT disconnected."));
  }
}

void onMqttStateChanged(HAMqtt::ConnectionState state) {
  if (Serial) {
    Serial.print(F("MQTT state changed: "));
    Serial.println(static_cast<int>(state));
  }
}

void configureHomeAssistant() {
  device.enableExtendedUniqueIds();
  device.enableSharedAvailability();
  device.enableLastWill();
  device.setName(AUTOTERRA_HA_DEVICE_NAME);
  device.setManufacturer(AUTOTERRA_HA_MANUFACTURER);
  device.setModel(AUTOTERRA_HA_MODEL);
  device.setSoftwareVersion("ha-ota-uptime-1");

  uptimeSensor.setName("AutoTerra Test Uptime");
  uptimeSensor.setObjectId("terrarium_ha_test_uptime_seconds");
  uptimeSensor.setIcon("mdi:timer-outline");
  uptimeSensor.setUnitOfMeasurement("s");
  uptimeSensor.setDeviceClass("duration");
  uptimeSensor.setStateClass("total_increasing");
  uptimeSensor.setCurrentValue(static_cast<uint32_t>(0));

  mqtt.onConnected(onMqttConnected);
  mqtt.onDisconnected(onMqttDisconnected);
  mqtt.onStateChanged(onMqttStateChanged);
}

void beginWifiAttempt(unsigned long nowMs) {
  if (!wifiModuleAvailable) {
    return;
  }

  lastWifiAttemptMs = nowMs;

  if (Serial) {
    Serial.print(F("Starting WiFi connection attempt for SSID: "));
    Serial.println(AUTOTERRA_WIFI_SSID);
  }

  WiFi.begin(AUTOTERRA_WIFI_SSID, AUTOTERRA_WIFI_PASSWORD);
}

void updateWifi() {
  if (!wifiModuleAvailable) {
    return;
  }

  unsigned long nowMs = millis();
  int currentStatus = WiFi.status();

  if (currentStatus != lastWifiStatus) {
    lastWifiStatus = currentStatus;

    if (Serial) {
      Serial.print(F("WiFi status changed: "));
      Serial.println(currentStatus);
      if (currentStatus == WL_CONNECTED) {
        printWifiStatus();
      }
    }
  }

  if (currentStatus == WL_CONNECTED) {
    return;
  }

  if (lastWifiAttemptMs == 0 || nowMs - lastWifiAttemptMs >= AUTOTERRA_WIFI_RECONNECT_INTERVAL_MS) {
    beginWifiAttempt(nowMs);
  }
}

void ensureMqttStarted() {
  if (mqttStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }

  mqttStarted = mqtt.begin(
    AUTOTERRA_MQTT_HOST,
    AUTOTERRA_MQTT_PORT,
    optionalCredential(AUTOTERRA_MQTT_USERNAME),
    optionalCredential(AUTOTERRA_MQTT_PASSWORD)
  );

  if (Serial) {
    Serial.print(F("MQTT begin: "));
    Serial.println(mqttStarted ? F("ok") : F("failed"));
  }
}

void updateMqtt() {
  if (!mqttStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }

  mqtt.loop();
}

void ensureOtaStarted() {
  if (otaStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }

  ArduinoOTA.begin(
    WiFi.localIP(),
    AUTOTERRA_OTA_HOSTNAME,
    AUTOTERRA_OTA_PASSWORD,
    InternalStorage
  );
  otaStarted = true;

  if (Serial) {
    Serial.print(F("ArduinoOTA ready as "));
    Serial.print(AUTOTERRA_OTA_HOSTNAME);
    Serial.print(F(" at "));
    Serial.println(WiFi.localIP());
  }
}

void updateOta() {
  if (otaStarted && WiFi.status() != WL_CONNECTED) {
    ArduinoOTA.end();
    otaStarted = false;

    if (Serial) {
      Serial.println(F("ArduinoOTA stopped because WiFi disconnected."));
    }
    return;
  }

  ensureOtaStarted();

  if (otaStarted) {
    ArduinoOTA.poll();
  }
}

void updateUptimePublish() {
  unsigned long nowMs = millis();

  if (pendingUptimeRepublish) {
    pendingUptimeRepublish = false;
    lastUptimePublishMs = nowMs;
    publishUptime(true);
    return;
  }

  if (nowMs - lastUptimePublishMs >= AUTOTERRA_UPTIME_PUBLISH_INTERVAL_MS) {
    lastUptimePublishMs = nowMs;
    publishUptime(false);
  }
}

void printPeriodicSerialStatus() {
  unsigned long nowMs = millis();
  if (nowMs - lastSerialStatusMs < 30000UL) {
    return;
  }

  lastSerialStatusMs = nowMs;
  if (Serial) {
    Serial.print(F("STATUS,uptime_s="));
    Serial.print(nowMs / 1000UL);
    Serial.print(F(",wifi_status="));
    Serial.print(WiFi.status());
    Serial.print(F(",mqtt_connected="));
    Serial.print(mqtt.isConnected() ? F("1") : F("0"));
    Serial.print(F(",ota_started="));
    Serial.println(otaStarted ? F("1") : F("0"));
  }
}

void setup() {
  pinMode(5, OUTPUT);
  digitalWrite(5, LOW);
  Serial.begin(115200);
  unsigned long serialStartMs = millis();
  while (!Serial && millis() - serialStartMs < AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS) {
    // Keep standalone boot and OTA reachability independent from Serial.
  }

  if (Serial) {
    Serial.println();
    Serial.println(F("AutoTerra hardware test 1: OTA + MQTT uptime"));
    Serial.println(F("Target board: Arduino Nano 33 IoT"));
#ifdef AUTOTERRA_USING_EXAMPLE_CREDENTIALS
    Serial.println(F("WARNING: Using Credentials.example.h fallback. Create Credentials.h before hardware upload."));
#endif
  }

  if (WiFi.status() == WL_NO_MODULE) {
    wifiModuleAvailable = false;
    if (Serial) {
      Serial.println(F("FATAL: WiFiNINA module was not found. WiFi, MQTT, and OTA are unavailable."));
    }
  }

  configureHomeAssistant();
  beginWifiAttempt(millis());
}

void loop() {
  updateWifi();
  ensureMqttStarted();
  updateMqtt();
  updateOta();
  updateUptimePublish();
  printPeriodicSerialStatus();
}
