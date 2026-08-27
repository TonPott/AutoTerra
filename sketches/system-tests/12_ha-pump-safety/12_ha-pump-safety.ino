#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFiNINA.h>
#include <ArduinoOTA.h>
#include <ArduinoHA.h>
#include <Adafruit_TCS34725.h>
#include <SensirionI2cSht4x.h>
#include <RTClib.h>
#include <JC_EEPROM.h>
#include <NTC_Thermistor.h>
#include <math.h>
#include <string.h>

#if __has_include("Credentials.h")
#include "Credentials.h"
#else
#include "../../../Credentials.example.h"
#define AUTOTERRA_USING_EXAMPLE_CREDENTIALS 1
#endif

constexpr uint8_t PIN_NTC = A0;
constexpr uint8_t PIN_LIQUID_SENSOR = A1;
constexpr uint8_t PIN_RTC_INT = 2;
constexpr uint8_t PIN_IR_SEND = 3;
constexpr uint8_t PIN_TCS_LED = 4;
constexpr uint8_t PIN_FAN_PWM = 6;
constexpr uint8_t PIN_FAN1_TACH = 9;
constexpr uint8_t PIN_FAN2_TACH = 10;
constexpr uint8_t PIN_PUMP_RELAY = 11;
constexpr uint8_t PIN_TCS_INT = A7;

constexpr uint8_t I2C_ADDRESS_TCS = 0x29;
constexpr uint8_t I2C_ADDRESS_SHT = 0x44;
constexpr uint8_t I2C_ADDRESS_RTC = 0x68;
constexpr uint8_t I2C_ADDRESS_EEPROM = 0x57;
constexpr uint8_t TCS_COMMAND_AUTO_INCREMENT = 0x20;
constexpr uint8_t TCS_COMMAND_CLEAR_INTERRUPT = 0x66;

constexpr uint8_t HA_ENTITY_COUNT = 57;
constexpr char SKETCH_IDENTITY[] = "12_ha-pump-safety.ino - 12r9";
constexpr char SOFTWARE_VERSION[] = "12r9";
constexpr unsigned long I2C_STARTUP_GRACE_MS = 20000UL;
constexpr unsigned long I2C_RETRY_MS = 10000UL;
constexpr unsigned long I2C_ALL_DOWN_RECOVERY_MS = 15000UL;
constexpr unsigned long MQTT_HARD_RECOVERY_MS = 60000UL;
constexpr unsigned long MQTT_EVENT_PUBLISH_MIN_INTERVAL_MS = 100UL;
constexpr unsigned long MQTT_POST_CONNECT_PUBLISH_DELAY_MS = 1000UL;
constexpr unsigned long LEGACY_CLEANUP_START_DELAY_MS = 2000UL;
constexpr unsigned long LEGACY_CLEANUP_INTERVAL_MS = 100UL;
constexpr unsigned long SENSOR_PUBLISH_INTERVAL_MS = 60000UL;
constexpr uint16_t SENSOR_EXPIRE_SECONDS = 150;
constexpr unsigned long SHT_INTERVAL_MS = 30000UL;
constexpr unsigned long SHT_RESET_WAIT_MS = 10UL;
constexpr unsigned long NTC_INTERVAL_MS = 60000UL;
constexpr unsigned long LIQUID_WINDOW_MS = 2000UL;
constexpr unsigned long FAN_WINDOW_MS = 2000UL;
constexpr unsigned long RTC_INTERVAL_MS = 60000UL;
constexpr unsigned long TCS_STALE_MS = 2000UL;
constexpr uint8_t TCS_FAILURE_CONFIRMATIONS = 3;
constexpr unsigned long RELAY_AUTO_OFF_MS = 60000UL;
constexpr unsigned long PUMP_OFF_PULSE_MS = 200UL;
constexpr unsigned long PUMP_ON_PULSE_MS = 600UL;
constexpr unsigned long PUMP_FEEDBACK_TIMEOUT_MS = 7000UL;
constexpr unsigned long PUMP_SETTLE_MS = 20000UL;
constexpr unsigned long PUMP_MEASUREMENT_BLANKING_MS = 3000UL;
constexpr uint8_t LATENCY_TEST_PAIRS = 10;
constexpr uint32_t EVENT_MARKER_OFFSET = 0x0200UL;
constexpr uint32_t EVENT_MARKER_MAGIC = 0x41545045UL;
constexpr uint16_t EVENT_MARKER_VERSION = 2;
constexpr uint32_t WATCHDOG_BREADCRUMB_MAGIC = 0xA7120000UL;

constexpr uint8_t NTC_ADC_BITS = 10;
constexpr uint16_t NTC_ADC_MAX = 1023;
constexpr uint16_t NTC_RAIL_FAULT = 5;
constexpr uint8_t NTC_RAW_SAMPLES = 20;
constexpr uint8_t NTC_READINGS = 10;
constexpr long NTC_READING_DELAY_MS = 5;
constexpr double NTC_REFERENCE_OHM = 8200.0;
constexpr double NTC_NOMINAL_OHM = 10000.0;
constexpr double NTC_NOMINAL_C = 25.0;
constexpr double NTC_B_COEFFICIENT = 3950.0;
constexpr float NTC_MIN_C = -20.0f;
constexpr float NTC_MAX_C = 80.0f;
constexpr float LEVEL_TOLERANCE_PERCENT = 10.0f;
constexpr uint8_t LIQUID_FILTER_SAMPLES = 4;
constexpr uint8_t FAN_PULSES_PER_REVOLUTION = 2;
constexpr unsigned long EVENT_CHECKPOINTS_MS[] = {
  250UL, 1000UL, 5000UL, 15000UL, 30000UL
};
constexpr uint8_t EVENT_CHECKPOINT_COUNT =
  sizeof(EVENT_CHECKPOINTS_MS) / sizeof(EVENT_CHECKPOINTS_MS[0]);

enum DeviceIndex : uint8_t {
  DEVICE_TCS, DEVICE_SHT, DEVICE_RTC, DEVICE_EEPROM, DEVICE_COUNT
};
enum ShtState : uint8_t { SHT_NEEDS_INIT, SHT_WAIT_RESET, SHT_READY };
enum LiquidLevel : uint8_t {
  LEVEL_NO_LIQUID, LEVEL_1, LEVEL_2, LEVEL_3, LEVEL_4, LEVEL_UNKNOWN
};
enum RelayEventType : uint8_t {
  EVENT_NONE,
  EVENT_RELAY_ON_NO_PUMP,
  EVENT_RELAY_OFF_NO_PUMP,
  EVENT_RELAY_ON_WITH_PUMP,
  EVENT_RELAY_OFF_WITH_PUMP,
  EVENT_LOAD_CONNECT_RELAY_OFF,
  EVENT_LOAD_DISCONNECT_RELAY_OFF,
  EVENT_LOAD_CONNECT_WHILE_RELAY_ON,
  EVENT_LOAD_DISCONNECT_WHILE_RELAY_ON,
  EVENT_AUTO_OFF,
  EVENT_OTA_FORCED_OFF
};
enum PulseState : uint8_t {
  PULSE_IDLE, PULSE_PRESSING, PULSE_WAIT_FEEDBACK, PULSE_SETTLING
};
enum LoopPhase : uint8_t {
  PHASE_IDLE, PHASE_SETUP, PHASE_WIFI, PHASE_OTA, PHASE_MQTT,
  PHASE_I2C, PHASE_TCS, PHASE_SHT, PHASE_RTC, PHASE_EEPROM,
  PHASE_WATER, PHASE_NTC, PHASE_FAN, PHASE_RELAY, PHASE_PUBLISH
};

struct RetainedPhase {
  uint32_t word;
  uint32_t inverseWord;
};
volatile RetainedPhase retainedPhase __attribute__((section(".noinit")));

struct TcsReading {
  uint16_t red;
  uint16_t green;
  uint16_t blue;
  uint16_t clear;
  uint16_t lux;
};
struct LevelDefinition {
  LiquidLevel level;
  const char* name;
  float nominalHz;
};
struct DeviceHealth {
  bool available;
  uint32_t errors;
  unsigned long lastAttemptMs;
  char status[40];
};
struct DiagnosticCounters {
  uint32_t tcs;
  uint32_t sht;
  uint32_t rtc;
  uint32_t eeprom;
  uint32_t busRecoveries;
  uint32_t wifiDisconnects;
  uint32_t mqttDisconnects;
  uint32_t mqttRecoveries;
  uint32_t unexpectedTachPulses;
};
struct EventMarker {
  uint32_t magic;
  uint16_t version;
  uint16_t length;
  uint32_t bootCount;
  uint32_t sequence;
  uint8_t open;
  uint8_t eventType;
  uint8_t relayState;
  uint8_t oldContext;
  uint8_t newContext;
  uint8_t pulseTarget;
  uint8_t feedbackKnown;
  uint8_t feedbackState;
  uint8_t pulsePhase;
  uint8_t reserved[7];
};
static_assert(sizeof(EventMarker) == 32, "Event marker layout changed");

constexpr LevelDefinition LEVELS[] = {
  {LEVEL_NO_LIQUID, "NO_LIQUID", 20.0f},
  {LEVEL_1, "LEVEL_1", 50.0f},
  {LEVEL_2, "LEVEL_2", 100.0f},
  {LEVEL_3, "LEVEL_3", 200.0f},
  {LEVEL_4, "LEVEL_4", 400.0f}
};

WiFiClient wifiClient;
HADevice device(AUTOTERRA_HA_UNIQUE_ID);
HAMqtt mqtt(wifiClient, device, HA_ENTITY_COUNT);

HASwitch pumpRelayCommandSwitch("pump_relay_command");
HASwitch pumpConnectedSwitch("pump_connected");
HABinarySensor relayOutputStateSensor("pump_relay_output_state");
HASensor pumpTestStatusSensor("pump_test_status");
HASensorNumber relayEventSequenceSensor("pump_relay_event_sequence");
HABinarySensor relayObservationActiveSensor("pump_relay_observation_active");
HASensor relayLastEdgeSensor("pump_relay_last_edge");
HASensorNumber relayAutoOffRemainingSensor("pump_relay_auto_off_remaining");
HASensorNumber relayEventErrorDeltaSensor("pump_relay_event_error_delta");
HASwitch pumpFeedbackSwitch("pump_smart_switch_feedback");
HAButton pumpLatencyTestButton("pump_latency_test");
HASensorNumber pumpFeedbackRequestSequenceSensor("pump_feedback_request_sequence");
HASensorNumber pumpFeedbackLatencyLastSensor("pump_feedback_latency_last_ms");
HASensorNumber pumpFeedbackLatencyMaxSensor("pump_feedback_latency_max_ms");
HASensorNumber pumpFeedbackLatencySamplesSensor("pump_feedback_latency_sample_count");
HASensorNumber pumpFeedbackTimeoutCountSensor("pump_feedback_timeout_count");
HASensor pumpLatencyTestProgressSensor("pump_latency_test_progress");

HASensor uptimeSensor("uptime");
HASensor sketchIdentitySensor("sketch_identity");
HASensor resetCauseSensor("reset_cause");
HASensor lastWatchdogPhaseSensor("last_watchdog_phase");
HASensorNumber bootCountSensor("diagnostic_boot_count");
HASensorNumber wifiRssiSensor("wifi_rssi");
HASensorNumber wifiDisconnectCountSensor("wifi_disconnect_count");
HASensorNumber mqttDisconnectCountSensor("mqtt_disconnect_count");
HASensorNumber mqttRecoveryCountSensor("mqtt_recovery_count");
HASensorNumber i2cBusRecoveryCountSensor("i2c_bus_recovery_count");

HABinarySensor tcsAvailableSensor("tcs_available");
HASensor tcsStatusSensor("tcs_status");
HASensorNumber tcsErrorCountSensor("tcs_i2c_error_count");
HABinarySensor shtAvailableSensor("sht45_available");
HASensor shtStatusSensor("sht45_status");
HASensorNumber shtErrorCountSensor("sht45_i2c_error_count");
HABinarySensor rtcAvailableSensor("rtc_available");
HASensor rtcStatusSensor("rtc_status");
HASensorNumber rtcErrorCountSensor("rtc_i2c_error_count");
HABinarySensor eepromAvailableSensor("eeprom_available");
HASensor eepromStatusSensor("eeprom_status");
HASensorNumber eepromErrorCountSensor("eeprom_i2c_error_count");

HASensorNumber rawRedSensor("light_raw_red");
HASensorNumber rawGreenSensor("light_raw_green");
HASensorNumber rawBlueSensor("light_raw_blue");
HASensorNumber rawClearSensor("light_raw_clear");
HASensorNumber lightLuxSensor("light_lux");
HASensorNumber airTemperatureSensor(
  "air_temperature", HABaseDeviceType::PrecisionP1);
HASensorNumber airHumiditySensor(
  "air_humidity", HABaseDeviceType::PrecisionP1);
HASensor rtcTimeSensor("rtc_time");
HASensorNumber waterTemperatureSensor(
  "water_temperature_c", HABaseDeviceType::PrecisionP1);
HASensor ntcStatusSensor("water_temp_status");
HASensor waterLevelSensor("water_level");
HASensorNumber waterFrequencySensor(
  "water_level_frequency", HABaseDeviceType::PrecisionP1);
HASensor waterStatusSensor("water_status");
HASensorNumber fanPwmSensor("fan_pwm_percent");
HASensorNumber fan1RpmSensor("fan1_rpm");
HASensorNumber fan2RpmSensor("fan2_rpm");
HASensor fanStatusSensor("fan_status");
HASensor safeOutputsStatusSensor("safe_outputs_status");

Adafruit_TCS34725 tcs(
  TCS34725_INTEGRATIONTIME_154MS, TCS34725_GAIN_1X);
RTC_DS3231 rtc;
JC_EEPROM at24c32(
  JC_EEPROM::kbits_32, 1, 32, I2C_ADDRESS_EEPROM);
SensirionI2cSht4x sht;
NTC_Thermistor waterThermistor(
  PIN_NTC, NTC_REFERENCE_OHM, NTC_NOMINAL_OHM, NTC_NOMINAL_C,
  NTC_B_COEFFICIENT, NTC_READINGS, NTC_READING_DELAY_MS
);

volatile uint32_t liquidPulses = 0;
volatile bool tcsInterruptPending = false;
volatile uint32_t tcsInterruptCount = 0;
volatile uint32_t fan1Pulses = 0;
volatile uint32_t fan2Pulses = 0;

DeviceHealth health[DEVICE_COUNT] = {
  {false, 0, 0, "NOT_STARTED"},
  {false, 0, 0, "NOT_STARTED"},
  {false, 0, 0, "NOT_STARTED"},
  {false, 0, 0, "NOT_STARTED"}
};

bool wifiModuleAvailable = true;
bool mqttStarted = false;
bool otaStarted = false;
bool i2cStarted = false;
bool i2cConfigured = false;
bool tcsInterruptAvailable = false;
bool liquidInterruptAvailable = false;
bool fanInterruptsAvailable = false;
bool relayOn = false;
bool pumpConnected = false;
bool pumpFeedbackKnown = false;
bool pumpFeedbackOn = false;
bool pumpFeedbackAvailable = false;
bool pumpCommandTargetOn = false;
bool pulseTargetOn = false;
bool latencyTestActive = false;
bool latencyTestNextOn = true;
bool latencyNormalization = false;
bool feedbackMatchedDuringPulse = false;
bool pumpMeasurementBlankingActive = false;
bool observationActive = false;
bool eventMarkerPersisted = false;
bool pendingIdentityPublish = true;
bool pendingFullPublish = true;
bool pendingForcePublish = true;
bool pendingRecoveredMeasurementPublish = false;
bool pendingWaterUnknown = false;
bool legacyCleanupPending = true;
bool hasTcsReading = false;
bool hasShtReading = false;
bool hasRtcReading = false;
bool hasNtcReading = false;
bool hasLiquidReading = false;
bool watchdogEnabled = false;
bool eepromBootLoaded = false;

ShtState shtState = SHT_NEEDS_INIT;
TcsReading latestTcs = {};
float latestAirTemperatureC = 0.0f;
float latestHumidity = 0.0f;
float latestWaterTemperatureC = 0.0f;
float latestWaterFrequencyHz = 0.0f;
float latestFan1Rpm = 0.0f;
float latestFan2Rpm = 0.0f;
LiquidLevel latestWaterLevel = LEVEL_UNKNOWN;
char latestRtcTime[6] = "--:--";
char ntcStatus[40] = "NOT_STARTED";
char waterStatus[40] = "NOT_STARTED";
char fanStatus[40] = "NOT_STARTED";
char safeOutputsStatus[40] = "SAFE";
char pumpTestStatus[56] = "READY";
char relayLastEdge[48] = "NONE";
char bootEventStatus[48] = "NO_OPEN_EVENT";
const char* resetCause = "BOOT_RESET";
const char* lastWatchdogPhase = "NOT_WATCHDOG_RESET";

uint8_t tcsConsecutiveFailures = 0;
uint32_t lastTcsInterruptSeen = 0;
uint32_t i2cBusRecoveryCount = 0;
uint32_t wifiDisconnectCount = 0;
uint32_t mqttDisconnectCount = 0;
uint32_t mqttRecoveryCount = 0;
uint32_t unexpectedTachPulses = 0;
uint32_t bootCount = 0;
uint32_t relayEventSequence = 0;
uint32_t relayEventErrorDelta = 0;
uint32_t pumpFeedbackRequestSequence = 0;
uint32_t pumpFeedbackLatencyLastMs = 0;
uint32_t pumpFeedbackLatencyMaxMs = 0;
uint32_t pumpFeedbackLatencySampleCount = 0;
uint32_t pumpFeedbackTimeoutCount = 0;
uint8_t latencyTestCompletedPairs = 0;
PulseState pulseState = PULSE_IDLE;
RelayEventType currentEvent = EVENT_NONE;
DiagnosticCounters eventBaseline = {};
EventMarker marker = {};
int lastWifiStatus = WL_IDLE_STATUS;
bool mqttWasConnected = false;
unsigned long bootStartedMs = 0;
unsigned long lastUptimeTickMs = 0;
uint64_t uptimeMilliseconds = 0;
unsigned long lastWifiAttemptMs = 0;
unsigned long mqttDisconnectedSinceMs = 0;
unsigned long mqttConnectedMs = 0;
unsigned long allI2cUnavailableSinceMs = 0;
unsigned long lastBusRecoveryMs = 0;
unsigned long shtResetStartedMs = 0;
unsigned long lastShtMeasurementMs = 0;
unsigned long lastRtcMeasurementMs = 0;
unsigned long lastNtcMeasurementMs = 0;
unsigned long lastPublishMs = 0;
unsigned long lastEventPublishMs = 0;
unsigned long lastLegacyCleanupMs = 0;
unsigned long lastSerialMs = 0;
unsigned long tcsMonitoringStartedMs = 0;
unsigned long lastTcsInterruptMs = 0;
unsigned long lastTcsStaleCheckMs = 0;
unsigned long latestTcsMs = 0;
unsigned long latestShtMs = 0;
unsigned long latestRtcMs = 0;
unsigned long latestNtcMs = 0;
unsigned long liquidWindowStartedMs = 0;
unsigned long fanWindowStartedMs = 0;
uint32_t lastLiquidPulseTotal = 0;
uint32_t lastFan1PulseTotal = 0;
uint32_t lastFan2PulseTotal = 0;
float liquidFilter[LIQUID_FILTER_SAMPLES] = {};
uint8_t liquidFilterCount = 0;
uint8_t liquidFilterIndex = 0;
unsigned long relayOnStartedMs = 0;
unsigned long pulseStartedMs = 0;
unsigned long pulseReleasedMs = 0;
unsigned long feedbackMatchedMs = 0;
unsigned long feedbackMatchedDuringPulseMs = 0;
unsigned long pumpMeasurementBlankingStartedMs = 0;
unsigned long observationStartedMs = 0;
uint8_t nextCheckpointIndex = 0;
uint8_t legacyCleanupIndex = 0;
unsigned long lastRemainingPublishMs = 0;
char latencyTestProgress[40] = "IDLE";

const char* optionalCredential(const char* value) {
  return value != nullptr && strlen(value) > 0 ? value : nullptr;
}
const char* eventName(RelayEventType event) {
  switch (event) {
    case EVENT_RELAY_ON_NO_PUMP: return "RELAY_ON_NO_PUMP";
    case EVENT_RELAY_OFF_NO_PUMP: return "RELAY_OFF_NO_PUMP";
    case EVENT_RELAY_ON_WITH_PUMP: return "RELAY_ON_WITH_PUMP";
    case EVENT_RELAY_OFF_WITH_PUMP: return "RELAY_OFF_WITH_PUMP";
    case EVENT_LOAD_CONNECT_RELAY_OFF: return "LOAD_CONNECT_RELAY_OFF";
    case EVENT_LOAD_DISCONNECT_RELAY_OFF: return "LOAD_DISCONNECT_RELAY_OFF";
    case EVENT_LOAD_CONNECT_WHILE_RELAY_ON: return "LOAD_CONNECT_WHILE_RELAY_ON";
    case EVENT_LOAD_DISCONNECT_WHILE_RELAY_ON: return "LOAD_DISCONNECT_WHILE_RELAY_ON";
    case EVENT_AUTO_OFF: return "AUTO_OFF";
    case EVENT_OTA_FORCED_OFF: return "OTA_FORCED_OFF";
    default: return "NONE";
  }
}

const char* waterLevelName(LiquidLevel level) {
  switch (level) {
    case LEVEL_NO_LIQUID: return "NO_LIQUID";
    case LEVEL_1: return "LEVEL_1";
    case LEVEL_2: return "LEVEL_2";
    case LEVEL_3: return "LEVEL_3";
    case LEVEL_4: return "LEVEL_4";
    default: return "UNKNOWN";
  }
}
const char* phaseName(uint8_t phase) {
  switch (phase) {
    case PHASE_SETUP: return "SETUP";
    case PHASE_WIFI: return "WIFI";
    case PHASE_OTA: return "OTA";
    case PHASE_MQTT: return "MQTT";
    case PHASE_I2C: return "I2C";
    case PHASE_TCS: return "TCS";
    case PHASE_SHT: return "SHT";
    case PHASE_RTC: return "RTC";
    case PHASE_EEPROM: return "EEPROM";
    case PHASE_WATER: return "WATER";
    case PHASE_NTC: return "NTC";
    case PHASE_FAN: return "FAN";
    case PHASE_RELAY: return "RELAY";
    case PHASE_PUBLISH: return "PUBLISH";
    default: return "IDLE";
  }
}
void copyText(char* target, size_t size, const char* source) {
  strncpy(target, source, size - 1);
  target[size - 1] = '\0';
}
void setDeviceStatus(DeviceIndex index, const char* status) {
  if (strcmp(health[index].status, status) != 0) {
    copyText(health[index].status, sizeof(health[index].status), status);
    pendingFullPublish = true;
  }
}
void recordDeviceError(DeviceIndex index, const char* status) {
  health[index].errors++;
  health[index].available = false;
  setDeviceStatus(index, status);
  pendingFullPublish = true;
}
void setPumpStatus(const char* status) {
  copyText(pumpTestStatus, sizeof(pumpTestStatus), status);
  pendingFullPublish = true;
}
void setLoopPhase(LoopPhase phase) {
  uint8_t value = static_cast<uint8_t>(phase);
  uint32_t word = WATCHDOG_BREADCRUMB_MAGIC |
    (static_cast<uint32_t>(value) << 8) |
    static_cast<uint8_t>(~value);
  retainedPhase.word = word;
  retainedPhase.inverseWord = ~word;
}

void waitForWatchdogSync() {
#if defined(ARDUINO_ARCH_SAMD)
  while (WDT->STATUS.bit.SYNCBUSY) {}
#endif
}
void enableWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  GCLK->GENDIV.reg = GCLK_GENDIV_ID(2) | GCLK_GENDIV_DIV(5);
  while (GCLK->STATUS.bit.SYNCBUSY) {}
  GCLK->GENCTRL.reg = GCLK_GENCTRL_ID(2) |
    GCLK_GENCTRL_SRC_OSCULP32K | GCLK_GENCTRL_DIVSEL |
    GCLK_GENCTRL_GENEN;
  while (GCLK->STATUS.bit.SYNCBUSY) {}
  GCLK->CLKCTRL.reg = GCLK_CLKCTRL_ID_WDT |
    GCLK_CLKCTRL_GEN_GCLK2 | GCLK_CLKCTRL_CLKEN;
  while (GCLK->STATUS.bit.SYNCBUSY) {}
  WDT->CTRL.reg = 0;
  waitForWatchdogSync();
  WDT->CONFIG.reg = WDT_CONFIG_PER_16K;
  waitForWatchdogSync();
  WDT->CTRL.reg = WDT_CTRL_ENABLE;
  waitForWatchdogSync();
#endif
  watchdogEnabled = true;
}
void disableWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  WDT->CTRL.reg &= ~WDT_CTRL_ENABLE;
  waitForWatchdogSync();
#endif
  watchdogEnabled = false;
}
void feedWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  if (watchdogEnabled) {
    waitForWatchdogSync();
    WDT->CLEAR.reg = WDT_CLEAR_CLEAR_KEY;
    waitForWatchdogSync();
  }
#endif
}
const char* decodeResetCause() {
#if defined(ARDUINO_ARCH_SAMD)
  uint8_t cause = PM->RCAUSE.reg;
  if (cause & PM_RCAUSE_WDT) return "BOOT_WATCHDOG_RESET";
  // ArduinoOTA apply is the only software-reset source in this sketch.
  if (cause & PM_RCAUSE_SYST) return "BOOT_FIRMWARE_UPDATE";
  if (cause & PM_RCAUSE_EXT) return "BOOT_EXTERNAL_RESET";
  if (cause & (PM_RCAUSE_BOD33 | PM_RCAUSE_BOD12)) {
    return "BOOT_BROWNOUT_RESET";
  }
  if (cause & PM_RCAUSE_POR) return "BOOT_POWER_ON";
#endif
  return "BOOT_RESET";
}
const char* decodeRetainedPhase(bool watchdogReset) {
  if (!watchdogReset) return "NOT_WATCHDOG_RESET";
  uint32_t word = retainedPhase.word;
  uint8_t value = static_cast<uint8_t>((word >> 8) & 0xFF);
  if (retainedPhase.inverseWord != ~word ||
      (word & 0xFFFF0000UL) != WATCHDOG_BREADCRUMB_MAGIC ||
      static_cast<uint8_t>(~value) !=
        static_cast<uint8_t>(word & 0xFF)) {
    return "INVALID_BREADCRUMB";
  }
  return phaseName(value);
}
bool pinSupportsInterrupt(uint8_t pin) {
  EExt_Interrupts ext = g_APinDescription[pin].ulExtInt;
  return ext != EXTERNAL_INT_NONE && ext != EXTERNAL_INT_NMI;
}
uint32_t readCounter(volatile uint32_t& counter) {
  noInterrupts();
  uint32_t value = counter;
  interrupts();
  return value;
}
void configureSafeOutputs() {
  digitalWrite(PIN_PUMP_RELAY, LOW);
  pinMode(PIN_PUMP_RELAY, OUTPUT);
  digitalWrite(PIN_FAN_PWM, HIGH);
  pinMode(PIN_FAN_PWM, OUTPUT);
  analogWrite(PIN_FAN_PWM, 255);
  digitalWrite(PIN_IR_SEND, LOW);
  pinMode(PIN_IR_SEND, OUTPUT);
  digitalWrite(PIN_TCS_LED, LOW);
  pinMode(PIN_TCS_LED, OUTPUT);
  pinMode(PIN_RTC_INT, INPUT_PULLUP);
  pinMode(PIN_TCS_INT, INPUT_PULLUP);
  relayOn = false;
}

void liquidIsr() { liquidPulses++; }
void tcsIsr() {
  tcsInterruptPending = true;
  tcsInterruptCount++;
}
void fan1Isr() { fan1Pulses++; }
void fan2Isr() { fan2Pulses++; }

bool consumeTcsInterrupt() {
  noInterrupts();
  bool pending = tcsInterruptPending;
  tcsInterruptPending = false;
  interrupts();
  return pending;
}
void clearTcsInterruptFlags() {
  noInterrupts();
  tcsInterruptPending = false;
#if defined(ARDUINO_ARCH_SAMD)
  EExt_Interrupts ext = g_APinDescription[PIN_TCS_INT].ulExtInt;
  if (ext != EXTERNAL_INT_NONE && ext != EXTERNAL_INT_NMI) {
    EIC->INTFLAG.reg = 1UL << static_cast<uint8_t>(ext);
  }
#endif
  interrupts();
}
bool recoverAndStartI2cBus() {
  if (i2cStarted) {
    Wire.end();
    i2cStarted = false;
  }
  pinMode(PIN_WIRE_SDA, INPUT_PULLUP);
  pinMode(PIN_WIRE_SCL, INPUT_PULLUP);
  delayMicroseconds(10);
  if (digitalRead(PIN_WIRE_SCL) == LOW) return false;
  for (uint8_t pulse = 0; pulse < 9 && digitalRead(PIN_WIRE_SDA) == LOW; pulse++) {
    pinMode(PIN_WIRE_SCL, OUTPUT);
    digitalWrite(PIN_WIRE_SCL, LOW);
    delayMicroseconds(5);
    pinMode(PIN_WIRE_SCL, INPUT_PULLUP);
    delayMicroseconds(5);
  }
  pinMode(PIN_WIRE_SDA, OUTPUT);
  digitalWrite(PIN_WIRE_SDA, LOW);
  delayMicroseconds(5);
  pinMode(PIN_WIRE_SCL, INPUT_PULLUP);
  delayMicroseconds(5);
  pinMode(PIN_WIRE_SDA, INPUT_PULLUP);
  delayMicroseconds(10);
  if (digitalRead(PIN_WIRE_SDA) == LOW || digitalRead(PIN_WIRE_SCL) == LOW) return false;
  Wire.begin();
  i2cStarted = true;
  return true;
}
bool probeAddress(uint8_t address) {
  if (!i2cStarted) return false;
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}
bool readRegisters(uint8_t address, uint8_t start, uint8_t* data, size_t length) {
  if (!i2cStarted || data == nullptr || length == 0) return false;
  Wire.beginTransmission(address);
  Wire.write(start);
  if (Wire.endTransmission(false) != 0) return false;
  size_t received = Wire.requestFrom(address, length, true);
  if (received != length) {
    while (Wire.available()) Wire.read();
    return false;
  }
  for (size_t i = 0; i < length; i++) {
    if (!Wire.available()) return false;
    data[i] = static_cast<uint8_t>(Wire.read());
  }
  return true;
}
bool writeTcsRegister(uint8_t reg, uint8_t value) {
  if (!i2cStarted) return false;
  Wire.beginTransmission(I2C_ADDRESS_TCS);
  if (Wire.write(TCS34725_COMMAND_BIT | reg) != 1 || Wire.write(value) != 1) {
    Wire.endTransmission(true);
    return false;
  }
  return Wire.endTransmission(true) == 0;
}
bool clearTcsInterrupt() {
  if (!i2cStarted) return false;
  Wire.beginTransmission(I2C_ADDRESS_TCS);
  if (Wire.write(TCS34725_COMMAND_BIT | TCS_COMMAND_CLEAR_INTERRUPT) != 1) {
    Wire.endTransmission(true);
    return false;
  }
  return Wire.endTransmission(true) == 0;
}
bool readTcsAtomic(TcsReading& reading, uint8_t& status) {
  uint8_t data[9] = {};
  if (!readRegisters(
        I2C_ADDRESS_TCS,
        TCS34725_COMMAND_BIT | TCS_COMMAND_AUTO_INCREMENT | TCS34725_STATUS,
        data, sizeof(data))) {
    return false;
  }
  status = data[0];
  reading.clear = static_cast<uint16_t>(data[1]) |
    (static_cast<uint16_t>(data[2]) << 8);
  reading.red = static_cast<uint16_t>(data[3]) |
    (static_cast<uint16_t>(data[4]) << 8);
  reading.green = static_cast<uint16_t>(data[5]) |
    (static_cast<uint16_t>(data[6]) << 8);
  reading.blue = static_cast<uint16_t>(data[7]) |
    (static_cast<uint16_t>(data[8]) << 8);
  reading.lux = tcs.calculateLux(reading.red, reading.green, reading.blue);
  return true;
}
void markTcsUnavailable(const char* status, bool countError) {
  if (tcsInterruptAvailable) detachInterrupt(digitalPinToInterrupt(PIN_TCS_INT));
  tcsInterruptAvailable = false;
  health[DEVICE_TCS].available = false;
  hasTcsReading = false;
  if (countError) recordDeviceError(DEVICE_TCS, status);
  else setDeviceStatus(DEVICE_TCS, status);
  pendingFullPublish = true;
}
bool configureTcs() {
  DeviceHealth& item = health[DEVICE_TCS];
  item.lastAttemptMs = millis();
  if (tcsInterruptAvailable) detachInterrupt(digitalPinToInterrupt(PIN_TCS_INT));
  tcsInterruptAvailable = false;
  clearTcsInterruptFlags();
  digitalWrite(PIN_TCS_LED, LOW);
  if (!probeAddress(I2C_ADDRESS_TCS)) {
    markTcsUnavailable("ADDRESS_MISSING", true);
    return false;
  }
  uint8_t id = 0;
  if (!readRegisters(I2C_ADDRESS_TCS, TCS34725_COMMAND_BIT | TCS34725_ID, &id, 1)) {
    markTcsUnavailable("ID_READ_ERROR", true);
    return false;
  }
  if (id != 0x44 && id != 0x4D && id != 0x10) {
    markTcsUnavailable("DEVICE_ID_INVALID", true);
    return false;
  }
  if (!pinSupportsInterrupt(PIN_TCS_INT)) {
    markTcsUnavailable("INTERRUPT_UNAVAILABLE", false);
    return false;
  }
  if (!tcs.begin(I2C_ADDRESS_TCS, &Wire)) {
    markTcsUnavailable("LIBRARY_BEGIN_ERROR", true);
    return false;
  }
  tcs.setIntegrationTime(TCS34725_INTEGRATIONTIME_154MS);
  tcs.setGain(TCS34725_GAIN_1X);
  if (!writeTcsRegister(TCS34725_PERS, TCS34725_PERS_NONE)) {
    markTcsUnavailable("PERS_WRITE_ERROR", true);
    return false;
  }
  if (!clearTcsInterrupt()) {
    markTcsUnavailable("INTERRUPT_CLEAR_ERROR", true);
    return false;
  }
  tcs.setInterrupt(true);
  uint8_t enable = 0;
  if (!readRegisters(
        I2C_ADDRESS_TCS, TCS34725_COMMAND_BIT | TCS34725_ENABLE, &enable, 1) ||
      (enable & TCS34725_ENABLE_AIEN) == 0) {
    markTcsUnavailable("INTERRUPT_ENABLE_ERROR", true);
    return false;
  }
  clearTcsInterruptFlags();
  attachInterrupt(digitalPinToInterrupt(PIN_TCS_INT), tcsIsr, FALLING);
  tcsInterruptAvailable = true;
  item.available = true;
  tcsConsecutiveFailures = 0;
  tcsMonitoringStartedMs = millis();
  lastTcsInterruptMs = tcsMonitoringStartedMs;
  lastTcsInterruptSeen = readCounter(tcsInterruptCount);
  setDeviceStatus(DEVICE_TCS, "OK");
  return true;
}
void recordTcsFailure(const char* status, bool transportError) {
  if (transportError) health[DEVICE_TCS].errors++;
  if (tcsConsecutiveFailures < 255) tcsConsecutiveFailures++;
  setDeviceStatus(DEVICE_TCS, status);
  if (tcsConsecutiveFailures >= TCS_FAILURE_CONFIRMATIONS) {
    markTcsUnavailable(status, false);
    health[DEVICE_TCS].lastAttemptMs = millis();
  }
}
void updateTcs() {
  if (!health[DEVICE_TCS].available || !tcsInterruptAvailable) return;
  uint32_t interruptsSeen = readCounter(tcsInterruptCount);
  if (interruptsSeen != lastTcsInterruptSeen) {
    lastTcsInterruptSeen = interruptsSeen;
    lastTcsInterruptMs = millis();
  }
  if (consumeTcsInterrupt()) {
    TcsReading reading = {};
    uint8_t status = 0;
    if (!readTcsAtomic(reading, status)) {
      recordTcsFailure("SAMPLE_READ_ERROR", true);
      return;
    }
    if ((status & TCS34725_STATUS_AINT) == 0 ||
        (status & TCS34725_STATUS_AVALID) == 0) {
      if (!clearTcsInterrupt()) {
        recordTcsFailure("INTERRUPT_CLEAR_ERROR", true);
      } else {
        recordTcsFailure("SAMPLE_FLAGS_INVALID", false);
      }
      return;
    }
    if (!clearTcsInterrupt()) {
      recordTcsFailure("INTERRUPT_CLEAR_ERROR", true);
      return;
    }
    clearTcsInterruptFlags();
    latestTcs = reading;
    latestTcsMs = millis();
    hasTcsReading = true;
    tcsConsecutiveFailures = 0;
    setDeviceStatus(DEVICE_TCS, reading.clear >= 62258 ? "SATURATED" : "OK");
    return;
  }
  unsigned long now = millis();
  if (now - tcsMonitoringStartedMs >= TCS_STALE_MS &&
      now - lastTcsInterruptMs >= TCS_STALE_MS &&
      now - lastTcsStaleCheckMs >= TCS_STALE_MS) {
    lastTcsStaleCheckMs = now;
    uint8_t status = 0;
    if (!readRegisters(
          I2C_ADDRESS_TCS, TCS34725_COMMAND_BIT | TCS34725_STATUS, &status, 1)) {
      recordTcsFailure("STALE_STATUS_READ_ERROR", true);
    } else if ((status & TCS34725_STATUS_AINT) &&
               (status & TCS34725_STATUS_AVALID)) {
      noInterrupts();
      tcsInterruptPending = true;
      interrupts();
    } else {
      recordTcsFailure("DATA_STALE", false);
    }
  }
}
void updateTcsRecovery() {
  DeviceHealth& item = health[DEVICE_TCS];
  if (i2cStarted && !item.available && millis() - item.lastAttemptMs >= I2C_RETRY_MS) {
    setDeviceStatus(DEVICE_TCS, "RECOVERY");
    configureTcs();
  }
}
void startSht() {
  DeviceHealth& item = health[DEVICE_SHT];
  item.lastAttemptMs = millis();
  if (!probeAddress(I2C_ADDRESS_SHT)) {
    shtState = SHT_NEEDS_INIT;
    hasShtReading = false;
    recordDeviceError(DEVICE_SHT, "ADDRESS_MISSING");
    return;
  }
  sht.begin(Wire, I2C_ADDRESS_SHT);
  int16_t error = sht.softReset();
  if (error != 0) {
    shtState = SHT_NEEDS_INIT;
    hasShtReading = false;
    recordDeviceError(DEVICE_SHT, "RESET_ERROR");
    return;
  }
  shtResetStartedMs = millis();
  shtState = SHT_WAIT_RESET;
  setDeviceStatus(DEVICE_SHT, "STARTING");
}
void updateSht() {
  DeviceHealth& item = health[DEVICE_SHT];
  unsigned long now = millis();
  if (shtState == SHT_NEEDS_INIT) {
    if (now - item.lastAttemptMs >= I2C_RETRY_MS) {
      setDeviceStatus(DEVICE_SHT, "RECOVERY");
      startSht();
    }
    return;
  }
  if (shtState == SHT_WAIT_RESET) {
    if (now - shtResetStartedMs < SHT_RESET_WAIT_MS) return;
    uint32_t serial = 0;
    if (sht.serialNumber(serial) != 0) {
      shtState = SHT_NEEDS_INIT;
      hasShtReading = false;
      item.lastAttemptMs = now;
      recordDeviceError(DEVICE_SHT, "SERIAL_READ_ERROR");
      return;
    }
    shtState = SHT_READY;
    item.available = true;
    lastShtMeasurementMs = now - SHT_INTERVAL_MS;
    setDeviceStatus(DEVICE_SHT, "OK");
  }
  if (shtState != SHT_READY || now - lastShtMeasurementMs < SHT_INTERVAL_MS) return;
  lastShtMeasurementMs = now;
  float temperature = 0.0f;
  float humidity = 0.0f;
  int16_t error = sht.measureHighPrecision(temperature, humidity);
  if (error != 0 || !isfinite(temperature) || !isfinite(humidity)) {
    shtState = SHT_NEEDS_INIT;
    hasShtReading = false;
    item.lastAttemptMs = now;
    recordDeviceError(DEVICE_SHT,
      error != 0 ? "MEASUREMENT_ERROR" : "MEASUREMENT_INVALID");
    return;
  }
  latestAirTemperatureC = temperature;
  latestHumidity = humidity;
  latestShtMs = now;
  hasShtReading = true;
  item.available = true;
  setDeviceStatus(DEVICE_SHT, humidity > 100.0f ? "OK_RH_ABOVE_100" : "OK");
}
uint8_t bcdToBinary(uint8_t value) { return value - 6 * (value >> 4); }
bool readRtc(DateTime& value) {
  uint8_t data[7] = {};
  if (!readRegisters(I2C_ADDRESS_RTC, 0x00, data, sizeof(data))) return false;
  uint8_t hour = 0;
  if (data[2] & 0x40) {
    hour = bcdToBinary(data[2] & 0x1F);
    if (hour == 12) hour = 0;
    if (data[2] & 0x20) hour += 12;
  } else {
    hour = bcdToBinary(data[2] & 0x3F);
  }
  DateTime candidate(
    bcdToBinary(data[6]) + 2000U, bcdToBinary(data[5] & 0x7F),
    bcdToBinary(data[4] & 0x3F), hour,
    bcdToBinary(data[1] & 0x7F), bcdToBinary(data[0] & 0x7F)
  );
  if (!candidate.isValid()) return false;
  value = candidate;
  return true;
}
bool readRtcLostPower(bool& lostPower) {
  uint8_t status = 0;
  if (!readRegisters(I2C_ADDRESS_RTC, 0x0F, &status, 1)) return false;
  lostPower = (status & 0x80) != 0;
  return true;
}
bool configureRtc() {
  DeviceHealth& item = health[DEVICE_RTC];
  item.lastAttemptMs = millis();
  if (!probeAddress(I2C_ADDRESS_RTC)) {
    hasRtcReading = false;
    recordDeviceError(DEVICE_RTC, "ADDRESS_MISSING");
    return false;
  }
  if (!rtc.begin(&Wire)) {
    hasRtcReading = false;
    recordDeviceError(DEVICE_RTC, "LIBRARY_BEGIN_ERROR");
    return false;
  }
  DateTime now;
  if (!readRtc(now)) {
    hasRtcReading = false;
    recordDeviceError(DEVICE_RTC, "REGISTER_READ_ERROR");
    return false;
  }
  bool lostPower = false;
  if (!readRtcLostPower(lostPower)) {
    hasRtcReading = false;
    recordDeviceError(DEVICE_RTC, "STATUS_READ_ERROR");
    return false;
  }
  item.available = true;
  latestRtcMs = millis();
  hasRtcReading = true;
  snprintf(latestRtcTime, sizeof(latestRtcTime), "%02u:%02u", now.hour(), now.minute());
  setDeviceStatus(DEVICE_RTC, lostPower ? "TIME_INVALID_LOST_POWER" : "OK");
  return true;
}
void updateRtc() {
  DeviceHealth& item = health[DEVICE_RTC];
  unsigned long nowMs = millis();
  if (!item.available) {
    if (i2cStarted && nowMs - item.lastAttemptMs >= I2C_RETRY_MS) {
      setDeviceStatus(DEVICE_RTC, "RECOVERY");
      configureRtc();
    }
    return;
  }
  if (nowMs - lastRtcMeasurementMs < RTC_INTERVAL_MS) return;
  lastRtcMeasurementMs = nowMs;
  DateTime now;
  if (!readRtc(now)) {
    hasRtcReading = false;
    recordDeviceError(DEVICE_RTC, "REGISTER_READ_ERROR");
    item.lastAttemptMs = nowMs;
    return;
  }
  bool lostPower = false;
  if (!readRtcLostPower(lostPower)) {
    hasRtcReading = false;
    recordDeviceError(DEVICE_RTC, "STATUS_READ_ERROR");
    item.lastAttemptMs = nowMs;
    return;
  }
  snprintf(latestRtcTime, sizeof(latestRtcTime), "%02u:%02u", now.hour(), now.minute());
  latestRtcMs = nowMs;
  hasRtcReading = true;
  setDeviceStatus(DEVICE_RTC, lostPower ? "TIME_INVALID_LOST_POWER" : "OK");
}
bool markerValid(const EventMarker& value) {
  return value.magic == EVENT_MARKER_MAGIC &&
    value.version == EVENT_MARKER_VERSION &&
    value.length == sizeof(EventMarker);
}
void defaultMarker() {
  memset(&marker, 0, sizeof(marker));
  marker.magic = EVENT_MARKER_MAGIC;
  marker.version = EVENT_MARKER_VERSION;
  marker.length = sizeof(EventMarker);
}
bool writeMarker() {
  if (!health[DEVICE_EEPROM].available) {
    eventMarkerPersisted = false;
    return false;
  }
  uint8_t error = at24c32.write(
    EVENT_MARKER_OFFSET, reinterpret_cast<uint8_t*>(&marker), sizeof(marker));
  if (error != 0) {
    eventMarkerPersisted = false;
    recordDeviceError(DEVICE_EEPROM, "EVENT_WRITE_ERROR");
    return false;
  }
  eventMarkerPersisted = true;
  setDeviceStatus(DEVICE_EEPROM, marker.open ? "EVENT_MARKED" : "OK");
  return true;
}
const char* resetEventStatus(RelayEventType event, bool markedRelayOn) {
  if (event == EVENT_LOAD_CONNECT_RELAY_OFF ||
      event == EVENT_LOAD_CONNECT_WHILE_RELAY_ON) return "RESET_DURING_LOAD_CONNECT";
  if (event == EVENT_LOAD_DISCONNECT_RELAY_OFF ||
      event == EVENT_LOAD_DISCONNECT_WHILE_RELAY_ON) return "RESET_DURING_LOAD_DISCONNECT";
  return markedRelayOn ? "RESET_DURING_RELAY_ON" : "RESET_DURING_RELAY_OFF";
}
bool configureEeprom() {
  DeviceHealth& item = health[DEVICE_EEPROM];
  item.lastAttemptMs = millis();
  if (!probeAddress(I2C_ADDRESS_EEPROM)) {
    recordDeviceError(DEVICE_EEPROM, "ADDRESS_MISSING");
    return false;
  }
  if (at24c32.begin(JC_EEPROM::twiClock100kHz) != 0) {
    recordDeviceError(DEVICE_EEPROM, "BEGIN_ERROR");
    return false;
  }
  item.available = true;

  if (eepromBootLoaded) {
    if (!writeMarker()) {
      return false;
    }
    setDeviceStatus(DEVICE_EEPROM, marker.open ? "EVENT_MARKED" : "OK");
    return true;
  }

  EventMarker stored = {};
  uint8_t error = at24c32.read(
    EVENT_MARKER_OFFSET, reinterpret_cast<uint8_t*>(&stored), sizeof(stored));
  if (error != 0) {
    recordDeviceError(DEVICE_EEPROM, "EVENT_READ_ERROR");
    return false;
  }
  if (!markerValid(stored)) {
    defaultMarker();
    bootCount = 1;
    marker.bootCount = bootCount;
    eepromBootLoaded = true;
    if (!writeMarker()) {
      return false;
    }
    setDeviceStatus(DEVICE_EEPROM, "EVENT_MARKER_INITIALIZED");
    return true;
  }

  marker = stored;
  bootCount = marker.bootCount + 1;
  relayEventSequence = marker.sequence;
  if (marker.open) {
    copyText(bootEventStatus, sizeof(bootEventStatus),
      resetEventStatus(
        static_cast<RelayEventType>(marker.eventType),
        marker.relayState != 0));
    setPumpStatus(bootEventStatus);
  }
  marker.bootCount = bootCount;
  marker.open = 0;
  marker.relayState = 0;
  eepromBootLoaded = true;
  if (!writeMarker()) {
    return false;
  }
  setDeviceStatus(DEVICE_EEPROM, "OK");
  return true;
}
void updateEepromRecovery() {
  DeviceHealth& item = health[DEVICE_EEPROM];
  if (i2cStarted && !item.available && millis() - item.lastAttemptMs >= I2C_RETRY_MS) {
    setDeviceStatus(DEVICE_EEPROM, "RECOVERY");
    configureEeprom();
  }
}

void configureLiquidAndFans() {
  pinMode(PIN_LIQUID_SENSOR, INPUT_PULLUP);
  liquidInterruptAvailable = pinSupportsInterrupt(PIN_LIQUID_SENSOR);
  if (liquidInterruptAvailable) {
    attachInterrupt(digitalPinToInterrupt(PIN_LIQUID_SENSOR), liquidIsr, FALLING);
    copyText(waterStatus, sizeof(waterStatus), "STARTING");
  } else {
    copyText(waterStatus, sizeof(waterStatus), "INTERRUPT_UNAVAILABLE");
  }
  pinMode(PIN_FAN1_TACH, INPUT_PULLUP);
  pinMode(PIN_FAN2_TACH, INPUT_PULLUP);
  fanInterruptsAvailable =
    pinSupportsInterrupt(PIN_FAN1_TACH) && pinSupportsInterrupt(PIN_FAN2_TACH);
  if (fanInterruptsAvailable) {
    attachInterrupt(digitalPinToInterrupt(PIN_FAN1_TACH), fan1Isr, FALLING);
    attachInterrupt(digitalPinToInterrupt(PIN_FAN2_TACH), fan2Isr, FALLING);
    copyText(fanStatus, sizeof(fanStatus), "STOPPED_EXPECTED");
  } else {
    copyText(fanStatus, sizeof(fanStatus), "INTERRUPT_UNAVAILABLE");
  }
  liquidWindowStartedMs = fanWindowStartedMs = millis();
  lastLiquidPulseTotal = readCounter(liquidPulses);
  lastFan1PulseTotal = readCounter(fan1Pulses);
  lastFan2PulseTotal = readCounter(fan2Pulses);
}
float absoluteFloat(float value) { return value < 0.0f ? -value : value; }
LiquidLevel classifyWater(float frequency) {
  const LevelDefinition* best = &LEVELS[0];
  float bestPercent = absoluteFloat((frequency - best->nominalHz) * 100.0f / best->nominalHz);
  for (uint8_t i = 1; i < sizeof(LEVELS) / sizeof(LEVELS[0]); i++) {
    float percent = absoluteFloat(
      (frequency - LEVELS[i].nominalHz) * 100.0f / LEVELS[i].nominalHz);
    if (percent < bestPercent) {
      best = &LEVELS[i];
      bestPercent = percent;
    }
  }
  return bestPercent <= LEVEL_TOLERANCE_PERCENT ? best->level : LEVEL_UNKNOWN;
}
void updateWater() {
  if (!liquidInterruptAvailable) return;
  unsigned long now = millis();
  unsigned long elapsed = now - liquidWindowStartedMs;
  if (elapsed < LIQUID_WINDOW_MS) return;
  uint32_t total = readCounter(liquidPulses);
  uint32_t pulses = total - lastLiquidPulseTotal;
  lastLiquidPulseTotal = total;
  liquidWindowStartedMs = now;
  if (pulses == 0) {
    bool changed = latestWaterLevel != LEVEL_UNKNOWN;
    latestWaterLevel = LEVEL_UNKNOWN;
    hasLiquidReading = true;
    liquidFilterCount = 0;
    liquidFilterIndex = 0;
    copyText(waterStatus, sizeof(waterStatus), "SIGNAL_LOST");
    if (changed) pendingWaterUnknown = true;
    return;
  }
  float frequency = static_cast<float>(pulses) * 1000.0f / elapsed;
  liquidFilter[liquidFilterIndex] = frequency;
  liquidFilterIndex = (liquidFilterIndex + 1) % LIQUID_FILTER_SAMPLES;
  if (liquidFilterCount < LIQUID_FILTER_SAMPLES) liquidFilterCount++;
  float sum = 0.0f;
  for (uint8_t i = 0; i < liquidFilterCount; i++) sum += liquidFilter[i];
  latestWaterFrequencyHz = sum / liquidFilterCount;
  LiquidLevel previous = latestWaterLevel;
  latestWaterLevel = classifyWater(latestWaterFrequencyHz);
  hasLiquidReading = true;
  copyText(waterStatus, sizeof(waterStatus),
    latestWaterLevel == LEVEL_UNKNOWN ? "UNCLASSIFIED" : "OK");
  if (latestWaterLevel == LEVEL_UNKNOWN && previous != LEVEL_UNKNOWN) {
    pendingWaterUnknown = true;
  }
}
float averageNtcRaw() {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < NTC_RAW_SAMPLES; i++) {
    sum += static_cast<uint16_t>(analogRead(PIN_NTC));
    delayMicroseconds(250);
  }
  return static_cast<float>(sum) / NTC_RAW_SAMPLES;
}
void updateNtc(bool forceNow = false) {
  if (pumpMeasurementBlankingActive) return;
  unsigned long now = millis();
  if (!forceNow && lastNtcMeasurementMs != 0 &&
      now - lastNtcMeasurementMs < NTC_INTERVAL_MS) return;
  lastNtcMeasurementMs = now;
  float raw = averageNtcRaw();
  if (raw <= NTC_RAIL_FAULT || raw >= NTC_ADC_MAX - NTC_RAIL_FAULT) {
    hasNtcReading = false;
    copyText(ntcStatus, sizeof(ntcStatus), "OPEN_OR_SHORT");
    return;
  }
  float kelvin = static_cast<float>(waterThermistor.readKelvin());
  float celsius = kelvin - 273.15f;
  if (!isfinite(kelvin) || kelvin <= 0.0f ||
      celsius < NTC_MIN_C || celsius > NTC_MAX_C) {
    hasNtcReading = false;
    copyText(ntcStatus, sizeof(ntcStatus), "MEASUREMENT_INVALID");
    return;
  }
  latestWaterTemperatureC = celsius;
  latestNtcMs = now;
  hasNtcReading = true;
  copyText(ntcStatus, sizeof(ntcStatus), "OK");
}
void updateFans() {
  if (!fanInterruptsAvailable) return;
  unsigned long now = millis();
  unsigned long elapsed = now - fanWindowStartedMs;
  if (elapsed < FAN_WINDOW_MS) return;
  uint32_t total1 = readCounter(fan1Pulses);
  uint32_t total2 = readCounter(fan2Pulses);
  uint32_t pulses1 = total1 - lastFan1PulseTotal;
  uint32_t pulses2 = total2 - lastFan2PulseTotal;
  lastFan1PulseTotal = total1;
  lastFan2PulseTotal = total2;
  fanWindowStartedMs = now;
  if (pumpMeasurementBlankingActive) {
    latestFan1Rpm = 0.0f;
    latestFan2Rpm = 0.0f;
    copyText(fanStatus, sizeof(fanStatus), "PUMP_SWITCH_BLANKING");
    return;
  }
  latestFan1Rpm = static_cast<float>(pulses1) * 60000.0f /
    (FAN_PULSES_PER_REVOLUTION * elapsed);
  latestFan2Rpm = static_cast<float>(pulses2) * 60000.0f /
    (FAN_PULSES_PER_REVOLUTION * elapsed);
  if (pulses1 + pulses2 > 0) {
    unexpectedTachPulses += pulses1 + pulses2;
    copyText(fanStatus, sizeof(fanStatus), "UNEXPECTED_FAN_ACTIVITY");
  } else {
    copyText(fanStatus, sizeof(fanStatus), "STOPPED_EXPECTED");
  }
}
DiagnosticCounters snapshotCounters() {
  return {
    health[DEVICE_TCS].errors,
    health[DEVICE_SHT].errors,
    health[DEVICE_RTC].errors,
    health[DEVICE_EEPROM].errors,
    i2cBusRecoveryCount,
    wifiDisconnectCount,
    mqttDisconnectCount,
    mqttRecoveryCount,
    unexpectedTachPulses
  };
}
uint32_t counterDelta(const DiagnosticCounters& before, const DiagnosticCounters& after) {
  return (after.tcs - before.tcs) +
    (after.sht - before.sht) +
    (after.rtc - before.rtc) +
    (after.eeprom - before.eeprom) +
    (after.busRecoveries - before.busRecoveries) +
    (after.wifiDisconnects - before.wifiDisconnects) +
    (after.mqttDisconnects - before.mqttDisconnects) +
    (after.mqttRecoveries - before.mqttRecoveries) +
    (after.unexpectedTachPulses - before.unexpectedTachPulses);
}
bool persistEventMarker(
    RelayEventType event, bool oldContext, bool newContext, bool relayState) {
  relayEventSequence++;
  marker.magic = EVENT_MARKER_MAGIC;
  marker.version = EVENT_MARKER_VERSION;
  marker.length = sizeof(EventMarker);
  marker.bootCount = bootCount;
  marker.sequence = relayEventSequence;
  marker.open = 1;
  marker.eventType = static_cast<uint8_t>(event);
  marker.relayState = relayState ? 1 : 0;
  marker.oldContext = oldContext ? 1 : 0;
  marker.newContext = newContext ? 1 : 0;
  marker.pulseTarget = pulseTargetOn ? 1 : 0;
  marker.feedbackKnown = pumpFeedbackKnown ? 1 : 0;
  marker.feedbackState = pumpFeedbackOn ? 1 : 0;
  marker.pulsePhase = relayState
    ? static_cast<uint8_t>(PULSE_PRESSING)
    : static_cast<uint8_t>(pulseState);
  if (!writeMarker()) {
    setPumpStatus("EVENT_UNPERSISTED");
    return false;
  }
  return true;
}
void closeMarkerIfRelayOff() {
  if (relayOn || !health[DEVICE_EEPROM].available) return;
  marker.open = 0;
  marker.relayState = 0;
  writeMarker();
}
void runImmediateHealthCheck() {
  const uint8_t addresses[DEVICE_COUNT] = {
    I2C_ADDRESS_TCS, I2C_ADDRESS_SHT, I2C_ADDRESS_RTC, I2C_ADDRESS_EEPROM
  };
  for (uint8_t i = 0; i < DEVICE_COUNT; i++) {
    if (!health[i].available) continue;
    if (!probeAddress(addresses[i])) {
      recordDeviceError(static_cast<DeviceIndex>(i), "EVENT_ADDRESS_NACK");
      health[i].lastAttemptMs = millis();
      if (i == DEVICE_TCS) {
        if (tcsInterruptAvailable) detachInterrupt(digitalPinToInterrupt(PIN_TCS_INT));
        tcsInterruptAvailable = false;
        hasTcsReading = false;
      } else if (i == DEVICE_SHT) {
        shtState = SHT_NEEDS_INIT;
        hasShtReading = false;
      } else if (i == DEVICE_RTC) {
        hasRtcReading = false;
      }
    }
  }
}
void startObservation(
    RelayEventType event, bool oldContext, bool newContext, bool relayState) {
  if (observationActive) setPumpStatus("SUPERSEDED_BY_LOAD_CHANGE");
  currentEvent = event;
  observationActive = true;
  observationStartedMs = millis();
  nextCheckpointIndex = 0;
  relayEventErrorDelta = 0;
  eventBaseline = snapshotCounters();
  copyText(relayLastEdge, sizeof(relayLastEdge), eventName(event));
  persistEventMarker(event, oldContext, newContext, relayState);
  runImmediateHealthCheck();
  pendingFullPublish = true;
}
void completeObservation() {
  observationActive = false;
  relayEventErrorDelta = counterDelta(eventBaseline, snapshotCounters());
  if (!eventMarkerPersisted) {
    setPumpStatus("EVENT_UNPERSISTED");
  } else if (relayEventErrorDelta == 0) {
    setPumpStatus("EVENT_COMPLETE_OK");
  } else {
    setPumpStatus("EVENT_COMPLETE_WITH_ERRORS");
  }
  if (relayOn && health[DEVICE_EEPROM].available) {
    marker.open = 1;
    marker.eventType = static_cast<uint8_t>(
      pumpConnected ? EVENT_RELAY_ON_WITH_PUMP : EVENT_RELAY_ON_NO_PUMP);
    marker.relayState = 1;
    marker.oldContext = pumpConnected ? 1 : 0;
    marker.newContext = marker.oldContext;
    writeMarker();
  } else {
    closeMarkerIfRelayOff();
  }
  pendingFullPublish = true;
}
void setButtonHardware(bool active) {
  digitalWrite(PIN_PUMP_RELAY, active ? HIGH : LOW);
  relayOn = active;
  pendingFullPublish = true;
}
RelayEventType relayEdgeEvent(bool targetOn) {
  if (targetOn) return pumpConnected ? EVENT_RELAY_ON_WITH_PUMP : EVENT_RELAY_ON_NO_PUMP;
  return pumpConnected ? EVENT_RELAY_OFF_WITH_PUMP : EVENT_RELAY_OFF_NO_PUMP;
}
void updateLatencyProgress(const char* phase) {
  snprintf(
    latencyTestProgress, sizeof(latencyTestProgress), "%u/%u %s",
    latencyTestCompletedPairs, LATENCY_TEST_PAIRS, phase);
  pendingFullPublish = true;
}
void abortLatencyTest(const char* status) {
  latencyTestActive = false;
  copyText(latencyTestProgress, sizeof(latencyTestProgress), status);
  setPumpStatus(status);
  pendingFullPublish = true;
}
void beginPumpMeasurementBlanking() {
  pumpMeasurementBlankingActive = true;
  pumpMeasurementBlankingStartedMs = millis();
  hasNtcReading = false;
  latestFan1Rpm = 0.0f;
  latestFan2Rpm = 0.0f;
  copyText(ntcStatus, sizeof(ntcStatus), "PUMP_SWITCH_BLANKING");
  copyText(fanStatus, sizeof(fanStatus), "PUMP_SWITCH_BLANKING");
  lastFan1PulseTotal = readCounter(fan1Pulses);
  lastFan2PulseTotal = readCounter(fan2Pulses);
  fanWindowStartedMs = pumpMeasurementBlankingStartedMs;
  pendingFullPublish = true;
}
void updatePumpMeasurementBlanking() {
  if (!pumpMeasurementBlankingActive ||
      millis() - pumpMeasurementBlankingStartedMs < PUMP_MEASUREMENT_BLANKING_MS) {
    return;
  }
  pumpMeasurementBlankingActive = false;
  lastFan1PulseTotal = readCounter(fan1Pulses);
  lastFan2PulseTotal = readCounter(fan2Pulses);
  fanWindowStartedMs = millis();
  latestFan1Rpm = 0.0f;
  latestFan2Rpm = 0.0f;
  copyText(fanStatus, sizeof(fanStatus), "STOPPED_EXPECTED");
  updateNtc(true);
  pendingRecoveredMeasurementPublish = true;
  pendingFullPublish = true;
}
bool isLatencyNormalizationPulse() {
  return latencyTestActive && latencyNormalization && !pulseTargetOn;
}
void acceptMatchedPumpFeedback(unsigned long matchedAt, unsigned long settleFrom) {
  if (!isLatencyNormalizationPulse()) {
    pumpFeedbackLatencyLastMs =
      static_cast<uint32_t>(matchedAt - pulseStartedMs);
    if (pumpFeedbackLatencyLastMs > pumpFeedbackLatencyMaxMs) {
      pumpFeedbackLatencyMaxMs = pumpFeedbackLatencyLastMs;
    }
    pumpFeedbackLatencySampleCount++;
  }
  feedbackMatchedMs = settleFrom;
  feedbackMatchedDuringPulse = false;
  pulseState = PULSE_SETTLING;
  if (isLatencyNormalizationPulse()) {
    setPumpStatus("LATENCY_NORMALIZATION_OFF_CONFIRMED");
    updateLatencyProgress("NORMALIZATION_SETTLING");
  } else {
    setPumpStatus("FEEDBACK_MATCHED_SETTLING");
    if (latencyTestActive) {
      updateLatencyProgress(pulseTargetOn ? "ON_SETTLING" : "OFF_SETTLING");
    }
  }
}
bool startPumpPulse(bool targetOn, RelayEventType event) {
  if (pulseState != PULSE_IDLE) return false;
  pulseTargetOn = targetOn;
  pulseStartedMs = millis();
  pulseReleasedMs = 0;
  feedbackMatchedMs = 0;
  feedbackMatchedDuringPulse = false;
  feedbackMatchedDuringPulseMs = 0;
  pumpFeedbackRequestSequence++;
  beginPumpMeasurementBlanking();
  startObservation(event, pumpConnected, pumpConnected, true);
  setButtonHardware(true);
  pulseState = PULSE_PRESSING;
  copyText(relayLastEdge, sizeof(relayLastEdge),
    targetOn ? "ON_PULSE_STARTED" : "OFF_PULSE_STARTED");
  setPumpStatus(targetOn ? "ON_PULSE_ACTIVE" : "OFF_PULSE_ACTIVE");
  pendingFullPublish = true;
  return true;
}
void finishPulsePress() {
  setButtonHardware(false);
  pulseReleasedMs = millis();
  beginPumpMeasurementBlanking();
  copyText(relayLastEdge, sizeof(relayLastEdge),
    pulseTargetOn ? "ON_PULSE_RELEASED" : "OFF_PULSE_RELEASED");

  if (feedbackMatchedDuringPulse && pumpFeedbackKnown &&
      pumpFeedbackOn == pulseTargetOn) {
    acceptMatchedPumpFeedback(feedbackMatchedDuringPulseMs, pulseReleasedMs);
    return;
  }

  // The initial OFF pulse is a deterministic normalization command, not a
  // measured transition. If feedback was unknown before the pulse, an already
  // OFF smart switch cannot produce a state change for HA to mirror.
  if (isLatencyNormalizationPulse() && !pumpFeedbackKnown) {
    feedbackMatchedMs = pulseReleasedMs;
    pulseState = PULSE_SETTLING;
    setPumpStatus("LATENCY_NORMALIZATION_OFF_ACCEPTED");
    updateLatencyProgress("NORMALIZATION_SETTLING");
    return;
  }

  pulseState = PULSE_WAIT_FEEDBACK;
  setPumpStatus("WAITING_FOR_FRESH_FEEDBACK");
  pendingFullPublish = true;
}
void onPumpFeedbackCommand(bool state, HASwitch* sender) {
  unsigned long now = millis();
  bool changed = !pumpFeedbackKnown || pumpFeedbackOn != state;
  pumpFeedbackKnown = true;
  pumpFeedbackAvailable = true;
  pumpFeedbackOn = state;
  sender->setState(state, true);
  if (changed) beginPumpMeasurementBlanking();
  if (changed && state) relayOnStartedMs = now;
  if (changed && !state) relayOnStartedMs = 0;

  if (pulseState == PULSE_PRESSING) {
    feedbackMatchedDuringPulse = state == pulseTargetOn;
    if (feedbackMatchedDuringPulse) {
      feedbackMatchedDuringPulseMs = now;
      setPumpStatus("FEEDBACK_MATCHED_DURING_PULSE");
    } else {
      setPumpStatus("FEEDBACK_MISMATCH_DURING_PULSE");
    }
  } else if (pulseState == PULSE_WAIT_FEEDBACK && state == pulseTargetOn) {
    acceptMatchedPumpFeedback(now, now);
  } else if (pulseState == PULSE_WAIT_FEEDBACK) {
    setPumpStatus("FEEDBACK_MISMATCH_WAITING");
  } else if (changed && pulseState == PULSE_IDLE) {
    setPumpStatus("EXTERNAL_STATE_UPDATED");
  }
  pendingFullPublish = true;
}void startNextLatencyPulse() {
  if (!latencyTestActive || pulseState != PULSE_IDLE) return;
  if (latencyTestNextOn) {
    updateLatencyProgress("STARTING_ON");
    if (!startPumpPulse(true, relayEdgeEvent(true))) {
      abortLatencyTest("LATENCY_ABORTED_BUSY");
    }
  } else {
    updateLatencyProgress("STARTING_OFF");
    if (!startPumpPulse(false, relayEdgeEvent(false))) {
      abortLatencyTest("LATENCY_ABORTED_BUSY");
    }
  }
}
void onPumpLatencyTestCommand(HAButton*) {
  if (latencyTestActive || pulseState != PULSE_IDLE || observationActive) {
    setPumpStatus("LATENCY_TEST_REJECTED_BUSY");
    return;
  }
  latencyTestActive = true;
  latencyTestCompletedPairs = 0;
  latencyNormalization = !pumpFeedbackKnown || pumpFeedbackOn;
  latencyTestNextOn = !latencyNormalization;
  updateLatencyProgress("STARTING");
  startNextLatencyPulse();
}
void forceButtonLow() {
  setButtonHardware(false);
  pulseState = PULSE_IDLE;
}
void requestRelayOff(RelayEventType event) {
  if (latencyTestActive) abortLatencyTest("LATENCY_ABORTED_MANUAL_OFF");
  pumpCommandTargetOn = false;
  forceButtonLow();
  if (!startPumpPulse(false, event)) {
    setPumpStatus("OFF_PULSE_REJECTED_BUSY");
  }
}
void onRelayCommand(bool state, HASwitch* sender) {
  if (latencyTestActive) {
    if (state) {
      setPumpStatus("COMMAND_REJECTED_LATENCY_TEST");
      sender->setState(pumpCommandTargetOn, true);
      return;
    }
    requestRelayOff(relayEdgeEvent(false));
    return;
  }
  if (pulseState != PULSE_IDLE || observationActive) {
    setPumpStatus("COMMAND_REJECTED_BUSY");
    sender->setState(pumpCommandTargetOn, true);
    return;
  }
  if (pumpFeedbackKnown && pumpFeedbackOn == state) {
    pumpCommandTargetOn = state;
    setPumpStatus("COMMAND_ALREADY_MATCHED");
    sender->setState(state, true);
    return;
  }
  bool previousTarget = pumpCommandTargetOn;
  pumpCommandTargetOn = state;
  if (!startPumpPulse(state, relayEdgeEvent(state))) {
    pumpCommandTargetOn = previousTarget;
    setPumpStatus("COMMAND_REJECTED_BUSY");
    sender->setState(pumpCommandTargetOn, true);
  }
}
void onPumpConnectedCommand(bool state, HASwitch* sender) {
  if (state == pumpConnected) {
    sender->setState(state, true);
    return;
  }
  bool oldContext = pumpConnected;
  RelayEventType event;
  if (pumpFeedbackKnown && pumpFeedbackOn) {
    event = state ? EVENT_LOAD_CONNECT_WHILE_RELAY_ON :
      EVENT_LOAD_DISCONNECT_WHILE_RELAY_ON;
  } else {
    event = state ? EVENT_LOAD_CONNECT_RELAY_OFF :
      EVENT_LOAD_DISCONNECT_RELAY_OFF;
  }
  if (observationActive) setPumpStatus("SUPERSEDED_BY_LOAD_CHANGE");
  pumpConnected = state;
  startObservation(event, oldContext, state, relayOn);
  sender->setState(state, true);
}
void updateRelayRuntime() {
  updatePumpMeasurementBlanking();
  unsigned long now = millis();
  if (pulseState == PULSE_PRESSING) {
    unsigned long duration = pulseTargetOn ? PUMP_ON_PULSE_MS : PUMP_OFF_PULSE_MS;
    if (now - pulseStartedMs >= duration) finishPulsePress();
  } else if (pulseState == PULSE_WAIT_FEEDBACK &&
             now - pulseReleasedMs >= PUMP_FEEDBACK_TIMEOUT_MS) {
    pumpFeedbackTimeoutCount++;
    pulseState = PULSE_IDLE;
    setPumpStatus("FEEDBACK_TIMEOUT");
    if (!latencyTestActive) {
      pumpCommandTargetOn = pumpFeedbackKnown ? pumpFeedbackOn : false;
    }
    pumpRelayCommandSwitch.setState(pumpCommandTargetOn, true);
    if (latencyTestActive) abortLatencyTest("LATENCY_ABORTED_FEEDBACK_TIMEOUT");
  } else if (pulseState == PULSE_SETTLING &&
             now - feedbackMatchedMs >= PUMP_SETTLE_MS &&
             !observationActive) {
    pulseState = PULSE_IDLE;
    if (latencyTestActive) {
      if (pulseTargetOn) {
        latencyTestNextOn = false;
        startNextLatencyPulse();
      } else {
        if (latencyNormalization) {
          latencyNormalization = false;
          latencyTestNextOn = true;
          startNextLatencyPulse();
          return;
        }
        latencyTestCompletedPairs++;
        if (latencyTestCompletedPairs >= LATENCY_TEST_PAIRS) {
          latencyTestActive = false;
          copyText(latencyTestProgress, sizeof(latencyTestProgress), "10/10 COMPLETE_OFF");
          setPumpStatus("LATENCY_TEST_COMPLETE");
          pendingFullPublish = true;
        } else {
          latencyTestNextOn = true;
          startNextLatencyPulse();
        }
      }
    } else {
      setPumpStatus("COMMAND_COMPLETE");
    }
  }

  if (pumpFeedbackKnown && pumpFeedbackOn && relayOnStartedMs != 0 &&
      now - relayOnStartedMs >= RELAY_AUTO_OFF_MS &&
      pulseState == PULSE_IDLE && !latencyTestActive && !observationActive) {
    pumpCommandTargetOn = false;
    startPumpPulse(false, EVENT_AUTO_OFF);
  }

  if (observationActive) {
    unsigned long observationNow = millis();
    while (nextCheckpointIndex < EVENT_CHECKPOINT_COUNT &&
           observationNow - observationStartedMs >= EVENT_CHECKPOINTS_MS[nextCheckpointIndex]) {
      runImmediateHealthCheck();
      relayEventErrorDelta = counterDelta(eventBaseline, snapshotCounters());
      pendingFullPublish = true;
      nextCheckpointIndex++;
    }
    if (nextCheckpointIndex >= EVENT_CHECKPOINT_COUNT) completeObservation();
  }
  if (pumpFeedbackKnown && pumpFeedbackOn &&
      now - lastRemainingPublishMs >= 1000UL) {
    lastRemainingPublishMs = now;
    if (mqtt.isConnected()) {
      relayAutoOffRemainingSensor.setValue(relayRemainingSeconds(), true);
    }
  }
}
void initializeI2c() {
  setLoopPhase(PHASE_I2C);
  if (!recoverAndStartI2cBus()) {
    for (uint8_t i = 0; i < DEVICE_COUNT; i++) {
      health[i].available = false;
      setDeviceStatus(static_cast<DeviceIndex>(i), "BUS_START_ERROR");
      health[i].lastAttemptMs = millis();
    }
    return;
  }
  i2cConfigured = true;
  configureEeprom();
  configureRtc();
  configureTcs();
  startSht();
}
void updateI2cStartup() {
  if (i2cConfigured) return;
  if ((otaStarted && mqttStarted) || millis() - bootStartedMs >= I2C_STARTUP_GRACE_MS) {
    initializeI2c();
  }
}
void updateSharedBusRecovery() {
  if (!i2cConfigured) return;
  bool allDown = true;
  for (uint8_t i = 0; i < DEVICE_COUNT; i++) {
    if (health[i].available) {
      allDown = false;
      break;
    }
  }
  unsigned long now = millis();
  if (!allDown) {
    allI2cUnavailableSinceMs = 0;
    return;
  }
  if (allI2cUnavailableSinceMs == 0) {
    allI2cUnavailableSinceMs = now;
    return;
  }
  if (now - allI2cUnavailableSinceMs < I2C_ALL_DOWN_RECOVERY_MS ||
      now - lastBusRecoveryMs < I2C_ALL_DOWN_RECOVERY_MS) return;
  lastBusRecoveryMs = now;
  i2cBusRecoveryCount++;
  if (tcsInterruptAvailable) detachInterrupt(digitalPinToInterrupt(PIN_TCS_INT));
  tcsInterruptAvailable = false;
  shtState = SHT_NEEDS_INIT;
  for (uint8_t i = 0; i < DEVICE_COUNT; i++) {
    health[i].available = false;
    setDeviceStatus(static_cast<DeviceIndex>(i), "BUS_RECOVERY");
  }
  initializeI2c();
  allI2cUnavailableSinceMs = 0;
}

struct LegacyEntity { const char* component; const char* uniqueId; };
constexpr LegacyEntity LEGACY_ENTITIES[] = {
  {"sensor", "uptime_seconds"},
  {"sensor", "light_red_raw"},
  {"sensor", "light_green_raw"},
  {"sensor", "light_blue_raw"},
  {"sensor", "light_clear_raw"},
  {"sensor", "light_interrupt_count"},
  {"number", "fade_target_red"},
  {"number", "fade_target_green"},
  {"number", "fade_target_blue"},
  {"number", "fade_target_white"},
  {"number", "fade_duration_seconds"},
  {"button", "fade_start"},
  {"button", "fade_cancel"},
  {"sensor", "water_level_mm"},
  {"binary_sensor", "water_level_valid"},
  {"sensor", "light_red_percent"},
  {"sensor", "light_green_percent"},
  {"sensor", "light_blue_percent"},
  {"sensor", "light_chromaticity_x"},
  {"sensor", "light_chromaticity_y"},
  {"sensor", "rtc_test_status"},
  {"sensor", "light_expected_state"},
  {"sensor", "light_actual_state"},
  {"sensor", "light_color_temperature"},
  {"binary_sensor", "light_sensor_available"},
  {"sensor", "water_temperature_f"},
  {"sensor", "water_temperature_k"},
  {"binary_sensor", "water_temp_fault"},
  {"fan", "fans"},
  {"select", "fan_mode"},
  {"number", "fan_manual_percent"},
  {"sensor", "fan_auto_target_percent"},
  {"sensor", "fan_min_pwm_percent"},
  {"binary_sensor", "fan_auto_fallback"},
  {"binary_sensor", "fan1_fault"},
  {"binary_sensor", "fan2_fault"},
  {"binary_sensor", "eeprom_config_valid"},
  {"sensor", "eeprom_boot_count"},
  {"sensor", "eeprom_write_count"},
  {"button", "eeprom_save_config"},
  {"button", "eeprom_reload_config"},
  {"button", "eeprom_defaults"},
  {"switch", "pump_enable"},
  {"binary_sensor", "pump_cutoff_active"},
  {"binary_sensor", "pump_actual_state"},
  {"binary_sensor", "water_sensor_unavailable_warning"},
  {"binary_sensor", "pump_feedback_available"},
  {"binary_sensor", "pump_button_active"},
  {"sensor", "pump_control_status"},
  {"sensor", "pump_last_command"},
  {"sensor", "pump_feedback_latency_ms"},
  {"sensor", "pump_correction_count"},
  {"binary_sensor", "pump_correction_exhausted"},
  {"sensor", "pump_lockout_remaining"},
  {"select", "manual_ir_command"},
  {"button", "manual_ir_send"},
  {"button", "ir_queue_test"},
  {"sensor", "ir_last_command"},
  {"sensor", "ir_send_status"},
  {"sensor", "ir_queue_depth"},
  {"sensor", "ir_queue_overflow_count"},
  {"sensor", "light_rgbw_model"},
  {"binary_sensor", "fade_active"},
  {"sensor", "fade_progress"},
  {"sensor", "fade_status"},
  {"select", "light_mode"},
  {"number", "standalone_day_time_hour"},
  {"number", "standalone_day_time_minute"},
  {"number", "standalone_night_time_hour"},
  {"number", "standalone_night_time_minute"},
  {"select", "standalone_day_preset"},
  {"select", "standalone_night_preset"},
  {"number", "standalone_fade_duration"},
  {"select", "ha_schedule_target_preset"},
  {"number", "ha_schedule_fade_duration"},
  {"button", "ha_schedule_trigger_now"},
  {"sensor", "light_schedule_status"},
  {"binary_sensor", "light_manual_override"}
};
void removeLegacyDiscovery() {
  if (!legacyCleanupPending || !mqtt.isConnected()) return;
  unsigned long now = millis();
  if (now - mqttConnectedMs < LEGACY_CLEANUP_START_DELAY_MS ||
      now - lastLegacyCleanupMs < LEGACY_CLEANUP_INTERVAL_MS) return;
  lastLegacyCleanupMs = now;
  const LegacyEntity& legacy = LEGACY_ENTITIES[legacyCleanupIndex];
  char topic[176];
  snprintf(topic, sizeof(topic), "homeassistant/%s/%s/%s/config",
    legacy.component, AUTOTERRA_HA_UNIQUE_ID, legacy.uniqueId);
  if (!mqtt.publish(topic, "", true)) return;
  legacyCleanupIndex++;
  if (legacyCleanupIndex >= sizeof(LEGACY_ENTITIES) / sizeof(LEGACY_ENTITIES[0])) {
    legacyCleanupPending = false;
  }
}
void configureMeasurement(
    HASensorNumber& sensor, const char* name, const char* objectId,
    const char* unit = nullptr, const char* deviceClass = nullptr) {
  sensor.setName(name);
  sensor.setObjectId(objectId);
  if (unit != nullptr) sensor.setUnitOfMeasurement(unit);
  if (deviceClass != nullptr) sensor.setDeviceClass(deviceClass);
  sensor.setStateClass("measurement");
  sensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);
}
void configureHomeAssistant() {
  device.enableExtendedUniqueIds();
  device.enableSharedAvailability();
  device.enableLastWill();
  device.setName("AutoTerra HA Test");
  device.setManufacturer(AUTOTERRA_HA_MANUFACTURER);
  device.setModel(AUTOTERRA_HA_MODEL);
  device.setSoftwareVersion(SOFTWARE_VERSION);

  pumpRelayCommandSwitch.setName("Pump Test Command");
  pumpRelayCommandSwitch.setObjectId("terrarium_pump_relay_command");
  pumpRelayCommandSwitch.setIcon("mdi:electric-switch");
  pumpRelayCommandSwitch.onCommand(onRelayCommand);
  pumpConnectedSwitch.setName("Pump Connected");
  pumpConnectedSwitch.setObjectId("terrarium_pump_connected");
  pumpConnectedSwitch.setIcon("mdi:water-pump");
  pumpConnectedSwitch.onCommand(onPumpConnectedCommand);
  relayOutputStateSensor.setName("Pump Button Active");
  relayOutputStateSensor.setObjectId("terrarium_pump_relay_output_state");
  relayOutputStateSensor.setIcon("mdi:electric-switch");
  pumpTestStatusSensor.setName("Pump Test Status");
  pumpTestStatusSensor.setObjectId("terrarium_pump_test_status");
  pumpTestStatusSensor.setIcon("mdi:test-tube");
  relayEventSequenceSensor.setName("Relay Event Sequence");
  relayEventSequenceSensor.setObjectId("terrarium_pump_relay_event_sequence");
  relayEventSequenceSensor.setStateClass("total_increasing");
  relayObservationActiveSensor.setName("Relay Observation Active");
  relayObservationActiveSensor.setObjectId("terrarium_pump_relay_observation_active");
  relayLastEdgeSensor.setName("Relay Last Edge");
  relayLastEdgeSensor.setObjectId("terrarium_pump_relay_last_edge");
  relayAutoOffRemainingSensor.setName("Relay Auto-Off Remaining");
  relayAutoOffRemainingSensor.setObjectId("terrarium_pump_relay_auto_off_remaining");
  relayAutoOffRemainingSensor.setUnitOfMeasurement("s");
  relayEventErrorDeltaSensor.setName("Relay Event Error Delta");
  relayEventErrorDeltaSensor.setObjectId("terrarium_pump_relay_event_error_delta");
  pumpFeedbackSwitch.setName("Pump Smart Switch Feedback");
  pumpFeedbackSwitch.setObjectId("terrarium_pump_smart_switch_feedback");
  pumpFeedbackSwitch.setIcon("mdi:water-pump");
  pumpFeedbackSwitch.onCommand(onPumpFeedbackCommand);
  pumpLatencyTestButton.setName("Pump Latency Test");
  pumpLatencyTestButton.setObjectId("terrarium_pump_latency_test");
  pumpLatencyTestButton.setIcon("mdi:timer-play-outline");
  pumpLatencyTestButton.onCommand(onPumpLatencyTestCommand);
  pumpFeedbackRequestSequenceSensor.setName("Pump Feedback Request Sequence");
  pumpFeedbackRequestSequenceSensor.setObjectId("terrarium_pump_feedback_request_sequence");
  pumpFeedbackRequestSequenceSensor.setStateClass("total_increasing");
  pumpFeedbackLatencyLastSensor.setName("Pump Feedback Latency Last");
  pumpFeedbackLatencyLastSensor.setObjectId("terrarium_pump_feedback_latency_last_ms");
  pumpFeedbackLatencyLastSensor.setUnitOfMeasurement("ms");
  pumpFeedbackLatencyMaxSensor.setName("Pump Feedback Latency Maximum");
  pumpFeedbackLatencyMaxSensor.setObjectId("terrarium_pump_feedback_latency_max_ms");
  pumpFeedbackLatencyMaxSensor.setUnitOfMeasurement("ms");
  pumpFeedbackLatencySamplesSensor.setName("Pump Feedback Latency Sample Count");
  pumpFeedbackLatencySamplesSensor.setObjectId("terrarium_pump_feedback_latency_sample_count");
  pumpFeedbackLatencySamplesSensor.setStateClass("total_increasing");
  pumpFeedbackTimeoutCountSensor.setName("Pump Feedback Timeout Count");
  pumpFeedbackTimeoutCountSensor.setObjectId("terrarium_pump_feedback_timeout_count");
  pumpFeedbackTimeoutCountSensor.setStateClass("total_increasing");
  pumpLatencyTestProgressSensor.setName("Pump Latency Test Progress");
  pumpLatencyTestProgressSensor.setObjectId("terrarium_pump_latency_test_progress");

  uptimeSensor.setName("Uptime");
  uptimeSensor.setObjectId("terrarium_uptime");
  uptimeSensor.setIcon("mdi:timer-outline");
  sketchIdentitySensor.setName("Sketch Identity");
  sketchIdentitySensor.setObjectId("terrarium_sketch_identity");
  resetCauseSensor.setName("Reset Cause");
  resetCauseSensor.setObjectId("terrarium_reset_cause");
  lastWatchdogPhaseSensor.setName("Last Watchdog Phase");
  lastWatchdogPhaseSensor.setObjectId("terrarium_last_watchdog_phase");
  bootCountSensor.setName("Boot Count");
  bootCountSensor.setObjectId("terrarium_diagnostic_boot_count");
  bootCountSensor.setStateClass("total_increasing");
  wifiRssiSensor.setName("WiFi RSSI");
  wifiRssiSensor.setObjectId("terrarium_wifi_rssi");
  wifiRssiSensor.setUnitOfMeasurement("dBm");
  wifiRssiSensor.setDeviceClass("signal_strength");
  wifiRssiSensor.setStateClass("measurement");
  wifiRssiSensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);
  wifiDisconnectCountSensor.setName("WiFi Disconnect Count");
  wifiDisconnectCountSensor.setObjectId("terrarium_wifi_disconnect_count");
  wifiDisconnectCountSensor.setStateClass("total_increasing");
  mqttDisconnectCountSensor.setName("MQTT Disconnect Count");
  mqttDisconnectCountSensor.setObjectId("terrarium_mqtt_disconnect_count");
  mqttDisconnectCountSensor.setStateClass("total_increasing");
  mqttRecoveryCountSensor.setName("MQTT Hard Recovery Count");
  mqttRecoveryCountSensor.setObjectId("terrarium_mqtt_recovery_count");
  mqttRecoveryCountSensor.setStateClass("total_increasing");
  i2cBusRecoveryCountSensor.setName("I2C Bus Recovery Count");
  i2cBusRecoveryCountSensor.setObjectId("terrarium_i2c_bus_recovery_count");
  i2cBusRecoveryCountSensor.setStateClass("total_increasing");

  HABinarySensor* availability[] = {
    &tcsAvailableSensor, &shtAvailableSensor, &rtcAvailableSensor, &eepromAvailableSensor
  };
  HASensor* statuses[] = {
    &tcsStatusSensor, &shtStatusSensor, &rtcStatusSensor, &eepromStatusSensor
  };
  HASensorNumber* errors[] = {
    &tcsErrorCountSensor, &shtErrorCountSensor, &rtcErrorCountSensor, &eepromErrorCountSensor
  };
  static const char* const availableNames[] = {
    "TCS34725 Available", "SHT45 Available", "DS3231 Available", "AT24C32 Available"
  };
  static const char* const availableObjectIds[] = {
    "terrarium_tcs_available", "terrarium_sht45_available",
    "terrarium_rtc_available", "terrarium_eeprom_available"
  };
  static const char* const statusNames[] = {
    "TCS34725 Status", "SHT45 Status", "DS3231 Status", "AT24C32 Status"
  };
  static const char* const statusObjectIds[] = {
    "terrarium_tcs_status", "terrarium_sht45_status",
    "terrarium_rtc_status", "terrarium_eeprom_status"
  };
  static const char* const errorNames[] = {
    "TCS34725 I2C Error Count", "SHT45 I2C Error Count",
    "DS3231 I2C Error Count", "AT24C32 I2C Error Count"
  };
  static const char* const errorObjectIds[] = {
    "terrarium_tcs_i2c_error_count", "terrarium_sht45_i2c_error_count",
    "terrarium_rtc_i2c_error_count", "terrarium_eeprom_i2c_error_count"
  };
  for (uint8_t i = 0; i < DEVICE_COUNT; i++) {
    availability[i]->setName(availableNames[i]);
    availability[i]->setObjectId(availableObjectIds[i]);
    availability[i]->setIcon("mdi:chip");
    statuses[i]->setName(statusNames[i]);
    statuses[i]->setObjectId(statusObjectIds[i]);
    statuses[i]->setIcon("mdi:chip");
    errors[i]->setName(errorNames[i]);
    errors[i]->setObjectId(errorObjectIds[i]);
    errors[i]->setStateClass("total_increasing");
  }

  configureMeasurement(rawRedSensor, "TCS Raw Red", "terrarium_tcs_raw_red");
  configureMeasurement(rawGreenSensor, "TCS Raw Green", "terrarium_tcs_raw_green");
  configureMeasurement(rawBlueSensor, "TCS Raw Blue", "terrarium_tcs_raw_blue");
  configureMeasurement(rawClearSensor, "TCS Raw Clear", "terrarium_tcs_raw_clear");
  configureMeasurement(lightLuxSensor, "Light Illuminance", "terrarium_light_lux", "lx", "illuminance");
  configureMeasurement(airTemperatureSensor, "Air Temperature", "terrarium_air_temperature", "\xC2\xB0" "C", "temperature");
  configureMeasurement(airHumiditySensor, "Air Humidity", "terrarium_air_humidity", "%", "humidity");
  rtcTimeSensor.setName("RTC Time");
  rtcTimeSensor.setObjectId("terrarium_rtc_time");
  rtcTimeSensor.setIcon("mdi:clock-outline");
  rtcTimeSensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);
  configureMeasurement(waterTemperatureSensor, "Water Temperature", "terrarium_water_temperature_c", "\xC2\xB0" "C", "temperature");
  ntcStatusSensor.setName("NTC Status");
  ntcStatusSensor.setObjectId("terrarium_water_temp_status");
  waterLevelSensor.setName("Water Level");
  waterLevelSensor.setObjectId("terrarium_water_level");
  waterLevelSensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);
  configureMeasurement(waterFrequencySensor, "Water Level Raw Frequency", "terrarium_water_level_frequency", "Hz");
  waterStatusSensor.setName("Water Level Status");
  waterStatusSensor.setObjectId("terrarium_water_status");
  configureMeasurement(fanPwmSensor, "Fan Effective PWM", "terrarium_fan_pwm_percent", "%");
  configureMeasurement(fan1RpmSensor, "Fan 1 RPM", "terrarium_fan1_rpm", "rpm");
  configureMeasurement(fan2RpmSensor, "Fan 2 RPM", "terrarium_fan2_rpm", "rpm");
  fanStatusSensor.setName("Fan Status");
  fanStatusSensor.setObjectId("terrarium_fan_status");
  safeOutputsStatusSensor.setName("Safe Outputs Status");
  safeOutputsStatusSensor.setObjectId("terrarium_safe_outputs_status");

  mqtt.onConnected([]() {
    device.setAvailability(true);
    pendingIdentityPublish = true;
    pendingFullPublish = true;
    pendingForcePublish = true;
    mqttConnectedMs = millis();
    pumpFeedbackAvailable = false;
    pumpFeedbackRequestSequence++;
    mqttDisconnectedSinceMs = 0;
    mqttWasConnected = true;
  });
  mqtt.onDisconnected([]() {
    if (latencyTestActive) {
      abortLatencyTest("LATENCY_ABORTED_MQTT_LOST");
      requestRelayOff(EVENT_RELAY_OFF_WITH_PUMP);
    }
    if (mqttWasConnected) {
      mqttDisconnectCount++;
      mqttWasConnected = false;
    }
    if (WiFi.status() == WL_CONNECTED && mqttDisconnectedSinceMs == 0) {
      mqttDisconnectedSinceMs = millis();
    }
  });
}
void beginWifiAttempt(unsigned long now) {
  if (!wifiModuleAvailable) return;
  lastWifiAttemptMs = now;
  WiFi.begin(AUTOTERRA_WIFI_SSID, AUTOTERRA_WIFI_PASSWORD);
}
void updateWifi() {
  int status = WiFi.status();
  if (status == WL_NO_MODULE) {
    wifiModuleAvailable = false;
    return;
  }
  if (lastWifiStatus == WL_CONNECTED && status != WL_CONNECTED) {
    wifiDisconnectCount++;
    pendingFullPublish = true;
  }
  lastWifiStatus = status;
  if (status != WL_CONNECTED &&
      (lastWifiAttemptMs == 0 ||
       millis() - lastWifiAttemptMs >= AUTOTERRA_WIFI_RECONNECT_INTERVAL_MS)) {
    beginWifiAttempt(millis());
  }
}
void ensureMqttStarted() {
  if (mqttStarted || WiFi.status() != WL_CONNECTED) return;
  mqttStarted = mqtt.begin(
    AUTOTERRA_MQTT_HOST, AUTOTERRA_MQTT_PORT,
    optionalCredential(AUTOTERRA_MQTT_USERNAME),
    optionalCredential(AUTOTERRA_MQTT_PASSWORD));
  if (mqttStarted && !mqtt.isConnected()) mqttDisconnectedSinceMs = millis();
}
void hardRecoverMqtt() {
  mqtt.disconnect();
  wifiClient.stop();
  mqttStarted = false;
  mqttDisconnectedSinceMs = 0;
  mqttRecoveryCount++;
  pendingFullPublish = true;
}
void updateMqtt() {
  if (WiFi.status() != WL_CONNECTED) {
    mqttDisconnectedSinceMs = 0;
    return;
  }
  ensureMqttStarted();
  if (!mqttStarted) return;
  mqtt.loop();
  if (mqtt.isConnected()) {
    mqttDisconnectedSinceMs = 0;
    mqttWasConnected = true;
    return;
  }
  unsigned long now = millis();
  if (mqttDisconnectedSinceMs == 0) mqttDisconnectedSinceMs = now;
  else if (now - mqttDisconnectedSinceMs >= MQTT_HARD_RECOVERY_MS) hardRecoverMqtt();
}
void otaForcedOff() {
  if (latencyTestActive) abortLatencyTest("LATENCY_ABORTED_OTA");
  pumpCommandTargetOn = false;
  forceButtonLow();
  delay(100);
  setButtonHardware(true);
  delay(PUMP_OFF_PULSE_MS);
  setButtonHardware(false);
  pulseState = PULSE_IDLE;
  pumpFeedbackRequestSequence++;
  copyText(relayLastEdge, sizeof(relayLastEdge), "OTA_OFF_PULSE");
  setPumpStatus("OTA_FORCED_OFF");
}
void onOtaStart() {
  disableWatchdog();
  otaForcedOff();
}
void onOtaError(int, const char*) {
  enableWatchdog();
  feedWatchdog();
}
void beforeOtaApply() {
  otaForcedOff();
  disableWatchdog();
}
void updateOta() {
  if (otaStarted && WiFi.status() != WL_CONNECTED) {
    ArduinoOTA.end();
    otaStarted = false;
  }
  if (!otaStarted && WiFi.status() == WL_CONNECTED) {
    ArduinoOTA.onStart(onOtaStart);
    ArduinoOTA.onError(onOtaError);
    ArduinoOTA.beforeApply(beforeOtaApply);
    ArduinoOTA.begin(
      WiFi.localIP(), AUTOTERRA_OTA_HOSTNAME,
      AUTOTERRA_OTA_PASSWORD, InternalStorage);
    otaStarted = true;
  }
  if (otaStarted) ArduinoOTA.poll();
}
void formatUptime(char* output, size_t size) {
  uint64_t totalMinutes = uptimeMilliseconds / 60000ULL;
  uint64_t hours = totalMinutes / 60ULL;
  uint8_t minutes = static_cast<uint8_t>(totalMinutes % 60ULL);
  char reversedHours[21] = {};
  uint8_t digits = 0;
  do {
    reversedHours[digits++] = static_cast<char>('0' + (hours % 10ULL));
    hours /= 10ULL;
  } while (hours > 0 && digits < sizeof(reversedHours));
  if (static_cast<size_t>(digits) + 4 > size) {
    if (size > 0) output[0] = '\0';
    return;
  }
  size_t index = 0;
  while (digits > 0) output[index++] = reversedHours[--digits];
  output[index++] = ':';
  output[index++] = static_cast<char>('0' + minutes / 10);
  output[index++] = static_cast<char>('0' + minutes % 10);
  output[index] = '\0';
}
unsigned long relayRemainingSeconds() {
  if (!pumpFeedbackKnown || !pumpFeedbackOn || relayOnStartedMs == 0) return 0;
  unsigned long elapsed = millis() - relayOnStartedMs;
  if (elapsed >= RELAY_AUTO_OFF_MS) return 0;
  return (RELAY_AUTO_OFF_MS - elapsed + 999UL) / 1000UL;
}
void refreshSafeOutputStatus() {
  bool safe = digitalRead(PIN_IR_SEND) == LOW &&
    digitalRead(PIN_TCS_LED) == LOW &&
    digitalRead(PIN_FAN_PWM) == HIGH;
  copyText(safeOutputsStatus, sizeof(safeOutputsStatus),
    safe ? "SAFE" : "UNEXPECTED_OUTPUT_STATE");
}
void publishAll(bool force) {
  if (!mqtt.isConnected()) return;
  refreshSafeOutputStatus();
  pumpRelayCommandSwitch.setState(pumpCommandTargetOn, force);
  pumpConnectedSwitch.setState(pumpConnected, force);
  relayOutputStateSensor.setState(relayOn, force);
  if (pumpFeedbackKnown) pumpFeedbackSwitch.setState(pumpFeedbackOn, force);
  pumpTestStatusSensor.setValue(pumpTestStatus);
  relayEventSequenceSensor.setValue(relayEventSequence, force);
  relayObservationActiveSensor.setState(observationActive, force);
  relayLastEdgeSensor.setValue(relayLastEdge);
  relayAutoOffRemainingSensor.setValue(relayRemainingSeconds(), force);
  relayEventErrorDeltaSensor.setValue(relayEventErrorDelta, force);
  pumpFeedbackRequestSequenceSensor.setValue(pumpFeedbackRequestSequence, force);
  pumpFeedbackLatencyLastSensor.setValue(pumpFeedbackLatencyLastMs, force);
  pumpFeedbackLatencyMaxSensor.setValue(pumpFeedbackLatencyMaxMs, force);
  pumpFeedbackLatencySamplesSensor.setValue(pumpFeedbackLatencySampleCount, force);
  pumpFeedbackTimeoutCountSensor.setValue(pumpFeedbackTimeoutCount, force);
  pumpLatencyTestProgressSensor.setValue(latencyTestProgress);

  char uptime[28] = {};
  formatUptime(uptime, sizeof(uptime));
  uptimeSensor.setValue(uptime);
  resetCauseSensor.setValue(resetCause);
  lastWatchdogPhaseSensor.setValue(lastWatchdogPhase);
  bootCountSensor.setValue(bootCount, force);
  if (WiFi.status() == WL_CONNECTED) wifiRssiSensor.setValue(WiFi.RSSI(), force);
  wifiDisconnectCountSensor.setValue(wifiDisconnectCount, force);
  mqttDisconnectCountSensor.setValue(mqttDisconnectCount, force);
  mqttRecoveryCountSensor.setValue(mqttRecoveryCount, force);
  i2cBusRecoveryCountSensor.setValue(i2cBusRecoveryCount, force);

  HABinarySensor* availability[] = {
    &tcsAvailableSensor, &shtAvailableSensor, &rtcAvailableSensor, &eepromAvailableSensor
  };
  HASensor* statuses[] = {
    &tcsStatusSensor, &shtStatusSensor, &rtcStatusSensor, &eepromStatusSensor
  };
  HASensorNumber* errors[] = {
    &tcsErrorCountSensor, &shtErrorCountSensor, &rtcErrorCountSensor, &eepromErrorCountSensor
  };
  for (uint8_t i = 0; i < DEVICE_COUNT; i++) {
    availability[i]->setState(health[i].available, force);
    statuses[i]->setValue(health[i].status);
    errors[i]->setValue(health[i].errors, force);
  }
  unsigned long now = millis();
  if (hasTcsReading && health[DEVICE_TCS].available &&
      now - latestTcsMs <= SENSOR_EXPIRE_SECONDS * 1000UL) {
    rawRedSensor.setValue(latestTcs.red, force);
    rawGreenSensor.setValue(latestTcs.green, force);
    rawBlueSensor.setValue(latestTcs.blue, force);
    rawClearSensor.setValue(latestTcs.clear, force);
    lightLuxSensor.setValue(latestTcs.lux, force);
  }
  if (hasShtReading && health[DEVICE_SHT].available &&
      now - latestShtMs <= SENSOR_EXPIRE_SECONDS * 1000UL) {
    airTemperatureSensor.setValue(latestAirTemperatureC, force);
    airHumiditySensor.setValue(latestHumidity, force);
  }
  if (hasRtcReading && health[DEVICE_RTC].available &&
      now - latestRtcMs <= SENSOR_EXPIRE_SECONDS * 1000UL) {
    rtcTimeSensor.setValue(latestRtcTime);
  }
  if (hasNtcReading && now - latestNtcMs <= SENSOR_EXPIRE_SECONDS * 1000UL) {
    waterTemperatureSensor.setValue(latestWaterTemperatureC, force);
  }
  ntcStatusSensor.setValue(ntcStatus);
  if (hasLiquidReading) {
    waterLevelSensor.setValue(waterLevelName(latestWaterLevel));
    if (latestWaterLevel != LEVEL_UNKNOWN) {
      waterFrequencySensor.setValue(latestWaterFrequencyHz, force);
    }
  }
  waterStatusSensor.setValue(waterStatus);
  fanPwmSensor.setValue(0, force);
  fan1RpmSensor.setValue(latestFan1Rpm, force);
  fan2RpmSensor.setValue(latestFan2Rpm, force);
  fanStatusSensor.setValue(fanStatus);
  safeOutputsStatusSensor.setValue(safeOutputsStatus);
  pendingFullPublish = false;
  lastEventPublishMs = now;
  if (force) lastPublishMs = now;
}
void updatePublishing() {
  if (!mqtt.isConnected()) return;
  unsigned long now = millis();
  removeLegacyDiscovery();
  if (now - mqttConnectedMs < MQTT_POST_CONNECT_PUBLISH_DELAY_MS) return;
  if (pendingIdentityPublish && sketchIdentitySensor.setValue(SKETCH_IDENTITY)) {
    pendingIdentityPublish = false;
  }
  if (pendingWaterUnknown && waterLevelSensor.setValue("UNKNOWN")) {
    pendingWaterUnknown = false;
  }
  if (pendingRecoveredMeasurementPublish &&
      now - lastEventPublishMs >= MQTT_EVENT_PUBLISH_MIN_INTERVAL_MS) {
    bool published = true;
    if (hasNtcReading) {
      published = waterTemperatureSensor.setValue(latestWaterTemperatureC, true) && published;
    }
    published = fan1RpmSensor.setValue(latestFan1Rpm, true) && published;
    published = fan2RpmSensor.setValue(latestFan2Rpm, true) && published;
    if (published) pendingRecoveredMeasurementPublish = false;
    lastEventPublishMs = now;
  }
  bool periodicPublish = now - lastPublishMs >= SENSOR_PUBLISH_INTERVAL_MS;
  bool forcePublish = pendingForcePublish || periodicPublish;
  bool eventPublishDue = pendingFullPublish &&
    now - lastEventPublishMs >= MQTT_EVENT_PUBLISH_MIN_INTERVAL_MS;
  if (forcePublish || eventPublishDue) {
    publishAll(forcePublish);
    if (forcePublish) pendingForcePublish = false;
  }
}
void updateSerial() {
  if (!Serial || millis() - lastSerialMs < SENSOR_PUBLISH_INTERVAL_MS) return;
  lastSerialMs = millis();
  Serial.print(F("STATUS,relay="));
  Serial.print(relayOn ? 1 : 0);
  Serial.print(F(",pump_context="));
  Serial.print(pumpConnected ? 1 : 0);
  Serial.print(F(",event="));
  Serial.print(eventName(currentEvent));
  Serial.print(F(",event_delta="));
  Serial.print(relayEventErrorDelta);
  Serial.print(F(",wifi="));
  Serial.print(WiFi.status());
  Serial.print(F(",mqtt="));
  Serial.println(mqtt.isConnected() ? 1 : 0);
}
void setup() {
  setLoopPhase(PHASE_SETUP);
  configureSafeOutputs();
  resetCause = decodeResetCause();
#if defined(ARDUINO_ARCH_SAMD)
  lastWatchdogPhase = decodeRetainedPhase((PM->RCAUSE.reg & PM_RCAUSE_WDT) != 0);
#endif
  Serial.begin(115200);
  unsigned long serialStarted = millis();
  while (!Serial &&
         millis() - serialStarted < AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS) {}
  if (Serial) {
    Serial.println();
    Serial.println(SKETCH_IDENTITY);
  }
  bootStartedMs = millis();
  lastUptimeTickMs = bootStartedMs;
  analogReadResolution(NTC_ADC_BITS);
  configureLiquidAndFans();
  configureHomeAssistant();
  lastWifiStatus = WiFi.status();
  wifiModuleAvailable = lastWifiStatus != WL_NO_MODULE;
  if (wifiModuleAvailable) beginWifiAttempt(millis());
  enableWatchdog();
  feedWatchdog();
}
void loop() {
  unsigned long now = millis();
  uptimeMilliseconds += static_cast<uint32_t>(now - lastUptimeTickMs);
  lastUptimeTickMs = now;
  feedWatchdog();

  // A smart-switch button pulse must end on local time even if a network or
  // peripheral call would block. During the at-most 600 ms HIGH window, service
  // only the relay state machine and watchdog.
  if (pulseState == PULSE_PRESSING) {
    setLoopPhase(PHASE_RELAY);
    updateRelayRuntime();
    setLoopPhase(PHASE_IDLE);
    feedWatchdog();
    return;
  }

  setLoopPhase(PHASE_WIFI);
  updateWifi();
  setLoopPhase(PHASE_OTA);
  updateOta();
  setLoopPhase(PHASE_MQTT);
  updateMqtt();
  setLoopPhase(PHASE_I2C);
  updateI2cStartup();

  setLoopPhase(PHASE_RELAY);
  updateRelayRuntime();
  if (pulseState == PULSE_PRESSING) {
    setLoopPhase(PHASE_IDLE);
    feedWatchdog();
    return;
  }
  setLoopPhase(PHASE_WATER);
  updateWater();
  setLoopPhase(PHASE_FAN);
  updateFans();
  setLoopPhase(PHASE_TCS);
  updateTcs();
  updateTcsRecovery();
  setLoopPhase(PHASE_SHT);
  updateSht();
  setLoopPhase(PHASE_RTC);
  updateRtc();
  setLoopPhase(PHASE_EEPROM);
  updateEepromRecovery();
  updateSharedBusRecovery();
  setLoopPhase(PHASE_NTC);
  updateNtc();

  setLoopPhase(PHASE_PUBLISH);
  updatePublishing();
  updateSerial();
  setLoopPhase(PHASE_IDLE);
  feedWatchdog();
}
