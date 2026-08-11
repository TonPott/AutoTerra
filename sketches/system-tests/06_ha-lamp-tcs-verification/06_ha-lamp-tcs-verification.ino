#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFiNINA.h>
#include <WiFiUdp.h>
#include <ArduinoOTA.h>
#include <ArduinoHA.h>
#include <Adafruit_TCS34725.h>
#include <RTClib.h>
#define DISABLE_CODE_FOR_RECEIVER
#define NO_LED_SEND_FEEDBACK_CODE
#include <IRremote.hpp>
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
constexpr uint8_t PIN_IR_SEND = 3;

constexpr unsigned long LIQUID_MEASUREMENT_WINDOW_MS = 2000UL;
constexpr unsigned long SENSOR_PUBLISH_INTERVAL_MS = 10000UL;
constexpr uint16_t NTP_LOCAL_PORT = 2390;
constexpr uint16_t NTP_SERVER_PORT = 123;
constexpr uint8_t NTP_PACKET_SIZE = 48;
constexpr unsigned long NTP_REQUEST_TIMEOUT_MS = 5000UL;
constexpr unsigned long NTP_RETRY_INTERVAL_MS = 10000UL;
constexpr unsigned long NTP_RESYNC_INTERVAL_MS = 86400000UL;
constexpr uint32_t NTP_TO_UNIX_EPOCH_SECONDS = 2208988800UL;
constexpr uint32_t TEST_LOCAL_UTC_OFFSET_SECONDS = 7200UL;
constexpr uint8_t MORNING_ALARM_HOUR = 17;
constexpr uint8_t AFTERNOON_ALARM_HOUR = 18;
constexpr uint16_t IR_TOGGLE_ADDRESS = 0x04;
constexpr uint8_t IR_TOGGLE_COMMAND = 0x40;
constexpr uint8_t IR_TOGGLE_REPEATS = 0;
constexpr unsigned long LAMP_VERIFY_SETTLE_MS = 3000UL;
constexpr unsigned long LAMP_VERIFY_TIMEOUT_MS = 10000UL;
constexpr uint8_t LAMP_VERIFY_MIN_CHANGE_PERCENT = 20;
constexpr uint16_t LAMP_VERIFY_MIN_CLEAR_DELTA = 100;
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

enum NtpSyncState {
  NTP_WAITING_FOR_WIFI,
  NTP_READY_TO_REQUEST,
  NTP_WAITING_FOR_RESPONSE,
  NTP_SYNCED
};

enum PendingIrAction {
  IR_ACTION_NONE,
  IR_ACTION_EXPECT_ON,
  IR_ACTION_EXPECT_OFF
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
  float redPercent;
  float greenPercent;
  float bluePercent;
  float chromaticityX;
  float chromaticityY;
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
WiFiUDP ntpUdp;
HADevice device(AUTOTERRA_HA_UNIQUE_ID);
HAMqtt mqtt(wifiClient, device);

HASensorNumber uptimeSensor("uptime_seconds");
HASensor waterLevelSensor("water_level");
HASensorNumber waterLevelMmSensor("water_level_mm", HABaseDeviceType::PrecisionP1);
HASensorNumber waterFrequencySensor("water_level_frequency", HABaseDeviceType::PrecisionP1);
HABinarySensor waterLevelValidSensor("water_level_valid");
HASensorNumber lightRedPercentSensor("light_red_percent", HABaseDeviceType::PrecisionP1);
HASensorNumber lightGreenPercentSensor("light_green_percent", HABaseDeviceType::PrecisionP1);
HASensorNumber lightBluePercentSensor("light_blue_percent", HABaseDeviceType::PrecisionP1);
HASensorNumber lightChromaticityXSensor("light_chromaticity_x", HABaseDeviceType::PrecisionP3);
HASensorNumber lightChromaticityYSensor("light_chromaticity_y", HABaseDeviceType::PrecisionP3);
HASensor rtcStatusSensor("rtc_test_status");
HASensor rtcTimeSensor("rtc_time");
HASensor lampExpectedStateSensor("light_expected_state");
HASensor lampActualStateSensor("light_actual_state");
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
bool rtcAlarmsConfigured = false;
bool ntpUdpStarted = false;
bool pendingRtcStatusPublish = true;
bool pendingLampExpectedStatePublish = true;
bool pendingLampActualStatePublish = true;
bool lampVerificationPending = false;
NtpSyncState ntpSyncState = NTP_WAITING_FOR_WIFI;
bool hasLiquidReading = false;
bool tcsAvailable = false;
bool hasTcsReading = false;
int lastWifiStatus = WL_IDLE_STATUS;

unsigned long lastWifiAttemptMs = 0;
unsigned long lastUptimePublishMs = 0;
unsigned long lastSensorPublishMs = 0;
unsigned long lastSerialStatusMs = 0;
unsigned long ntpRequestStartedMs = 0;
unsigned long lastNtpAttemptMs = 0;
unsigned long lastSuccessfulNtpSyncMs = 0;
uint32_t lastSyncedUtcEpoch = 0;

DateTime morningAlarmTarget;
DateTime afternoonAlarmTarget;
const char* rtcStatus = "STARTING";
const char* lampExpectedState = "UNKNOWN";
const char* lampActualState = "UNKNOWN";
PendingIrAction pendingIrAction = IR_ACTION_NONE;
PendingIrAction lampVerificationAction = IR_ACTION_NONE;
unsigned long lampVerificationStartedMs = 0;
uint32_t lampVerificationBaselineSequence = 0;
uint16_t lampVerificationBaselineClear = 0;
uint16_t lampVerificationBaselineLux = 0;
uint32_t tcsReadingSequence = 0;
unsigned long latestTcsReadingMs = 0;
uint8_t ntpPacket[NTP_PACKET_SIZE] = {};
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

void setLampExpectedState(const char* state) {
  lampExpectedState = state;
  pendingLampExpectedStatePublish = true;

  if (Serial) {
    Serial.print(F("IR,lamp_expected_state="));
    Serial.println(lampExpectedState);
  }
}

void setLampActualState(const char* state) {
  lampActualState = state;
  pendingLampActualStatePublish = true;

  if (Serial) {
    Serial.print(F("TCS,lamp_actual_state="));
    Serial.println(lampActualState);
  }
}

bool queueIrToggle(PendingIrAction action) {
  if (pendingIrAction != IR_ACTION_NONE) {
    setLampExpectedState("UNKNOWN");
    if (Serial) {
      Serial.println(F("IR toggle not queued: send queue already occupied."));
    }
    return false;
  }

  pendingIrAction = action;
  return true;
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

void publishLampExpectedState() {
  if (!pendingLampExpectedStatePublish || !mqtt.isConnected()) {
    return;
  }

  if (lampExpectedStateSensor.setValue(lampExpectedState)) {
    pendingLampExpectedStatePublish = false;
  }
}

void publishLampActualState() {
  if (!pendingLampActualStatePublish || !mqtt.isConnected()) {
    return;
  }

  if (lampActualStateSensor.setValue(lampActualState)) {
    pendingLampActualStatePublish = false;
  }
}

void publishSensorValues(bool force) {
  waterLevelValidSensor.setState(hasLiquidReading && latestClassification.withinTolerance, force);
  lightSensorAvailableSensor.setState(tcsAvailable && tcsInterruptAvailable, force);

  if (rtcAvailable && lastSyncedUtcEpoch != 0) {
    DateTime now = rtc.now();
    char timeText[6] = {
      static_cast<char>('0' + (now.hour() / 10)),
      static_cast<char>('0' + (now.hour() % 10)),
      ':',
      static_cast<char>('0' + (now.minute() / 10)),
      static_cast<char>('0' + (now.minute() % 10)),
      '\0'
    };
    rtcTimeSensor.setValue(timeText);
  }

  if (hasLiquidReading) {
    waterLevelSensor.setValue(latestClassification.name);
    waterFrequencySensor.setValue(latestRawFrequencyHz, force);
    if (latestClassification.hasWaterHeight) {
      waterLevelMmSensor.setValue(latestClassification.waterHeightMm, force);
    }
  }

  if (hasTcsReading) {
    lightRedPercentSensor.setValue(latestTcsReading.redPercent, force);
    lightGreenPercentSensor.setValue(latestTcsReading.greenPercent, force);
    lightBluePercentSensor.setValue(latestTcsReading.bluePercent, force);
    lightChromaticityXSensor.setValue(latestTcsReading.chromaticityX, force);
    lightChromaticityYSensor.setValue(latestTcsReading.chromaticityY, force);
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
      Serial.print(F(",r_pct="));
      Serial.print(latestTcsReading.redPercent, 1);
      Serial.print(F(",g_pct="));
      Serial.print(latestTcsReading.greenPercent, 1);
      Serial.print(F(",b_pct="));
      Serial.print(latestTcsReading.bluePercent, 1);
      Serial.print(F(",cie_x="));
      Serial.print(latestTcsReading.chromaticityX, 3);
      Serial.print(F(",cie_y="));
      Serial.println(latestTcsReading.chromaticityY, 3);
    }
  }
}

void onMqttConnected() {
  device.setAvailability(true);
  pendingUptimeRepublish = true;
  pendingSensorRepublish = true;
  pendingRtcStatusPublish = true;
  pendingLampExpectedStatePublish = true;
  pendingLampActualStatePublish = true;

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
  device.setSoftwareVersion("ha-lamp-tcs-verification-6");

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

  lightRedPercentSensor.setName("Light Red Share");
  lightRedPercentSensor.setObjectId("terrarium_light_red_percent");
  lightRedPercentSensor.setUnitOfMeasurement("%");
  lightRedPercentSensor.setStateClass("measurement");
  lightGreenPercentSensor.setName("Light Green Share");
  lightGreenPercentSensor.setObjectId("terrarium_light_green_percent");
  lightGreenPercentSensor.setUnitOfMeasurement("%");
  lightGreenPercentSensor.setStateClass("measurement");
  lightBluePercentSensor.setName("Light Blue Share");
  lightBluePercentSensor.setObjectId("terrarium_light_blue_percent");
  lightBluePercentSensor.setUnitOfMeasurement("%");
  lightBluePercentSensor.setStateClass("measurement");
  lightChromaticityXSensor.setName("Light Chromaticity x");
  lightChromaticityXSensor.setObjectId("terrarium_light_chromaticity_x");
  lightChromaticityXSensor.setStateClass("measurement");
  lightChromaticityYSensor.setName("Light Chromaticity y");
  lightChromaticityYSensor.setObjectId("terrarium_light_chromaticity_y");
  lightChromaticityYSensor.setStateClass("measurement");
  rtcStatusSensor.setName("RTC Test Status");
  rtcStatusSensor.setObjectId("terrarium_rtc_test_status");
  rtcStatusSensor.setIcon("mdi:alarm");
  rtcTimeSensor.setName("RTC Time");
  rtcTimeSensor.setObjectId("terrarium_rtc_time");
  rtcTimeSensor.setIcon("mdi:clock-outline");
  lampExpectedStateSensor.setName("Lamp Expected State");
  lampExpectedStateSensor.setObjectId("terrarium_light_expected_state");
  lampExpectedStateSensor.setIcon("mdi:lightbulb-question-outline");
  lampActualStateSensor.setName("Lamp Actual State");
  lampActualStateSensor.setObjectId("terrarium_light_actual_state");
  lampActualStateSensor.setIcon("mdi:lightbulb-check-outline");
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

void configureIrOutput() {
  digitalWrite(PIN_IR_SEND, LOW);
  pinMode(PIN_IR_SEND, OUTPUT);
  IrSender.begin(PIN_IR_SEND);
  setLampExpectedState("UNKNOWN");
  setLampActualState("UNKNOWN");

  if (Serial) {
    Serial.println(F("IRremote sender initialized on D3 with active-HIGH external driver."));
  }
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

DateTime utcToTestLocal(uint32_t utcEpoch) {
  return DateTime(utcEpoch + TEST_LOCAL_UTC_OFFSET_SECONDS);
}

DateTime nextDailyAlarm(const DateTime& now, uint8_t hour) {
  DateTime target(now.year(), now.month(), now.day(), hour, 0, 0);
  if (target.unixtime() <= now.unixtime()) {
    target = DateTime(target.unixtime() + SECONDS_PER_DAY);
  }
  return target;
}

bool configureDailyAlarms() {
  rtc.disableAlarm(1);
  rtc.disableAlarm(2);
  rtc.clearAlarm(1);
  rtc.clearAlarm(2);
  rtc.writeSqwPinMode(DS3231_OFF);

  DateTime now = rtc.now();
  morningAlarmTarget = nextDailyAlarm(now, MORNING_ALARM_HOUR);
  afternoonAlarmTarget = nextDailyAlarm(now, AFTERNOON_ALARM_HOUR);

  bool morningOk = rtc.setAlarm1(morningAlarmTarget, DS3231_A1_Date);
  bool afternoonOk = rtc.setAlarm2(afternoonAlarmTarget, DS3231_A2_Date);
  rtcAlarmsConfigured = morningOk && afternoonOk;

  if (!rtcAlarmsConfigured) {
    rtc.disableAlarm(1);
    rtc.disableAlarm(2);
    rtc.clearAlarm(1);
    rtc.clearAlarm(2);
  }

  return rtcAlarmsConfigured;
}

void printAlarmTargets() {
  if (!Serial) {
    return;
  }

  Serial.print(F("RTC Alarm1 07:00 target: "));
  printRtcDateTime(morningAlarmTarget);
  Serial.println();
  Serial.print(F("RTC Alarm2 15:00 target: "));
  printRtcDateTime(afternoonAlarmTarget);
  Serial.println();
}

void configureRtcForNtp() {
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
  ntpSyncState = NTP_WAITING_FOR_WIFI;
  setRtcStatus("WAITING_FOR_NTP");

  if (Serial) {
    Serial.print(F("RTC connection: ok, lost_power="));
    Serial.println(rtc.lostPower() ? F("yes") : F("no"));
    Serial.println(F("RTC D2 alarm interrupt attached on falling edges."));
  }
}

void stopNtpUdp() {
  if (ntpUdpStarted) {
    ntpUdp.stop();
    ntpUdpStarted = false;
  }
}

bool sendNtpRequest() {
  if (!ntpUdpStarted) {
    ntpUdpStarted = ntpUdp.begin(NTP_LOCAL_PORT) == 1;
    if (!ntpUdpStarted) {
      return false;
    }
  }

  while (ntpUdp.parsePacket() > 0) {
    while (ntpUdp.available() > 0) {
      ntpUdp.read();
    }
  }

  memset(ntpPacket, 0, sizeof(ntpPacket));
  ntpPacket[0] = 0b00100011;
  ntpPacket[1] = 0;
  ntpPacket[2] = 6;
  ntpPacket[3] = 0xEC;
  ntpPacket[12] = 49;
  ntpPacket[13] = 0x4E;
  ntpPacket[14] = 49;
  ntpPacket[15] = 52;

  if (ntpUdp.beginPacket(AUTOTERRA_NTP_SERVER, NTP_SERVER_PORT) != 1) {
    return false;
  }

  if (ntpUdp.write(ntpPacket, sizeof(ntpPacket)) != sizeof(ntpPacket)) {
    ntpUdp.endPacket();
    return false;
  }

  if (ntpUdp.endPacket() != 1) {
    return false;
  }

  ntpRequestStartedMs = millis();
  lastNtpAttemptMs = ntpRequestStartedMs;
  ntpSyncState = NTP_WAITING_FOR_RESPONSE;
  setRtcStatus("NTP_REQUEST_SENT");

  if (Serial) {
    Serial.print(F("NTP request sent to "));
    Serial.println(AUTOTERRA_NTP_SERVER);
  }
  return true;
}

bool readNtpResponse(uint32_t& utcEpoch) {
  int packetSize = ntpUdp.parsePacket();
  if (packetSize < NTP_PACKET_SIZE) {
    return false;
  }

  int bytesRead = ntpUdp.read(ntpPacket, sizeof(ntpPacket));
  if (bytesRead < NTP_PACKET_SIZE) {
    return false;
  }

  uint8_t leapIndicator = ntpPacket[0] >> 6;
  uint8_t mode = ntpPacket[0] & 0x07;
  uint8_t stratum = ntpPacket[1];
  uint32_t ntpSeconds =
    (static_cast<uint32_t>(ntpPacket[40]) << 24) |
    (static_cast<uint32_t>(ntpPacket[41]) << 16) |
    (static_cast<uint32_t>(ntpPacket[42]) << 8) |
    static_cast<uint32_t>(ntpPacket[43]);

  if (leapIndicator == 3 || (mode != 4 && mode != 5) ||
      stratum == 0 || stratum > 15 ||
      ntpSeconds <= NTP_TO_UNIX_EPOCH_SECONDS) {
    return false;
  }

  utcEpoch = ntpSeconds - NTP_TO_UNIX_EPOCH_SECONDS;
  return utcEpoch >= 1577836800UL;
}

void updateNtpSync() {
  if (!rtcAvailable || !rtcInterruptAvailable) {
    return;
  }

  unsigned long nowMs = millis();

  if (ntpSyncState == NTP_SYNCED) {
    if (nowMs - lastSuccessfulNtpSyncMs < NTP_RESYNC_INTERVAL_MS) {
      return;
    }
    ntpSyncState = NTP_READY_TO_REQUEST;
    lastNtpAttemptMs = nowMs - NTP_RETRY_INTERVAL_MS;
  }

  if (WiFi.status() != WL_CONNECTED) {
    if (ntpSyncState == NTP_WAITING_FOR_RESPONSE) {
      stopNtpUdp();
    }
    ntpSyncState = NTP_WAITING_FOR_WIFI;
    return;
  }


  if (ntpSyncState == NTP_WAITING_FOR_WIFI) {
    ntpSyncState = NTP_READY_TO_REQUEST;
    lastNtpAttemptMs = nowMs - NTP_RETRY_INTERVAL_MS;
  }

  if (ntpSyncState == NTP_READY_TO_REQUEST &&
      nowMs - lastNtpAttemptMs >= NTP_RETRY_INTERVAL_MS) {
    lastNtpAttemptMs = nowMs;
    if (!sendNtpRequest()) {
      stopNtpUdp();
      setRtcStatus("NTP_REQUEST_FAILED");
    }
    return;
  }

  if (ntpSyncState != NTP_WAITING_FOR_RESPONSE) {
    return;
  }

  uint32_t utcEpoch = 0;
  if (readNtpResponse(utcEpoch)) {
    DateTime localTime = utcToTestLocal(utcEpoch);

    rtc.adjust(localTime);
    lastSyncedUtcEpoch = utcEpoch;
    lastSuccessfulNtpSyncMs = nowMs;
    stopNtpUdp();

    if (!configureDailyAlarms()) {
      ntpSyncState = NTP_READY_TO_REQUEST;
      setRtcStatus("ALARM_SETUP_FAILED");
      return;
    }

    ntpSyncState = NTP_SYNCED;
    setRtcStatus("WAITING_FOR_ALARMS");

    if (Serial) {
      Serial.print(F("NTP UTC received; RTC test time (fixed UTC+02:00): "));
      printRtcDateTime(localTime);
      Serial.println();
      printAlarmTargets();
    }
    return;
  }

  if (nowMs - ntpRequestStartedMs >= NTP_REQUEST_TIMEOUT_MS) {
    stopNtpUdp();
    ntpSyncState = NTP_READY_TO_REQUEST;
    lastNtpAttemptMs = nowMs;
    setRtcStatus("NTP_TIMEOUT");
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

void calculateTcsColorMetrics(TcsReading& reading) {
  uint32_t rgbSum =
    static_cast<uint32_t>(reading.red) +
    static_cast<uint32_t>(reading.green) +
    static_cast<uint32_t>(reading.blue);

  if (rgbSum > 0) {
    reading.redPercent = (100.0f * reading.red) / rgbSum;
    reading.greenPercent = (100.0f * reading.green) / rgbSum;
    reading.bluePercent = (100.0f * reading.blue) / rgbSum;
  } else {
    reading.redPercent = 0.0f;
    reading.greenPercent = 0.0f;
    reading.bluePercent = 0.0f;
  }

  // Same empirical RGB-to-XYZ correlation used by Adafruit's CCT helper.
  float xTristimulus =
    (-0.14282f * reading.red) +
    (1.54924f * reading.green) +
    (-0.95641f * reading.blue);
  float yTristimulus =
    (-0.32466f * reading.red) +
    (1.57837f * reading.green) +
    (-0.73191f * reading.blue);
  float zTristimulus =
    (-0.68202f * reading.red) +
    (0.77073f * reading.green) +
    (0.56332f * reading.blue);
  float tristimulusSum = xTristimulus + yTristimulus + zTristimulus;

  reading.chromaticityX = 0.0f;
  reading.chromaticityY = 0.0f;
  if (tristimulusSum > 0.0f) {
    float chromaticityX = xTristimulus / tristimulusSum;
    float chromaticityY = yTristimulus / tristimulusSum;
    if (chromaticityX >= 0.0f && chromaticityX <= 1.0f &&
        chromaticityY >= 0.0f && chromaticityY <= 1.0f &&
        chromaticityX + chromaticityY <= 1.0f) {
      reading.chromaticityX = chromaticityX;
      reading.chromaticityY = chromaticityY;
    }
  }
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
  calculateTcsColorMetrics(latestTcsReading);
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
  latestTcsReadingMs = millis();
  tcsReadingSequence++;
  tcs.clearInterrupt();
}


uint16_t lampVerificationThreshold(uint16_t baselineClear) {
  uint32_t relativeThreshold =
    (static_cast<uint32_t>(baselineClear) * LAMP_VERIFY_MIN_CHANGE_PERCENT + 99UL) / 100UL;
  return relativeThreshold > LAMP_VERIFY_MIN_CLEAR_DELTA
    ? static_cast<uint16_t>(relativeThreshold)
    : LAMP_VERIFY_MIN_CLEAR_DELTA;
}

void startLampVerification(PendingIrAction action,
                           uint16_t baselineClear,
                           uint16_t baselineLux,
                           uint32_t baselineSequence) {
  lampVerificationAction = action;
  lampVerificationBaselineClear = baselineClear;
  lampVerificationBaselineLux = baselineLux;
  lampVerificationBaselineSequence = baselineSequence;
  lampVerificationStartedMs = millis();
  lampVerificationPending = true;
  setLampActualState("UNKNOWN");

  if (Serial) {
    Serial.print(F("TCS,lamp_verify_started,expected="));
    Serial.print(action == IR_ACTION_EXPECT_ON ? F("ON") : F("OFF"));
    Serial.print(F(",baseline_clear="));
    Serial.print(baselineClear);
    Serial.print(F(",baseline_lux="));
    Serial.println(baselineLux);
  }
}

void updateIrOutput() {
  PendingIrAction action = pendingIrAction;
  if (action == IR_ACTION_NONE) {
    return;
  }

  pendingIrAction = IR_ACTION_NONE;
  bool canVerify = hasTcsReading && tcsAvailable && tcsInterruptAvailable;
  uint16_t baselineClear = latestTcsReading.clear;
  uint16_t baselineLux = latestTcsReading.lux;
  uint32_t baselineSequence = tcsReadingSequence;

  IrSender.sendNEC(IR_TOGGLE_ADDRESS, IR_TOGGLE_COMMAND, IR_TOGGLE_REPEATS);

  const char* expectedState =
    action == IR_ACTION_EXPECT_ON ? "ON" : "OFF";
  setLampExpectedState(expectedState);

  if (canVerify) {
    startLampVerification(action, baselineClear, baselineLux, baselineSequence);
  } else {
    lampVerificationPending = false;
    lampVerificationAction = IR_ACTION_NONE;
    setLampActualState("UNKNOWN");
    setRtcStatus("LAMP_VERIFY_NO_TCS");
  }

  if (Serial) {
    Serial.print(F("IR,protocol=NEC,address=0x"));
    Serial.print(IR_TOGGLE_ADDRESS, HEX);
    Serial.print(F(",command=0x"));
    Serial.print(IR_TOGGLE_COMMAND, HEX);
    Serial.print(F(",repeats="));
    Serial.print(IR_TOGGLE_REPEATS);
    Serial.print(F(",expected_state="));
    Serial.println(expectedState);
  }
}

void updateLampVerification() {
  if (!lampVerificationPending) {
    return;
  }

  unsigned long elapsedMs = millis() - lampVerificationStartedMs;
  bool hasNewReading =
    hasTcsReading && tcsReadingSequence != lampVerificationBaselineSequence;
  bool hasSettledReading =
    hasNewReading &&
    latestTcsReadingMs - lampVerificationStartedMs >= LAMP_VERIFY_SETTLE_MS;

  if (!hasSettledReading) {
    if (elapsedMs >= LAMP_VERIFY_TIMEOUT_MS) {
      lampVerificationPending = false;
      lampVerificationAction = IR_ACTION_NONE;
      setRtcStatus("LAMP_VERIFY_NO_TCS_DATA");
      setLampActualState("UNKNOWN");
    }
    return;
  }

  int32_t clearDelta =
    static_cast<int32_t>(latestTcsReading.clear) -
    static_cast<int32_t>(lampVerificationBaselineClear);
  int32_t luxDelta =
    static_cast<int32_t>(latestTcsReading.lux) -
    static_cast<int32_t>(lampVerificationBaselineLux);
  uint16_t threshold =
    lampVerificationThreshold(lampVerificationBaselineClear);

  bool expectedOn = lampVerificationAction == IR_ACTION_EXPECT_ON;
  bool verified = expectedOn
    ? clearDelta >= static_cast<int32_t>(threshold)
    : clearDelta <= -static_cast<int32_t>(threshold);

  lampVerificationPending = false;
  lampVerificationAction = IR_ACTION_NONE;

  const char* verifiedState =
    verified ? (expectedOn ? "ON" : "OFF") : "UNKNOWN";
  const char* verificationStatus = verified
    ? (expectedOn ? "LAMP_ON_VERIFIED" : "LAMP_OFF_VERIFIED")
    : (expectedOn ? "LAMP_ON_VERIFY_FAILED" : "LAMP_OFF_VERIFY_FAILED");

  if (Serial) {
    Serial.print(F("TCS,lamp_verify_result,expected="));
    Serial.print(expectedOn ? F("ON") : F("OFF"));
    Serial.print(F(",baseline_clear="));
    Serial.print(lampVerificationBaselineClear);
    Serial.print(F(",current_clear="));
    Serial.print(latestTcsReading.clear);
    Serial.print(F(",clear_delta="));
    Serial.print(clearDelta);
    Serial.print(F(",threshold="));
    Serial.print(threshold);
    Serial.print(F(",lux_delta="));
    Serial.print(luxDelta);
    Serial.print(F(",result="));
    Serial.println(verified ? F("VERIFIED") : F("FAILED"));
  }

  setRtcStatus(verificationStatus);
  setLampActualState(verifiedState);
}

void updateRtcAlarms() {
  if (!rtcAvailable || !rtcInterruptAvailable || !rtcAlarmsConfigured ||
      !consumeRtcAlarmInterrupt()) {
    return;
  }

  bool morningFired = rtc.alarmFired(1);
  bool afternoonFired = rtc.alarmFired(2);

  rtc.clearAlarm(1);
  rtc.clearAlarm(2);

  const char* alarmStatus = "RTC_UNEXPECTED_INTERRUPT";
  if (morningFired && afternoonFired) {
    alarmStatus = "IR_AMBIGUOUS_ALARMS";
    setLampExpectedState("UNKNOWN");
  } else if (morningFired) {
    alarmStatus = queueIrToggle(IR_ACTION_EXPECT_ON)
      ? "Alarm 07:00"
      : "IR_QUEUE_BUSY";
  } else if (afternoonFired) {
    alarmStatus = queueIrToggle(IR_ACTION_EXPECT_OFF)
      ? "Alarm 15:00"
      : "IR_QUEUE_BUSY";
  }

  if (!configureDailyAlarms()) {
    setRtcStatus("ALARM_REARM_FAILED");
    return;
  }

  setRtcStatus(alarmStatus);

  if (Serial) {
    Serial.print(F("RTC alarm interrupt: alarm1="));
    Serial.print(morningFired ? F("set") : F("not_set"));
    Serial.print(F(", alarm2="));
    Serial.print(afternoonFired ? F("set") : F("not_set"));
    Serial.print(F(", D2_after_clear="));
    Serial.println(digitalRead(PIN_RTC_INT) == HIGH ? F("HIGH") : F("LOW"));
    printAlarmTargets();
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
    Serial.print(F(",ntp_state="));
    Serial.print(static_cast<int>(ntpSyncState));
    Serial.print(F(",rtc_status="));
    Serial.print(rtcStatus);
    Serial.print(F(",rtc_d2="));
    Serial.print(digitalRead(PIN_RTC_INT) == HIGH ? F("HIGH") : F("LOW"));
    Serial.print(F(",lamp_expected_state="));
    Serial.print(lampExpectedState);
    Serial.print(F(",lamp_actual_state="));
    Serial.println(lampActualState);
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
    Serial.println(F("AutoTerra hardware test 6: TCS lamp-state verification"));
    Serial.println(F("Target board: Arduino Nano 33 IoT"));
#ifdef AUTOTERRA_USING_EXAMPLE_CREDENTIALS
    Serial.println(F("WARNING: Using Credentials.example.h fallback. Create local Credentials.h before upload."));
#endif
  }

  configureHomeAssistant();
  configureIrOutput();
  Wire.begin();
  liquidInterruptAvailable = configureLiquidSensor();
  configureTcsSensor();
  configureRtcForNtp();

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
  updateLampVerification();
  updateRtcAlarms();
  updateIrOutput();
  updateNtpSync();

  publishRtcStatus();
  publishLampExpectedState();
  publishLampActualState();
  updateUptimePublish();
  updateSensorPublish();
  printPeriodicSerialStatus();
}
