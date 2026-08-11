#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFiNINA.h>
#include <WiFiUdp.h>
#include <ArduinoOTA.h>
#include <ArduinoHA.h>
#include <Adafruit_TCS34725.h>
#include <SensirionI2cSht4x.h>
#include <RTClib.h>
#include <JC_EEPROM.h>
#include <NTC_Thermistor.h>
#include <math.h>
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

constexpr uint8_t PIN_NTC = A0;
constexpr uint8_t PIN_LIQUID_SENSOR = A1;
constexpr uint8_t PIN_RTC_INT = 2;
constexpr uint8_t PIN_IR_SEND = 3;
constexpr uint8_t PIN_TCS_LED = 4;
constexpr uint8_t PIN_FAN_PWM = 6;
constexpr uint8_t PIN_PUMP_RELAY = 11;
constexpr uint8_t PIN_TCS_INT = A7;

constexpr uint8_t I2C_ADDRESS_TCS34725 = 0x29;
constexpr uint8_t I2C_ADDRESS_SHT45 = 0x44;
constexpr uint8_t I2C_ADDRESS_RTC = 0x68;
constexpr uint8_t I2C_ADDRESS_EEPROM = 0x57;
constexpr uint8_t TCS_COMMAND_AUTO_INCREMENT = 0x20;
constexpr uint8_t TCS_COMMAND_CLEAR_INTERRUPT = 0x66;

constexpr uint8_t HA_ENTITY_COUNT = 25;
constexpr const char* HA_UNIQUE_ID = "autoterra_local_schedule_monitor";
constexpr const char* HA_DEVICE_NAME = "AutoTerra Local Schedule Monitor";
constexpr const char* SKETCH_IDENTITY =
  "17_ha-local-schedule-monitor.ino - 17r3";

constexpr unsigned long I2C_STARTUP_GRACE_MS = 20000UL;
constexpr unsigned long I2C_RETRY_MS = 10000UL;
constexpr unsigned long I2C_ALL_DOWN_RECOVERY_MS = 15000UL;
constexpr unsigned long MQTT_HARD_RECOVERY_MS = 60000UL;
constexpr unsigned long SENSOR_PUBLISH_INTERVAL_MS = 60000UL;
constexpr uint16_t SENSOR_EXPIRE_SECONDS = 150;
constexpr unsigned long SHT45_MEASUREMENT_INTERVAL_MS = 30000UL;
constexpr unsigned long SHT45_RESET_WAIT_MS = 10UL;
constexpr unsigned long NTC_MEASUREMENT_INTERVAL_MS = 60000UL;
constexpr unsigned long LIQUID_MEASUREMENT_WINDOW_MS = 2000UL;
constexpr unsigned long TCS_STALE_TIMEOUT_MS = 2000UL;
constexpr uint8_t TCS_FAILURE_CONFIRMATIONS = 3;
constexpr unsigned long RTC_HEALTH_INTERVAL_MS = 60000UL;

constexpr uint16_t NTP_LOCAL_PORT = 2390;
constexpr uint16_t NTP_SERVER_PORT = 123;
constexpr uint8_t NTP_PACKET_SIZE = 48;
constexpr unsigned long NTP_REQUEST_TIMEOUT_MS = 5000UL;
constexpr unsigned long NTP_RETRY_INTERVAL_MS = 10000UL;
constexpr unsigned long NTP_RESYNC_INTERVAL_MS = 86400000UL;
constexpr uint32_t NTP_TO_UNIX_EPOCH_SECONDS = 2208988800UL;
constexpr uint32_t FIXED_LOCAL_UTC_OFFSET_SECONDS = 7200UL;

constexpr uint16_t IR_ADDRESS = 0x04;
constexpr uint8_t IR_REPEATS = 0;
constexpr uint8_t IR_POWER_COMMAND = 0x40;
constexpr uint8_t IR_SUN_COMMAND = 0x1B;
constexpr unsigned long IR_MIN_INTERVAL_MS = 200UL;
constexpr uint8_t IR_QUEUE_CAPACITY = 6;
constexpr unsigned long LAMP_VERIFY_SETTLE_MS = 3000UL;
constexpr unsigned long LAMP_VERIFY_TIMEOUT_MS = 10000UL;
constexpr uint8_t LAMP_VERIFY_MIN_CHANGE_PERCENT = 20;
constexpr uint16_t LAMP_VERIFY_MIN_CLEAR_DELTA = 100;

constexpr uint8_t NTC_ADC_RESOLUTION_BITS = 10;
constexpr uint16_t NTC_ADC_MAX_COUNT = 1023;
constexpr uint16_t NTC_RAIL_FAULT_COUNT = 5;
constexpr uint8_t NTC_RAW_SAMPLE_COUNT = 20;
constexpr uint8_t NTC_THERMISTOR_READINGS = 10;
constexpr long NTC_THERMISTOR_READING_DELAY_MS = 5;
constexpr double NTC_REFERENCE_RESISTOR_OHM = 8200.0;
constexpr double NTC_NOMINAL_RESISTANCE_OHM = 10000.0;
constexpr double NTC_NOMINAL_TEMPERATURE_C = 25.0;
constexpr double NTC_B_COEFFICIENT = 3950.0;
constexpr float NTC_MIN_PLAUSIBLE_C = -20.0f;
constexpr float NTC_MAX_PLAUSIBLE_C = 80.0f;

constexpr float LEVEL_TOLERANCE_PERCENT = 10.0f;
constexpr uint8_t FILTER_SAMPLE_COUNT = 4;

constexpr uint32_t EEPROM_CONFIG_OFFSET = 0x0000UL;
constexpr uint32_t EEPROM_CONFIG_MAGIC = 0x41544346UL;
constexpr uint16_t EEPROM_CONFIG_VERSION = 3;
constexpr uint8_t DEFAULT_EVENT_1_HOUR = 7;
constexpr uint8_t DEFAULT_EVENT_1_MINUTE = 0;
constexpr uint8_t DEFAULT_EVENT_2_HOUR = 15;
constexpr uint8_t DEFAULT_EVENT_2_MINUTE = 0;
constexpr uint16_t COMPATIBLE_DEFAULT_FADE_SECONDS = 60;

enum SchedulePreset : uint8_t {
  PRESET_P1 = 0, PRESET_P2, PRESET_P3, PRESET_P4,
  PRESET_MOON1, PRESET_MOON2, PRESET_MOON3, PRESET_SUN,
  PRESET_CLOUD1, PRESET_CLOUD2, PRESET_CLOUD3, PRESET_CLOUD4,
  PRESET_STORM1, PRESET_STORM2, PRESET_STORM3, PRESET_CYCLE,
  PRESET_RED, PRESET_LIGHT_BLUE, PRESET_PURPLE, PRESET_WHITE,
  PRESET_YELLOW, PRESET_BLUE, PRESET_OFF, PRESET_COUNT
};

enum PowerState : uint8_t { POWER_UNKNOWN, POWER_ON, POWER_OFF };
enum ActionState : uint8_t {
  ACTION_IDLE,
  ACTION_WAITING_FOR_PROBE_SEND,
  ACTION_WAITING_FOR_PROBE_RESULT,
  ACTION_EXECUTING_TARGET
};
enum NtpState : uint8_t {
  NTP_WAITING_FOR_WIFI, NTP_READY_TO_REQUEST,
  NTP_WAITING_FOR_RESPONSE, NTP_SYNCED
};
enum ShtState : uint8_t {
  SHT_READY_TO_INITIALIZE, SHT_WAITING_AFTER_RESET, SHT_READY
};
enum LiquidLevel : uint8_t {
  LEVEL_NO_LIQUID, LEVEL_1, LEVEL_2, LEVEL_3, LEVEL_4, LEVEL_UNKNOWN
};

struct EepromBlobHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t length;
};

// Keep byte-for-byte compatibility with Test 15 config blob version 3.
struct PersistentConfigBlob {
  EepromBlobHeader header;
  uint8_t fanMode;
  uint8_t manualPercent;
  uint8_t minimumPwmPercent;
  uint8_t pumpEnableRequested;
  uint8_t lightMode;
  uint8_t standaloneDayHour;
  uint8_t standaloneDayMinute;
  uint8_t standaloneNightHour;
  uint8_t standaloneNightMinute;
  uint8_t standaloneDayPreset;
  uint8_t standaloneNightPreset;
  uint16_t standaloneFadeDurationSeconds;
  uint8_t reserved[3];
};

static_assert(sizeof(PersistentConfigBlob) == 28,
              "Test 15 config blob v3 layout changed");

struct TcsReading { uint16_t red, green, blue, clear; };
struct LevelDefinition {
  LiquidLevel level;
  const char* name;
  float nominalFrequencyHz;
};
struct Classification { LiquidLevel level; const char* name; };
struct IrQueueItem { uint8_t command; bool probe; };

constexpr char PRESET_OPTIONS[] =
  "P1;P2;P3;P4;MOON1;MOON2;MOON3;SUN;CLOUD1;CLOUD2;CLOUD3;CLOUD4;"
  "STORM1;STORM2;STORM3;CYCLE;RED;LIGHT_BLUE;PURPLE;WHITE;YELLOW;BLUE;OFF";
constexpr uint8_t PRESET_COMMANDS[] = {
  0x1C, 0x1D, 0x1E, 0x1F, 0x18, 0x19, 0x1A, 0x1B,
  0x14, 0x15, 0x16, 0x17, 0x10, 0x11, 0x12, 0x13,
  0x5C, 0x5D, 0x41, 0x58, 0x59, 0x45
};
static_assert(sizeof(PRESET_COMMANDS) == static_cast<uint8_t>(PRESET_OFF),
              "Preset command table is not aligned with SchedulePreset");
static_assert(sizeof(PRESET_OPTIONS) <= 255,
              "ArduinoHA select options exceed the MQTT state limit");

constexpr LevelDefinition LEVEL_DEFINITIONS[] = {
  {LEVEL_NO_LIQUID, "NO_LIQUID", 20.0f},
  {LEVEL_1, "LEVEL_1", 50.0f},
  {LEVEL_2, "LEVEL_2", 100.0f},
  {LEVEL_3, "LEVEL_3", 200.0f},
  {LEVEL_4, "LEVEL_4", 400.0f}
};

WiFiClient wifiClient;
WiFiUDP ntpUdp;
HADevice device(HA_UNIQUE_ID);
HAMqtt mqtt(wifiClient, device, HA_ENTITY_COUNT);

HANumber event1HourNumber("schedule_event_1_hour");
HANumber event1MinuteNumber("schedule_event_1_minute");
HASelect event1PresetSelect("schedule_event_1_preset");
HANumber event2HourNumber("schedule_event_2_hour");
HANumber event2MinuteNumber("schedule_event_2_minute");
HASelect event2PresetSelect("schedule_event_2_preset");
HASensor scheduleStatusSensor("light_schedule_status");
HASensorNumber airTemperatureSensor("air_temperature", HABaseDeviceType::PrecisionP1);
HASensorNumber airHumiditySensor("air_humidity", HABaseDeviceType::PrecisionP1);
HASensorNumber waterTemperatureSensor("water_temperature_c", HABaseDeviceType::PrecisionP1);
HASensor waterLevelSensor("water_level");
HASensorNumber rawRedSensor("light_raw_red");
HASensorNumber rawGreenSensor("light_raw_green");
HASensorNumber rawBlueSensor("light_raw_blue");
HASensorNumber rawClearSensor("light_raw_clear");
HASensor tcsStatusSensor("tcs_status");
HASensorNumber tcsErrorCountSensor("tcs_i2c_error_count");
HASensor shtStatusSensor("sht45_status");
HASensorNumber shtErrorCountSensor("sht45_i2c_error_count");
HASensor rtcStatusSensor("rtc_status");
HASensorNumber rtcErrorCountSensor("rtc_i2c_error_count");
HASensor eepromStatusSensor("eeprom_status");
HASensorNumber eepromErrorCountSensor("eeprom_i2c_error_count");
HASensor uptimeSensor("uptime");
HASensor sketchIdentitySensor("sketch_identity");

Adafruit_TCS34725 tcs(TCS34725_INTEGRATIONTIME_154MS, TCS34725_GAIN_1X);
RTC_DS3231 rtc;
JC_EEPROM at24c32(JC_EEPROM::kbits_32, 1, 32, I2C_ADDRESS_EEPROM);
SensirionI2cSht4x sht45;
NTC_Thermistor waterThermistor(
  PIN_NTC, NTC_REFERENCE_RESISTOR_OHM, NTC_NOMINAL_RESISTANCE_OHM,
  NTC_NOMINAL_TEMPERATURE_C, NTC_B_COEFFICIENT,
  NTC_THERMISTOR_READINGS, NTC_THERMISTOR_READING_DELAY_MS
);

volatile uint32_t liquidPulseCount = 0;
volatile bool tcsInterruptPending = false;
volatile uint32_t tcsHardwareInterruptCount = 0;
volatile bool rtcInterruptPending = false;

bool wifiModuleAvailable = true;
bool mqttStarted = false;
bool otaStarted = false;
bool i2cInitialized = false;
bool i2cConfigured = false;
bool liquidInterruptAvailable = false;
bool tcsAvailable = false;
bool tcsInterruptAvailable = false;
bool shtAvailable = false;
bool rtcAvailable = false;
bool rtcInterruptAvailable = false;
bool rtcAlarmsConfigured = false;
bool eepromAvailable = false;
bool configurationReady = false;
bool hasTcsReading = false;
bool hasShtReading = false;
bool hasNtcReading = false;
bool hasLiquidReading = false;
bool pendingDiagnosticsPublish = true;
bool pendingSchedulePublish = true;
bool pendingMeasurementsPublish = true;
bool pendingIdentityPublish = true;
bool pendingWaterUnknownPublish = false;

uint8_t event1Hour = DEFAULT_EVENT_1_HOUR;
uint8_t event1Minute = DEFAULT_EVENT_1_MINUTE;
uint8_t event2Hour = DEFAULT_EVENT_2_HOUR;
uint8_t event2Minute = DEFAULT_EVENT_2_MINUTE;
SchedulePreset event1Preset = PRESET_P2;
SchedulePreset event2Preset = PRESET_OFF;
PersistentConfigBlob configBlob = {};

char scheduleStatus[48] = "STARTING";
char tcsStatus[48] = "STARTING";
char shtStatus[48] = "STARTING";
char rtcStatus[48] = "STARTING";
char eepromStatus[48] = "STARTING";
uint32_t tcsI2cErrorCount = 0;
uint32_t shtI2cErrorCount = 0;
uint32_t rtcI2cErrorCount = 0;
uint32_t eepromI2cErrorCount = 0;

TcsReading latestTcsReading = {};
uint32_t tcsReadingSequence = 0;
uint32_t lastTcsInterruptObserved = 0;
unsigned long latestTcsReadingMs = 0;
unsigned long lastTcsHardwareInterruptMs = 0;
unsigned long tcsMonitoringStartedMs = 0;
uint8_t tcsConsecutiveFailures = 0;

ShtState shtState = SHT_READY_TO_INITIALIZE;
float latestAirTemperatureC = 0.0f;
float latestAirHumidity = 0.0f;
float latestWaterTemperatureC = 0.0f;
unsigned long latestShtReadingMs = 0;
unsigned long latestNtcReadingMs = 0;
float liquidFilter[FILTER_SAMPLE_COUNT] = {};
uint8_t liquidFilterCount = 0;
uint8_t liquidFilterIndex = 0;
Classification latestLiquidClassification = {LEVEL_UNKNOWN, "UNKNOWN"};

DateTime alarm1Target;
DateTime alarm2Target;
NtpState ntpState = NTP_WAITING_FOR_WIFI;
uint8_t ntpPacket[NTP_PACKET_SIZE] = {};
bool ntpUdpStarted = false;

IrQueueItem irQueue[IR_QUEUE_CAPACITY] = {};
uint8_t irQueueHead = 0;
uint8_t irQueueTail = 0;
uint8_t irQueueCount = 0;
PowerState commandedPowerState = POWER_UNKNOWN;
ActionState actionState = ACTION_IDLE;
SchedulePreset activeTargetPreset = PRESET_OFF;
uint8_t activeEvent = 0;
PowerState actionFinalPowerState = POWER_UNKNOWN;
uint16_t probeBaselineClear = 0;
uint32_t probeBaselineSequence = 0;
unsigned long probeSentMs = 0;

int lastWifiStatus = WL_IDLE_STATUS;
unsigned long lastWifiAttemptMs = 0;
unsigned long mqttDisconnectedSinceMs = 0;
unsigned long lastI2cAttemptMs = 0;
unsigned long allI2cUnavailableSinceMs = 0;
unsigned long lastI2cBusRecoveryMs = 0;
unsigned long lastTcsRecoveryMs = 0;
unsigned long lastShtAttemptMs = 0;
unsigned long shtResetStartedMs = 0;
unsigned long lastShtMeasurementMs = 0;
unsigned long lastRtcRecoveryMs = 0;
unsigned long lastRtcHealthMs = 0;
unsigned long lastEepromRecoveryMs = 0;
unsigned long lastNtcMeasurementMs = 0;
unsigned long liquidWindowStartedMs = 0;
uint32_t lastLiquidPulseTotal = 0;
unsigned long lastIrSendMs = 0;
unsigned long lastMeasurementPublishMs = 0;
unsigned long lastSerialStatusMs = 0;
unsigned long ntpRequestStartedMs = 0;
unsigned long lastNtpAttemptMs = 0;
unsigned long lastNtpSuccessMs = 0;
unsigned long lastUptimeTickMs = 0;
uint64_t uptimeMilliseconds = 0;

bool configureDailyAlarms();
void setScheduleStatus(const char* status);
void beginScheduleEvent(uint8_t eventNumber, SchedulePreset target);
const char* optionalCredential(const char* value) {
  return value != nullptr && strlen(value) > 0 ? value : nullptr;
}

void formatUptime(char* output, size_t outputSize,
                  uint64_t hours, uint8_t minutes) {
  if (output == nullptr || outputSize < 5) {
    return;
  }
  char reversedHours[21] = {};
  uint8_t digitCount = 0;
  do {
    reversedHours[digitCount++] = static_cast<char>('0' + (hours % 10ULL));
    hours /= 10ULL;
  } while (hours > 0 && digitCount < sizeof(reversedHours));

  size_t required = static_cast<size_t>(digitCount) + 4;
  if (required > outputSize) {
    output[0] = '\0';
    return;
  }
  size_t index = 0;
  while (digitCount > 0) {
    output[index++] = reversedHours[--digitCount];
  }
  output[index++] = ':';
  output[index++] = static_cast<char>('0' + minutes / 10);
  output[index++] = static_cast<char>('0' + minutes % 10);
  output[index] = '\0';
}

void copyStatus(char* target, size_t targetSize, const char* value) {
  if (strcmp(target, value) == 0) {
    return;
  }
  strncpy(target, value, targetSize - 1);
  target[targetSize - 1] = '\0';
  pendingDiagnosticsPublish = true;
  if (Serial) {
    Serial.print(F("STATUS,"));
    Serial.println(value);
  }
}

void setTcsStatus(const char* value) { copyStatus(tcsStatus, sizeof(tcsStatus), value); }
void setShtStatus(const char* value) { copyStatus(shtStatus, sizeof(shtStatus), value); }
void setRtcStatus(const char* value) { copyStatus(rtcStatus, sizeof(rtcStatus), value); }
void setEepromStatus(const char* value) { copyStatus(eepromStatus, sizeof(eepromStatus), value); }

void setScheduleStatus(const char* value) {
  if (strcmp(scheduleStatus, value) == 0) {
    return;
  }
  strncpy(scheduleStatus, value, sizeof(scheduleStatus) - 1);
  scheduleStatus[sizeof(scheduleStatus) - 1] = '\0';
  pendingSchedulePublish = true;
  if (Serial) {
    Serial.print(F("SCHEDULE,status="));
    Serial.println(scheduleStatus);
  }
}

void recordTcsI2cError(const char* status) {
  tcsI2cErrorCount++;
  setTcsStatus(status);
}
void recordShtI2cError(const char* status) {
  shtI2cErrorCount++;
  setShtStatus(status);
}
void recordRtcI2cError(const char* status) {
  rtcI2cErrorCount++;
  setRtcStatus(status);
}
void recordEepromI2cError(const char* status) {
  eepromI2cErrorCount++;
  setEepromStatus(status);
}

void waitForWatchdogSync() {
#if defined(ARDUINO_ARCH_SAMD)
  while (WDT->STATUS.bit.SYNCBUSY) {
  }
#endif
}

void enableWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  GCLK->GENDIV.reg = GCLK_GENDIV_ID(2) | GCLK_GENDIV_DIV(5);
  while (GCLK->STATUS.bit.SYNCBUSY) {
  }
  GCLK->GENCTRL.reg = GCLK_GENCTRL_ID(2) |
    GCLK_GENCTRL_SRC_OSCULP32K | GCLK_GENCTRL_DIVSEL |
    GCLK_GENCTRL_GENEN;
  while (GCLK->STATUS.bit.SYNCBUSY) {
  }
  GCLK->CLKCTRL.reg = GCLK_CLKCTRL_ID_WDT |
    GCLK_CLKCTRL_GEN_GCLK2 | GCLK_CLKCTRL_CLKEN;
  while (GCLK->STATUS.bit.SYNCBUSY) {
  }
  WDT->CTRL.reg = 0;
  waitForWatchdogSync();
  WDT->CONFIG.reg = WDT_CONFIG_PER_16K;
  waitForWatchdogSync();
  WDT->CTRL.reg = WDT_CTRL_ENABLE;
  waitForWatchdogSync();
#endif
}

void disableWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  WDT->CTRL.reg &= ~WDT_CTRL_ENABLE;
  waitForWatchdogSync();
#endif
}

void feedWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  waitForWatchdogSync();
  WDT->CLEAR.reg = WDT_CLEAR_CLEAR_KEY;
  waitForWatchdogSync();
#endif
}

void configureSafeOutputs() {
  digitalWrite(PIN_FAN_PWM, HIGH);
  pinMode(PIN_FAN_PWM, OUTPUT);
  analogWrite(PIN_FAN_PWM, 255);
  digitalWrite(PIN_PUMP_RELAY, LOW);
  pinMode(PIN_PUMP_RELAY, OUTPUT);
  digitalWrite(PIN_TCS_LED, LOW);
  pinMode(PIN_TCS_LED, OUTPUT);
  digitalWrite(PIN_IR_SEND, LOW);
  pinMode(PIN_IR_SEND, OUTPUT);
}

bool pinSupportsExternalInterrupt(uint8_t pin) {
  EExt_Interrupts extInt = g_APinDescription[pin].ulExtInt;
  return extInt != EXTERNAL_INT_NONE && extInt != EXTERNAL_INT_NMI;
}

void liquidPulseIsr() { liquidPulseCount++; }
void tcsDataReadyIsr() {
  tcsInterruptPending = true;
  tcsHardwareInterruptCount++;
}
void rtcAlarmIsr() { rtcInterruptPending = true; }

uint32_t readVolatileCounter(volatile uint32_t& counter) {
  noInterrupts();
  uint32_t value = counter;
  interrupts();
  return value;
}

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
  EExt_Interrupts extInt = g_APinDescription[PIN_TCS_INT].ulExtInt;
  if (extInt != EXTERNAL_INT_NONE && extInt != EXTERNAL_INT_NMI) {
    EIC->INTFLAG.reg = 1UL << static_cast<uint8_t>(extInt);
  }
#endif
  interrupts();
}

bool consumeRtcInterrupt() {
  noInterrupts();
  bool pending = rtcInterruptPending;
  rtcInterruptPending = false;
  interrupts();
  return pending;
}

void clearRtcInterruptFlag() {
  noInterrupts();
  rtcInterruptPending = false;
  interrupts();
}

void clearRtcEicPendingFlag() {
#if defined(ARDUINO_ARCH_SAMD)
  EExt_Interrupts extInt = g_APinDescription[PIN_RTC_INT].ulExtInt;
  if (extInt != EXTERNAL_INT_NONE && extInt != EXTERNAL_INT_NMI) {
    EIC->INTFLAG.reg = 1UL << static_cast<uint8_t>(extInt);
  }
#endif
}

bool recoverAndStartI2cBus() {
  if (i2cInitialized) {
    Wire.end();
    i2cInitialized = false;
  }
  pinMode(PIN_WIRE_SDA, INPUT_PULLUP);
  pinMode(PIN_WIRE_SCL, INPUT_PULLUP);
  delayMicroseconds(10);
  if (digitalRead(PIN_WIRE_SCL) == LOW) {
    return false;
  }
  for (uint8_t pulse = 0;
       pulse < 9 && digitalRead(PIN_WIRE_SDA) == LOW;
       pulse++) {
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
  if (digitalRead(PIN_WIRE_SDA) == LOW || digitalRead(PIN_WIRE_SCL) == LOW) {
    return false;
  }
  Wire.begin();
  i2cInitialized = true;
  return true;
}

bool probeI2cAddress(uint8_t address) {
  if (!i2cInitialized) {
    return false;
  }
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

bool readI2cRegisters(uint8_t address, uint8_t startRegister,
                      uint8_t* data, size_t length) {
  if (!i2cInitialized || data == nullptr || length == 0) {
    return false;
  }
  Wire.beginTransmission(address);
  Wire.write(startRegister);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }
  size_t received = Wire.requestFrom(address, length, true);
  if (received != length) {
    while (Wire.available()) {
      Wire.read();
    }
    return false;
  }
  for (size_t i = 0; i < length; i++) {
    if (!Wire.available()) {
      return false;
    }
    data[i] = static_cast<uint8_t>(Wire.read());
  }
  return true;
}

bool writeTcsRegister(uint8_t registerAddress, uint8_t value) {
  if (!i2cInitialized) {
    return false;
  }
  Wire.beginTransmission(I2C_ADDRESS_TCS34725);
  if (Wire.write(TCS34725_COMMAND_BIT | registerAddress) != 1 ||
      Wire.write(value) != 1) {
    Wire.endTransmission(true);
    return false;
  }
  return Wire.endTransmission(true) == 0;
}

bool clearTcsInterrupt() {
  if (!i2cInitialized) {
    return false;
  }
  Wire.beginTransmission(I2C_ADDRESS_TCS34725);
  if (Wire.write(TCS34725_COMMAND_BIT | TCS_COMMAND_CLEAR_INTERRUPT) != 1) {
    Wire.endTransmission(true);
    return false;
  }
  return Wire.endTransmission(true) == 0;
}

uint8_t bcdToBinary(uint8_t value) { return value - 6 * (value >> 4); }

bool readRtcDateTime(DateTime& value) {
  uint8_t registers[7] = {};
  if (!readI2cRegisters(I2C_ADDRESS_RTC, 0x00, registers, sizeof(registers))) {
    return false;
  }
  uint8_t hour = 0;
  if ((registers[2] & 0x40) != 0) {
    hour = bcdToBinary(registers[2] & 0x1F);
    bool afternoon = (registers[2] & 0x20) != 0;
    if (hour == 12) {
      hour = 0;
    }
    if (afternoon) {
      hour += 12;
    }
  } else {
    hour = bcdToBinary(registers[2] & 0x3F);
  }
  DateTime candidate(
    bcdToBinary(registers[6]) + 2000U,
    bcdToBinary(registers[5] & 0x7F),
    bcdToBinary(registers[4] & 0x3F), hour,
    bcdToBinary(registers[1] & 0x7F),
    bcdToBinary(registers[0] & 0x7F)
  );
  if (!candidate.isValid() || candidate.hour() > 23 ||
      candidate.minute() > 59 || candidate.second() > 59) {
    return false;
  }
  value = candidate;
  return true;
}

float absoluteFloat(float value) { return value < 0.0f ? -value : value; }
float frequencyDeviation(float measured, float nominal) {
  return nominal > 0.0f ? ((measured - nominal) * 100.0f) / nominal : 0.0f;
}

Classification classifyFrequency(float frequency) {
  const LevelDefinition* best = &LEVEL_DEFINITIONS[0];
  float bestDeviation = absoluteFloat(
    frequencyDeviation(frequency, best->nominalFrequencyHz)
  );
  for (uint8_t i = 1;
       i < sizeof(LEVEL_DEFINITIONS) / sizeof(LEVEL_DEFINITIONS[0]);
       i++) {
    float deviation = absoluteFloat(
      frequencyDeviation(frequency, LEVEL_DEFINITIONS[i].nominalFrequencyHz)
    );
    if (deviation < bestDeviation) {
      best = &LEVEL_DEFINITIONS[i];
      bestDeviation = deviation;
    }
  }
  return bestDeviation <= LEVEL_TOLERANCE_PERCENT
    ? Classification{best->level, best->name}
    : Classification{LEVEL_UNKNOWN, "UNKNOWN"};
}

void configureLiquidSensor() {
  pinMode(PIN_LIQUID_SENSOR, INPUT_PULLUP);
  liquidInterruptAvailable = pinSupportsExternalInterrupt(PIN_LIQUID_SENSOR);
  if (liquidInterruptAvailable) {
    attachInterrupt(PIN_LIQUID_SENSOR, liquidPulseIsr, FALLING);
  }
  liquidWindowStartedMs = millis();
  lastLiquidPulseTotal = readVolatileCounter(liquidPulseCount);
}

void updateLiquidSensor() {
  if (!liquidInterruptAvailable) {
    return;
  }
  unsigned long nowMs = millis();
  unsigned long elapsedMs = nowMs - liquidWindowStartedMs;
  if (elapsedMs < LIQUID_MEASUREMENT_WINDOW_MS) {
    return;
  }
  uint32_t total = readVolatileCounter(liquidPulseCount);
  uint32_t pulses = total - lastLiquidPulseTotal;
  float frequency = static_cast<float>(pulses) * 1000.0f / elapsedMs;
  if (pulses == 0) {
    Classification previous = latestLiquidClassification;
    latestLiquidClassification = {LEVEL_UNKNOWN, "UNKNOWN"};
    hasLiquidReading = true;
    liquidFilterCount = 0;
    liquidFilterIndex = 0;
    if (previous.level != LEVEL_UNKNOWN) {
      pendingWaterUnknownPublish = true;
    }
    liquidWindowStartedMs = nowMs;
    lastLiquidPulseTotal = total;
    return;
  }
  liquidFilter[liquidFilterIndex] = frequency;
  liquidFilterIndex = (liquidFilterIndex + 1) % FILTER_SAMPLE_COUNT;
  if (liquidFilterCount < FILTER_SAMPLE_COUNT) {
    liquidFilterCount++;
  }
  float sum = 0.0f;
  for (uint8_t i = 0; i < liquidFilterCount; i++) {
    sum += liquidFilter[i];
  }
  Classification previous = latestLiquidClassification;
  latestLiquidClassification = classifyFrequency(sum / liquidFilterCount);
  hasLiquidReading = true;
  if (latestLiquidClassification.level == LEVEL_UNKNOWN &&
      previous.level != LEVEL_UNKNOWN) {
    pendingWaterUnknownPublish = true;
  }
  liquidWindowStartedMs = nowMs;
  lastLiquidPulseTotal = total;
}

float readAverageNtcRaw() {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < NTC_RAW_SAMPLE_COUNT; i++) {
    sum += static_cast<uint16_t>(analogRead(PIN_NTC));
    delayMicroseconds(250);
  }
  return static_cast<float>(sum) / NTC_RAW_SAMPLE_COUNT;
}

void updateNtcMeasurement() {
  unsigned long nowMs = millis();
  if (lastNtcMeasurementMs != 0 &&
      nowMs - lastNtcMeasurementMs < NTC_MEASUREMENT_INTERVAL_MS) {
    return;
  }
  lastNtcMeasurementMs = nowMs;
  float raw = readAverageNtcRaw();
  if (raw <= NTC_RAIL_FAULT_COUNT ||
      raw >= NTC_ADC_MAX_COUNT - NTC_RAIL_FAULT_COUNT) {
    hasNtcReading = false;
    return;
  }
  float kelvin = static_cast<float>(waterThermistor.readKelvin());
  float celsius = kelvin - 273.15f;
  hasNtcReading = isfinite(kelvin) && kelvin > 0.0f &&
    celsius >= NTC_MIN_PLAUSIBLE_C && celsius <= NTC_MAX_PLAUSIBLE_C;
  if (hasNtcReading) {
    latestWaterTemperatureC = celsius;
    latestNtcReadingMs = nowMs;
  }
}
bool readTcsAtomic(TcsReading& reading, uint8_t& status) {
  uint8_t data[9] = {};
  if (!readI2cRegisters(
        I2C_ADDRESS_TCS34725,
        TCS34725_COMMAND_BIT | TCS_COMMAND_AUTO_INCREMENT | TCS34725_STATUS,
        data,
        sizeof(data))) {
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
  return true;
}

void markTcsUnavailable(const char* status, bool transportFailure) {
  detachInterrupt(digitalPinToInterrupt(PIN_TCS_INT));
  tcsInterruptAvailable = false;
  tcsAvailable = false;
  hasTcsReading = false;
  if (transportFailure) {
    recordTcsI2cError(status);
  } else {
    setTcsStatus(status);
  }
}

bool configureTcsSensor() {
  lastTcsRecoveryMs = millis();
  detachInterrupt(digitalPinToInterrupt(PIN_TCS_INT));
  tcsInterruptAvailable = false;
  clearTcsInterruptFlags();
  noInterrupts();
  tcsHardwareInterruptCount = 0;
  interrupts();
  lastTcsInterruptObserved = 0;
  digitalWrite(PIN_TCS_LED, LOW);

  if (!probeI2cAddress(I2C_ADDRESS_TCS34725)) {
    markTcsUnavailable("ADDRESS_MISSING", true);
    return false;
  }

  uint8_t sensorId = 0;
  if (!readI2cRegisters(
        I2C_ADDRESS_TCS34725,
        TCS34725_COMMAND_BIT | TCS34725_ID,
        &sensorId,
        1)) {
    markTcsUnavailable("ID_READ_ERROR", true);
    return false;
  }
  if (sensorId != 0x44 && sensorId != 0x4D && sensorId != 0x10) {
    markTcsUnavailable("DEVICE_ID_INVALID", false);
    return false;
  }
  if (!pinSupportsExternalInterrupt(PIN_TCS_INT)) {
    markTcsUnavailable("INTERRUPT_UNAVAILABLE", false);
    return false;
  }
  if (!tcs.begin(I2C_ADDRESS_TCS34725, &Wire)) {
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
  uint8_t enableRegister = 0;
  if (!readI2cRegisters(
        I2C_ADDRESS_TCS34725,
        TCS34725_COMMAND_BIT | TCS34725_ENABLE,
        &enableRegister,
        1)) {
    markTcsUnavailable("ENABLE_READ_ERROR", true);
    return false;
  }
  if ((enableRegister & TCS34725_ENABLE_AIEN) == 0) {
    markTcsUnavailable("INTERRUPT_ENABLE_ERROR", false);
    return false;
  }

  pinMode(PIN_TCS_INT, INPUT_PULLUP);
  clearTcsInterruptFlags();
  attachInterrupt(digitalPinToInterrupt(PIN_TCS_INT), tcsDataReadyIsr, FALLING);
  tcsInterruptAvailable = true;
  tcsAvailable = true;
  tcsConsecutiveFailures = 0;
  tcsMonitoringStartedMs = millis();
  lastTcsHardwareInterruptMs = tcsMonitoringStartedMs;
  setTcsStatus("OK");
  return true;
}

void recordTcsCycleFailure(const char* status, bool transportFailure) {
  if (tcsConsecutiveFailures < 255) {
    tcsConsecutiveFailures++;
  }
  if (transportFailure) {
    recordTcsI2cError(status);
  }
  if (tcsConsecutiveFailures >= TCS_FAILURE_CONFIRMATIONS) {
    markTcsUnavailable(status, false);
    lastTcsRecoveryMs = millis();
  }
}

void updateTcsSensor() {
  if (!tcsAvailable || !tcsInterruptAvailable) {
    return;
  }

  uint32_t interruptCount = readVolatileCounter(tcsHardwareInterruptCount);
  if (interruptCount != lastTcsInterruptObserved) {
    lastTcsInterruptObserved = interruptCount;
    lastTcsHardwareInterruptMs = millis();
  }

  if (consumeTcsInterrupt()) {
    TcsReading reading = {};
    uint8_t status = 0;
    if (!readTcsAtomic(reading, status)) {
      recordTcsCycleFailure("SAMPLE_READ_ERROR", true);
      return;
    }
    bool aint = (status & TCS34725_STATUS_AINT) != 0;
    bool avalid = (status & TCS34725_STATUS_AVALID) != 0;
    if (!aint || !avalid) {
      if (!clearTcsInterrupt()) {
        recordTcsCycleFailure("INTERRUPT_CLEAR_ERROR", true);
      } else {
        clearTcsInterruptFlags();
        if (!avalid) {
          recordTcsCycleFailure("SAMPLE_AVALID_MISSING", false);
        } else if (Serial) {
          Serial.println(F("TCS,discarded already-cleared duplicate interrupt"));
        }
      }
      return;
    }
    if (!clearTcsInterrupt()) {
      recordTcsCycleFailure("INTERRUPT_CLEAR_ERROR", true);
      return;
    }
    clearTcsInterruptFlags();

    latestTcsReading = reading;
    latestTcsReadingMs = millis();
    tcsReadingSequence++;
    hasTcsReading = true;
    tcsConsecutiveFailures = 0;
    setTcsStatus("OK");
    return;
  }

  unsigned long nowMs = millis();
  static unsigned long lastStaleCheckMs = 0;
  if (nowMs - tcsMonitoringStartedMs >= TCS_STALE_TIMEOUT_MS &&
      nowMs - lastTcsHardwareInterruptMs >= TCS_STALE_TIMEOUT_MS &&
      nowMs - lastStaleCheckMs >= TCS_STALE_TIMEOUT_MS) {
    lastStaleCheckMs = nowMs;
    uint8_t status = 0;
    if (!readI2cRegisters(
          I2C_ADDRESS_TCS34725,
          TCS34725_COMMAND_BIT | TCS34725_STATUS,
          &status,
          1)) {
      recordTcsCycleFailure("STALE_STATUS_READ_ERROR", true);
    } else if ((status & TCS34725_STATUS_AINT) != 0 &&
               (status & TCS34725_STATUS_AVALID) != 0) {
      noInterrupts();
      tcsInterruptPending = true;
      interrupts();
    } else {
      recordTcsCycleFailure("DATA_STALE", false);
    }
  }
}

void updateTcsRecovery() {
  if (!i2cInitialized || tcsAvailable ||
      millis() - lastTcsRecoveryMs < I2C_RETRY_MS) {
    return;
  }
  setTcsStatus("RECOVERY");
  configureTcsSensor();
}

void startShtInitialization() {
  unsigned long nowMs = millis();
  lastShtAttemptMs = nowMs;
  if (!probeI2cAddress(I2C_ADDRESS_SHT45)) {
    shtAvailable = false;
    hasShtReading = false;
    shtState = SHT_READY_TO_INITIALIZE;
    recordShtI2cError("ADDRESS_MISSING");
    return;
  }

  sht45.begin(Wire, I2C_ADDRESS_SHT45);
  int16_t error = sht45.softReset();
  if (error != 0) {
    shtAvailable = false;
    hasShtReading = false;
    shtState = SHT_READY_TO_INITIALIZE;
    recordShtI2cError("RESET_ERROR");
    return;
  }
  shtResetStartedMs = nowMs;
  shtState = SHT_WAITING_AFTER_RESET;
  setShtStatus("STARTING");
}

void updateShtSensor() {
  unsigned long nowMs = millis();
  if (shtState == SHT_READY_TO_INITIALIZE) {
    if (nowMs - lastShtAttemptMs >= I2C_RETRY_MS) {
      setShtStatus("RECOVERY");
      startShtInitialization();
    }
    return;
  }
  if (shtState == SHT_WAITING_AFTER_RESET) {
    if (nowMs - shtResetStartedMs < SHT45_RESET_WAIT_MS) {
      return;
    }
    uint32_t serialNumber = 0;
    int16_t error = sht45.serialNumber(serialNumber);
    if (error != 0) {
      shtAvailable = false;
      hasShtReading = false;
      shtState = SHT_READY_TO_INITIALIZE;
      lastShtAttemptMs = nowMs;
      recordShtI2cError("SERIAL_READ_ERROR");
      return;
    }
    shtAvailable = true;
    shtState = SHT_READY;
    lastShtMeasurementMs = nowMs - SHT45_MEASUREMENT_INTERVAL_MS;
    setShtStatus("OK");
  }
  if (shtState != SHT_READY ||
      nowMs - lastShtMeasurementMs < SHT45_MEASUREMENT_INTERVAL_MS) {
    return;
  }

  lastShtMeasurementMs = nowMs;
  float temperatureC = 0.0f;
  float humidity = 0.0f;
  int16_t error = sht45.measureHighPrecision(temperatureC, humidity);
  if (error != 0 || !isfinite(temperatureC) || !isfinite(humidity)) {
    shtAvailable = false;
    hasShtReading = false;
    shtState = SHT_READY_TO_INITIALIZE;
    lastShtAttemptMs = nowMs;
    recordShtI2cError(error != 0 ? "MEASUREMENT_ERROR" : "MEASUREMENT_INVALID");
    return;
  }

  latestAirTemperatureC = temperatureC;
  latestAirHumidity = humidity;
  latestShtReadingMs = nowMs;
  hasShtReading = true;
  shtAvailable = true;
  setShtStatus("OK");
}
bool scheduleTimesEqual(uint8_t firstHour, uint8_t firstMinute,
                        uint8_t secondHour, uint8_t secondMinute) {
  return firstHour == secondHour && firstMinute == secondMinute;
}

PersistentConfigBlob makeDefaultConfigBlob() {
  PersistentConfigBlob blob = {};
  blob.header.magic = EEPROM_CONFIG_MAGIC;
  blob.header.version = EEPROM_CONFIG_VERSION;
  blob.header.length = sizeof(PersistentConfigBlob);
  blob.fanMode = 0;
  blob.manualPercent = 0;
  blob.minimumPwmPercent = 10;
  blob.pumpEnableRequested = 0;
  blob.lightMode = 1;
  blob.standaloneDayHour = DEFAULT_EVENT_1_HOUR;
  blob.standaloneDayMinute = DEFAULT_EVENT_1_MINUTE;
  blob.standaloneNightHour = DEFAULT_EVENT_2_HOUR;
  blob.standaloneNightMinute = DEFAULT_EVENT_2_MINUTE;
  blob.standaloneDayPreset = PRESET_P2;
  blob.standaloneNightPreset = PRESET_OFF;
  blob.standaloneFadeDurationSeconds = COMPATIBLE_DEFAULT_FADE_SECONDS;
  return blob;
}

bool configBlobValid(const PersistentConfigBlob& blob) {
  return blob.header.magic == EEPROM_CONFIG_MAGIC &&
    blob.header.version == EEPROM_CONFIG_VERSION &&
    blob.header.length == sizeof(PersistentConfigBlob) &&
    blob.standaloneDayHour <= 23 &&
    blob.standaloneNightHour <= 23 &&
    blob.standaloneDayMinute <= 59 &&
    blob.standaloneNightMinute <= 59 &&
    blob.standaloneDayPreset < PRESET_COUNT &&
    blob.standaloneNightPreset < PRESET_COUNT &&
    !scheduleTimesEqual(
      blob.standaloneDayHour,
      blob.standaloneDayMinute,
      blob.standaloneNightHour,
      blob.standaloneNightMinute
    );
}

void applyScheduleFromBlob(const PersistentConfigBlob& blob) {
  event1Hour = blob.standaloneDayHour;
  event1Minute = blob.standaloneDayMinute;
  event2Hour = blob.standaloneNightHour;
  event2Minute = blob.standaloneNightMinute;
  event1Preset = static_cast<SchedulePreset>(blob.standaloneDayPreset);
  event2Preset = static_cast<SchedulePreset>(blob.standaloneNightPreset);
  pendingSchedulePublish = true;
}

void copyScheduleIntoBlob() {
  configBlob.header.magic = EEPROM_CONFIG_MAGIC;
  configBlob.header.version = EEPROM_CONFIG_VERSION;
  configBlob.header.length = sizeof(PersistentConfigBlob);
  configBlob.lightMode = 1;
  configBlob.standaloneDayHour = event1Hour;
  configBlob.standaloneDayMinute = event1Minute;
  configBlob.standaloneNightHour = event2Hour;
  configBlob.standaloneNightMinute = event2Minute;
  configBlob.standaloneDayPreset = event1Preset;
  configBlob.standaloneNightPreset = event2Preset;
}

bool writeCurrentConfiguration() {
  if (!eepromAvailable) {
    setEepromStatus("ADDRESS_MISSING");
    return false;
  }
  copyScheduleIntoBlob();
  uint8_t error = at24c32.write(
    EEPROM_CONFIG_OFFSET,
    reinterpret_cast<uint8_t*>(&configBlob),
    sizeof(configBlob)
  );
  if (error != 0) {
    eepromAvailable = false;
    recordEepromI2cError("CONFIG_WRITE_ERROR");
    return false;
  }
  setEepromStatus("CONFIG_SAVED");
  return true;
}

void loadConfigurationDefaults(const char* status) {
  configBlob = makeDefaultConfigBlob();
  applyScheduleFromBlob(configBlob);
  configurationReady = true;
  setEepromStatus(status);
}

bool configureEeprom() {
  lastEepromRecoveryMs = millis();
  if (!probeI2cAddress(I2C_ADDRESS_EEPROM)) {
    eepromAvailable = false;
    recordEepromI2cError("ADDRESS_MISSING");
    if (!configurationReady) {
      loadConfigurationDefaults("DEFAULTS_RAM_ONLY");
    }
    return false;
  }
  uint8_t beginError = at24c32.begin(JC_EEPROM::twiClock100kHz);
  if (beginError != 0) {
    eepromAvailable = false;
    recordEepromI2cError("BEGIN_ERROR");
    if (!configurationReady) {
      loadConfigurationDefaults("DEFAULTS_RAM_ONLY");
    }
    return false;
  }

  eepromAvailable = true;
  if (configurationReady) {
    bool saved = writeCurrentConfiguration();
    if (saved) {
      setEepromStatus("RECOVERED_CONFIG_SAVED");
    }
    return saved;
  }

  PersistentConfigBlob stored = {};
  uint8_t readError = at24c32.read(
    EEPROM_CONFIG_OFFSET,
    reinterpret_cast<uint8_t*>(&stored),
    sizeof(stored)
  );
  if (readError != 0) {
    eepromAvailable = false;
    recordEepromI2cError("CONFIG_READ_ERROR");
    loadConfigurationDefaults("DEFAULTS_RAM_ONLY");
    return false;
  }
  if (!configBlobValid(stored)) {
    loadConfigurationDefaults("CONFIG_INVALID_DEFAULTS");
    writeCurrentConfiguration();
    return true;
  }

  configBlob = stored;
  applyScheduleFromBlob(configBlob);
  configurationReady = true;
  setEepromStatus("CONFIG_LOADED");
  return true;
}

void updateEepromRecovery() {
  if (!i2cInitialized || eepromAvailable ||
      millis() - lastEepromRecoveryMs < I2C_RETRY_MS) {
    return;
  }
  setEepromStatus("RECOVERY");
  configureEeprom();
}

DateTime nextDailyAlarm(const DateTime& now, uint8_t hour, uint8_t minute) {
  DateTime target(now.year(), now.month(), now.day(), hour, minute, 0);
  if (target.unixtime() <= now.unixtime()) {
    target = DateTime(target.unixtime() + 86400UL);
  }
  return target;
}

bool attachRtcInterrupt() {
  if (!pinSupportsExternalInterrupt(PIN_RTC_INT)) {
    setRtcStatus("INTERRUPT_UNAVAILABLE");
    return false;
  }
  pinMode(PIN_RTC_INT, INPUT_PULLUP);
  if (digitalRead(PIN_RTC_INT) == LOW) {
    setRtcStatus("INTERRUPT_STUCK_LOW");
    return false;
  }
  clearRtcInterruptFlag();
  clearRtcEicPendingFlag();
  attachInterrupt(digitalPinToInterrupt(PIN_RTC_INT), rtcAlarmIsr, FALLING);
  rtcInterruptAvailable = true;
  return true;
}

bool configureDailyAlarms() {
  detachInterrupt(digitalPinToInterrupt(PIN_RTC_INT));
  rtcInterruptAvailable = false;
  rtcAlarmsConfigured = false;
  clearRtcInterruptFlag();
  clearRtcEicPendingFlag();
  if (!rtcAvailable || !configurationReady) {
    return false;
  }
  if (scheduleTimesEqual(event1Hour, event1Minute, event2Hour, event2Minute)) {
    setScheduleStatus("REJECTED_EQUAL_TIMES");
    return false;
  }

  DateTime now;
  if (!readRtcDateTime(now)) {
    rtcAvailable = false;
    recordRtcI2cError("TIME_READ_ERROR");
    return false;
  }

  rtc.disableAlarm(1);
  rtc.disableAlarm(2);
  rtc.clearAlarm(1);
  rtc.clearAlarm(2);
  rtc.writeSqwPinMode(DS3231_OFF);
  alarm1Target = nextDailyAlarm(now, event1Hour, event1Minute);
  alarm2Target = nextDailyAlarm(now, event2Hour, event2Minute);
  bool alarm1Ok = rtc.setAlarm1(alarm1Target, DS3231_A1_Date);
  bool alarm2Ok = rtc.setAlarm2(alarm2Target, DS3231_A2_Date);
  if (!alarm1Ok || !alarm2Ok) {
    rtc.disableAlarm(1);
    rtc.disableAlarm(2);
    rtc.clearAlarm(1);
    rtc.clearAlarm(2);
    recordRtcI2cError("ALARM_WRITE_ERROR");
    return false;
  }
  if (!attachRtcInterrupt()) {
    return false;
  }

  rtcAlarmsConfigured = true;
  setRtcStatus("WAITING_FOR_ALARMS");
  return true;
}

bool configureRtc() {
  lastRtcRecoveryMs = millis();
  pinMode(PIN_RTC_INT, INPUT_PULLUP);
  detachInterrupt(digitalPinToInterrupt(PIN_RTC_INT));
  rtcInterruptAvailable = false;
  rtcAlarmsConfigured = false;

  if (!probeI2cAddress(I2C_ADDRESS_RTC)) {
    rtcAvailable = false;
    recordRtcI2cError("ADDRESS_MISSING");
    return false;
  }
  if (!rtc.begin(&Wire)) {
    rtcAvailable = false;
    recordRtcI2cError("BEGIN_ERROR");
    return false;
  }
  rtcAvailable = true;
  rtc.disableAlarm(1);
  rtc.disableAlarm(2);
  rtc.clearAlarm(1);
  rtc.clearAlarm(2);
  rtc.writeSqwPinMode(DS3231_OFF);
  if (rtc.lostPower()) {
    setRtcStatus("TIME_INVALID_WAITING_FOR_NTP");
    ntpState = NTP_WAITING_FOR_WIFI;
    return attachRtcInterrupt();
  }
  if (!configureDailyAlarms()) {
    return false;
  }
  return true;
}

void updateRtcRecovery() {
  if (!i2cInitialized || rtcAvailable ||
      millis() - lastRtcRecoveryMs < I2C_RETRY_MS) {
    return;
  }
  setRtcStatus("RECOVERY");
  configureRtc();
}

void updateRtcHealth() {
  if (!rtcAvailable || millis() - lastRtcHealthMs < RTC_HEALTH_INTERVAL_MS) {
    return;
  }
  lastRtcHealthMs = millis();
  DateTime current;
  if (!readRtcDateTime(current)) {
    rtcAvailable = false;
    rtcAlarmsConfigured = false;
    detachInterrupt(digitalPinToInterrupt(PIN_RTC_INT));
    rtcInterruptAvailable = false;
    recordRtcI2cError("HEALTH_READ_ERROR");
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
  ntpState = NTP_WAITING_FOR_RESPONSE;
  setRtcStatus("NTP_REQUEST_SENT");
  return true;
}

bool readNtpResponse(uint32_t& utcEpoch) {
  int packetSize = ntpUdp.parsePacket();
  if (packetSize < NTP_PACKET_SIZE ||
      ntpUdp.read(ntpPacket, sizeof(ntpPacket)) < NTP_PACKET_SIZE) {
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
  if (!rtcAvailable) {
    return;
  }
  unsigned long nowMs = millis();
  if (ntpState == NTP_SYNCED &&
      nowMs - lastNtpSuccessMs < NTP_RESYNC_INTERVAL_MS) {
    return;
  }
  if (ntpState == NTP_SYNCED) {
    ntpState = NTP_READY_TO_REQUEST;
    lastNtpAttemptMs = nowMs - NTP_RETRY_INTERVAL_MS;
  }
  if (WiFi.status() != WL_CONNECTED) {
    if (ntpState == NTP_WAITING_FOR_RESPONSE) {
      stopNtpUdp();
    }
    ntpState = NTP_WAITING_FOR_WIFI;
    return;
  }
  if (ntpState == NTP_WAITING_FOR_WIFI) {
    ntpState = NTP_READY_TO_REQUEST;
    lastNtpAttemptMs = nowMs - NTP_RETRY_INTERVAL_MS;
  }
  if (ntpState == NTP_READY_TO_REQUEST &&
      nowMs - lastNtpAttemptMs >= NTP_RETRY_INTERVAL_MS) {
    lastNtpAttemptMs = nowMs;
    if (!sendNtpRequest()) {
      stopNtpUdp();
      setRtcStatus("NTP_REQUEST_FAILED");
    }
    return;
  }
  if (ntpState != NTP_WAITING_FOR_RESPONSE) {
    return;
  }

  uint32_t utcEpoch = 0;
  if (readNtpResponse(utcEpoch)) {
    DateTime localTime(utcEpoch + FIXED_LOCAL_UTC_OFFSET_SECONDS);
    rtc.adjust(localTime);
    DateTime confirmed;
    if (!readRtcDateTime(confirmed)) {
      stopNtpUdp();
      rtcAvailable = false;
      recordRtcI2cError("NTP_VERIFY_ERROR");
      return;
    }
    stopNtpUdp();
    lastNtpSuccessMs = nowMs;
    ntpState = NTP_SYNCED;
    if (!configureDailyAlarms()) {
      setRtcStatus("NTP_OK_ALARM_ERROR");
    } else {
      setRtcStatus("NTP_SYNCED_WAITING_FOR_ALARMS");
    }
    return;
  }

  if (nowMs - ntpRequestStartedMs >= NTP_REQUEST_TIMEOUT_MS) {
    stopNtpUdp();
    ntpState = NTP_READY_TO_REQUEST;
    setRtcStatus("NTP_TIMEOUT");
  }
}

bool enqueueIr(uint8_t command, bool probe = false) {
  if (irQueueCount >= IR_QUEUE_CAPACITY) {
    setScheduleStatus("IR_QUEUE_FULL");
    return false;
  }
  irQueue[irQueueTail] = {command, probe};
  irQueueTail = (irQueueTail + 1) % IR_QUEUE_CAPACITY;
  irQueueCount++;
  return true;
}

void clearIrQueue() {
  irQueueHead = 0;
  irQueueTail = 0;
  irQueueCount = 0;
}

bool presetIsOff(SchedulePreset preset) {
  return preset == PRESET_OFF;
}

void completeScheduleAction() {
  commandedPowerState = actionFinalPowerState;
  actionState = ACTION_IDLE;
  char status[40] = {};
  snprintf(status, sizeof(status), "EVENT_%u_APPLIED", activeEvent);
  setScheduleStatus(status);
  activeEvent = 0;
}

bool queueKnownTarget(SchedulePreset target) {
  if (commandedPowerState == POWER_UNKNOWN) {
    return false;
  }
  uint8_t needed = 0;
  if (target == PRESET_OFF) {
    needed = commandedPowerState == POWER_ON ? 1 : 0;
    actionFinalPowerState = POWER_OFF;
  } else {
    needed = commandedPowerState == POWER_OFF ? 2 : 1;
    actionFinalPowerState = POWER_ON;
  }
  if (needed > IR_QUEUE_CAPACITY - irQueueCount) {
    setScheduleStatus("IR_QUEUE_FULL");
    actionState = ACTION_IDLE;
    return false;
  }

  actionState = ACTION_EXECUTING_TARGET;
  if (target == PRESET_OFF) {
    if (commandedPowerState == POWER_ON) {
      enqueueIr(IR_POWER_COMMAND);
    }
  } else {
    if (commandedPowerState == POWER_OFF) {
      enqueueIr(IR_POWER_COMMAND);
    }
    enqueueIr(PRESET_COMMANDS[target]);
  }
  if (needed == 0) {
    completeScheduleAction();
  }
  return true;
}

bool queuePowerSunFallback() {
  uint8_t needed = activeTargetPreset == PRESET_OFF ? 3 :
    (activeTargetPreset == PRESET_SUN ? 2 : 3);
  if (needed > IR_QUEUE_CAPACITY - irQueueCount) {
    setScheduleStatus("IR_QUEUE_FULL");
    actionState = ACTION_IDLE;
    return false;
  }

  actionState = ACTION_EXECUTING_TARGET;
  actionFinalPowerState = activeTargetPreset == PRESET_OFF ? POWER_OFF : POWER_ON;
  enqueueIr(IR_POWER_COMMAND);
  enqueueIr(IR_SUN_COMMAND);
  if (activeTargetPreset == PRESET_OFF) {
    enqueueIr(IR_POWER_COMMAND);
  } else if (activeTargetPreset != PRESET_SUN) {
    enqueueIr(PRESET_COMMANDS[activeTargetPreset]);
  }
  setScheduleStatus("POWER_SUN_FALLBACK");
  return true;
}

void beginScheduleEvent(uint8_t eventNumber, SchedulePreset target) {
  if (actionState != ACTION_IDLE || irQueueCount != 0) {
    setScheduleStatus("EVENT_REJECTED_BUSY");
    return;
  }
  activeEvent = eventNumber;
  activeTargetPreset = target;
  if (commandedPowerState != POWER_UNKNOWN) {
    queueKnownTarget(target);
    return;
  }

  unsigned long nowMs = millis();
  bool tcsFresh = tcsAvailable && hasTcsReading &&
    nowMs - latestTcsReadingMs < TCS_STALE_TIMEOUT_MS;
  if (!tcsFresh) {
    queuePowerSunFallback();
    return;
  }

  probeBaselineClear = latestTcsReading.clear;
  probeBaselineSequence = tcsReadingSequence;
  actionState = ACTION_WAITING_FOR_PROBE_SEND;
  if (!enqueueIr(IR_POWER_COMMAND, true)) {
    actionState = ACTION_IDLE;
  } else {
    setScheduleStatus("POWER_PROBE_QUEUED");
  }
}

uint16_t lampVerificationThreshold(uint16_t baselineClear) {
  uint32_t relative =
    (static_cast<uint32_t>(baselineClear) * LAMP_VERIFY_MIN_CHANGE_PERCENT + 99UL) /
    100UL;
  return static_cast<uint16_t>(
    relative > LAMP_VERIFY_MIN_CLEAR_DELTA
      ? relative
      : LAMP_VERIFY_MIN_CLEAR_DELTA
  );
}

void updateProbeResult() {
  if (actionState != ACTION_WAITING_FOR_PROBE_RESULT) {
    return;
  }
  unsigned long nowMs = millis();
  bool settledFreshSample = tcsAvailable && hasTcsReading &&
    tcsReadingSequence != probeBaselineSequence &&
    latestTcsReadingMs >= probeSentMs &&
    latestTcsReadingMs - probeSentMs >= LAMP_VERIFY_SETTLE_MS;
  if (settledFreshSample) {
    int32_t delta = static_cast<int32_t>(latestTcsReading.clear) -
      static_cast<int32_t>(probeBaselineClear);
    int32_t threshold = lampVerificationThreshold(probeBaselineClear);
    if (delta >= threshold) {
      commandedPowerState = POWER_ON;
      setScheduleStatus("POWER_PROBE_DETECTED_ON");
      queueKnownTarget(activeTargetPreset);
      return;
    }
    if (delta <= -threshold) {
      commandedPowerState = POWER_OFF;
      setScheduleStatus("POWER_PROBE_DETECTED_OFF");
      queueKnownTarget(activeTargetPreset);
      return;
    }
  }
  if (!tcsAvailable || nowMs - probeSentMs >= LAMP_VERIFY_TIMEOUT_MS) {
    commandedPowerState = POWER_UNKNOWN;
    queuePowerSunFallback();
  }
}

void updateIrQueue() {
  if (irQueueCount == 0) {
    return;
  }
  unsigned long nowMs = millis();
  if (lastIrSendMs != 0 && nowMs - lastIrSendMs < IR_MIN_INTERVAL_MS) {
    return;
  }

  IrQueueItem item = irQueue[irQueueHead];
  irQueueHead = (irQueueHead + 1) % IR_QUEUE_CAPACITY;
  irQueueCount--;
  lastIrSendMs = nowMs;
  feedWatchdog();
  IrSender.sendNEC(IR_ADDRESS, item.command, IR_REPEATS);
  feedWatchdog();
  digitalWrite(PIN_IR_SEND, LOW);

  if (item.probe) {
    probeSentMs = nowMs;
    actionState = ACTION_WAITING_FOR_PROBE_RESULT;
    setScheduleStatus("POWER_PROBE_WAITING");
  } else if (irQueueCount == 0 && actionState == ACTION_EXECUTING_TARGET) {
    completeScheduleAction();
  }
}

void updateRtcAlarms() {
  if (!rtcAvailable || !rtcInterruptAvailable || !rtcAlarmsConfigured ||
      !consumeRtcInterrupt()) {
    return;
  }
  uint8_t status = 0;
  if (!readI2cRegisters(I2C_ADDRESS_RTC, 0x0F, &status, 1)) {
    rtcAvailable = false;
    rtcAlarmsConfigured = false;
    recordRtcI2cError("ALARM_STATUS_READ_ERROR");
    return;
  }
  bool firstFired = (status & 0x01) != 0;
  bool secondFired = (status & 0x02) != 0;
  if (!firstFired && !secondFired) {
    clearRtcInterruptFlag();
    clearRtcEicPendingFlag();
    if (Serial) {
      Serial.println(F("RTC,interrupt_without_alarm_flag=1"));
    }
    return;
  }

  uint8_t eventNumber;
  SchedulePreset target;
  bool bothFired = firstFired && secondFired;
  if (bothFired) {
    bool firstWasLater = alarm1Target.unixtime() >= alarm2Target.unixtime();
    eventNumber = firstWasLater ? 1 : 2;
    target = firstWasLater ? event1Preset : event2Preset;
  } else if (firstFired) {
    eventNumber = 1;
    target = event1Preset;
  } else {
    eventNumber = 2;
    target = event2Preset;
  }
  rtc.clearAlarm(1);
  rtc.clearAlarm(2);
  if (!configureDailyAlarms()) {
    setRtcStatus("ALARM_REARM_ERROR");
  } else if (bothFired) {
    setRtcStatus("BOTH_ALARMS_MOST_RECENT_SELECTED");
  }
  beginScheduleEvent(eventNumber, target);
}
uint8_t roundedHaNumber(HANumeric number, uint8_t maximum) {
  float requested = number.toFloat();
  if (requested <= 0.0f) {
    return 0;
  }
  uint16_t rounded = static_cast<uint16_t>(requested + 0.5f);
  return static_cast<uint8_t>(rounded > maximum ? maximum : rounded);
}

void publishScheduleControls(bool force) {
  if (!mqtt.isConnected() || !configurationReady) {
    return;
  }
  event1HourNumber.setState(event1Hour, force);
  event1MinuteNumber.setState(event1Minute, force);
  event1PresetSelect.setState(static_cast<int8_t>(event1Preset), force);
  event2HourNumber.setState(event2Hour, force);
  event2MinuteNumber.setState(event2Minute, force);
  event2PresetSelect.setState(static_cast<int8_t>(event2Preset), force);
  scheduleStatusSensor.setValue(scheduleStatus);
  pendingSchedulePublish = false;
}

void applyConfigurationChange() {
  bool alarmOk = !rtcAvailable || configureDailyAlarms();
  bool persisted = writeCurrentConfiguration();
  pendingSchedulePublish = true;
  if (!persisted) {
    setScheduleStatus("CONFIG_APPLIED_RAM_ONLY");
  } else if (!rtcAvailable) {
    setScheduleStatus("CONFIG_SAVED_WAITING_FOR_RTC");
  } else if (!alarmOk) {
    setScheduleStatus("CONFIG_SAVED_ALARM_ERROR");
  } else {
    setScheduleStatus("CONFIG_SAVED");
  }
}

void rejectScheduleChange(const char* status) {
  setScheduleStatus(status);
  pendingSchedulePublish = true;
}

void onScheduleTimeCommand(HANumeric number, HANumber* sender) {
  if (!number.isSet() || !configurationReady) {
    rejectScheduleChange("REJECTED_NOT_READY");
    return;
  }
  uint8_t candidate1Hour = event1Hour;
  uint8_t candidate1Minute = event1Minute;
  uint8_t candidate2Hour = event2Hour;
  uint8_t candidate2Minute = event2Minute;
  if (sender == &event1HourNumber) {
    candidate1Hour = roundedHaNumber(number, 23);
  } else if (sender == &event1MinuteNumber) {
    candidate1Minute = roundedHaNumber(number, 59);
  } else if (sender == &event2HourNumber) {
    candidate2Hour = roundedHaNumber(number, 23);
  } else if (sender == &event2MinuteNumber) {
    candidate2Minute = roundedHaNumber(number, 59);
  } else {
    rejectScheduleChange("REJECTED_UNKNOWN_CONTROL");
    return;
  }
  if (scheduleTimesEqual(
        candidate1Hour,
        candidate1Minute,
        candidate2Hour,
        candidate2Minute)) {
    rejectScheduleChange("REJECTED_EQUAL_TIMES");
    return;
  }
  event1Hour = candidate1Hour;
  event1Minute = candidate1Minute;
  event2Hour = candidate2Hour;
  event2Minute = candidate2Minute;
  applyConfigurationChange();
}

void onSchedulePresetCommand(int8_t index, HASelect* sender) {
  if (!configurationReady) {
    rejectScheduleChange("REJECTED_NOT_READY");
    return;
  }
  if (index < 0 || index >= static_cast<int8_t>(PRESET_COUNT)) {
    rejectScheduleChange("REJECTED_INVALID_PRESET");
    return;
  }
  if (sender == &event1PresetSelect) {
    event1Preset = static_cast<SchedulePreset>(index);
  } else if (sender == &event2PresetSelect) {
    event2Preset = static_cast<SchedulePreset>(index);
  } else {
    rejectScheduleChange("REJECTED_UNKNOWN_CONTROL");
    return;
  }
  applyConfigurationChange();
}

void onMqttConnected() {
  device.setAvailability(true);
  mqttDisconnectedSinceMs = 0;
  pendingIdentityPublish = true;
  pendingSchedulePublish = true;
  pendingDiagnosticsPublish = true;
  pendingMeasurementsPublish = true;
}

void onMqttDisconnected() {
  if (mqttDisconnectedSinceMs == 0 && WiFi.status() == WL_CONNECTED) {
    mqttDisconnectedSinceMs = millis();
  }
}

void onMqttStateChanged(HAMqtt::ConnectionState state) {
  if (Serial) {
    Serial.print(F("MQTT,state="));
    Serial.println(static_cast<int>(state));
  }
}

void configureHomeAssistant() {
  device.enableExtendedUniqueIds();
  device.enableSharedAvailability();
  device.enableLastWill();
  device.setName(HA_DEVICE_NAME);
  device.setManufacturer(AUTOTERRA_HA_MANUFACTURER);
  device.setModel(AUTOTERRA_HA_MODEL);
  device.setSoftwareVersion("17r3");

  HANumber* timeNumbers[] = {
    &event1HourNumber, &event1MinuteNumber,
    &event2HourNumber, &event2MinuteNumber
  };
  const char* timeNames[] = {
    "Schedule Event 1 Hour", "Schedule Event 1 Minute",
    "Schedule Event 2 Hour", "Schedule Event 2 Minute"
  };
  const char* timeObjectIds[] = {
    "local_schedule_event_1_hour", "local_schedule_event_1_minute",
    "local_schedule_event_2_hour", "local_schedule_event_2_minute"
  };
  const uint8_t timeMaximums[] = {23, 59, 23, 59};
  for (uint8_t i = 0; i < 4; i++) {
    timeNumbers[i]->setName(timeNames[i]);
    timeNumbers[i]->setObjectId(timeObjectIds[i]);
    timeNumbers[i]->setIcon("mdi:clock-outline");
    timeNumbers[i]->setMode(HANumber::ModeBox);
    timeNumbers[i]->setMin(0);
    timeNumbers[i]->setMax(timeMaximums[i]);
    timeNumbers[i]->setStep(1);
    timeNumbers[i]->onCommand(onScheduleTimeCommand);
  }

  event1PresetSelect.setName("Schedule Event 1 Preset");
  event1PresetSelect.setObjectId("local_schedule_event_1_preset");
  event1PresetSelect.setIcon("mdi:white-balance-sunny");
  event1PresetSelect.setOptions(PRESET_OPTIONS);
  event1PresetSelect.onCommand(onSchedulePresetCommand);
  event2PresetSelect.setName("Schedule Event 2 Preset");
  event2PresetSelect.setObjectId("local_schedule_event_2_preset");
  event2PresetSelect.setIcon("mdi:weather-night");
  event2PresetSelect.setOptions(PRESET_OPTIONS);
  event2PresetSelect.onCommand(onSchedulePresetCommand);
  scheduleStatusSensor.setName("Light Schedule Status");
  scheduleStatusSensor.setObjectId("local_light_schedule_status");
  scheduleStatusSensor.setIcon("mdi:calendar-clock");

  airTemperatureSensor.setName("Air Temperature");
  airTemperatureSensor.setObjectId("local_air_temperature");
  airTemperatureSensor.setUnitOfMeasurement("\xC2\xB0" "C");
  airTemperatureSensor.setDeviceClass("temperature");
  airTemperatureSensor.setStateClass("measurement");
  airTemperatureSensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);
  airHumiditySensor.setName("Air Humidity");
  airHumiditySensor.setObjectId("local_air_humidity");
  airHumiditySensor.setUnitOfMeasurement("%");
  airHumiditySensor.setDeviceClass("humidity");
  airHumiditySensor.setStateClass("measurement");
  airHumiditySensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);
  waterTemperatureSensor.setName("Water Temperature");
  waterTemperatureSensor.setObjectId("local_water_temperature_c");
  waterTemperatureSensor.setUnitOfMeasurement("\xC2\xB0" "C");
  waterTemperatureSensor.setDeviceClass("temperature");
  waterTemperatureSensor.setStateClass("measurement");
  waterTemperatureSensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);
  waterLevelSensor.setName("Water Level");
  waterLevelSensor.setObjectId("local_water_level");
  waterLevelSensor.setIcon("mdi:waves-arrow-up");
  waterLevelSensor.setExpireAfter(SENSOR_EXPIRE_SECONDS);

  HASensorNumber* rawSensors[] = {
    &rawRedSensor, &rawGreenSensor, &rawBlueSensor, &rawClearSensor
  };
  const char* rawNames[] = {
    "TCS Raw Red", "TCS Raw Green", "TCS Raw Blue", "TCS Raw Clear"
  };
  const char* rawObjectIds[] = {
    "local_tcs_raw_red", "local_tcs_raw_green",
    "local_tcs_raw_blue", "local_tcs_raw_clear"
  };
  for (uint8_t i = 0; i < 4; i++) {
    rawSensors[i]->setName(rawNames[i]);
    rawSensors[i]->setObjectId(rawObjectIds[i]);
    rawSensors[i]->setStateClass("measurement");
    rawSensors[i]->setExpireAfter(SENSOR_EXPIRE_SECONDS);
  }

  HASensor* statusSensors[] = {
    &tcsStatusSensor, &shtStatusSensor, &rtcStatusSensor, &eepromStatusSensor
  };
  const char* statusNames[] = {
    "TCS34725 Status", "SHT45 Status", "DS3231 Status", "AT24C32 Status"
  };
  const char* statusObjectIds[] = {
    "local_tcs_status", "local_sht45_status",
    "local_ds3231_status", "local_at24c32_status"
  };
  HASensorNumber* errorSensors[] = {
    &tcsErrorCountSensor, &shtErrorCountSensor,
    &rtcErrorCountSensor, &eepromErrorCountSensor
  };
  const char* errorNames[] = {
    "TCS34725 I2C Error Count", "SHT45 I2C Error Count",
    "DS3231 I2C Error Count", "AT24C32 I2C Error Count"
  };
  const char* errorObjectIds[] = {
    "local_tcs_i2c_error_count", "local_sht45_i2c_error_count",
    "local_ds3231_i2c_error_count", "local_at24c32_i2c_error_count"
  };
  for (uint8_t i = 0; i < 4; i++) {
    statusSensors[i]->setName(statusNames[i]);
    statusSensors[i]->setObjectId(statusObjectIds[i]);
    statusSensors[i]->setIcon("mdi:chip");
    errorSensors[i]->setName(errorNames[i]);
    errorSensors[i]->setObjectId(errorObjectIds[i]);
    errorSensors[i]->setStateClass("total_increasing");
  }

  uptimeSensor.setName("Uptime");
  uptimeSensor.setObjectId("local_uptime");
  uptimeSensor.setIcon("mdi:timer-outline");
  sketchIdentitySensor.setName("Sketch Identity");
  sketchIdentitySensor.setObjectId("local_sketch_identity");
  sketchIdentitySensor.setIcon("mdi:identifier");

  mqtt.onConnected(onMqttConnected);
  mqtt.onDisconnected(onMqttDisconnected);
  mqtt.onStateChanged(onMqttStateChanged);
}
void beginWifiAttempt(unsigned long nowMs) {
  if (!wifiModuleAvailable) {
    return;
  }
  lastWifiAttemptMs = nowMs;
  WiFi.begin(AUTOTERRA_WIFI_SSID, AUTOTERRA_WIFI_PASSWORD);
}

void updateWifi() {
  if (!wifiModuleAvailable) {
    return;
  }
  unsigned long nowMs = millis();
  int currentStatus = WiFi.status();
  if (currentStatus == WL_NO_MODULE) {
    wifiModuleAvailable = false;
    return;
  }
  if (currentStatus != lastWifiStatus) {
    lastWifiStatus = currentStatus;
    if (Serial) {
      Serial.print(F("WiFi,state="));
      Serial.println(currentStatus);
    }
  }
  if (currentStatus != WL_CONNECTED &&
      (lastWifiAttemptMs == 0 ||
       nowMs - lastWifiAttemptMs >= AUTOTERRA_WIFI_RECONNECT_INTERVAL_MS)) {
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
  if (mqttStarted && !mqtt.isConnected()) {
    mqttDisconnectedSinceMs = millis();
  }
}

void hardRecoverMqtt() {
  mqtt.disconnect();
  wifiClient.stop();
  mqttStarted = false;
  mqttDisconnectedSinceMs = 0;
  if (Serial) {
    Serial.println(F("MQTT,hard_reinitialize=1"));
  }
}

void updateMqtt() {
  if (WiFi.status() != WL_CONNECTED) {
    mqttDisconnectedSinceMs = 0;
    return;
  }
  ensureMqttStarted();
  if (!mqttStarted) {
    return;
  }
  mqtt.loop();
  if (mqtt.isConnected()) {
    mqttDisconnectedSinceMs = 0;
    return;
  }
  unsigned long nowMs = millis();
  if (mqttDisconnectedSinceMs == 0) {
    mqttDisconnectedSinceMs = nowMs;
  } else if (nowMs - mqttDisconnectedSinceMs >= MQTT_HARD_RECOVERY_MS) {
    hardRecoverMqtt();
  }
}

void onOtaStart() {
  disableWatchdog();
}

void onOtaError(int code, const char* message) {
  (void)code;
  (void)message;
  enableWatchdog();
  feedWatchdog();
}

void beforeOtaApply() {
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
      WiFi.localIP(),
      AUTOTERRA_OTA_HOSTNAME,
      AUTOTERRA_OTA_PASSWORD,
      InternalStorage
    );
    otaStarted = true;
  }
  if (otaStarted) {
    ArduinoOTA.poll();
  }
}

void initializeI2cDevices() {
  lastI2cAttemptMs = millis();
  if (!recoverAndStartI2cBus()) {
    setTcsStatus("BUS_START_ERROR");
    setShtStatus("BUS_START_ERROR");
    setRtcStatus("BUS_START_ERROR");
    setEepromStatus("BUS_START_ERROR");
    return;
  }
  i2cConfigured = true;
  configureEeprom();
  configureRtc();
  configureTcsSensor();
  startShtInitialization();
  if (rtcAvailable && configurationReady && !rtcAlarmsConfigured &&
      !rtc.lostPower()) {
    configureDailyAlarms();
  }
}

void updateI2cStartup(unsigned long bootStartedMs) {
  if (i2cConfigured) {
    return;
  }
  bool networkServicesReady = otaStarted && mqttStarted;
  if (networkServicesReady || millis() - bootStartedMs >= I2C_STARTUP_GRACE_MS) {
    initializeI2cDevices();
  }
}

void updateSharedI2cRecovery() {
  if (!i2cConfigured) {
    return;
  }
  bool allUnavailable = !tcsAvailable && !shtAvailable &&
    !rtcAvailable && !eepromAvailable;
  unsigned long nowMs = millis();
  if (!allUnavailable) {
    allI2cUnavailableSinceMs = 0;
    return;
  }
  if (allI2cUnavailableSinceMs == 0) {
    allI2cUnavailableSinceMs = nowMs;
    return;
  }
  if (nowMs - allI2cUnavailableSinceMs < I2C_ALL_DOWN_RECOVERY_MS ||
      nowMs - lastI2cBusRecoveryMs < I2C_ALL_DOWN_RECOVERY_MS) {
    return;
  }

  lastI2cBusRecoveryMs = nowMs;
  detachInterrupt(digitalPinToInterrupt(PIN_TCS_INT));
  detachInterrupt(digitalPinToInterrupt(PIN_RTC_INT));
  tcsInterruptAvailable = false;
  rtcInterruptAvailable = false;
  rtcAlarmsConfigured = false;
  setTcsStatus("BUS_RECOVERY");
  setShtStatus("BUS_RECOVERY");
  setRtcStatus("BUS_RECOVERY");
  setEepromStatus("BUS_RECOVERY");
  initializeI2cDevices();
  allI2cUnavailableSinceMs = 0;
}

void publishDiagnostics(bool force) {
  if (!mqtt.isConnected()) {
    return;
  }
  tcsStatusSensor.setValue(tcsStatus);
  shtStatusSensor.setValue(shtStatus);
  rtcStatusSensor.setValue(rtcStatus);
  eepromStatusSensor.setValue(eepromStatus);
  tcsErrorCountSensor.setValue(tcsI2cErrorCount, force);
  shtErrorCountSensor.setValue(shtI2cErrorCount, force);
  rtcErrorCountSensor.setValue(rtcI2cErrorCount, force);
  eepromErrorCountSensor.setValue(eepromI2cErrorCount, force);
  pendingDiagnosticsPublish = false;
}

void publishMeasurements(bool force) {
  if (!mqtt.isConnected()) {
    return;
  }
  unsigned long nowMs = millis();
  if (hasShtReading && shtAvailable &&
      nowMs - latestShtReadingMs <= SENSOR_EXPIRE_SECONDS * 1000UL) {
    airTemperatureSensor.setValue(latestAirTemperatureC, force);
    airHumiditySensor.setValue(latestAirHumidity, force);
  }
  if (hasNtcReading &&
      nowMs - latestNtcReadingMs <= SENSOR_EXPIRE_SECONDS * 1000UL) {
    waterTemperatureSensor.setValue(latestWaterTemperatureC, force);
  }
  if (hasLiquidReading) {
    waterLevelSensor.setValue(latestLiquidClassification.name);
  }
  if (hasTcsReading && tcsAvailable &&
      nowMs - latestTcsReadingMs <= SENSOR_EXPIRE_SECONDS * 1000UL) {
    rawRedSensor.setValue(latestTcsReading.red, force);
    rawGreenSensor.setValue(latestTcsReading.green, force);
    rawBlueSensor.setValue(latestTcsReading.blue, force);
    rawClearSensor.setValue(latestTcsReading.clear, force);
  }

  uint64_t totalMinutes = uptimeMilliseconds / 60000ULL;
  uint64_t hours = totalMinutes / 60ULL;
  uint8_t minutes = static_cast<uint8_t>(totalMinutes % 60ULL);
  char uptime[28] = {};
  formatUptime(uptime, sizeof(uptime), hours, minutes);
  uptimeSensor.setValue(uptime);
  pendingMeasurementsPublish = false;
  lastMeasurementPublishMs = nowMs;
}

void updatePublishing() {
  if (!mqtt.isConnected()) {
    return;
  }
  if (pendingIdentityPublish) {
    if (sketchIdentitySensor.setValue(SKETCH_IDENTITY)) {
      pendingIdentityPublish = false;
    }
  }
  if (pendingSchedulePublish) {
    publishScheduleControls(true);
  }
  if (pendingDiagnosticsPublish) {
    publishDiagnostics(true);
  }
  if (pendingWaterUnknownPublish) {
    if (waterLevelSensor.setValue("UNKNOWN")) {
      pendingWaterUnknownPublish = false;
    }
  }
  unsigned long nowMs = millis();
  if (pendingMeasurementsPublish ||
      nowMs - lastMeasurementPublishMs >= SENSOR_PUBLISH_INTERVAL_MS) {
    updateNtcMeasurement();
    publishMeasurements(true);
  }
}

void updateSerialStatus() {
  if (!Serial || millis() - lastSerialStatusMs < SENSOR_PUBLISH_INTERVAL_MS) {
    return;
  }
  lastSerialStatusMs = millis();
  Serial.print(F("STATUS,uptime_ms="));
  Serial.print(static_cast<unsigned long>(uptimeMilliseconds));
  Serial.print(F(",wifi="));
  Serial.print(WiFi.status());
  Serial.print(F(",mqtt="));
  Serial.print(mqtt.isConnected() ? F("1") : F("0"));
  Serial.print(F(",water="));
  Serial.print(latestLiquidClassification.name);
  Serial.print(F(",tcs="));
  Serial.print(tcsStatus);
  Serial.print(F(",sht="));
  Serial.print(shtStatus);
  Serial.print(F(",rtc="));
  Serial.print(rtcStatus);
  Serial.print(F(",eeprom="));
  Serial.println(eepromStatus);
}
void setup() {
  configureSafeOutputs();
  Serial.begin(115200);
  unsigned long serialWaitStartedMs = millis();
  while (!Serial &&
         millis() - serialWaitStartedMs < AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS) {
  }
  if (Serial) {
    Serial.println();
    Serial.println(SKETCH_IDENTITY);
  }

  analogReadResolution(NTC_ADC_RESOLUTION_BITS);
  configureLiquidSensor();
  IrSender.begin(PIN_IR_SEND);
  digitalWrite(PIN_IR_SEND, LOW);
  configureHomeAssistant();

  lastUptimeTickMs = millis();
  int initialWifiStatus = WiFi.status();
  wifiModuleAvailable = initialWifiStatus != WL_NO_MODULE;
  lastWifiStatus = initialWifiStatus;
  if (wifiModuleAvailable) {
    beginWifiAttempt(millis());
  }
  enableWatchdog();
  feedWatchdog();
}

void loop() {
  static const unsigned long bootStartedMs = millis();
  unsigned long nowMs = millis();
  uptimeMilliseconds += static_cast<uint32_t>(nowMs - lastUptimeTickMs);
  lastUptimeTickMs = nowMs;
  feedWatchdog();

  updateWifi();
  updateOta();
  updateMqtt();
  updateI2cStartup(bootStartedMs);

  updateLiquidSensor();
  updateTcsSensor();
  updateShtSensor();
  updateRtcAlarms();
  updateIrQueue();
  updateProbeResult();
  updateNtpSync();

  updateTcsRecovery();
  updateRtcRecovery();
  updateEepromRecovery();
  updateRtcHealth();
  updateSharedI2cRecovery();

  updatePublishing();
  updateSerialStatus();
  feedWatchdog();
}
