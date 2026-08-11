#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFiNINA.h>
#include <ArduinoOTA.h>
#include <ArduinoHA.h>
#include <Adafruit_TCS34725.h>
#include <RTClib.h>
#include <string.h>

#if __has_include("Credentials.h")
#include "Credentials.h"
#else
#include "../../../Credentials.example.h"
#define AUTOTERRA_USING_EXAMPLE_CREDENTIALS 1
#endif

constexpr uint8_t PIN_LIQUID_SENSOR = A1;
constexpr uint8_t PIN_TCS_LED = 4;
constexpr uint8_t PIN_TCS_INT = A7;
constexpr uint8_t PIN_RTC_INT = 2;

constexpr unsigned long LIQUID_MEASUREMENT_WINDOW_MS = 2000UL;
constexpr unsigned long SENSOR_PUBLISH_INTERVAL_MS = 10000UL;
constexpr unsigned long RTC_ALARM_OFFSET_SECONDS = 30UL;
constexpr unsigned long RTC_ALARM_TIMEOUT_MS = 90000UL;
constexpr float LEVEL_TOLERANCE_PERCENT = 10.0f;
constexpr float LEVEL4_DEPTH_FROM_TOP_MM = 24.4f;
constexpr float LEVEL_SPACING_MM = 16.0f;
constexpr float SENSOR_TOP_TO_TANK_BOTTOM_MM = 76.0f;
constexpr uint8_t FILTER_SAMPLE_COUNT = 4;

enum LiquidLevel {
  LEVEL_NO_LIQUID,
  LEVEL_1,
  LEVEL_2,
  LEVEL_3,
  LEVEL_4,
  LEVEL_UNKNOWN
};

struct LevelDefinition {
  LiquidLevel level;
  const char* name;
  float nominalFrequencyHz;
  bool hasDepth;
  float depthFromTopMm;
};

struct Classification {
  LiquidLevel level;
  const char* name;
  float nominalFrequencyHz;
  float deviationPercent;
  bool withinTolerance;
  bool hasWaterHeight;
  float waterHeightMm;
};

struct TcsReading {
  uint16_t red;
  uint16_t green;
  uint16_t blue;
  uint16_t clear;
  uint16_t colorTemperatureK;
  uint16_t lux;
};

const LevelDefinition LEVEL_DEFINITIONS[] = {
  {LEVEL_NO_LIQUID, "NO_LIQUID", 20.0f, false, 0.0f},
  {LEVEL_1, "LEVEL_1", 50.0f, true, LEVEL4_DEPTH_FROM_TOP_MM + (3.0f * LEVEL_SPACING_MM)},
  {LEVEL_2, "LEVEL_2", 100.0f, true, LEVEL4_DEPTH_FROM_TOP_MM + (2.0f * LEVEL_SPACING_MM)},
  {LEVEL_3, "LEVEL_3", 200.0f, true, LEVEL4_DEPTH_FROM_TOP_MM + LEVEL_SPACING_MM},
  {LEVEL_4, "LEVEL_4", 400.0f, true, LEVEL4_DEPTH_FROM_TOP_MM},
};
constexpr uint8_t LEVEL_DEFINITION_COUNT = sizeof(LEVEL_DEFINITIONS) / sizeof(LEVEL_DEFINITIONS[0]);

WiFiClient wifiClient;
HADevice device(AUTOTERRA_HA_UNIQUE_ID);
HAMqtt mqtt(wifiClient, device);

HASensorNumber uptimeSensor("uptime_seconds");
HASensor waterLevelSensor("water_level");
HASensorNumber waterLevelMmSensor("water_level_mm", HABaseDeviceType::PrecisionP1);
HASensorNumber waterFrequencySensor("water_level_frequency", HABaseDeviceType::PrecisionP1);
HABinarySensor waterLevelValidSensor("water_level_valid");
HASensorNumber lightRedSensor("light_red_raw");
HASensorNumber lightGreenSensor("light_green_raw");
HASensorNumber lightBlueSensor("light_blue_raw");
HASensorNumber lightClearSensor("light_clear_raw");
HASensor rtcStatusSensor("rtc_test_status");
HASensorNumber lightColorTemperatureSensor("light_color_temperature");
HASensorNumber lightLuxSensor("light_lux");
HABinarySensor lightSensorAvailableSensor("light_sensor_available");

Adafruit_TCS34725 tcs(TCS34725_INTEGRATIONTIME_154MS, TCS34725_GAIN_1X);
RTC_DS3231 rtc;

volatile unsigned long liquidPulseCount = 0;
volatile bool tcsInterruptPending = false;
volatile bool rtcAlarmInterruptPending = false;

bool wifiModuleAvailable = true;
bool mqttStarted = false;
bool otaStarted = false;
bool pendingUptimeRepublish = true;
bool pendingSensorRepublish = true;
bool liquidInterruptAvailable = false;
bool tcsInterruptAvailable = false;
bool rtcAvailable = false;
bool rtcInterruptAvailable = false;
bool rtcAlarmConfigured = false;
bool rtcAlarmHandled = false;
bool pendingRtcStatusPublish = true;
bool hasLiquidReading = false;
bool tcsAvailable = false;
bool hasTcsReading = false;
int lastWifiStatus = WL_IDLE_STATUS;

unsigned long lastWifiAttemptMs = 0;
unsigned long lastUptimePublishMs = 0;
unsigned long lastSensorPublishMs = 0;
unsigned long lastSerialStatusMs = 0;
unsigned long rtcAlarmConfiguredMs = 0;
DateTime rtcAlarmTarget;
const char* rtcStatus = "STARTING";
unsigned long liquidMeasurementStartedMs = 0;
unsigned long lastLiquidPulseTotal = 0;

float filterSamples[FILTER_SAMPLE_COUNT] = {};
uint8_t filterCount = 0;
uint8_t filterIndex = 0;
float latestRawFrequencyHz = 0.0f;
float latestFilteredFrequencyHz = 0.0f;
Classification latestClassification = {
  LEVEL_UNKNOWN, "UNKNOWN", 0.0f, 0.0f, false, false, 0.0f
};
TcsReading latestTcsReading = {};

const char* optionalCredential(const char* value) {
  return value != nullptr && strlen(value) > 0 ? value : nullptr;
}

bool pinSupportsExternalInterrupt(uint8_t pin) {
  EExt_Interrupts extInt = g_APinDescription[pin].ulExtInt;
  return extInt != EXTERNAL_INT_NONE && extInt != EXTERNAL_INT_NMI;
}

void liquidPulseIsr() {
  liquidPulseCount++;
}

void tcsDataReadyIsr() {
  tcsInterruptPending = true;
}

void rtcAlarmIsr() {
  rtcAlarmInterruptPending = true;
}

unsigned long readPulseCount() {
  noInterrupts();
  unsigned long pulses = liquidPulseCount;
  interrupts();
  return pulses;
}

bool tcsInterruptIsPending() {
  noInterrupts();
  bool pending = tcsInterruptPending;
  interrupts();
  return pending;
}

void clearTcsInterruptPending() {
  noInterrupts();
  tcsInterruptPending = false;
  interrupts();
}

bool consumeRtcAlarmInterrupt() {
  noInterrupts();
  bool pending = rtcAlarmInterruptPending;
  rtcAlarmInterruptPending = false;
  interrupts();
  return pending;
}

void setRtcStatus(const char* status) {
  rtcStatus = status;
  pendingRtcStatusPublish = true;

  if (Serial) {
    Serial.print(F("RTC,status="));
    Serial.println(rtcStatus);
  }
}

float absoluteFloat(float value) {
  return value < 0.0f ? -value : value;
}

float clampToZero(float value) {
  return value < 0.0f ? 0.0f : value;
}

float deviationPercent(float measuredHz, float nominalHz) {
  if (nominalHz <= 0.0f) {
    return 0.0f;
  }
  return ((measuredHz - nominalHz) * 100.0f) / nominalHz;
}

void addFilterSample(float frequencyHz) {
  filterSamples[filterIndex] = frequencyHz;
  filterIndex = (filterIndex + 1) % FILTER_SAMPLE_COUNT;
  if (filterCount < FILTER_SAMPLE_COUNT) {
    filterCount++;
  }
}

float filteredFrequencyHz() {
  if (filterCount == 0) {
    return 0.0f;
  }

  float sum = 0.0f;
  for (uint8_t i = 0; i < filterCount; i++) {
    sum += filterSamples[i];
  }
  return sum / static_cast<float>(filterCount);
}

Classification classifyFrequency(float frequencyHz) {
  const LevelDefinition* bestDefinition = &LEVEL_DEFINITIONS[0];
  float bestAbsDeviation = absoluteFloat(deviationPercent(frequencyHz, bestDefinition->nominalFrequencyHz));

  for (uint8_t i = 1; i < LEVEL_DEFINITION_COUNT; i++) {
    float currentAbsDeviation = absoluteFloat(
      deviationPercent(frequencyHz, LEVEL_DEFINITIONS[i].nominalFrequencyHz)
    );
    if (currentAbsDeviation < bestAbsDeviation) {
      bestDefinition = &LEVEL_DEFINITIONS[i];
      bestAbsDeviation = currentAbsDeviation;
    }
  }

  Classification result;
  result.level = bestAbsDeviation <= LEVEL_TOLERANCE_PERCENT ? bestDefinition->level : LEVEL_UNKNOWN;
  result.name = result.level == LEVEL_UNKNOWN ? "UNKNOWN" : bestDefinition->name;
  result.nominalFrequencyHz = bestDefinition->nominalFrequencyHz;
  result.deviationPercent = deviationPercent(frequencyHz, bestDefinition->nominalFrequencyHz);
  result.withinTolerance = result.level != LEVEL_UNKNOWN;
  result.hasWaterHeight = false;
  result.waterHeightMm = 0.0f;

  if (result.withinTolerance) {
    if (bestDefinition->level == LEVEL_NO_LIQUID) {
      result.hasWaterHeight = true;
    } else if (bestDefinition->hasDepth) {
      result.hasWaterHeight = true;
      result.waterHeightMm = clampToZero(SENSOR_TOP_TO_TANK_BOTTOM_MM - bestDefinition->depthFromTopMm);
    }
  }

  return result;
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

void publishRtcStatus() {
  if (!pendingRtcStatusPublish || !mqtt.isConnected()) {
    return;
  }

  if (rtcStatusSensor.setValue(rtcStatus)) {
    pendingRtcStatusPublish = false;
  }
}

void publishSensorValues(bool force) {
  waterLevelValidSensor.setState(hasLiquidReading && latestClassification.withinTolerance, force);
  lightSensorAvailableSensor.setState(tcsAvailable && tcsInterruptAvailable, force);

  if (hasLiquidReading) {
    waterLevelSensor.setValue(latestClassification.name);
    waterFrequencySensor.setValue(latestRawFrequencyHz, force);
    if (latestClassification.hasWaterHeight) {
      waterLevelMmSensor.setValue(latestClassification.waterHeightMm, force);
    }
  }

  if (hasTcsReading) {
    lightRedSensor.setValue(latestTcsReading.red, force);
    lightGreenSensor.setValue(latestTcsReading.green, force);
    lightBlueSensor.setValue(latestTcsReading.blue, force);
    lightClearSensor.setValue(latestTcsReading.clear, force);
    lightColorTemperatureSensor.setValue(latestTcsReading.colorTemperatureK, force);
    lightLuxSensor.setValue(latestTcsReading.lux, force);

    if (Serial) {
      Serial.print(F("TCS34725,color_temp_k="));
      Serial.print(latestTcsReading.colorTemperatureK);
      Serial.print(F(",lux="));
      Serial.print(latestTcsReading.lux);
      Serial.print(F(",r="));
      Serial.print(latestTcsReading.red);
      Serial.print(F(",g="));
      Serial.print(latestTcsReading.green);
      Serial.print(F(",b="));
      Serial.print(latestTcsReading.blue);
      Serial.print(F(",c="));
      Serial.print(latestTcsReading.clear);
      Serial.println();
    }
  }
}

void onMqttConnected() {
  device.setAvailability(true);
  pendingUptimeRepublish = true;
  pendingSensorRepublish = true;
  pendingRtcStatusPublish = true;

  if (Serial) {
    Serial.println(F("MQTT connected; queued state republish."));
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
  device.setSoftwareVersion("ha-rtc-alarm-3");

  uptimeSensor.setName("AutoTerra Test Uptime");
  uptimeSensor.setObjectId("terrarium_ha_test_uptime_seconds");
  uptimeSensor.setIcon("mdi:timer-outline");
  uptimeSensor.setUnitOfMeasurement("s");
  uptimeSensor.setDeviceClass("duration");
  uptimeSensor.setStateClass("total_increasing");
  uptimeSensor.setCurrentValue(static_cast<uint32_t>(0));

  waterLevelSensor.setName("Water Level");
  waterLevelSensor.setObjectId("terrarium_water_level");
  waterLevelSensor.setIcon("mdi:waves-arrow-up");
  waterLevelMmSensor.setName("Water Level Height");
  waterLevelMmSensor.setObjectId("terrarium_water_level_mm");
  waterLevelMmSensor.setUnitOfMeasurement("mm");
  waterLevelMmSensor.setStateClass("measurement");
  waterFrequencySensor.setName("Water Level Frequency");
  waterFrequencySensor.setObjectId("terrarium_water_level_frequency");
  waterFrequencySensor.setUnitOfMeasurement("Hz");
  waterFrequencySensor.setStateClass("measurement");
  waterLevelValidSensor.setName("Water Level Valid");
  waterLevelValidSensor.setObjectId("terrarium_water_level_valid");
  waterLevelValidSensor.setIcon("mdi:waves-check");
  waterLevelValidSensor.setCurrentState(false);

  lightRedSensor.setName("Light Red Raw");
  lightRedSensor.setObjectId("terrarium_light_red_raw");
  lightGreenSensor.setName("Light Green Raw");
  lightGreenSensor.setObjectId("terrarium_light_green_raw");
  lightBlueSensor.setName("Light Blue Raw");
  lightBlueSensor.setObjectId("terrarium_light_blue_raw");
  lightClearSensor.setName("Light Clear Raw");
  lightClearSensor.setObjectId("terrarium_light_clear_raw");
  rtcStatusSensor.setName("RTC Test Status");
  rtcStatusSensor.setObjectId("terrarium_rtc_test_status");
  rtcStatusSensor.setIcon("mdi:alarm");
  lightColorTemperatureSensor.setName("Light Color Temperature");
  lightColorTemperatureSensor.setObjectId("terrarium_light_color_temperature");
  lightColorTemperatureSensor.setUnitOfMeasurement("K");
  lightColorTemperatureSensor.setIcon("mdi:temperature-kelvin");
  lightLuxSensor.setName("Light Illuminance");
  lightLuxSensor.setObjectId("terrarium_light_lux");
  lightLuxSensor.setUnitOfMeasurement("lx");
  lightLuxSensor.setDeviceClass("illuminance");
  lightLuxSensor.setStateClass("measurement");
  lightSensorAvailableSensor.setName("Light Sensor Available");
  lightSensorAvailableSensor.setObjectId("terrarium_light_sensor_available");
  lightSensorAvailableSensor.setIcon("mdi:brightness-5");
  lightSensorAvailableSensor.setCurrentState(false);

  mqtt.onConnected(onMqttConnected);
  mqtt.onDisconnected(onMqttDisconnected);
  mqtt.onStateChanged(onMqttStateChanged);
}

bool configureLiquidSensor() {
  pinMode(PIN_LIQUID_SENSOR, INPUT_PULLUP);
  if (!pinSupportsExternalInterrupt(PIN_LIQUID_SENSOR)) {
    if (Serial) {
      Serial.println(F("ERROR: A1 does not map to an external interrupt."));
    }
    return false;
  }

  attachInterrupt(PIN_LIQUID_SENSOR, liquidPulseIsr, FALLING);
  liquidMeasurementStartedMs = millis();
  lastLiquidPulseTotal = readPulseCount();

  if (Serial) {
    Serial.println(F("Liquid sensor interrupt attached on A1 falling edges."));
  }
  return true;
}

void configureTcsSensor() {
  digitalWrite(PIN_TCS_LED, LOW);
  pinMode(PIN_TCS_LED, OUTPUT);
  pinMode(PIN_TCS_INT, INPUT_PULLUP);

  tcsAvailable = tcs.begin();

  if (tcsAvailable && pinSupportsExternalInterrupt(PIN_TCS_INT)) {
    tcs.write8(TCS34725_PERS, TCS34725_PERS_NONE);
    tcs.clearInterrupt();
    attachInterrupt(PIN_TCS_INT, tcsDataReadyIsr, FALLING);
    tcs.setInterrupt(true);
    tcsInterruptAvailable = true;
  }

  lightSensorAvailableSensor.setCurrentState(tcsAvailable && tcsInterruptAvailable);

  if (Serial) {
    Serial.print(F("TCS34725 initialization: "));
    Serial.println(tcsAvailable ? F("ok") : F("failed"));
    Serial.print(F("TCS34725 D4 commanded LOW; digital readback="));
    Serial.println(digitalRead(PIN_TCS_LED) == LOW ? F("LOW") : F("HIGH"));
    Serial.print(F("TCS34725 A7 data-ready interrupt: "));
    Serial.println(tcsInterruptAvailable ? F("attached on A7") : F("unavailable"));
  }
}

void printTwoDigits(uint8_t value) {
  if (value < 10) {
    Serial.print('0');
  }
  Serial.print(value);
}

void printRtcDateTime(const DateTime& value) {
  Serial.print(value.year());
  Serial.print('-');
  printTwoDigits(value.month());
  Serial.print('-');
  printTwoDigits(value.day());
  Serial.print(' ');
  printTwoDigits(value.hour());
  Serial.print(':');
  printTwoDigits(value.minute());
  Serial.print(':');
  printTwoDigits(value.second());
}

void configureRtcAlarm() {
  pinMode(PIN_RTC_INT, INPUT_PULLUP);
  rtcAvailable = rtc.begin();

  if (!rtcAvailable) {
    setRtcStatus("RTC_NOT_FOUND");
    return;
  }

  if (!pinSupportsExternalInterrupt(PIN_RTC_INT)) {
    setRtcStatus("RTC_INTERRUPT_UNAVAILABLE");
    return;
  }

  rtc.disableAlarm(1);
  rtc.disableAlarm(2);
  rtc.clearAlarm(1);
  rtc.clearAlarm(2);
  rtc.writeSqwPinMode(DS3231_OFF);

  if (digitalRead(PIN_RTC_INT) == LOW) {
    setRtcStatus("RTC_INTERRUPT_STUCK_LOW");
    return;
  }

  attachInterrupt(PIN_RTC_INT, rtcAlarmIsr, FALLING);
  rtcInterruptAvailable = true;

  DateTime now = rtc.now();
  rtcAlarmTarget = now + TimeSpan(RTC_ALARM_OFFSET_SECONDS);
  rtcAlarmConfigured = rtc.setAlarm1(rtcAlarmTarget, DS3231_A1_Date);

  if (!rtcAlarmConfigured) {
    detachInterrupt(PIN_RTC_INT);
    rtcInterruptAvailable = false;
    setRtcStatus("ALARM_SETUP_FAILED");
    return;
  }

  rtcAlarmConfiguredMs = millis();
  setRtcStatus("WAITING_FOR_ALARM");

  if (Serial) {
    Serial.print(F("RTC connection: ok, lost_power="));
    Serial.println(rtc.lostPower() ? F("yes") : F("no"));
    Serial.print(F("RTC Alarm1 target: "));
    printRtcDateTime(rtcAlarmTarget);
    Serial.println();
    Serial.println(F("RTC D2 alarm interrupt attached on falling edges."));
  }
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

  if (currentStatus != WL_CONNECTED &&
      (lastWifiAttemptMs == 0 || nowMs - lastWifiAttemptMs >= AUTOTERRA_WIFI_RECONNECT_INTERVAL_MS)) {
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
  if (mqttStarted && WiFi.status() == WL_CONNECTED) {
    mqtt.loop();
  }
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

void updateLiquidSensor() {
  if (!liquidInterruptAvailable) {
    return;
  }

  unsigned long nowMs = millis();
  unsigned long elapsedMs = nowMs - liquidMeasurementStartedMs;
  if (elapsedMs < LIQUID_MEASUREMENT_WINDOW_MS) {
    return;
  }

  unsigned long pulseTotal = readPulseCount();
  unsigned long pulses = pulseTotal - lastLiquidPulseTotal;
  latestRawFrequencyHz = static_cast<float>(pulses) / (static_cast<float>(elapsedMs) / 1000.0f);
  addFilterSample(latestRawFrequencyHz);
  latestFilteredFrequencyHz = filteredFrequencyHz();
  latestClassification = classifyFrequency(latestRawFrequencyHz);
  hasLiquidReading = true;

  if (Serial) {
    Serial.print(F("LIQUID,raw_hz="));
    Serial.print(latestRawFrequencyHz, 1);
    Serial.print(F(",filtered_hz="));
    Serial.print(latestFilteredFrequencyHz, 1);
    Serial.print(F(",level="));
    Serial.print(latestClassification.name);
    Serial.print(F(",water_height_mm="));
    if (latestClassification.hasWaterHeight) {
      Serial.println(latestClassification.waterHeightMm, 1);
    } else {
      Serial.println(F("unavailable"));
    }
  }

  liquidMeasurementStartedMs = nowMs;
  lastLiquidPulseTotal = pulseTotal;
}

// Adafruit's interrupt example reads the completed integration directly so no
// additional integration-time delay is introduced by getRawData().
void getRawData_noDelay(uint16_t* red,
                        uint16_t* green,
                        uint16_t* blue,
                        uint16_t* clear) {
  *clear = tcs.read16(TCS34725_CDATAL);
  *red = tcs.read16(TCS34725_RDATAL);
  *green = tcs.read16(TCS34725_GDATAL);
  *blue = tcs.read16(TCS34725_BDATAL);
}

void updateTcsSensor() {
  if (!tcsAvailable || !tcsInterruptAvailable || !tcsInterruptIsPending()) {
    return;
  }

  clearTcsInterruptPending();
  getRawData_noDelay(
    &latestTcsReading.red,
    &latestTcsReading.green,
    &latestTcsReading.blue,
    &latestTcsReading.clear
  );
  latestTcsReading.colorTemperatureK = tcs.calculateColorTemperature_dn40(
    latestTcsReading.red,
    latestTcsReading.green,
    latestTcsReading.blue,
    latestTcsReading.clear
  );
  latestTcsReading.lux = tcs.calculateLux(
    latestTcsReading.red,
    latestTcsReading.green,
    latestTcsReading.blue
  );
  hasTcsReading = true;
  tcs.clearInterrupt();
}

void updateRtcAlarm() {
  if (!rtcAvailable || !rtcInterruptAvailable || !rtcAlarmConfigured || rtcAlarmHandled) {
    return;
  }

  if (consumeRtcAlarmInterrupt()) {
    bool alarmFlagSet = rtc.alarmFired(1);
    rtcAlarmHandled = true;
    rtcAlarmConfigured = false;
    setRtcStatus("Alarm");

    rtc.clearAlarm(1);
    rtc.disableAlarm(1);

    if (Serial) {
      Serial.print(F("RTC Alarm1 interrupt received, alarm_flag="));
      Serial.print(alarmFlagSet ? F("set") : F("not_set"));
      Serial.print(F(", D2_after_clear="));
      Serial.println(digitalRead(PIN_RTC_INT) == HIGH ? F("HIGH") : F("LOW"));
    }
    return;
  }

  if (millis() - rtcAlarmConfiguredMs >= RTC_ALARM_TIMEOUT_MS) {
    rtcAlarmConfigured = false;
    rtc.clearAlarm(1);
    rtc.disableAlarm(1);
    setRtcStatus("ALARM_TIMEOUT");
  }
}

void updateUptimePublish() {
  unsigned long nowMs = millis();
  if (pendingUptimeRepublish || nowMs - lastUptimePublishMs >= AUTOTERRA_UPTIME_PUBLISH_INTERVAL_MS) {
    bool force = pendingUptimeRepublish;
    pendingUptimeRepublish = false;
    lastUptimePublishMs = nowMs;
    publishUptime(force);
  }
}

void updateSensorPublish() {
  unsigned long nowMs = millis();
  if (pendingSensorRepublish || nowMs - lastSensorPublishMs >= SENSOR_PUBLISH_INTERVAL_MS) {
    bool force = pendingSensorRepublish;
    pendingSensorRepublish = false;
    lastSensorPublishMs = nowMs;
    publishSensorValues(force);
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
    Serial.print(otaStarted ? F("1") : F("0"));
    Serial.print(F(",liquid_available="));
    Serial.print(liquidInterruptAvailable ? F("1") : F("0"));
    Serial.print(F(",tcs_available="));
    Serial.print(tcsAvailable ? F("1") : F("0"));
    Serial.print(F(",rtc_available="));
    Serial.print(rtcAvailable ? F("1") : F("0"));
    Serial.print(F(",rtc_status="));
    Serial.print(rtcStatus);
    Serial.print(F(",rtc_d2="));
    Serial.println(digitalRead(PIN_RTC_INT) == HIGH ? F("HIGH") : F("LOW"));
  }
}

void setup() {
  Serial.begin(115200);
  unsigned long serialStartMs = millis();
  while (!Serial && millis() - serialStartMs < AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS) {
    // Keep standalone boot and OTA reachability independent from Serial.
  }

  if (Serial) {
    Serial.println();
    Serial.println(F("AutoTerra hardware test 3: sensors + RTC alarm interrupt"));
    Serial.println(F("Target board: Arduino Nano 33 IoT"));
#ifdef AUTOTERRA_USING_EXAMPLE_CREDENTIALS
    Serial.println(F("WARNING: Using Credentials.example.h fallback. Create local Credentials.h before upload."));
#endif
  }

  configureHomeAssistant();
  Wire.begin();
  liquidInterruptAvailable = configureLiquidSensor();
  configureTcsSensor();
  configureRtcAlarm();

  if (WiFi.status() == WL_NO_MODULE) {
    wifiModuleAvailable = false;
    if (Serial) {
      Serial.println(F("FATAL: WiFiNINA module was not found. WiFi, MQTT, and OTA are unavailable."));
    }
  }

  beginWifiAttempt(millis());
}

void loop() {
  updateWifi();
  ensureMqttStarted();
  updateMqtt();
  updateOta();
  updateLiquidSensor();
  updateTcsSensor();
  updateRtcAlarm();
  publishRtcStatus();
  updateUptimePublish();
  updateSensorPublish();
  printPeriodicSerialStatus();
}
