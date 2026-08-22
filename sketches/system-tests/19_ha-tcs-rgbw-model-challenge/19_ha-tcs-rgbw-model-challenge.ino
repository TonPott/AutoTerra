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
constexpr uint8_t PIN_TCS_LED = 4;
constexpr uint8_t PIN_TCS_INT = A7;
constexpr uint8_t PIN_RTC_INT = 2;
constexpr uint8_t PIN_RTC_32KHZ = 8;
constexpr uint8_t PIN_IR_SEND = 3;
constexpr uint8_t PIN_FAN_PWM = 6;
constexpr uint8_t PIN_FAN1_TACH = 9;
constexpr uint8_t PIN_FAN2_TACH = 10;
constexpr uint8_t PIN_PUMP_RELAY = 11;
constexpr uint8_t I2C_ADDRESS_TCS34725 = 0x29;
constexpr uint8_t I2C_ADDRESS_SHT45 = 0x44;
constexpr uint8_t I2C_ADDRESS_RTC = 0x68;
constexpr uint8_t I2C_ADDRESS_EEPROM = 0x57;
constexpr uint8_t TCS_COMMAND_AUTO_INCREMENT = 0x20;
constexpr uint8_t TCS_COMMAND_CLEAR_INTERRUPT = 0x66;

constexpr unsigned long LIQUID_MEASUREMENT_WINDOW_MS = 2000UL;
constexpr unsigned long SENSOR_PUBLISH_INTERVAL_MS = 10000UL;
constexpr unsigned long CAL_MONITOR_PUBLISH_INTERVAL_MS = 60000UL;
constexpr uint16_t CAL_MONITOR_ENTITY_EXPIRE_SECONDS = 150;
constexpr unsigned long SHT45_MEASUREMENT_INTERVAL_MS = 30000UL;
constexpr unsigned long SHT45_PUBLISH_INTERVAL_MS = 60000UL;
constexpr unsigned long SHT45_RETRY_INTERVAL_MS = 30000UL;
constexpr unsigned long SHT45_RESET_WAIT_MS = 10UL;
constexpr unsigned long I2C_STARTUP_GRACE_MS = 20000UL;
constexpr unsigned long I2C_STARTUP_RETRY_MS = 10000UL;
constexpr unsigned long I2C_ALL_UNAVAILABLE_RECOVERY_MS = 15000UL;
constexpr unsigned long I2C_AFTER_MQTT_GRACE_MS = 5000UL;
constexpr unsigned long TCS_STALE_TIMEOUT_MS = 2000UL;
constexpr unsigned long TCS_INTERRUPT_HEARTBEAT_TIMEOUT_MS = 2000UL;
constexpr unsigned long TCS_RECOVERY_INTERVAL_MS = 10000UL;
constexpr unsigned long TCS_HEALTH_CHECK_INTERVAL_MS = 5000UL;
constexpr unsigned long MQTT_HARD_RECOVERY_MS = 60000UL;
constexpr uint8_t TCS_FAILURE_CONFIRMATIONS = 3;
constexpr unsigned long RTC_RECOVERY_INTERVAL_MS = 10000UL;
constexpr unsigned long EEPROM_RECOVERY_INTERVAL_MS = 10000UL;
constexpr uint16_t SHT45_ENTITY_EXPIRE_SECONDS = 90;
constexpr uint16_t TCS_ENTITY_EXPIRE_SECONDS = 30;
constexpr unsigned long NTC_MEASUREMENT_INTERVAL_MS = 60000UL;
constexpr uint8_t NTC_RAW_SAMPLE_COUNT = 20;
constexpr uint8_t NTC_THERMISTOR_READINGS = 10;
constexpr long NTC_THERMISTOR_READING_DELAY_MS = 5;
constexpr uint16_t NTC_ENTITY_EXPIRE_SECONDS = 150;
constexpr uint8_t NTC_ADC_RESOLUTION_BITS = 10;
constexpr uint16_t NTC_ADC_MAX_COUNT = 1023;
constexpr uint16_t NTC_RAIL_FAULT_COUNT = 5;
constexpr uint8_t HA_ENTITY_COUNT = 59;
constexpr bool VERBOSE_SERIAL_DIAGNOSTICS = false;
constexpr const char* CALIBRATION_HA_UNIQUE_ID =
  "autoterra_tcs_rgbw_model_challenge";
constexpr const char* CALIBRATION_HA_DEVICE_NAME =
  "AutoTerra TCS RGBW Model Challenge";
constexpr const char* SKETCH_IDENTITY =
  "19_ha-tcs-rgbw-model-challenge.ino - 19r3";
constexpr unsigned long FAN_RPM_INTERVAL_MS = 2000UL;
constexpr unsigned long FAN_SPINUP_GRACE_MS = 5000UL;
constexpr uint16_t FAN_RPM_FAULT_THRESHOLD = 100;
constexpr uint8_t FAN_PULSES_PER_REVOLUTION = 2;
constexpr uint8_t FAN_DEFAULT_PERCENT = 30;
constexpr uint8_t FAN_MIN_EFFECTIVE_PERCENT = 10;
constexpr uint8_t FAN_AUTO_FALLBACK_PERCENT = 50;
constexpr uint8_t FAN1_MIN_EXPECTED_PERCENT = 7;
constexpr uint8_t FAN2_MIN_EXPECTED_PERCENT = 9;
constexpr float NTC_MIN_PLAUSIBLE_C = -20.0f;
constexpr float NTC_MAX_PLAUSIBLE_C = 80.0f;
constexpr double NTC_REFERENCE_RESISTOR_OHM = 8200.0;
constexpr double NTC_NOMINAL_RESISTANCE_OHM = 10000.0;
constexpr double NTC_NOMINAL_TEMPERATURE_C = 25.0;
constexpr double NTC_B_COEFFICIENT = 3950.0;
constexpr bool PUMP_RELAY_ACTIVE_HIGH = true;
constexpr uint8_t PUMP_RELAY_ON_LEVEL = PUMP_RELAY_ACTIVE_HIGH ? HIGH : LOW;
constexpr uint8_t PUMP_RELAY_OFF_LEVEL = PUMP_RELAY_ACTIVE_HIGH ? LOW : HIGH;
constexpr unsigned long PUMP_CUTOFF_LOCKOUT_MS = 20000UL;
constexpr float PUMP_SENSOR_MIN_SIGNAL_HZ = 1.0f;
constexpr unsigned long PUMP_UNCLASSIFIED_GRACE_MS =
  3UL * LIQUID_MEASUREMENT_WINDOW_MS;
constexpr uint8_t SHT45_ADDRESS = SHT45_I2C_ADDR_44;
constexpr uint32_t WATCHDOG_BREADCRUMB_MAGIC = 0xA57E0000UL;

enum LoopPhase : uint8_t {
  LOOP_PHASE_IDLE = 0,
  LOOP_PHASE_SETUP,
  LOOP_PHASE_WIFI,
  LOOP_PHASE_OTA,
  LOOP_PHASE_MQTT,
  LOOP_PHASE_I2C,
  LOOP_PHASE_SENSORS,
  LOOP_PHASE_RTC,
  LOOP_PHASE_CALIBRATION,
  LOOP_PHASE_PUBLISH
};

struct RetainedLoopPhaseWords {
  uint32_t word;
  uint32_t inverseWord;
};

volatile RetainedLoopPhaseWords retainedLoopPhaseWords
  __attribute__((section(".noinit")));

struct FanCurvePoint {
  float input;
  uint8_t percent;
};

enum LightMode : uint8_t {
  LIGHT_MODE_MANUAL = 0,
  LIGHT_MODE_STANDALONE,
  LIGHT_MODE_HA_SCHEDULE
};

enum SchedulePreset : uint8_t {
  SCHEDULE_PRESET_P1 = 0,
  SCHEDULE_PRESET_P2,
  SCHEDULE_PRESET_P3,
  SCHEDULE_PRESET_P4,
  SCHEDULE_PRESET_MOON1,
  SCHEDULE_PRESET_MOON2,
  SCHEDULE_PRESET_MOON3,
  SCHEDULE_PRESET_SUN,
  SCHEDULE_PRESET_CLOUD1,
  SCHEDULE_PRESET_CLOUD2,
  SCHEDULE_PRESET_CLOUD3,
  SCHEDULE_PRESET_CLOUD4,
  SCHEDULE_PRESET_STORM1,
  SCHEDULE_PRESET_STORM2,
  SCHEDULE_PRESET_STORM3,
  SCHEDULE_PRESET_CYCLE,
  SCHEDULE_PRESET_RED,
  SCHEDULE_PRESET_LIGHT_BLUE,
  SCHEDULE_PRESET_PURPLE,
  SCHEDULE_PRESET_WHITE,
  SCHEDULE_PRESET_YELLOW,
  SCHEDULE_PRESET_BLUE,
  SCHEDULE_PRESET_OFF,
  SCHEDULE_PRESET_COUNT
};

constexpr FanCurvePoint FAN_TEMPERATURE_CURVE[] = {
  { 22.0f, 0 },
  { 28.0f, 30 },
  { 32.0f, 50 },
  { 35.0f, 70 }
};

constexpr FanCurvePoint FAN_HUMIDITY_CURVE[] = {
  { 75.0f, 0 },
  { 85.0f, 20 },
  { 90.0f, 50 },
  { 98.0f, 80 }
};

struct EepromBlobHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t length;
};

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

struct PersistentRuntimeBlob {
  EepromBlobHeader header;
  uint32_t bootCount;
  uint8_t reserved[8];
};
constexpr uint32_t EEPROM_CONFIG_OFFSET = 0x0000UL;
constexpr uint32_t EEPROM_RUNTIME_OFFSET = 0x0100UL;
constexpr uint32_t EEPROM_CONFIG_MAGIC = 0x41544346UL;
constexpr uint32_t EEPROM_RUNTIME_MAGIC = 0x41545254UL;
constexpr uint16_t EEPROM_CONFIG_VERSION = 3;
constexpr uint16_t EEPROM_RUNTIME_VERSION = 2;
constexpr uint32_t AT24C32_SIZE_BYTES = 4096UL;
constexpr uint16_t NTP_LOCAL_PORT = 2390;
constexpr uint16_t NTP_SERVER_PORT = 123;
constexpr uint8_t NTP_PACKET_SIZE = 48;
constexpr unsigned long NTP_REQUEST_TIMEOUT_MS = 5000UL;
constexpr unsigned long NTP_RETRY_INTERVAL_MS = 10000UL;
constexpr unsigned long NTP_RESYNC_INTERVAL_MS = 86400000UL;
constexpr uint32_t NTP_TO_UNIX_EPOCH_SECONDS = 2208988800UL;
constexpr uint32_t TEST_LOCAL_UTC_OFFSET_SECONDS = 7200UL;
constexpr uint8_t STANDALONE_DEFAULT_DAY_HOUR = 7;
constexpr uint8_t STANDALONE_DEFAULT_DAY_MINUTE = 0;
constexpr uint8_t STANDALONE_DEFAULT_NIGHT_HOUR = 15;
constexpr uint8_t STANDALONE_DEFAULT_NIGHT_MINUTE = 0;
constexpr uint16_t STANDALONE_DEFAULT_FADE_SECONDS = 60;
constexpr uint16_t IR_TOGGLE_ADDRESS = 0x04;
constexpr uint8_t IR_TOGGLE_COMMAND = 0x40;
constexpr uint8_t IR_TOGGLE_REPEATS = 0;
constexpr unsigned long IR_COMMAND_MIN_INTERVAL_MS = 200UL;
constexpr uint8_t IR_QUEUE_CAPACITY = 16;
constexpr uint16_t FADE_DEFAULT_DURATION_SECONDS = 20;
constexpr uint16_t FADE_MAX_DURATION_SECONDS = 600;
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
  IR_ACTION_EXPECT_OFF,
  IR_ACTION_DETECT_TOGGLE
};

enum FadeCommandKind : uint8_t {
  FADE_COMMAND_NONE,
  FADE_COMMAND_STEP,
  FADE_COMMAND_POWER_ON,
  FADE_COMMAND_POWER_OFF,
  FADE_COMMAND_SCHEDULE_DIRECT
};

enum CommandedPowerState : uint8_t {
  COMMANDED_POWER_UNKNOWN,
  COMMANDED_POWER_ON,
  COMMANDED_POWER_OFF
};

enum FadePhase : uint8_t {
  FADE_PHASE_IDLE,
  FADE_PHASE_RUNNING,
  FADE_PHASE_POWERING_ON,
  FADE_PHASE_POWERING_OFF
};

enum IrCommandIndex : uint8_t {
  IR_COMMAND_POWER_TOGGLE = 0,
  IR_COMMAND_START_PAUSE,
  IR_COMMAND_RED_MINUS,
  IR_COMMAND_RED_PLUS,
  IR_COMMAND_GREEN_MINUS,
  IR_COMMAND_GREEN_PLUS,
  IR_COMMAND_BLUE_MINUS,
  IR_COMMAND_BLUE_PLUS,
  IR_COMMAND_WHITE_MINUS,
  IR_COMMAND_WHITE_PLUS,
  IR_COMMAND_USER_PRESET_1,
  IR_COMMAND_USER_PRESET_2,
  IR_COMMAND_USER_PRESET_3,
  IR_COMMAND_USER_PRESET_4,
  IR_COMMAND_MOON_LOW,
  IR_COMMAND_MOON_HALF,
  IR_COMMAND_MOON_HIGH,
  IR_COMMAND_SUNRISE_SUNSET,
  IR_COMMAND_CLOUDS_LIGHT,
  IR_COMMAND_CLOUDS_MEDIUM,
  IR_COMMAND_CLOUDS_HEAVY,
  IR_COMMAND_CLOUDS_MAX,
  IR_COMMAND_THUNDER_STRONG,
  IR_COMMAND_THUNDER_LIGHT,
  IR_COMMAND_THUNDER_SUNNY,
  IR_COMMAND_COLOR_CYCLE,
  IR_COMMAND_COLOR_RED,
  IR_COMMAND_COLOR_LIGHT_BLUE,
  IR_COMMAND_COLOR_PURPLE,
  IR_COMMAND_COLOR_WHITE,
  IR_COMMAND_COLOR_YELLOW,
  IR_COMMAND_COLOR_BLUE,
  IR_COMMAND_COUNT
};

struct IrCommandDefinition {
  const char* name;
  uint8_t command;
};

struct QueuedIrCommand {
  uint8_t commandIndex;
  PendingIrAction expectedAction;
  FadeCommandKind fadeCommandKind;
};

struct RgbwState {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
  uint8_t white;
};

struct CalTarget;

constexpr IrCommandDefinition IR_COMMANDS[] = {
  {"POWER_TOGGLE", 0x40},
  {"START_PAUSE", 0x44},
  {"RED_MINUS", 0x50},
  {"RED_PLUS", 0x54},
  {"GREEN_MINUS", 0x51},
  {"GREEN_PLUS", 0x55},
  {"BLUE_MINUS", 0x4D},
  {"BLUE_PLUS", 0x49},
  {"WHITE_MINUS", 0x4C},
  {"WHITE_PLUS", 0x48},
  {"USER_PRESET_1", 0x1C},
  {"USER_PRESET_2", 0x1D},
  {"USER_PRESET_3", 0x1E},
  {"USER_PRESET_4", 0x1F},
  {"MOON_LOW", 0x18},
  {"MOON_HALF", 0x19},
  {"MOON_HIGH", 0x1A},
  {"SUNRISE_SUNSET", 0x1B},
  {"CLOUDS_LIGHT", 0x14},
  {"CLOUDS_MEDIUM", 0x15},
  {"CLOUDS_HEAVY", 0x16},
  {"CLOUDS_MAX", 0x17},
  {"THUNDER_STRONG", 0x10},
  {"THUNDER_LIGHT", 0x11},
  {"THUNDER_SUNNY", 0x12},
  {"COLOR_CYCLE", 0x13},
  {"COLOR_RED", 0x5C},
  {"COLOR_LIGHT_BLUE", 0x5D},
  {"COLOR_PURPLE", 0x41},
  {"COLOR_WHITE", 0x58},
  {"COLOR_YELLOW", 0x59},
  {"COLOR_BLUE", 0x45}
};

constexpr char IR_COMMAND_OPTIONS[] =
  "POWER;START_PAUSE;R-;R+;G-;G+;B-;B+;W-;W+;P1;P2;P3;P4;"
  "MOON1;MOON2;MOON3;SUN;CLOUD1;CLOUD2;CLOUD3;CLOUD4;"
  "STORM1;STORM2;STORM3;CYCLE;RED;LIGHT_BLUE;PURPLE;WHITE;YELLOW;BLUE";

constexpr char LIGHT_MODE_OPTIONS[] = "MANUAL;STANDALONE;HA_SCHEDULE";
constexpr char SCHEDULE_PRESET_OPTIONS[] =
  "P1;P2;P3;P4;MOON1;MOON2;MOON3;SUN;CLOUD1;CLOUD2;CLOUD3;CLOUD4;"
  "STORM1;STORM2;STORM3;CYCLE;RED;LIGHT_BLUE;PURPLE;WHITE;YELLOW;BLUE;OFF";

constexpr uint8_t IR_QUEUE_TEST_SEQUENCE[] = {
  IR_COMMAND_COLOR_WHITE,
  IR_COMMAND_RED_PLUS,
  IR_COMMAND_RED_PLUS,
  IR_COMMAND_RED_PLUS,
  IR_COMMAND_RED_MINUS,
  IR_COMMAND_RED_MINUS,
  IR_COMMAND_RED_MINUS
};

static_assert(
  sizeof(IR_COMMANDS) / sizeof(IR_COMMANDS[0]) == IR_COMMAND_COUNT,
  "IR command table and index enum must remain aligned"
);
static_assert(
  sizeof(IR_COMMAND_OPTIONS) <= 255,
  "ArduinoHA 2.1.0 HASelect options must fit its uint8_t parser"
);
static_assert(
  sizeof(SCHEDULE_PRESET_OPTIONS) <= 255,
  "Schedule preset options must fit ArduinoHA's uint8_t parser"
);

enum Sht45InitState {
  SHT45_READY_TO_INITIALIZE,
  SHT45_WAITING_AFTER_RESET,
  SHT45_READY
};

enum FanMode : uint8_t {
  FAN_MODE_AUTO = 0,
  FAN_MODE_MANUAL = 1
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
HADevice device(CALIBRATION_HA_UNIQUE_ID);

// Most Test 15 entities stay internal through null IDs. The four selected
// environmental monitoring entities are registered explicitly after HAMqtt.
HASensorNumber waterLevelMmSensor(nullptr, HABaseDeviceType::PrecisionP1);
HABinarySensor waterLevelValidSensor(nullptr);
HASensorNumber lightRedPercentSensor(nullptr, HABaseDeviceType::PrecisionP1);
HASensorNumber lightGreenPercentSensor(nullptr, HABaseDeviceType::PrecisionP1);
HASensorNumber lightBluePercentSensor(nullptr, HABaseDeviceType::PrecisionP1);
HASensorNumber lightChromaticityXSensor(nullptr, HABaseDeviceType::PrecisionP3);
HASensorNumber lightChromaticityYSensor(nullptr, HABaseDeviceType::PrecisionP3);
HASensor rtcStatusSensor(nullptr);
HABinarySensor rtcAvailableSensor(nullptr);
HASensor lampExpectedStateSensor(nullptr);
HASensor lampActualStateSensor(nullptr);
HASensorNumber lightColorTemperatureSensor(nullptr);
HABinarySensor lightSensorAvailableSensor(nullptr);


HABinarySensor sht45AvailableSensor(nullptr);
HASensor sht45StatusSensor(nullptr);

HASensorNumber waterTemperatureFSensor(nullptr, HABaseDeviceType::PrecisionP1);
HASensorNumber waterTemperatureKSensor(nullptr, HABaseDeviceType::PrecisionP1);
HABinarySensor waterTempFaultSensor(nullptr);
HASensor waterTempStatusSensor(nullptr);
HAFan fans(nullptr, HAFan::SpeedsFeature);
HASelect fanModeSelect(nullptr);
HANumber fanManualPercentNumber(nullptr);
HASensorNumber fanPwmPercentSensor(nullptr);
HASensorNumber fan1RpmSensor(nullptr);
HASensorNumber fan2RpmSensor(nullptr);
HASensorNumber fanAutoTargetPercentSensor(nullptr);
HABinarySensor fanAutoFallbackSensor(nullptr);
HABinarySensor fan1FaultSensor(nullptr);
HABinarySensor fan2FaultSensor(nullptr);
HABinarySensor eepromAvailableSensor(nullptr);
HABinarySensor eepromConfigValidSensor(nullptr);
HASensor eepromStatusSensor(nullptr);
HASensorNumber eepromWriteCountSensor(nullptr);

HAButton eepromReloadConfigButton(nullptr);
HAButton eepromDefaultsButton(nullptr);
HASwitch pumpEnableSwitch(nullptr);
HABinarySensor pumpCutoffActiveSensor(nullptr);
HABinarySensor pumpActualStateSensor(nullptr);
HABinarySensor waterSensorUnavailableWarningSensor(nullptr);
HASelect manualIrCommandSelect(nullptr);
HAButton manualIrSendButton(nullptr);
HAButton irQueueTestButton(nullptr);
HASensor irLastCommandSensor(nullptr);
HASensor irSendStatusSensor(nullptr);
HASensorNumber irQueueDepthSensor(nullptr);
HASensorNumber irQueueOverflowCountSensor(nullptr);
HASensor lightRgbwModelSensor(nullptr);
HABinarySensor fadeActiveSensor(nullptr);
HASensorNumber fadeProgressSensor(nullptr);
HASensor fadeStatusSensor(nullptr);
HASelect lightModeSelect(nullptr);
HANumber standaloneDayHourNumber(nullptr);
HANumber standaloneDayMinuteNumber(nullptr);
HANumber standaloneNightHourNumber(nullptr);
HANumber standaloneNightMinuteNumber(nullptr);
HASelect standaloneDayPresetSelect(nullptr);
HASelect standaloneNightPresetSelect(nullptr);
HANumber standaloneFadeDurationNumber(nullptr);
HASelect haScheduleTargetPresetSelect(nullptr);
HANumber haScheduleFadeDurationNumber(nullptr);
HAButton haScheduleTriggerNowButton(nullptr);
HASensor lightScheduleStatusSensor(nullptr);
HABinarySensor lightManualOverrideSensor(nullptr);

HAMqtt mqtt(wifiClient, device, HA_ENTITY_COUNT);
HASensor waterLevelSensor("monitor_water_level");
HASensorNumber airTemperatureSensor(
  "monitor_air_temperature", HABaseDeviceType::PrecisionP1
);
HASensorNumber airHumiditySensor(
  "monitor_air_humidity", HABaseDeviceType::PrecisionP1
);
HASensorNumber waterTemperatureCSensor(
  "monitor_water_temperature_c", HABaseDeviceType::PrecisionP1
);
HASensor calibrationRtcStatusSensor("cal_rtc_status");

HABinarySensor calibrationTcsAvailableSensor("cal_tcs_available");
HASwitch calibrationArmSwitch("cal_arm");
HAButton calibrationStartButton("cal_start_now");
HABinarySensor calibrationActiveSensor("cal_active");
HASensor calibrationStatusSensor("cal_status");
HASensor calibrationRoomRequestSensor("cal_room_light_request_state");
HASwitch calibrationRoomAckSwitch("cal_room_light_ack");

HASensorNumber lightLuxSensor("light_lux");
HASensor sketchIdentitySensor("sketch_identity");
HASensor calibrationPhaseSensor("cal_phase");
HASensor calibrationTargetKindSensor("cal_target_kind");
HABinarySensor calibrationTargetPowerSensor("cal_target_power");
HASensorNumber calibrationTargetRedSensor("cal_target_red");
HASensorNumber calibrationTargetGreenSensor("cal_target_green");
HASensorNumber calibrationTargetBlueSensor("cal_target_blue");
HASensorNumber calibrationTargetWhiteSensor("cal_target_white");
HASensorNumber calibrationShortRedSensor("cal_short_red");
HASensorNumber calibrationShortGreenSensor("cal_short_green");
HASensorNumber calibrationShortBlueSensor("cal_short_blue");
HASensorNumber calibrationShortClearSensor("cal_short_clear");
HASensorNumber calibrationLongRedSensor("cal_long_red");
HASensorNumber calibrationLongGreenSensor("cal_long_green");
HASensorNumber calibrationLongBlueSensor("cal_long_blue");
HASensorNumber calibrationLongClearSensor("cal_long_clear");
HABinarySensor calibrationShortSaturatedSensor("cal_short_saturated");
HABinarySensor calibrationLongSaturatedSensor("cal_long_saturated");
HASensorNumber calibrationMeasurementSequenceSensor("cal_measurement_sequence");
HASensorNumber calibrationLiveRedSensor("cal_live_raw_red");
HASensorNumber calibrationLiveGreenSensor("cal_live_raw_green");
HASensorNumber calibrationLiveBlueSensor("cal_live_raw_blue");
HASensorNumber calibrationLiveClearSensor("cal_live_raw_clear");
Adafruit_TCS34725 tcs(TCS34725_INTEGRATIONTIME_154MS, TCS34725_GAIN_1X);
RTC_DS3231 rtc;
JC_EEPROM at24c32(JC_EEPROM::kbits_32, 1, 32, I2C_ADDRESS_EEPROM);
SensirionI2cSht4x sht45;
NTC_Thermistor waterThermistor(
  PIN_NTC,
  NTC_REFERENCE_RESISTOR_OHM,
  NTC_NOMINAL_RESISTANCE_OHM,
  NTC_NOMINAL_TEMPERATURE_C,
  NTC_B_COEFFICIENT,
  NTC_THERMISTOR_READINGS,
  NTC_THERMISTOR_READING_DELAY_MS
);

volatile unsigned long liquidPulseCount = 0;
volatile bool tcsInterruptPending = false;
volatile uint32_t tcsHardwareInterruptCount = 0;
volatile bool rtcAlarmInterruptPending = false;
volatile unsigned long fan1PulseCount = 0;
volatile unsigned long fan2PulseCount = 0;

bool wifiModuleAvailable = true;
bool mqttStarted = false;
bool otaStarted = false;
uint8_t tcsConsecutiveFailures = 0;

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
bool lampVerificationAllowsFadeSteps = false;
bool i2cInitialized = false;
bool i2cSubsystemConfigured = false;
NtpSyncState ntpSyncState = NTP_WAITING_FOR_WIFI;
bool hasLiquidReading = false;
bool tcsAvailable = false;
bool hasTcsReading = false;
bool hasObservedTcsHardwareInterrupt = false;
bool sht45Available = false;
bool hasSht45Reading = false;
bool pendingSht45Publish = true;
bool pendingNtcPublish = true;
bool hasNtcReading = false;
bool ntcFault = true;
bool ntcMeasurementCompletedOnce = false;
bool fanTachInterruptsAvailable = false;
bool fanCommandedOn = false;
FanMode fanMode = FAN_MODE_MANUAL;
bool fanAutoFallback = false;
bool eepromAvailable = false;
bool eepromConfigValid = false;
bool pendingEepromPublish = true;
bool eepromBootAccountingDone = false;
bool eepromConfigHandled = false;
bool fan1Fault = false;
bool fan2Fault = false;
bool pendingFanPublish = true;
bool pumpEnableRequested = false;
bool pumpEnablePersistentRequest = false;
bool pumpCutoffActive = false;
bool pumpActualState = false;
bool pumpSensorFailureOverride = false;
bool waterSensorUnavailableWarning = true;
bool pumpWaterConfirmed = false;
bool firstPumpWaterCheckDone = false;
bool pendingPumpPublish = true;
bool pendingIrStatePublish = true;
bool pendingFadePublish = true;
bool forceFadeRepublish = true;
bool pendingSchedulePublish = true;
bool forceScheduleRepublish = true;
bool rgbwModelKnown = false;
bool fadeActive = false;
bool lightManualOverride = false;
bool standaloneReconcilePending = false;
CommandedPowerState commandedPowerState = COMMANDED_POWER_UNKNOWN;
FadePhase fadePhase = FADE_PHASE_IDLE;
LightMode lightMode = LIGHT_MODE_MANUAL;
Sht45InitState sht45InitState = SHT45_READY_TO_INITIALIZE;
int lastWifiStatus = WL_IDLE_STATUS;

unsigned long lastWifiAttemptMs = 0;

unsigned long lastSensorPublishMs = 0;
unsigned long lastSerialStatusMs = 0;
unsigned long ntpRequestStartedMs = 0;
unsigned long lastNtpAttemptMs = 0;
unsigned long lastSuccessfulNtpSyncMs = 0;
unsigned long lastSht45InitAttemptMs = 0;
unsigned long sht45ResetStartedMs = 0;
unsigned long lastSht45MeasurementMs = 0;
unsigned long lastFanRpmMeasurementMs = 0;
unsigned long fanCommandChangedMs = 0;
unsigned long lastFan1PulseCount = 0;
unsigned long lastFan2PulseCount = 0;
unsigned long lastSht45PublishMs = 0;
unsigned long lastNtcMeasurementMs = 0;
unsigned long lastI2cInitAttemptMs = 0;
unsigned long mqttConnectedSinceMs = 0;
unsigned long mqttDisconnectedSinceMs = 0;
unsigned long allI2cUnavailableSinceMs = 0;
unsigned long lastI2cBusRecoveryMs = 0;
unsigned long lastTcsHealthCheckMs = 0;
unsigned long lastTcsRecoveryAttemptMs = 0;
unsigned long lastTcsHardwareInterruptMs = 0;
unsigned long tcsInterruptMonitoringStartedMs = 0;
unsigned long lastRtcRecoveryAttemptMs = 0;
unsigned long lastEepromRecoveryAttemptMs = 0;
unsigned long pumpCutoffStartedMs = 0;
unsigned long pumpUnclassifiedStartedMs = 0;
unsigned long lastIrSendMs = 0;
uint32_t lastSyncedUtcEpoch = 0;

DateTime morningAlarmTarget;
DateTime afternoonAlarmTarget;
const char* rtcStatus = "STARTING";
const char* lampExpectedState = "UNKNOWN";
const char* lampActualState = "UNKNOWN";

PendingIrAction lampVerificationAction = IR_ACTION_NONE;
unsigned long lampVerificationStartedMs = 0;
uint32_t lampVerificationBaselineSequence = 0;
uint16_t lampVerificationBaselineClear = 0;
uint16_t lampVerificationBaselineLux = 0;
uint32_t tcsReadingSequence = 0;
uint32_t lastPublishedTcsSequence = 0;
uint32_t calibrationLiveResumeSequence = 0;
uint32_t lastObservedTcsHardwareInterruptCount = 0;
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
float latestAirTemperatureC = 0.0f;
float latestAirHumidityPercent = 0.0f;
float latestWaterTemperatureC = 0.0f;
float latestWaterTemperatureF = 0.0f;
float latestWaterTemperatureK = 0.0f;
float latestNtcRawAdc = 0.0f;
float latestFan1Rpm = 0.0f;
float latestFan2Rpm = 0.0f;
uint8_t selectedFanPercent = FAN_DEFAULT_PERCENT;
uint8_t fanMinEffectivePercent = FAN_MIN_EFFECTIVE_PERCENT;
uint8_t fanAutoTargetPercent = 0;
uint8_t effectiveFanPercent = 0;
uint8_t fanArduinoPwm = 255;
const char* ntcStatus = "STARTING";
char sht45Status[32] = "STARTING";
char eepromStatus[40] = "STARTING";
uint32_t eepromBootCount = 0;
uint32_t eepromWriteCount = 0;
QueuedIrCommand irQueue[IR_QUEUE_CAPACITY] = {};
uint8_t irQueueHead = 0;
uint8_t irQueueTail = 0;
uint8_t irQueueCount = 0;
uint8_t selectedIrCommandIndex = IR_COMMAND_POWER_TOGGLE;
uint32_t irQueueOverflowCount = 0;
const char* irLastCommand = "NONE";
const char* irSendStatus = "READY";
RgbwState currentRgbw = {0, 0, 0, 0};
RgbwState fadeStartRgbw = {0, 0, 0, 0};
RgbwState fadeTargetRgbw = {0, 0, 0, 10};
RgbwState fadeGoalRgbw = {0, 0, 0, 10};
uint16_t fadeDurationSeconds = FADE_DEFAULT_DURATION_SECONDS;
uint8_t fadeTotalSteps = 0;
uint8_t fadeCompletedSteps = 0;
unsigned long fadeStartedMs = 0;
unsigned long fadeEffectiveDurationMs = 0;
unsigned long fadePowerCommandSentMs = 0;
const char* fadeStatus = "MODEL_UNKNOWN";
char rgbwModelText[24] = "UNKNOWN";
uint8_t standaloneDayHour = STANDALONE_DEFAULT_DAY_HOUR;
uint8_t standaloneDayMinute = STANDALONE_DEFAULT_DAY_MINUTE;
uint8_t standaloneNightHour = STANDALONE_DEFAULT_NIGHT_HOUR;
uint8_t standaloneNightMinute = STANDALONE_DEFAULT_NIGHT_MINUTE;
SchedulePreset standaloneDayPreset = SCHEDULE_PRESET_P2;
SchedulePreset standaloneNightPreset = SCHEDULE_PRESET_OFF;
uint16_t standaloneFadeDurationSeconds = STANDALONE_DEFAULT_FADE_SECONDS;
SchedulePreset haScheduleTargetPreset = SCHEDULE_PRESET_P2;
uint16_t haScheduleFadeDurationSeconds = STANDALONE_DEFAULT_FADE_SECONDS;
char lightScheduleStatus[48] = "MANUAL_IDLE";

bool writePersistentConfig(const char* reason);
bool configureDailyAlarms();
bool readRtcDateTime(DateTime& value);
void reconcileStandaloneNow();
void configureCalibrationHomeAssistant();
void calibrationOnMqttConnected();
void calibrationOnMqttDisconnected();
void calibrationOnOtaStart();
void updateCalibrationRunner();
bool calibrationOwnsLight();
const char* optionalCredential(const char* value) {
  return value != nullptr && strlen(value) > 0 ? value : nullptr;
}

const char* loopPhaseName(uint8_t phase) {
  switch (phase) {
    case LOOP_PHASE_IDLE: return "IDLE";
    case LOOP_PHASE_SETUP: return "SETUP";
    case LOOP_PHASE_WIFI: return "WIFI";
    case LOOP_PHASE_OTA: return "OTA";
    case LOOP_PHASE_MQTT: return "MQTT";
    case LOOP_PHASE_I2C: return "I2C";
    case LOOP_PHASE_SENSORS: return "SENSORS";
    case LOOP_PHASE_RTC: return "RTC";
    case LOOP_PHASE_CALIBRATION: return "CALIBRATION";
    case LOOP_PHASE_PUBLISH: return "PUBLISH";
    default: return "UNKNOWN";
  }
}

void setLoopPhase(LoopPhase phase) {
  uint8_t value = static_cast<uint8_t>(phase);
  uint32_t word =
    WATCHDOG_BREADCRUMB_MAGIC |
    (static_cast<uint32_t>(value) << 8) |
    static_cast<uint8_t>(~value);
  retainedLoopPhaseWords.word = word;
  retainedLoopPhaseWords.inverseWord = ~word;
}

const char* decodeResetCause() {
#if defined(ARDUINO_ARCH_SAMD)
  uint8_t cause = PM->RCAUSE.reg;
  if ((cause & PM_RCAUSE_WDT) != 0) return "BOOT_WATCHDOG_RESET";
  if ((cause & PM_RCAUSE_SYST) != 0) return "BOOT_SYSTEM_RESET";
  if ((cause & PM_RCAUSE_EXT) != 0) return "BOOT_EXTERNAL_RESET";
  if ((cause & PM_RCAUSE_BOD33) != 0 ||
      (cause & PM_RCAUSE_BOD12) != 0) return "BOOT_BROWNOUT_RESET";
  if ((cause & PM_RCAUSE_POR) != 0) return "BOOT_POWER_ON";
#endif
  return "BOOT_RESET";
}

const char* decodeRetainedLoopPhase(bool watchdogReset) {
  if (!watchdogReset) {
    return "NOT_WATCHDOG_RESET";
  }
  uint32_t word = retainedLoopPhaseWords.word;
  uint8_t value = static_cast<uint8_t>((word >> 8) & 0xFF);
  uint8_t inverse = static_cast<uint8_t>(word & 0xFF);
  bool valid =
    retainedLoopPhaseWords.inverseWord == ~word &&
    (word & 0xFFFF0000UL) == WATCHDOG_BREADCRUMB_MAGIC &&
    static_cast<uint8_t>(~value) == inverse;
  return valid ? loopPhaseName(value) : "INVALID_BREADCRUMB";
}

const char* bootResetCause = "BOOT_RESET";
const char* bootWatchdogPhase = "NOT_WATCHDOG_RESET";

void captureResetDiagnostics() {
  bootResetCause = decodeResetCause();
  bootWatchdogPhase = decodeRetainedLoopPhase(
    strcmp(bootResetCause, "BOOT_WATCHDOG_RESET") == 0
  );
}

void waitForWatchdogSync() {
#if defined(ARDUINO_ARCH_SAMD)
  while (WDT->STATUS.bit.SYNCBUSY) {
  }
#endif
}

void enableWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  // About 32 seconds, leaving margin over PubSubClient's 15-second socket timeout.
  GCLK->GENDIV.reg = GCLK_GENDIV_ID(2) | GCLK_GENDIV_DIV(5);
  while (GCLK->STATUS.bit.SYNCBUSY) {
  }

  GCLK->GENCTRL.reg =
    GCLK_GENCTRL_ID(2) |
    GCLK_GENCTRL_SRC_OSCULP32K |
    GCLK_GENCTRL_DIVSEL |
    GCLK_GENCTRL_GENEN;
  while (GCLK->STATUS.bit.SYNCBUSY) {
  }

  GCLK->CLKCTRL.reg =
    GCLK_CLKCTRL_ID_WDT |
    GCLK_CLKCTRL_GEN_GCLK2 |
    GCLK_CLKCTRL_CLKEN;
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

  if (digitalRead(PIN_WIRE_SDA) == LOW ||
      digitalRead(PIN_WIRE_SCL) == LOW) {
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

bool readI2cRegisters(uint8_t address,
                      uint8_t startRegister,
                      uint8_t* data,
                      size_t length) {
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

  for (size_t index = 0; index < length; index++) {
    if (!Wire.available()) {
      return false;
    }
    data[index] = static_cast<uint8_t>(Wire.read());
  }

  return true;
}

bool writeI2cRegisterChecked(uint8_t address,
                             uint8_t registerAddress,
                             uint8_t value) {
  if (!i2cInitialized) {
    return false;
  }
  Wire.beginTransmission(address);
  if (Wire.write(registerAddress) != 1 || Wire.write(value) != 1) {
    Wire.endTransmission(true);
    return false;
  }
  return Wire.endTransmission(true) == 0;
}
bool readTcsRegister(uint8_t registerAddress, uint8_t& value) {
  return readI2cRegisters(
    I2C_ADDRESS_TCS34725,
    TCS34725_COMMAND_BIT | registerAddress,
    &value,
    1
  );
}

bool readTcsAtomicSample(TcsReading& reading, uint8_t& status) {
  uint8_t registers[9] = {};
  if (!readI2cRegisters(
        I2C_ADDRESS_TCS34725,
        TCS34725_COMMAND_BIT | TCS_COMMAND_AUTO_INCREMENT |
          TCS34725_STATUS,
        registers,
        sizeof(registers))) {
    return false;
  }

  status = registers[0];
  reading.clear = registers[1] | (static_cast<uint16_t>(registers[2]) << 8);
  reading.red = registers[3] | (static_cast<uint16_t>(registers[4]) << 8);
  reading.green = registers[5] | (static_cast<uint16_t>(registers[6]) << 8);
  reading.blue = registers[7] | (static_cast<uint16_t>(registers[8]) << 8);
  return true;
}

bool writeTcsRegisterChecked(uint8_t registerAddress, uint8_t value) {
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

bool clearTcsInterruptChecked() {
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
uint8_t bcdToBinary(uint8_t value) {
  return value - 6 * (value >> 4);
}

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
    bcdToBinary(registers[4] & 0x3F),
    hour,
    bcdToBinary(registers[1] & 0x7F),
    bcdToBinary(registers[0] & 0x7F)
  );

  if (!candidate.isValid() ||
      candidate.hour() > 23 ||
      candidate.minute() > 59 ||
      candidate.second() > 59) {
    return false;
  }

  value = candidate;
  return true;
}

bool readRtcLostPowerChecked(bool& lostPower) {
  uint8_t status = 0;
  if (!readI2cRegisters(I2C_ADDRESS_RTC, 0x0F, &status, 1)) {
    return false;
  }
  lostPower = (status & 0x80) != 0;
  return true;
}
bool pinSupportsExternalInterrupt(uint8_t pin) {
  EExt_Interrupts extInt = g_APinDescription[pin].ulExtInt;
  return extInt != EXTERNAL_INT_NONE && extInt != EXTERNAL_INT_NMI;
}

void liquidPulseIsr() {
  liquidPulseCount++;
}
void fan1TachIsr() {
  fan1PulseCount++;
}

void fan2TachIsr() {
  fan2PulseCount++;
}

void tcsDataReadyIsr() {
  tcsInterruptPending = true;
  tcsHardwareInterruptCount++;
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

uint32_t readTcsHardwareInterruptCount() {
  noInterrupts();
  uint32_t count = tcsHardwareInterruptCount;
  interrupts();
  return count;
}

void resetTcsHardwareInterruptHeartbeat() {
  noInterrupts();
  tcsInterruptPending = false;
  tcsHardwareInterruptCount = 0;
  interrupts();
  lastObservedTcsHardwareInterruptCount = 0;
  lastTcsHardwareInterruptMs = 0;
  hasObservedTcsHardwareInterrupt = false;
  tcsInterruptMonitoringStartedMs = millis();
}

void updateTcsHardwareInterruptHeartbeat() {
  uint32_t count = readTcsHardwareInterruptCount();
  if (count == lastObservedTcsHardwareInterruptCount) {
    return;
  }
  lastObservedTcsHardwareInterruptCount = count;
  lastTcsHardwareInterruptMs = millis();
  hasObservedTcsHardwareInterrupt = true;
}

bool tcsHardwareInterruptHealthy() {
  return tcsAvailable && tcsInterruptAvailable &&
    hasObservedTcsHardwareInterrupt &&
    millis() - lastTcsHardwareInterruptMs <
      TCS_INTERRUPT_HEARTBEAT_TIMEOUT_MS;
}

bool tcsHardwareInterruptFailureConfirmed() {
  unsigned long referenceMs = hasObservedTcsHardwareInterrupt
    ? lastTcsHardwareInterruptMs
    : tcsInterruptMonitoringStartedMs;
  return millis() - referenceMs >= TCS_INTERRUPT_HEARTBEAT_TIMEOUT_MS;
}

bool consumeRtcAlarmInterrupt() {
  noInterrupts();
  bool pending = rtcAlarmInterruptPending;
  rtcAlarmInterruptPending = false;
  interrupts();
  return pending;
}

void clearRtcAlarmInterruptPending() {
  noInterrupts();
  rtcAlarmInterruptPending = false;
  interrupts();
}

bool attachRtcAlarmInterrupt() {
  clearRtcAlarmInterruptPending();
  if (digitalRead(PIN_RTC_INT) == LOW) {
    return false;
  }

  attachInterrupt(PIN_RTC_INT, rtcAlarmIsr, FALLING);
  rtcInterruptAvailable = true;
  return true;
}

void setRtcStatus(const char* status) {
  rtcStatus = status;
  pendingRtcStatusPublish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("RTC,status="));
    Serial.println(rtcStatus);
  }
}

void setRtcAvailable(bool available, const char* unavailableStatus = nullptr) {
  if (rtcAvailable != available) {
    rtcAvailable = available;
    pendingSensorRepublish = true;
  }

  if (!available) {
    detachInterrupt(PIN_RTC_INT);
    rtcInterruptAvailable = false;
    rtcAlarmsConfigured = false;
    lastSyncedUtcEpoch = 0;
    ntpSyncState = NTP_WAITING_FOR_WIFI;
    if (unavailableStatus != nullptr) {
      setRtcStatus(unavailableStatus);
    }
  }
}

void setTcsAvailable(bool available) {
  if (tcsAvailable == available) {
    return;
  }

  tcsAvailable = available;
  pendingSensorRepublish = true;

  if (!available) {
    detachInterrupt(PIN_TCS_INT);
    tcsInterruptAvailable = false;
    hasTcsReading = false;
    lampVerificationPending = false;
    lampVerificationAllowsFadeSteps = false;
    setLampActualState("UNKNOWN");
  }
}

void markTcsInterruptPending() {
  noInterrupts();
  tcsInterruptPending = true;
  interrupts();
}

void recordTcsCycleFailure(const char* reason) {
  if (tcsConsecutiveFailures < UINT8_MAX) {
    tcsConsecutiveFailures++;
  }
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("TCS34725,cycle_failure="));
    Serial.print(reason);
    Serial.print(F(",consecutive="));
    Serial.println(tcsConsecutiveFailures);
  }
  if (tcsConsecutiveFailures >= TCS_FAILURE_CONFIRMATIONS) {
    setTcsAvailable(false);
  }
}

void recordTcsCycleSuccess() {
  tcsConsecutiveFailures = 0;
}
void setLampExpectedState(const char* state) {
  lampExpectedState = state;
  pendingLampExpectedStatePublish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("IR,lamp_expected_state="));
    Serial.println(lampExpectedState);
  }
}

void setLampActualState(const char* state) {
  lampActualState = state;
  pendingLampActualStatePublish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("TCS,lamp_actual_state="));
    Serial.println(lampActualState);
  }
}

void setSht45Available(bool available) {
  if (sht45Available == available) {
    return;
  }

  sht45Available = available;
  pendingSht45Publish = true;
}

void setSht45Status(const char* status, int16_t error = 0) {
  char nextStatus[sizeof(sht45Status)] = {};
  if (error == 0) {
    snprintf(nextStatus, sizeof(nextStatus), "%s", status);
  } else {
    snprintf(nextStatus, sizeof(nextStatus), "%s_%d", status, error);
  }

  if (strcmp(sht45Status, nextStatus) == 0) {
    return;
  }

  snprintf(sht45Status, sizeof(sht45Status), "%s", nextStatus);
  pendingSht45Publish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("SHT45,status="));
    Serial.println(sht45Status);
  }
}

void printSht45Error(const __FlashStringHelper* operation, int16_t error) {
  if (!Serial) {
    return;
  }

  char errorMessage[64] = {};
  errorToString(error, errorMessage, sizeof(errorMessage));
  Serial.print(F("SHT45,operation="));
  Serial.print(operation);
  Serial.print(F(",error="));
  Serial.print(error);
  Serial.print(F(",message="));
  Serial.println(errorMessage);
}

void setIrSendStatus(const char* status) {
  irSendStatus = status;
  pendingIrStatePublish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("IR,status="));
    Serial.println(irSendStatus);
  }
}

void setFadeStatus(const char* status) {
  fadeStatus = status;
  pendingFadePublish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("FADE,status="));
    Serial.println(fadeStatus);
  }
}

void updateRgbwModelText() {
  if (!rgbwModelKnown) {
    strncpy(rgbwModelText, "UNKNOWN", sizeof(rgbwModelText));
    rgbwModelText[sizeof(rgbwModelText) - 1] = '\0';
  } else {
    snprintf(
      rgbwModelText,
      sizeof(rgbwModelText),
      "%u,%u,%u,%u",
      currentRgbw.red,
      currentRgbw.green,
      currentRgbw.blue,
      currentRgbw.white
    );
  }
  pendingFadePublish = true;
}

void setRgbwModel(const RgbwState& state) {
  currentRgbw = state;
  rgbwModelKnown = true;
  updateRgbwModelText();
}

void invalidateRgbwModel(const char* status) {
  rgbwModelKnown = false;
  updateRgbwModelText();
  setFadeStatus(status);
}

bool rgbwStatesEqual(const RgbwState& left, const RgbwState& right) {
  return left.red == right.red &&
         left.green == right.green &&
         left.blue == right.blue &&
         left.white == right.white;
}

bool rgbwIsZero(const RgbwState& state) {
  return state.red == 0 && state.green == 0 &&
         state.blue == 0 && state.white == 0;
}

const char* commandedPowerText() {
  switch (commandedPowerState) {
    case COMMANDED_POWER_ON: return "ON";
    case COMMANDED_POWER_OFF: return "OFF";
    default: return "UNKNOWN";
  }
}

uint8_t rgbwChannel(const RgbwState& state, uint8_t channel) {
  switch (channel) {
    case 0: return state.red;
    case 1: return state.green;
    case 2: return state.blue;
    default: return state.white;
  }
}

void setRgbwChannel(RgbwState& state, uint8_t channel, uint8_t value) {
  switch (channel) {
    case 0: state.red = value; break;
    case 1: state.green = value; break;
    case 2: state.blue = value; break;
    default: state.white = value; break;
  }
}

uint8_t stepDifference(uint8_t left, uint8_t right) {
  return left > right ? left - right : right - left;
}

bool hasQueuedFadeCommand() {
  for (uint8_t index = 0; index < irQueueCount; index++) {
    uint8_t queueIndex = (irQueueHead + index) % IR_QUEUE_CAPACITY;
    if (irQueue[queueIndex].fadeCommandKind != FADE_COMMAND_NONE) {
      return true;
    }
  }
  return false;
}

void removeQueuedFadeCommands() {
  QueuedIrCommand retained[IR_QUEUE_CAPACITY] = {};
  uint8_t retainedCount = 0;

  for (uint8_t index = 0; index < irQueueCount; index++) {
    uint8_t queueIndex = (irQueueHead + index) % IR_QUEUE_CAPACITY;
    if (irQueue[queueIndex].fadeCommandKind == FADE_COMMAND_NONE) {
      retained[retainedCount++] = irQueue[queueIndex];
    }
  }

  for (uint8_t index = 0; index < retainedCount; index++) {
    irQueue[index] = retained[index];
  }
  irQueueHead = 0;
  irQueueCount = retainedCount;
  irQueueTail = retainedCount % IR_QUEUE_CAPACITY;
  pendingIrStatePublish = true;
}

void cancelFade(const char* status) {
  if (hasQueuedFadeCommand()) {
    removeQueuedFadeCommands();
  }
  fadeActive = false;
  fadePhase = FADE_PHASE_IDLE;
  fadeEffectiveDurationMs = 0;
  setFadeStatus(status);
}

bool enqueueIrCommand(uint8_t commandIndex,
                      PendingIrAction expectedAction,
                      FadeCommandKind fadeCommandKind = FADE_COMMAND_NONE) {
  if (commandIndex >= IR_COMMAND_COUNT) {
    setIrSendStatus("INVALID_COMMAND");
    return false;
  }

  if (irQueueCount >= IR_QUEUE_CAPACITY) {
    irQueueOverflowCount++;
    pendingIrStatePublish = true;
    setIrSendStatus("QUEUE_FULL");
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.print(F("IR,queue_overflow_count="));
      Serial.println(irQueueOverflowCount);
    }
    return false;
  }

  irQueue[irQueueTail] = {commandIndex, expectedAction, fadeCommandKind};
  irQueueTail = (irQueueTail + 1) % IR_QUEUE_CAPACITY;
  irQueueCount++;
  pendingIrStatePublish = true;
  setIrSendStatus("QUEUED");

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("IR,queued="));
    Serial.print(IR_COMMANDS[commandIndex].name);
    Serial.print(F(",depth="));
    Serial.println(irQueueCount);
  }
  return true;
}

bool dequeueIrCommand(QueuedIrCommand& command) {
  if (irQueueCount == 0) {
    return false;
  }

  command = irQueue[irQueueHead];
  irQueueHead = (irQueueHead + 1) % IR_QUEUE_CAPACITY;
  irQueueCount--;
  pendingIrStatePublish = true;
  return true;
}

bool queueIrToggle(PendingIrAction action) {
  if (fadeActive || hasQueuedFadeCommand()) {
    cancelFade("CANCELLED_BY_SCHEDULE");
  }
  if (enqueueIrCommand(IR_COMMAND_POWER_TOGGLE, action)) {
    return true;
  }

  setLampExpectedState("UNKNOWN");
  return false;
}

PendingIrAction expectedManualPowerAction() {
  if (strcmp(lampActualState, "ON") == 0) {
    return IR_ACTION_EXPECT_OFF;
  }
  if (strcmp(lampActualState, "OFF") == 0) {
    return IR_ACTION_EXPECT_ON;
  }
  if (commandedPowerState == COMMANDED_POWER_ON) {
    return IR_ACTION_EXPECT_OFF;
  }
  if (commandedPowerState == COMMANDED_POWER_OFF) {
    return IR_ACTION_EXPECT_ON;
  }
  return IR_ACTION_DETECT_TOGGLE;
}

void onManualIrCommand(int8_t index, HASelect* sender) {
  if (index < 0 || index >= static_cast<int8_t>(IR_COMMAND_COUNT)) {
    setIrSendStatus("INVALID_SELECTION");
    return;
  }

  selectedIrCommandIndex = static_cast<uint8_t>(index);
  sender->setState(index);
  setIrSendStatus("SELECTED");

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("IR,selected="));
    Serial.println(IR_COMMANDS[selectedIrCommandIndex].name);
  }
}

void onManualIrSendCommand(HAButton* sender) {
  (void)sender;
  if (fadeActive || hasQueuedFadeCommand()) {
    cancelFade("CANCELLED_BY_MANUAL_IR");
  }
  PendingIrAction action = selectedIrCommandIndex == IR_COMMAND_POWER_TOGGLE
    ? IR_ACTION_DETECT_TOGGLE
    : IR_ACTION_NONE;
  if (enqueueIrCommand(selectedIrCommandIndex, action) &&
      lightMode != LIGHT_MODE_MANUAL) {
    lightManualOverride = true;
    pendingSchedulePublish = true;
  }
}

void onIrQueueTestCommand(HAButton* sender) {
  (void)sender;
  if (fadeActive || hasQueuedFadeCommand()) {
    cancelFade("CANCELLED_BY_QUEUE_TEST");
  }
  constexpr uint8_t sequenceLength =
    sizeof(IR_QUEUE_TEST_SEQUENCE) / sizeof(IR_QUEUE_TEST_SEQUENCE[0]);

  if (IR_QUEUE_CAPACITY - irQueueCount < sequenceLength) {
    irQueueOverflowCount++;
    pendingIrStatePublish = true;
    setIrSendStatus("QUEUE_FULL");
    return;
  }

  for (uint8_t index = 0; index < sequenceLength; index++) {
    enqueueIrCommand(IR_QUEUE_TEST_SEQUENCE[index], IR_ACTION_NONE);
  }
  setIrSendStatus("TEST_SEQUENCE_QUEUED");
  if (lightMode != LIGHT_MODE_MANUAL) {
    lightManualOverride = true;
    pendingSchedulePublish = true;
  }
}

void beginFadeRunning() {
  if (fadeTotalSteps == 0) {
    fadeActive = false;
    fadePhase = FADE_PHASE_IDLE;
    setFadeStatus("COMPLETE");
    return;
  }

  fadeStartedMs = millis();
  fadePhase = FADE_PHASE_RUNNING;
  fadeActive = true;
  setFadeStatus("RUNNING");
}

bool startConfiguredFade() {
  if (fadeActive || hasQueuedFadeCommand()) {
    cancelFade("RESTARTED");
  }
  if (irQueueCount != 0) {
    setFadeStatus("QUEUE_BUSY");
    return false;
  }
  if (!rgbwModelKnown) {
    setFadeStatus("MODEL_UNKNOWN");
    return false;
  }
  if (commandedPowerState == COMMANDED_POWER_UNKNOWN) {
    setFadeStatus("POWER_STATE_UNKNOWN");
    return false;
  }

  fadeStartRgbw = currentRgbw;
  fadeGoalRgbw = fadeTargetRgbw;
  fadeTotalSteps =
    stepDifference(fadeStartRgbw.red, fadeGoalRgbw.red) +
    stepDifference(fadeStartRgbw.green, fadeGoalRgbw.green) +
    stepDifference(fadeStartRgbw.blue, fadeGoalRgbw.blue) +
    stepDifference(fadeStartRgbw.white, fadeGoalRgbw.white);
  fadeCompletedSteps = 0;
  bool targetIsOff = rgbwIsZero(fadeGoalRgbw);

  if (targetIsOff && commandedPowerState == COMMANDED_POWER_OFF) {
    fadeActive = false;
    fadePhase = FADE_PHASE_IDLE;
    fadeCompletedSteps = fadeTotalSteps;
    setFadeStatus("ALREADY_OFF");
    return true;
  }
  if (targetIsOff && rgbwIsZero(currentRgbw)) {
    fadeActive = false;
    fadePhase = FADE_PHASE_IDLE;
    setFadeStatus("ZERO_STATE_CANNOT_TOGGLE_OFF");
    return false;
  }

  unsigned long requestedDurationMs =
    static_cast<unsigned long>(fadeDurationSeconds) * 1000UL;
  unsigned long transportMinimumMs =
    static_cast<unsigned long>(fadeTotalSteps) * IR_COMMAND_MIN_INTERVAL_MS;
  fadeEffectiveDurationMs = max(requestedDurationMs, transportMinimumMs);

  if (!targetIsOff && commandedPowerState == COMMANDED_POWER_OFF) {
    fadeActive = true;
    fadePhase = FADE_PHASE_POWERING_ON;
    fadePowerCommandSentMs = 0;
    setFadeStatus("POWERING_ON");
    if (!enqueueIrCommand(
          IR_COMMAND_POWER_TOGGLE,
          IR_ACTION_EXPECT_ON,
          FADE_COMMAND_POWER_ON
        )) {
      cancelFade("POWER_ON_QUEUE_FAILED");
      return false;
    }
    return true;
  }

  if (fadeTotalSteps == 0 || rgbwStatesEqual(currentRgbw, fadeGoalRgbw)) {
    fadeActive = false;
    fadePhase = FADE_PHASE_IDLE;
    setFadeStatus("ALREADY_AT_TARGET");
    return true;
  }

  beginFadeRunning();

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("FADE,start="));
    Serial.print(rgbwModelText);
    Serial.print(F(",target="));
    Serial.print(fadeGoalRgbw.red);
    Serial.print(',');
    Serial.print(fadeGoalRgbw.green);
    Serial.print(',');
    Serial.print(fadeGoalRgbw.blue);
    Serial.print(',');
    Serial.print(fadeGoalRgbw.white);
    Serial.print(F(",steps="));
    Serial.print(fadeTotalSteps);
    Serial.print(F(",effective_duration_ms="));
    Serial.println(fadeEffectiveDurationMs);
  }
  return true;
}

bool staticRgbwForCommand(uint8_t commandIndex, RgbwState& state) {
  switch (commandIndex) {
    case IR_COMMAND_USER_PRESET_1: state = {1, 1, 1, 4}; return true;
    case IR_COMMAND_USER_PRESET_2: state = {1, 3, 1, 6}; return true;
    case IR_COMMAND_USER_PRESET_3: state = {1, 4, 1, 8}; return true;
    case IR_COMMAND_USER_PRESET_4: state = {0, 1, 2, 1}; return true;
    case IR_COMMAND_COLOR_RED: state = {10, 0, 0, 0}; return true;
    case IR_COMMAND_COLOR_LIGHT_BLUE: state = {3, 3, 10, 0}; return true;
    case IR_COMMAND_COLOR_PURPLE: state = {10, 0, 10, 0}; return true;
    case IR_COMMAND_COLOR_WHITE: state = {0, 0, 0, 10}; return true;
    case IR_COMMAND_COLOR_YELLOW: state = {10, 10, 3, 0}; return true;
    case IR_COMMAND_COLOR_BLUE: state = {0, 0, 10, 0}; return true;
    default: return false;
  }
}

const char* lightModeText() {
  switch (lightMode) {
    case LIGHT_MODE_STANDALONE: return "STANDALONE";
    case LIGHT_MODE_HA_SCHEDULE: return "HA_SCHEDULE";
    default: return "MANUAL";
  }
}

bool standaloneTimesEqual() {
  return standaloneDayHour == standaloneNightHour &&
    standaloneDayMinute == standaloneNightMinute;
}

void setLightScheduleStatus(const char* status) {
  strncpy(lightScheduleStatus, status, sizeof(lightScheduleStatus) - 1);
  lightScheduleStatus[sizeof(lightScheduleStatus) - 1] = '\0';
  pendingSchedulePublish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("LIGHT_SCHEDULE,status="));
    Serial.println(lightScheduleStatus);
  }
}

bool schedulePresetCommand(SchedulePreset preset, uint8_t& commandIndex) {
  uint8_t presetIndex = static_cast<uint8_t>(preset);
  if (presetIndex >= static_cast<uint8_t>(SCHEDULE_PRESET_OFF)) {
    return false;
  }

  commandIndex = static_cast<uint8_t>(IR_COMMAND_USER_PRESET_1) + presetIndex;
  return commandIndex < IR_COMMAND_COUNT;
}

bool queueScheduleCommand(uint8_t commandIndex) {
  uint8_t requiredSlots = commandedPowerState == COMMANDED_POWER_OFF ? 2 : 1;
  if (IR_QUEUE_CAPACITY - irQueueCount < requiredSlots) {
    setLightScheduleStatus("REJECTED_QUEUE_FULL");
    return false;
  }

  if (commandedPowerState == COMMANDED_POWER_OFF &&
      !enqueueIrCommand(
        IR_COMMAND_POWER_TOGGLE,
        IR_ACTION_EXPECT_ON,
        FADE_COMMAND_POWER_ON
      )) {
    setLightScheduleStatus("REJECTED_POWER_QUEUE");
    return false;
  }

  if (!enqueueIrCommand(
        commandIndex,
        IR_ACTION_NONE,
        FADE_COMMAND_SCHEDULE_DIRECT
      )) {
    setLightScheduleStatus("REJECTED_TARGET_QUEUE");
    return false;
  }
  return true;
}

bool executeSchedulePreset(SchedulePreset preset,
                           uint16_t durationSeconds,
                           const char* acceptedStatus) {
  if (fadeActive || hasQueuedFadeCommand()) {
    cancelFade("CANCELLED_BY_SCHEDULE");
  }
  if (irQueueCount != 0) {
    setLightScheduleStatus("REJECTED_QUEUE_BUSY");
    return false;
  }
  if (commandedPowerState == COMMANDED_POWER_UNKNOWN) {
    setLightScheduleStatus("REJECTED_POWER_UNKNOWN");
    return false;
  }

  bool accepted = false;
  if (preset == SCHEDULE_PRESET_OFF) {
    if (commandedPowerState == COMMANDED_POWER_OFF) {
      setFadeStatus("ALREADY_OFF");
      accepted = true;
    } else if (durationSeconds > 0 && rgbwModelKnown && !rgbwIsZero(currentRgbw)) {
      fadeTargetRgbw = {0, 0, 0, 0};
      fadeDurationSeconds = durationSeconds;
      accepted = startConfiguredFade();
    } else {
      accepted = enqueueIrCommand(
        IR_COMMAND_POWER_TOGGLE,
        IR_ACTION_EXPECT_OFF,
        FADE_COMMAND_POWER_OFF
      );
    }
    if (!accepted) {
      setLightScheduleStatus("REJECTED_POWER_ACTION");
      return false;
    }
  } else {
    uint8_t commandIndex = 0;
    if (!schedulePresetCommand(preset, commandIndex)) {
      setLightScheduleStatus("REJECTED_INVALID_PRESET");
      return false;
    }

    RgbwState target = {};
    bool staticTarget = staticRgbwForCommand(commandIndex, target);
    if (staticTarget && durationSeconds > 0) {
      if (!rgbwModelKnown) {
        setLightScheduleStatus("REJECTED_RGBW_UNKNOWN");
        return false;
      }
      fadeTargetRgbw = target;
      fadeDurationSeconds = durationSeconds;
      accepted = startConfiguredFade();
      if (!accepted) {
        setLightScheduleStatus("REJECTED_FADE_START");
        return false;
      }
    } else {
      accepted = queueScheduleCommand(commandIndex);
      if (!accepted) {
        return false;
      }
    }
  }

  setLampExpectedState(
    preset == SCHEDULE_PRESET_OFF
      ? "OFF"
      : preset == SCHEDULE_PRESET_SUN ? "UNKNOWN" : "ON"
  );
  lightManualOverride = false;
  pendingSchedulePublish = true;
  setLightScheduleStatus(acceptedStatus);
  return true;
}

uint16_t roundedScheduleNumber(HANumeric number, uint16_t maximum) {
  float requested = number.toFloat();
  if (requested <= 0.0f) {
    return 0;
  }
  return min(static_cast<uint16_t>(requested + 0.5f), maximum);
}

void saveLightConfiguration(const char* status) {
  writePersistentConfig(status);
  pendingSchedulePublish = true;
  if (lightMode == LIGHT_MODE_STANDALONE && rtcAvailable) {
    configureDailyAlarms();
  }
}

void onLightModeCommand(int8_t index, HASelect* sender) {
  if (index < 0 || index > static_cast<int8_t>(LIGHT_MODE_HA_SCHEDULE)) {
    setLightScheduleStatus("REJECTED_INVALID_MODE");
    return;
  }

  if (fadeActive || hasQueuedFadeCommand()) {
    cancelFade("CANCELLED_BY_MODE_CHANGE");
  }
  lightMode = static_cast<LightMode>(index);
  lightManualOverride = false;
  standaloneReconcilePending = lightMode == LIGHT_MODE_STANDALONE;
  sender->setState(index);
  writePersistentConfig("CONFIG_SAVED_LIGHT_MODE");
  pendingSchedulePublish = true;

  if (lightMode == LIGHT_MODE_STANDALONE) {
    if (configureDailyAlarms()) {
      reconcileStandaloneNow();
    }
  } else {
    configureDailyAlarms();
    setLightScheduleStatus(
      lightMode == LIGHT_MODE_MANUAL ? "MANUAL_IDLE" : "HA_SCHEDULE_IDLE"
    );
  }
}

void onStandaloneTimeCommand(HANumeric number, HANumber* sender) {
  if (!number.isSet()) {
    pendingSchedulePublish = true;
    return;
  }

  if (sender == &standaloneDayHourNumber) {
    standaloneDayHour = roundedScheduleNumber(number, 23);
  } else if (sender == &standaloneDayMinuteNumber) {
    standaloneDayMinute = roundedScheduleNumber(number, 59);
  } else if (sender == &standaloneNightHourNumber) {
    standaloneNightHour = roundedScheduleNumber(number, 23);
  } else if (sender == &standaloneNightMinuteNumber) {
    standaloneNightMinute = roundedScheduleNumber(number, 59);
  }
  saveLightConfiguration("CONFIG_SAVED_LIGHT_TIME");
}

void onStandalonePresetCommand(int8_t index, HASelect* sender) {
  if (index < 0 || index >= static_cast<int8_t>(SCHEDULE_PRESET_COUNT)) {
    setLightScheduleStatus("REJECTED_INVALID_PRESET");
    return;
  }
  if (sender == &standaloneDayPresetSelect) {
    standaloneDayPreset = static_cast<SchedulePreset>(index);
  } else {
    standaloneNightPreset = static_cast<SchedulePreset>(index);
  }
  sender->setState(index);
  saveLightConfiguration("CONFIG_SAVED_LIGHT_PRESET");
}

void onStandaloneFadeDurationCommand(HANumeric number, HANumber* sender) {
  if (!number.isSet()) {
    pendingSchedulePublish = true;
    return;
  }
  standaloneFadeDurationSeconds = roundedScheduleNumber(
    number,
    FADE_MAX_DURATION_SECONDS
  );
  sender->setState(standaloneFadeDurationSeconds);
  saveLightConfiguration("CONFIG_SAVED_LIGHT_FADE");
}

void onHaSchedulePresetCommand(int8_t index, HASelect* sender) {
  if (index < 0 || index >= static_cast<int8_t>(SCHEDULE_PRESET_COUNT)) {
    setLightScheduleStatus("REJECTED_INVALID_PRESET");
    return;
  }
  haScheduleTargetPreset = static_cast<SchedulePreset>(index);
  sender->setState(index);
  pendingSchedulePublish = true;
}

void onHaScheduleFadeDurationCommand(HANumeric number, HANumber* sender) {
  if (!number.isSet()) {
    pendingSchedulePublish = true;
    return;
  }
  haScheduleFadeDurationSeconds = roundedScheduleNumber(
    number,
    FADE_MAX_DURATION_SECONDS
  );
  sender->setState(haScheduleFadeDurationSeconds);
  pendingSchedulePublish = true;
}

void onHaScheduleTriggerNowCommand(HAButton* sender) {
  (void)sender;
  if (lightMode != LIGHT_MODE_HA_SCHEDULE) {
    setLightScheduleStatus("REJECTED_WRONG_MODE");
    return;
  }

  if (!rtcAvailable) {
    setLightScheduleStatus("REJECTED_RTC_UNAVAILABLE");
    return;
  }

  DateTime now;
  if (!readRtcDateTime(now)) {
    setLightScheduleStatus("REJECTED_RTC_UNAVAILABLE");
    return;
  }

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("LIGHT_SCHEDULE,ha_trigger_epoch="));
    Serial.println(now.unixtime());
  }
  executeSchedulePreset(
    haScheduleTargetPreset,
    haScheduleFadeDurationSeconds,
    "HA_TRIGGER_ACCEPTED"
  );
}

bool relativeRgbwCommand(uint8_t commandIndex,
                         uint8_t& channel,
                         int8_t& direction) {
  switch (commandIndex) {
    case IR_COMMAND_RED_MINUS: channel = 0; direction = -1; return true;
    case IR_COMMAND_RED_PLUS: channel = 0; direction = 1; return true;
    case IR_COMMAND_GREEN_MINUS: channel = 1; direction = -1; return true;
    case IR_COMMAND_GREEN_PLUS: channel = 1; direction = 1; return true;
    case IR_COMMAND_BLUE_MINUS: channel = 2; direction = -1; return true;
    case IR_COMMAND_BLUE_PLUS: channel = 2; direction = 1; return true;
    case IR_COMMAND_WHITE_MINUS: channel = 3; direction = -1; return true;
    case IR_COMMAND_WHITE_PLUS: channel = 3; direction = 1; return true;
    default: return false;
  }
}

void updateRgbwModelAfterSend(uint8_t commandIndex,
                              FadeCommandKind fadeCommandKind) {
  bool fadeStep = fadeCommandKind == FADE_COMMAND_STEP;

  if (commandIndex == IR_COMMAND_POWER_TOGGLE) {
    if (fadeCommandKind == FADE_COMMAND_POWER_ON) {
      commandedPowerState = COMMANDED_POWER_ON;
      fadePowerCommandSentMs = millis();
      setFadeStatus("POWERING_ON");
      return;
    }
    if (fadeCommandKind == FADE_COMMAND_POWER_OFF) {
      commandedPowerState = COMMANDED_POWER_OFF;
      fadePowerCommandSentMs = millis();
      fadeCompletedSteps = fadeTotalSteps;
      fadeActive = false;
      fadePhase = FADE_PHASE_IDLE;
      pendingFadePublish = true;
      setFadeStatus("COMPLETE_OFF");
      return;
    }

    commandedPowerState = COMMANDED_POWER_UNKNOWN;
    invalidateRgbwModel("MODEL_UNKNOWN_POWER_TOGGLE");
    return;
  }
  if (commandIndex == IR_COMMAND_SUNRISE_SUNSET) {
    commandedPowerState = COMMANDED_POWER_UNKNOWN;
    invalidateRgbwModel("MODEL_UNKNOWN_SUN_PROGRAM");
    setLampActualState("UNKNOWN");
    return;
  }

  bool controllerOwnedCommand =
    fadeCommandKind != FADE_COMMAND_NONE;
  bool lampCanAcceptCommand = controllerOwnedCommand
    ? commandedPowerState == COMMANDED_POWER_ON
    : strcmp(lampActualState, "ON") == 0;
  if (!lampCanAcceptCommand) {
    if (fadeStep) {
      cancelFade("FADE_ABORTED_LAMP_NOT_ON");
    } else if (strcmp(lampActualState, "OFF") == 0) {
      setFadeStatus("COMMAND_IGNORED_LAMP_OFF");
    } else {
      invalidateRgbwModel("MODEL_UNKNOWN_LAMP_STATE");
    }
    return;
  }

  uint8_t channel = 0;
  int8_t direction = 0;
  if (relativeRgbwCommand(commandIndex, channel, direction)) {
    if (!rgbwModelKnown) {
      if (fadeStep) {
        cancelFade("FADE_ABORTED_MODEL_UNKNOWN");
      } else {
        setFadeStatus("MODEL_UNKNOWN_RELATIVE_COMMAND");
      }
      return;
    }

    uint8_t value = rgbwChannel(currentRgbw, channel);
    if (direction > 0 && value < 10) {
      value++;
    } else if (direction < 0 && value > 0) {
      value--;
    }
    setRgbwChannel(currentRgbw, channel, value);
    updateRgbwModelText();

    commandedPowerState = COMMANDED_POWER_ON;
    if (fadeStep) {
      fadeCompletedSteps++;
      setFadeStatus("RUNNING");
    } else {
      setFadeStatus("MODEL_UPDATED");
    }
    return;
  }

  RgbwState staticState = {};
  if (staticRgbwForCommand(commandIndex, staticState)) {
    commandedPowerState = COMMANDED_POWER_ON;
    setRgbwModel(staticState);
    setFadeStatus("MODEL_SYNCED");
    return;
  }

  invalidateRgbwModel("MODEL_UNKNOWN_DYNAMIC_PROGRAM");
}

void updateFade() {
  if (!fadeActive) {
    return;
  }

  if (fadePhase == FADE_PHASE_POWERING_ON) {
    if (fadePowerCommandSentMs == 0 ||
        millis() - fadePowerCommandSentMs < IR_COMMAND_MIN_INTERVAL_MS) {
      return;
    }
    beginFadeRunning();
    return;
  }
  if (fadePhase == FADE_PHASE_POWERING_OFF) {
    return;
  }
  if (fadePhase != FADE_PHASE_RUNNING) {
    cancelFade("FADE_PHASE_INVALID");
    return;
  }

  if (fadeCompletedSteps >= fadeTotalSteps) {
    if (!hasQueuedFadeCommand()) {
      fadeActive = false;
      currentRgbw = fadeGoalRgbw;
      updateRgbwModelText();
      setFadeStatus("COMPLETE");
    }
    return;
  }

  if (irQueueCount != 0) {
    return;
  }

  unsigned long nextDueMs =
    (fadeEffectiveDurationMs * (fadeCompletedSteps + 1UL)) / fadeTotalSteps;
  if (millis() - fadeStartedMs < nextDueMs) {
    return;
  }

  uint8_t remainingSteps = fadeTotalSteps - fadeCompletedSteps;
  if (rgbwIsZero(fadeGoalRgbw) && remainingSteps == 1) {
    fadePhase = FADE_PHASE_POWERING_OFF;
    fadePowerCommandSentMs = 0;
    setFadeStatus("POWERING_OFF");
    if (!enqueueIrCommand(
          IR_COMMAND_POWER_TOGGLE,
          IR_ACTION_EXPECT_OFF,
          FADE_COMMAND_POWER_OFF
        )) {
      cancelFade("POWER_OFF_QUEUE_FAILED");
    }
    return;
  }

  uint8_t selectedChannel = 0xFF;
  uint8_t selectedNextStep = 0;
  uint8_t selectedDelta = 1;
  for (uint8_t channel = 0; channel < 4; channel++) {
    uint8_t start = rgbwChannel(fadeStartRgbw, channel);
    uint8_t goal = rgbwChannel(fadeGoalRgbw, channel);
    uint8_t current = rgbwChannel(currentRgbw, channel);
    uint8_t delta = stepDifference(start, goal);
    uint8_t completed = stepDifference(start, current);
    if (delta == 0 || completed >= delta) {
      continue;
    }

    uint8_t nextStep = completed + 1;
    if (selectedChannel == 0xFF ||
        static_cast<uint16_t>(nextStep) * selectedDelta <
          static_cast<uint16_t>(selectedNextStep) * delta) {
      selectedChannel = channel;
      selectedNextStep = nextStep;
      selectedDelta = delta;
    }
  }

  if (selectedChannel == 0xFF) {
    cancelFade("FADE_MODEL_MISMATCH");
    return;
  }

  bool increase =
    rgbwChannel(fadeGoalRgbw, selectedChannel) >
    rgbwChannel(currentRgbw, selectedChannel);
  constexpr uint8_t minusCommands[] = {
    IR_COMMAND_RED_MINUS,
    IR_COMMAND_GREEN_MINUS,
    IR_COMMAND_BLUE_MINUS,
    IR_COMMAND_WHITE_MINUS
  };
  constexpr uint8_t plusCommands[] = {
    IR_COMMAND_RED_PLUS,
    IR_COMMAND_GREEN_PLUS,
    IR_COMMAND_BLUE_PLUS,
    IR_COMMAND_WHITE_PLUS
  };
  enqueueIrCommand(
    increase ? plusCommands[selectedChannel] : minusCommands[selectedChannel],
    IR_ACTION_NONE,
    FADE_COMMAND_STEP
  );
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

void setNtcResult(bool valid, const char* status) {
  hasNtcReading = valid;
  ntcFault = !valid;
  ntcStatus = status;
  pendingNtcPublish = true;
}

float readAverageNtcRawAdc() {
  uint32_t rawSum = 0;
  for (uint8_t sample = 0; sample < NTC_RAW_SAMPLE_COUNT; sample++) {
    rawSum += static_cast<uint16_t>(analogRead(PIN_NTC));
    delayMicroseconds(250);
  }
  return static_cast<float>(rawSum) / NTC_RAW_SAMPLE_COUNT;
}

void updateNtcMeasurement() {
  unsigned long nowMs = millis();
  if (ntcMeasurementCompletedOnce &&
      nowMs - lastNtcMeasurementMs < NTC_MEASUREMENT_INTERVAL_MS) {
    return;
  }

  ntcMeasurementCompletedOnce = true;
  lastNtcMeasurementMs = nowMs;
  latestNtcRawAdc = readAverageNtcRawAdc();

  if (latestNtcRawAdc <= NTC_RAIL_FAULT_COUNT) {
    setNtcResult(false, "SHORT_TO_GND_OR_OPEN_UPPER");
  } else if (latestNtcRawAdc >= NTC_ADC_MAX_COUNT - NTC_RAIL_FAULT_COUNT) {
    setNtcResult(false, "OPEN_NTC_OR_SHORT_TO_3V3");
  } else {
    latestWaterTemperatureK = static_cast<float>(waterThermistor.readKelvin());
    latestWaterTemperatureC = latestWaterTemperatureK - 273.15f;
    latestWaterTemperatureF = latestWaterTemperatureC * 1.8f + 32.0f;

    bool conversionValid =
      isfinite(latestWaterTemperatureK) && latestWaterTemperatureK > 0.0f;
    bool plausible =
      conversionValid &&
      latestWaterTemperatureC >= NTC_MIN_PLAUSIBLE_C &&
      latestWaterTemperatureC <= NTC_MAX_PLAUSIBLE_C;
    setNtcResult(
      plausible,
      !conversionValid ? "CONVERSION_ERROR" :
      (plausible ? "OK" : "IMPLAUSIBLE_TEMPERATURE")
    );
  }

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("NTC,status="));
    Serial.print(ntcStatus);
    Serial.print(F(",raw_adc="));
    Serial.print(latestNtcRawAdc, 1);
    if (hasNtcReading) {
      Serial.print(F(",temperature_c="));
      Serial.print(latestWaterTemperatureC, 1);
      Serial.print(F(",temperature_f="));
      Serial.print(latestWaterTemperatureF, 1);
      Serial.print(F(",temperature_k="));
      Serial.println(latestWaterTemperatureK, 1);
    } else {
      Serial.println(F(",temperature=unavailable"));
    }
  }
}

void publishNtcValues(bool force) {
  if (!mqtt.isConnected()) {
    return;
  }

  waterTempFaultSensor.setState(ntcFault, force);
  waterTempStatusSensor.setValue(ntcStatus);
  if (hasNtcReading && !ntcFault) {
    waterTemperatureCSensor.setValue(latestWaterTemperatureC, force);
    waterTemperatureFSensor.setValue(latestWaterTemperatureF, force);
    waterTemperatureKSensor.setValue(latestWaterTemperatureK, force);
  }
  pendingNtcPublish = false;
}

void updateNtcPublish() {
  if (pendingNtcPublish) {
    publishNtcValues(true);
  }
}
bool eepromAddressResponds() {
  Wire.beginTransmission(I2C_ADDRESS_EEPROM);
  return Wire.endTransmission() == 0;
}

void setEepromStatus(const char* status) {
  strncpy(eepromStatus, status, sizeof(eepromStatus) - 1);
  eepromStatus[sizeof(eepromStatus) - 1] = '\0';
  pendingEepromPublish = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("EEPROM,status="));
    Serial.println(eepromStatus);
  }
}

void setEepromAvailable(bool available) {
  eepromAvailable = available;
  pendingEepromPublish = true;
}

bool validateEepromHeader(
  const EepromBlobHeader& header,
  uint32_t expectedMagic,
  uint16_t expectedVersion,
  uint16_t expectedLength
) {
  return header.magic == expectedMagic &&
    header.version == expectedVersion &&
    header.length == expectedLength;
}

void loadDefaultPersistentConfig() {
  fanMode = FAN_MODE_MANUAL;
  selectedFanPercent = 0;
  fanMinEffectivePercent = FAN_MIN_EFFECTIVE_PERCENT;
  fanAutoFallback = false;
  fanAutoTargetPercent = 0;
  pumpEnableRequested = false;
  pumpEnablePersistentRequest = false;
  pumpSensorFailureOverride = false;
  pumpWaterConfirmed = false;
  firstPumpWaterCheckDone = false;
  lightMode = LIGHT_MODE_MANUAL;
  standaloneDayHour = STANDALONE_DEFAULT_DAY_HOUR;
  standaloneDayMinute = STANDALONE_DEFAULT_DAY_MINUTE;
  standaloneNightHour = STANDALONE_DEFAULT_NIGHT_HOUR;
  standaloneNightMinute = STANDALONE_DEFAULT_NIGHT_MINUTE;
  standaloneDayPreset = SCHEDULE_PRESET_P2;
  standaloneNightPreset = SCHEDULE_PRESET_OFF;
  standaloneFadeDurationSeconds = STANDALONE_DEFAULT_FADE_SECONDS;
  lightManualOverride = false;
  standaloneReconcilePending = false;
  pendingPumpPublish = true;
  pendingSchedulePublish = true;
  applyCurrentFanMode();
}

PersistentConfigBlob makePersistentConfigBlob() {
  PersistentConfigBlob blob = {};
  blob.header.magic = EEPROM_CONFIG_MAGIC;
  blob.header.version = EEPROM_CONFIG_VERSION;
  blob.header.length = sizeof(PersistentConfigBlob);
  blob.fanMode = static_cast<uint8_t>(fanMode);
  blob.manualPercent = selectedFanPercent;
  blob.minimumPwmPercent = fanMinEffectivePercent;
  blob.pumpEnableRequested = pumpEnablePersistentRequest ? 1 : 0;
  blob.lightMode = static_cast<uint8_t>(lightMode);
  blob.standaloneDayHour = standaloneDayHour;
  blob.standaloneDayMinute = standaloneDayMinute;
  blob.standaloneNightHour = standaloneNightHour;
  blob.standaloneNightMinute = standaloneNightMinute;
  blob.standaloneDayPreset = static_cast<uint8_t>(standaloneDayPreset);
  blob.standaloneNightPreset = static_cast<uint8_t>(standaloneNightPreset);
  blob.standaloneFadeDurationSeconds = standaloneFadeDurationSeconds;
  memset(blob.reserved, 0, sizeof(blob.reserved));
  return blob;
}

bool applyPersistentConfigBlob(const PersistentConfigBlob& blob) {
  if (!validateEepromHeader(
        blob.header,
        EEPROM_CONFIG_MAGIC,
        EEPROM_CONFIG_VERSION,
        sizeof(PersistentConfigBlob)
      )) {
    return false;
  }

  fanMinEffectivePercent = blob.minimumPwmPercent >= 1 && blob.minimumPwmPercent <= 100
    ? blob.minimumPwmPercent
    : FAN_MIN_EFFECTIVE_PERCENT;
  selectedFanPercent = blob.manualPercent <= 100 ? blob.manualPercent : 0;
  selectedFanPercent = normalizeFanPercent(selectedFanPercent);
  fanMode = blob.fanMode == static_cast<uint8_t>(FAN_MODE_AUTO)
    ? FAN_MODE_AUTO
    : FAN_MODE_MANUAL;
  pumpEnablePersistentRequest = blob.pumpEnableRequested == 1;
  pumpEnableRequested = pumpEnablePersistentRequest;
  pumpSensorFailureOverride = false;
  pumpWaterConfirmed = false;
  firstPumpWaterCheckDone = false;
  lightMode = blob.lightMode <= static_cast<uint8_t>(LIGHT_MODE_HA_SCHEDULE)
    ? static_cast<LightMode>(blob.lightMode)
    : LIGHT_MODE_MANUAL;
  standaloneDayHour = blob.standaloneDayHour <= 23
    ? blob.standaloneDayHour
    : STANDALONE_DEFAULT_DAY_HOUR;
  standaloneDayMinute = blob.standaloneDayMinute <= 59
    ? blob.standaloneDayMinute
    : STANDALONE_DEFAULT_DAY_MINUTE;
  standaloneNightHour = blob.standaloneNightHour <= 23
    ? blob.standaloneNightHour
    : STANDALONE_DEFAULT_NIGHT_HOUR;
  standaloneNightMinute = blob.standaloneNightMinute <= 59
    ? blob.standaloneNightMinute
    : STANDALONE_DEFAULT_NIGHT_MINUTE;
  standaloneDayPreset = blob.standaloneDayPreset < static_cast<uint8_t>(SCHEDULE_PRESET_COUNT)
    ? static_cast<SchedulePreset>(blob.standaloneDayPreset)
    : SCHEDULE_PRESET_P2;
  standaloneNightPreset = blob.standaloneNightPreset < static_cast<uint8_t>(SCHEDULE_PRESET_COUNT)
    ? static_cast<SchedulePreset>(blob.standaloneNightPreset)
    : SCHEDULE_PRESET_OFF;
  standaloneFadeDurationSeconds = min(
    blob.standaloneFadeDurationSeconds,
    FADE_MAX_DURATION_SECONDS
  );
  lightManualOverride = false;
  standaloneReconcilePending = lightMode == LIGHT_MODE_STANDALONE;
  applyCurrentFanMode();
  pendingFanPublish = true;
  pendingPumpPublish = true;
  pendingSchedulePublish = true;
  return true;
}

bool writePersistentConfig(const char* reason) {
  if (!eepromAvailable) {
    setEepromStatus("EEPROM_UNAVAILABLE");
    return false;
  }

  PersistentConfigBlob blob = makePersistentConfigBlob();
  uint8_t status = at24c32.write(
    EEPROM_CONFIG_OFFSET,
    reinterpret_cast<uint8_t*>(&blob),
    sizeof(blob)
  );
  if (status == 0) {
    setEepromAvailable(true);
    eepromWriteCount++;
    eepromConfigValid = true;
    setEepromStatus(reason);
  } else {
    setEepromAvailable(false);
    eepromConfigValid = false;
    setEepromStatus("CONFIG_WRITE_ERROR");
  }
  pendingEepromPublish = true;
  return status == 0;
}

bool readPersistentConfig(bool applyConfig) {
  if (!eepromAvailable) {
    setEepromStatus("EEPROM_UNAVAILABLE");
    return false;
  }

  PersistentConfigBlob blob = {};
  uint8_t status = at24c32.read(
    EEPROM_CONFIG_OFFSET,
    reinterpret_cast<uint8_t*>(&blob),
    sizeof(blob)
  );
  if (status != 0) {
    setEepromAvailable(false);
    eepromConfigValid = false;
    setEepromStatus("CONFIG_READ_ERROR");
    pendingEepromPublish = true;
    return false;
  }

  setEepromAvailable(true);
  bool valid = validateEepromHeader(
    blob.header,
    EEPROM_CONFIG_MAGIC,
    EEPROM_CONFIG_VERSION,
    sizeof(PersistentConfigBlob)
  );
  eepromConfigValid = valid;

  if (valid && applyConfig) {
    applyPersistentConfigBlob(blob);
    setEepromStatus("CONFIG_LOADED");
  } else if (valid) {
    setEepromStatus("CONFIG_VALID");
  } else {
    setEepromStatus("CONFIG_INVALID_DEFAULTS");
  }

  pendingEepromPublish = true;
  return valid;
}

bool writePersistentRuntime() {
  if (!eepromAvailable) {
    setEepromStatus("EEPROM_UNAVAILABLE");
    return false;
  }

  PersistentRuntimeBlob blob = {};
  blob.header.magic = EEPROM_RUNTIME_MAGIC;
  blob.header.version = EEPROM_RUNTIME_VERSION;
  blob.header.length = sizeof(PersistentRuntimeBlob);
  blob.bootCount = eepromBootCount;
  uint8_t status = at24c32.write(
    EEPROM_RUNTIME_OFFSET,
    reinterpret_cast<uint8_t*>(&blob),
    sizeof(blob)
  );
  if (status == 0) {
    setEepromAvailable(true);
    eepromWriteCount++;
    setEepromStatus("RUNTIME_SAVED");
  } else {
    setEepromAvailable(false);
    setEepromStatus("RUNTIME_WRITE_ERROR");
  }
  pendingEepromPublish = true;
  return status == 0;
}

void loadAndUpdatePersistentRuntime() {
  if (!eepromAvailable || eepromBootAccountingDone) {
    return;
  }

  PersistentRuntimeBlob blob = {};
  uint8_t status = at24c32.read(
    EEPROM_RUNTIME_OFFSET,
    reinterpret_cast<uint8_t*>(&blob),
    sizeof(blob)
  );
  if (status != 0) {
    setEepromAvailable(false);
    setEepromStatus("RUNTIME_READ_ERROR");
    pendingEepromPublish = true;
    return;
  }

  setEepromAvailable(true);
  bool valid = validateEepromHeader(
    blob.header,
    EEPROM_RUNTIME_MAGIC,
    EEPROM_RUNTIME_VERSION,
    sizeof(PersistentRuntimeBlob)
  );
  eepromBootCount = valid ? blob.bootCount + 1UL : 1UL;
  eepromBootAccountingDone = true;
  writePersistentRuntime();
}

void configureEepromPersistence() {
  if (!eepromAddressResponds()) {
    eepromAvailable = false;
    eepromConfigValid = false;
    setEepromStatus("ADDRESS_MISSING");
    if (!eepromConfigHandled) {
      loadDefaultPersistentConfig();
      eepromConfigHandled = true;
    }
    return;
  }

  uint8_t beginStatus = at24c32.begin(JC_EEPROM::twiClock100kHz);
  eepromAvailable = beginStatus == 0;
  if (!eepromAvailable) {
    eepromConfigValid = false;
    setEepromStatus("BEGIN_FAILED");
    if (!eepromConfigHandled) {
      loadDefaultPersistentConfig();
      eepromConfigHandled = true;
    }
    return;
  }

  LightMode previousLightMode = lightMode;
  bool configValid = readPersistentConfig(true);
  if (configValid) {
    eepromConfigHandled = true;
    if (rtcAvailable) {
      bool enteredStandalone =
        previousLightMode != LIGHT_MODE_STANDALONE &&
        lightMode == LIGHT_MODE_STANDALONE;
      standaloneReconcilePending = enteredStandalone;
      configureDailyAlarms();
      if (enteredStandalone) {
        reconcileStandaloneNow();
      }
    }
  } else if (!eepromConfigHandled) {
    loadDefaultPersistentConfig();
    eepromConfigHandled = true;
  }
  loadAndUpdatePersistentRuntime();
  pendingEepromPublish = true;
}

void updateEepromRecovery() {
  if (!i2cInitialized) {
    return;
  }

  unsigned long nowMs = millis();
  if (nowMs - lastEepromRecoveryAttemptMs < EEPROM_RECOVERY_INTERVAL_MS) {
    return;
  }

  lastEepromRecoveryAttemptMs = nowMs;
  if (!eepromAddressResponds()) {
    if (eepromAvailable || strcmp(eepromStatus, "ADDRESS_MISSING") != 0) {
      setEepromAvailable(false);
      eepromConfigValid = false;
      setEepromStatus("ADDRESS_MISSING");
    }
    return;
  }

  if (!eepromAvailable) {
    configureEepromPersistence();
  }
}

void publishEepromValues(bool force) {
  if (!mqtt.isConnected()) {
    return;
  }

  eepromAvailableSensor.setState(eepromAvailable, force);
  eepromConfigValidSensor.setState(eepromConfigValid, force);
  eepromStatusSensor.setValue(eepromStatus);
  eepromWriteCountSensor.setValue(eepromWriteCount, force);
  pendingEepromPublish = false;
}

void updateEepromPublish() {
  if (pendingEepromPublish) {
    publishEepromValues(true);
  }
}


void onEepromReloadConfigCommand(HAButton* sender) {
  (void)sender;
  LightMode previousLightMode = lightMode;
  if (readPersistentConfig(true)) {
    bool enteredStandalone =
      previousLightMode != LIGHT_MODE_STANDALONE &&
      lightMode == LIGHT_MODE_STANDALONE;
    standaloneReconcilePending = enteredStandalone;
    updatePumpSafety();
    publishFanValues(true);
    publishPumpValues(true);
    configureDailyAlarms();
    if (enteredStandalone) {
      reconcileStandaloneNow();
    }
  }
  publishEepromValues(true);
}

void onEepromDefaultsCommand(HAButton* sender) {
  (void)sender;
  loadDefaultPersistentConfig();
  eepromConfigHandled = true;
  writePersistentConfig("DEFAULTS_SAVED");
  updatePumpSafety();
  publishFanValues(true);
  publishPumpValues(true);
  configureDailyAlarms();
  publishEepromValues(true);
}
bool setBoolIfChanged(bool& target, bool value) {
  if (target == value) {
    return false;
  }
  target = value;
  return true;
}

bool pumpWaterSignalPresent() {
  return liquidInterruptAvailable && hasLiquidReading && latestRawFrequencyHz >= PUMP_SENSOR_MIN_SIGNAL_HZ;
}

bool pumpWaterLevelRecognized() {
  return pumpWaterSignalPresent() && latestClassification.withinTolerance;
}

bool pumpWaterLevelCritical() {
  return pumpWaterLevelRecognized() && latestClassification.level == LEVEL_NO_LIQUID;
}

bool pumpWaterLevelNonCritical() {
  return pumpWaterLevelRecognized() && latestClassification.level != LEVEL_NO_LIQUID;
}

bool pumpCutoffLockoutActive(unsigned long nowMs) {
  return pumpCutoffActive && nowMs - pumpCutoffStartedMs < PUMP_CUTOFF_LOCKOUT_MS;
}

void writePumpRelay(bool on) {
  digitalWrite(PIN_PUMP_RELAY, on ? PUMP_RELAY_ON_LEVEL : PUMP_RELAY_OFF_LEVEL);
  if (setBoolIfChanged(pumpActualState, on)) {
    pendingPumpPublish = true;
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.print(F("PUMP,relay="));
      Serial.println(on ? F("ON") : F("OFF"));
    }
  }
}

void configurePumpRelay() {
  pinMode(PIN_PUMP_RELAY, OUTPUT);
  digitalWrite(PIN_PUMP_RELAY, PUMP_RELAY_OFF_LEVEL);
  pumpActualState = false;
  pumpCutoffStartedMs = 0;
  pendingPumpPublish = true;
}

void updatePumpSafety() {
  bool changed = false;
  bool sensorSignalPresent = pumpWaterSignalPresent();
  bool sensorUnavailable = !sensorSignalPresent;
  bool criticalLevel = pumpWaterLevelCritical();
  bool nonCriticalLevel = pumpWaterLevelNonCritical();
  unsigned long nowMs = millis();
  bool lockoutActive = pumpCutoffLockoutActive(nowMs);

  bool unclassifiedSignal =
    sensorSignalPresent && !criticalLevel && !nonCriticalLevel;
  if (unclassifiedSignal) {
    if (pumpUnclassifiedStartedMs == 0) {
      pumpUnclassifiedStartedMs = nowMs;
    }
  } else {
    pumpUnclassifiedStartedMs = 0;
  }
  bool unclassifiedExpired =
    unclassifiedSignal &&
    nowMs - pumpUnclassifiedStartedMs >= PUMP_UNCLASSIFIED_GRACE_MS;

  changed |= setBoolIfChanged(
    waterSensorUnavailableWarning,
    sensorUnavailable || unclassifiedExpired
  );

  if (!firstPumpWaterCheckDone) {
    changed |= setBoolIfChanged(pumpSensorFailureOverride, false);
    writePumpRelay(false);
    if (changed) {
      pendingPumpPublish = true;
    }
    return;
  }

  bool persistentConfigChanged = false;
  if (criticalLevel && !pumpCutoffActive) {
    changed |= setBoolIfChanged(pumpCutoffActive, true);
    pumpCutoffStartedMs = nowMs;
    lockoutActive = true;
    changed |= setBoolIfChanged(pumpSensorFailureOverride, false);
    changed |= setBoolIfChanged(pumpWaterConfirmed, false);
    changed |= setBoolIfChanged(pumpEnableRequested, false);
    persistentConfigChanged |= setBoolIfChanged(pumpEnablePersistentRequest, false);
  } else if (pumpCutoffActive && lockoutActive) {
    changed |= setBoolIfChanged(pumpSensorFailureOverride, false);
    changed |= setBoolIfChanged(pumpWaterConfirmed, false);
    changed |= setBoolIfChanged(pumpEnableRequested, false);
    persistentConfigChanged |= setBoolIfChanged(pumpEnablePersistentRequest, false);
  } else if (pumpCutoffActive && nonCriticalLevel) {
    changed |= setBoolIfChanged(pumpCutoffActive, false);
  }

  if (nonCriticalLevel) {
    changed |= setBoolIfChanged(pumpWaterConfirmed, true);
    changed |= setBoolIfChanged(pumpSensorFailureOverride, false);
  } else if ((criticalLevel || sensorUnavailable || unclassifiedExpired) &&
             !pumpSensorFailureOverride) {
    changed |= setBoolIfChanged(pumpWaterConfirmed, false);
  }

  if (persistentConfigChanged) {
    writePersistentConfig("CONFIG_SAVED_PUMP_CUTOFF");
  }

  bool maintenanceOverrideAllowed = pumpEnableRequested && pumpSensorFailureOverride && !lockoutActive;
  bool normalRunAllowed = pumpEnableRequested && pumpWaterConfirmed && !pumpCutoffActive;
  writePumpRelay(normalRunAllowed || maintenanceOverrideAllowed);

  if (changed) {
    pendingPumpPublish = true;
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.print(F("PUMP,state,request="));
      Serial.print(pumpEnableRequested ? F("ON") : F("OFF"));
      Serial.print(F(",actual="));
      Serial.print(pumpActualState ? F("ON") : F("OFF"));
      Serial.print(F(",cutoff="));
      Serial.print(pumpCutoffActive ? F("1") : F("0"));
      Serial.print(F(",lockout="));
      Serial.print(pumpCutoffLockoutActive(millis()) ? F("1") : F("0"));
      Serial.print(F(",sensor_unavailable="));
      Serial.print(waterSensorUnavailableWarning ? F("1") : F("0"));
      Serial.print(F(",sensor_override="));
      Serial.print(pumpSensorFailureOverride ? F("1") : F("0"));
      Serial.print(F(",water_confirmed="));
      Serial.println(pumpWaterConfirmed ? F("1") : F("0"));
    }
  }
}

void publishPumpValues(bool force) {
  if (!mqtt.isConnected()) {
    return;
  }

  pumpEnableSwitch.setState(pumpEnableRequested, force);
  pumpCutoffActiveSensor.setState(pumpCutoffActive, force);
  pumpActualStateSensor.setState(pumpActualState, force);
  waterSensorUnavailableWarningSensor.setState(waterSensorUnavailableWarning, force);
  pendingPumpPublish = false;
}

void updatePumpPublish() {
  if (pendingPumpPublish) {
    publishPumpValues(true);
  }
}

void onPumpEnableCommand(bool state, HASwitch* sender) {
  (void)sender;

  bool criticalLevel = pumpWaterLevelCritical();
  bool nonCriticalLevel = pumpWaterLevelNonCritical();
  unsigned long nowMs = millis();
  bool lockoutActive = pumpCutoffLockoutActive(nowMs);
  bool persistentConfigChanged = false;
  const char* persistenceReason = nullptr;

  if (state && !firstPumpWaterCheckDone) {
    setBoolIfChanged(pumpEnableRequested, pumpEnablePersistentRequest);
    setBoolIfChanged(pumpSensorFailureOverride, false);
  } else if (!state) {
    setBoolIfChanged(pumpEnableRequested, false);
    setBoolIfChanged(pumpSensorFailureOverride, false);
    persistentConfigChanged |= setBoolIfChanged(pumpEnablePersistentRequest, false);
    persistenceReason = "CONFIG_SAVED_PUMP_DISABLE";
  } else if (criticalLevel && !pumpCutoffActive) {
    setBoolIfChanged(pumpCutoffActive, true);
    pumpCutoffStartedMs = nowMs;
    setBoolIfChanged(pumpEnableRequested, false);
    setBoolIfChanged(pumpSensorFailureOverride, false);
    setBoolIfChanged(pumpWaterConfirmed, false);
    persistentConfigChanged |= setBoolIfChanged(pumpEnablePersistentRequest, false);
    persistenceReason = "CONFIG_SAVED_PUMP_CUTOFF";
  } else if (lockoutActive) {
    setBoolIfChanged(pumpEnableRequested, false);
    setBoolIfChanged(pumpSensorFailureOverride, false);
    setBoolIfChanged(pumpWaterConfirmed, false);
    persistentConfigChanged |= setBoolIfChanged(pumpEnablePersistentRequest, false);
    persistenceReason = "CONFIG_SAVED_PUMP_LOCKOUT";
  } else if (nonCriticalLevel) {
    setBoolIfChanged(pumpCutoffActive, false);
    setBoolIfChanged(pumpWaterConfirmed, true);
    setBoolIfChanged(pumpSensorFailureOverride, false);
    setBoolIfChanged(pumpEnableRequested, true);
    persistentConfigChanged |= setBoolIfChanged(pumpEnablePersistentRequest, true);
    persistenceReason = "CONFIG_SAVED_PUMP_ENABLE";
  } else {
    setBoolIfChanged(pumpWaterConfirmed, false);
    setBoolIfChanged(pumpSensorFailureOverride, true);
    setBoolIfChanged(pumpEnableRequested, true);
    persistentConfigChanged |= setBoolIfChanged(pumpEnablePersistentRequest, false);
    persistenceReason = "CONFIG_SAVED_PUMP_OVERRIDE_NONPERSISTENT";
  }

  if (persistentConfigChanged && persistenceReason != nullptr) {
    writePersistentConfig(persistenceReason);
  }

  pendingPumpPublish = true;
  updatePumpSafety();
  publishPumpValues(true);
}

uint8_t effectivePercentToArduinoPwm(uint8_t percent) {
  percent = min(percent, static_cast<uint8_t>(100));
  return 255 - ((static_cast<uint16_t>(percent) * 255U) / 100U);
}

uint8_t normalizeFanPercent(uint8_t percent) {
  percent = min(percent, static_cast<uint8_t>(100));
  if (percent > 0 && percent < fanMinEffectivePercent) {
    return fanMinEffectivePercent;
  }
  return percent;
}

uint8_t interpolateFanCurve(
  const FanCurvePoint* points,
  size_t pointCount,
  float input
) {
  if (pointCount == 0 || input < points[0].input) {
    return 0;
  }

  for (size_t i = 1; i < pointCount; i++) {
    if (input <= points[i].input) {
      float span = points[i].input - points[i - 1].input;
      if (span <= 0.0f) {
        return points[i].percent;
      }
      float ratio = (input - points[i - 1].input) / span;
      float output = points[i - 1].percent +
        ratio * (points[i].percent - points[i - 1].percent);
      return normalizeFanPercent(static_cast<uint8_t>(output + 0.5f));
    }
  }

  return normalizeFanPercent(points[pointCount - 1].percent);
}

uint8_t computeAutoFanTargetPercent() {
  if (!sht45Available || !hasSht45Reading) {
    fanAutoFallback = true;
    return FAN_AUTO_FALLBACK_PERCENT;
  }

  fanAutoFallback = false;
  uint8_t temperaturePercent = interpolateFanCurve(
    FAN_TEMPERATURE_CURVE,
    sizeof(FAN_TEMPERATURE_CURVE) / sizeof(FAN_TEMPERATURE_CURVE[0]),
    latestAirTemperatureC
  );
  uint8_t humidityPercent = interpolateFanCurve(
    FAN_HUMIDITY_CURVE,
    sizeof(FAN_HUMIDITY_CURVE) / sizeof(FAN_HUMIDITY_CURVE[0]),
    latestAirHumidityPercent
  );
  return max(temperaturePercent, humidityPercent);
}

const char* fanModeText() {
  return fanMode == FAN_MODE_AUTO ? "AUTO" : "MANUAL";
}

void publishFanValues(bool force) {
  if (!mqtt.isConnected()) {
    return;
  }

  fans.setState(effectiveFanPercent > 0, force);
  fans.setSpeed(effectiveFanPercent, force);
  fanModeSelect.setState(static_cast<int8_t>(fanMode), force);
  fanManualPercentNumber.setState(selectedFanPercent, force);
  fanPwmPercentSensor.setValue(effectiveFanPercent, force);
  fanAutoTargetPercentSensor.setValue(fanAutoTargetPercent, force);
  fanAutoFallbackSensor.setState(fanAutoFallback, force);
  fan1FaultSensor.setState(fan1Fault, force);
  fan2FaultSensor.setState(fan2Fault, force);
  if (fanTachInterruptsAvailable) {
    fan1RpmSensor.setValue(latestFan1Rpm, force);
    fan2RpmSensor.setValue(latestFan2Rpm, force);
  }
  pendingFanPublish = false;
}

void applyEffectiveFanPercent(uint8_t percent) {
  uint8_t normalizedPercent = normalizeFanPercent(percent);
  bool changed = normalizedPercent != effectiveFanPercent;
  effectiveFanPercent = normalizedPercent;
  fanCommandedOn = effectiveFanPercent > 0;
  fanArduinoPwm = effectivePercentToArduinoPwm(effectiveFanPercent);

  if (changed) {
    analogWrite(PIN_FAN_PWM, fanArduinoPwm);
    fanCommandChangedMs = millis();
    fan1Fault = false;
    fan2Fault = false;
  }

  pendingFanPublish = true;

  if (changed && Serial) {
    Serial.print(F("FAN,mode="));
    Serial.print(fanModeText());
    Serial.print(F(",effective="));
    Serial.print(effectiveFanPercent);
    Serial.print(F("%,arduino_pwm="));
    Serial.print(fanArduinoPwm);
    Serial.print(F(",auto_target="));
    Serial.print(fanAutoTargetPercent);
    Serial.print(F(",fallback="));
    Serial.println(fanAutoFallback ? F("1") : F("0"));
  }
}

void applyCurrentFanMode() {
  if (fanMode == FAN_MODE_AUTO) {
    fanAutoTargetPercent = computeAutoFanTargetPercent();
    applyEffectiveFanPercent(fanAutoTargetPercent);
  } else {
    fanAutoFallback = false;
    fanAutoTargetPercent = 0;
    applyEffectiveFanPercent(selectedFanPercent);
  }
}

void updateFanControl(bool force = false) {
  if (!force || fanMode != FAN_MODE_AUTO) {
    return;
  }

  applyCurrentFanMode();
}

void onFanStateCommand(bool state, HAFan* sender) {
  (void)sender;
  fanMode = FAN_MODE_MANUAL;
  if (state) {
    selectedFanPercent = normalizeFanPercent(selectedFanPercent == 0
      ? FAN_DEFAULT_PERCENT
      : selectedFanPercent);
  } else {
    selectedFanPercent = 0;
  }
  applyCurrentFanMode();
  writePersistentConfig("CONFIG_SAVED_FAN_STATE");
  publishFanValues(true);
}

void onFanSpeedCommand(uint16_t speed, HAFan* sender) {
  (void)sender;
  fanMode = FAN_MODE_MANUAL;
  selectedFanPercent = normalizeFanPercent(min(speed, static_cast<uint16_t>(100)));
  applyCurrentFanMode();
  writePersistentConfig("CONFIG_SAVED_FAN_SPEED");
  publishFanValues(true);
}

void onFanModeCommand(int8_t index, HASelect* sender) {
  (void)sender;
  if (index == static_cast<int8_t>(FAN_MODE_AUTO)) {
    fanMode = FAN_MODE_AUTO;
  } else if (index == static_cast<int8_t>(FAN_MODE_MANUAL)) {
    fanMode = FAN_MODE_MANUAL;
  }
  updateFanControl(true);
  writePersistentConfig("CONFIG_SAVED_FAN_MODE");
  publishFanValues(true);
}

void onFanManualPercentCommand(HANumeric number, HANumber* sender) {
  (void)sender;
  if (!number.isSet()) {
    publishFanValues(true);
    return;
  }

  float requested = number.toFloat();
  if (requested <= 0.0f) {
    selectedFanPercent = 0;
  } else {
    selectedFanPercent = normalizeFanPercent(
      min(static_cast<uint8_t>(requested + 0.5f), static_cast<uint8_t>(100))
    );
  }

  if (fanMode == FAN_MODE_MANUAL) {
    applyCurrentFanMode();
  }
  writePersistentConfig("CONFIG_SAVED_MANUAL_PERCENT");
  publishFanValues(true);
}

bool configureFanHardware() {
  digitalWrite(PIN_FAN_PWM, HIGH);
  pinMode(PIN_FAN_PWM, OUTPUT);
  analogWrite(PIN_FAN_PWM, fanArduinoPwm);
  pinMode(PIN_FAN1_TACH, INPUT);
  pinMode(PIN_FAN2_TACH, INPUT);

  if (!pinSupportsExternalInterrupt(PIN_FAN1_TACH) ||
      !pinSupportsExternalInterrupt(PIN_FAN2_TACH)) {
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.println(F("ERROR: D9 or D10 is not interrupt-capable."));
    }
    return false;
  }

  attachInterrupt(PIN_FAN1_TACH, fan1TachIsr, FALLING);
  attachInterrupt(PIN_FAN2_TACH, fan2TachIsr, FALLING);
  noInterrupts();
  lastFan1PulseCount = fan1PulseCount;
  lastFan2PulseCount = fan2PulseCount;
  interrupts();
  lastFanRpmMeasurementMs = millis();

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.println(F("Fan tach interrupts attached: D9=EXTINT4, D10=EXTINT5."));
  }
  return true;
}

void updateFanRpm() {
  unsigned long nowMs = millis();
  unsigned long intervalMs = nowMs - lastFanRpmMeasurementMs;
  if (intervalMs < FAN_RPM_INTERVAL_MS) {
    return;
  }

  unsigned long fan1Total;
  unsigned long fan2Total;
  noInterrupts();
  fan1Total = fan1PulseCount;
  fan2Total = fan2PulseCount;
  interrupts();

  unsigned long fan1Delta = fan1Total - lastFan1PulseCount;
  unsigned long fan2Delta = fan2Total - lastFan2PulseCount;
  lastFan1PulseCount = fan1Total;
  lastFan2PulseCount = fan2Total;
  lastFanRpmMeasurementMs = nowMs;

  latestFan1Rpm = fanTachInterruptsAvailable
    ? (static_cast<float>(fan1Delta) * 60000.0f) /
        (static_cast<float>(FAN_PULSES_PER_REVOLUTION) * intervalMs)
    : 0.0f;
  latestFan2Rpm = fanTachInterruptsAvailable
    ? (static_cast<float>(fan2Delta) * 60000.0f) /
        (static_cast<float>(FAN_PULSES_PER_REVOLUTION) * intervalMs)
    : 0.0f;

  bool graceElapsed = nowMs - fanCommandChangedMs >= FAN_SPINUP_GRACE_MS;
  bool fan1ExpectedToRun =
    fanCommandedOn && effectiveFanPercent >= FAN1_MIN_EXPECTED_PERCENT;
  bool fan2ExpectedToRun =
    fanCommandedOn && effectiveFanPercent >= FAN2_MIN_EXPECTED_PERCENT;
  fan1Fault = fan1ExpectedToRun && graceElapsed &&
    (!fanTachInterruptsAvailable || latestFan1Rpm < FAN_RPM_FAULT_THRESHOLD);
  fan2Fault = fan2ExpectedToRun && graceElapsed &&
    (!fanTachInterruptsAvailable || latestFan2Rpm < FAN_RPM_FAULT_THRESHOLD);
  pendingFanPublish = true;
  publishFanValues(false);

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("FAN,effective="));
    Serial.print(effectiveFanPercent);
    Serial.print(F("%,fan1_rpm="));
    Serial.print(latestFan1Rpm, 1);
    Serial.print(F(",fan2_rpm="));
    Serial.print(latestFan2Rpm, 1);
    Serial.print(F(",fan1_fault="));
    Serial.print(fan1Fault ? F("1") : F("0"));
    Serial.print(F(",fan2_fault="));
    Serial.println(fan2Fault ? F("1") : F("0"));
  }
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

void publishIrState() {
  if (!pendingIrStatePublish || !mqtt.isConnected()) {
    return;
  }

  bool published = true;
  published = irLastCommandSensor.setValue(irLastCommand) && published;
  published = irSendStatusSensor.setValue(irSendStatus) && published;
  published = irQueueDepthSensor.setValue(irQueueCount, true) && published;
  published = irQueueOverflowCountSensor.setValue(irQueueOverflowCount, true) && published;
  if (published) {
    pendingIrStatePublish = false;
  }
}

void publishFadeState() {
  if (!pendingFadePublish || !mqtt.isConnected()) {
    return;
  }

  uint8_t progress = 0;
  if (fadeTotalSteps > 0) {
    progress = static_cast<uint8_t>(
      (static_cast<uint16_t>(fadeCompletedSteps) * 100U) / fadeTotalSteps
    );
  } else if (strcmp(fadeStatus, "ALREADY_AT_TARGET") == 0 ||
             strcmp(fadeStatus, "COMPLETE") == 0) {
    progress = 100;
  }

  bool force = forceFadeRepublish;
  bool published = true;
  published = lightRgbwModelSensor.setValue(rgbwModelText) && published;
  published = fadeActiveSensor.setState(fadeActive, force) && published;
  published = fadeProgressSensor.setValue(progress, force) && published;
  published = fadeStatusSensor.setValue(fadeStatus) && published;
  if (published) {
    pendingFadePublish = false;
    forceFadeRepublish = false;
  }
}

void publishScheduleState() {
  if (!pendingSchedulePublish || !mqtt.isConnected()) {
    return;
  }

  bool force = forceScheduleRepublish;
  bool published = true;
  published = lightModeSelect.setState(static_cast<int8_t>(lightMode), force) && published;
  published = standaloneDayHourNumber.setState(standaloneDayHour, force) && published;
  published = standaloneDayMinuteNumber.setState(standaloneDayMinute, force) && published;
  published = standaloneNightHourNumber.setState(standaloneNightHour, force) && published;
  published = standaloneNightMinuteNumber.setState(standaloneNightMinute, force) && published;
  published = standaloneDayPresetSelect.setState(
    static_cast<int8_t>(standaloneDayPreset),
    force
  ) && published;
  published = standaloneNightPresetSelect.setState(
    static_cast<int8_t>(standaloneNightPreset),
    force
  ) && published;
  published = standaloneFadeDurationNumber.setState(
    standaloneFadeDurationSeconds,
    force
  ) && published;
  published = haScheduleTargetPresetSelect.setState(
    static_cast<int8_t>(haScheduleTargetPreset),
    force
  ) && published;
  published = haScheduleFadeDurationNumber.setState(
    haScheduleFadeDurationSeconds,
    force
  ) && published;
  published = lightScheduleStatusSensor.setValue(lightScheduleStatus) && published;
  published = lightManualOverrideSensor.setState(lightManualOverride, force) && published;
  if (published) {
    pendingSchedulePublish = false;
    forceScheduleRepublish = false;
  }
}

void publishSensorValues(bool force) {
  waterLevelValidSensor.setState(hasLiquidReading && latestClassification.withinTolerance, force);
  lightSensorAvailableSensor.setState(tcsAvailable && tcsInterruptAvailable, force);
  rtcAvailableSensor.setState(rtcAvailable, force);
  publishNtcValues(force);

  if (rtcAvailable && lastSyncedUtcEpoch != 0) {
    DateTime now;
    if (!readRtcDateTime(now)) {
      setRtcAvailable(false, "RTC_READ_FAILED");
    }
  }

  if (hasLiquidReading) {
    waterLevelSensor.setValue(latestClassification.name);
    if (latestClassification.hasWaterHeight) {
      waterLevelMmSensor.setValue(latestClassification.waterHeightMm, force);
    }
  }

  bool hasFreshTcsReading =
    hasTcsReading &&
    tcsAvailable &&
    tcsInterruptAvailable &&
    millis() - latestTcsReadingMs < TCS_STALE_TIMEOUT_MS;
  bool hasNewTcsReading =
    tcsReadingSequence != lastPublishedTcsSequence;

  if (hasFreshTcsReading && (force || hasNewTcsReading)) {
    bool publishTcsForce = force || hasNewTcsReading;
    lightRedPercentSensor.setValue(latestTcsReading.redPercent, publishTcsForce);
    lightGreenPercentSensor.setValue(latestTcsReading.greenPercent, publishTcsForce);
    lightBluePercentSensor.setValue(latestTcsReading.bluePercent, publishTcsForce);
    lightChromaticityXSensor.setValue(latestTcsReading.chromaticityX, publishTcsForce);
    lightChromaticityYSensor.setValue(latestTcsReading.chromaticityY, publishTcsForce);
    lightColorTemperatureSensor.setValue(latestTcsReading.colorTemperatureK, publishTcsForce);
    lightLuxSensor.setValue(latestTcsReading.lux, publishTcsForce);

    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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

    lastPublishedTcsSequence = tcsReadingSequence;
  }
}

void removeDiscoveryEntity(const char* component, const char* uniqueId) {
  char topic[160] = {};
  snprintf(
    topic,
    sizeof(topic),
    "homeassistant/%s/%s/%s/config",
    component,
    AUTOTERRA_HA_UNIQUE_ID,
    uniqueId
  );
  mqtt.publish(topic, "", true);
}

void removeLegacyDiscoveryEntities() {
  removeDiscoveryEntity("sensor", "uptime_seconds");
  removeDiscoveryEntity("button", "eeprom_save_config");
  removeDiscoveryEntity("sensor", "rtc_time");
  removeDiscoveryEntity("sensor", "water_level_frequency");
  removeDiscoveryEntity("sensor", "fan_min_pwm_percent");
  removeDiscoveryEntity("sensor", "eeprom_boot_count");
  removeDiscoveryEntity("number", "fade_target_red");
  removeDiscoveryEntity("number", "fade_target_green");
  removeDiscoveryEntity("number", "fade_target_blue");
  removeDiscoveryEntity("number", "fade_target_white");
  removeDiscoveryEntity("number", "fade_duration_seconds");
  removeDiscoveryEntity("button", "fade_start");
  removeDiscoveryEntity("button", "fade_cancel");
}

void onMqttConnected() {
  mqttConnectedSinceMs = millis();
  mqttDisconnectedSinceMs = 0;
  device.setAvailability(true);
  calibrationOnMqttConnected();

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.println(F("MQTT connected; calibration state republish queued."));
  }
}

void onMqttDisconnected() {
  mqttConnectedSinceMs = 0;
  if (WiFi.status() == WL_CONNECTED && mqttStarted &&
      mqttDisconnectedSinceMs == 0) {
    mqttDisconnectedSinceMs = millis();
  }
  calibrationOnMqttDisconnected();
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.println(F("MQTT disconnected."));
  }
}
void onMqttStateChanged(HAMqtt::ConnectionState state) {
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("MQTT state changed: "));
    Serial.println(static_cast<int>(state));
  }
}

void configureHomeAssistant() {
  device.enableExtendedUniqueIds();
  device.enableSharedAvailability();
  device.enableLastWill();
  device.setName(CALIBRATION_HA_DEVICE_NAME);
  device.setManufacturer(AUTOTERRA_HA_MANUFACTURER);
  device.setModel("Nano 33 IoT Test 19 RGBW model challenge");
  device.setSoftwareVersion("ha-tcs-rgbw-model-challenge-19r3");

  configureCalibrationHomeAssistant();


  waterLevelSensor.setName("Water Level");
  waterLevelSensor.setObjectId("terrarium_water_level");
  waterLevelSensor.setIcon("mdi:waves-arrow-up");
  waterLevelSensor.setForceUpdate(true);
  waterLevelSensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  waterLevelMmSensor.setName("Water Level Height");
  waterLevelMmSensor.setObjectId("terrarium_water_level_mm");
  waterLevelMmSensor.setUnitOfMeasurement("mm");
  waterLevelMmSensor.setStateClass("measurement");
  waterLevelValidSensor.setName("Water Level Valid");
  waterLevelValidSensor.setObjectId("terrarium_water_level_valid");
  waterLevelValidSensor.setIcon("mdi:waves-check");
  waterLevelValidSensor.setCurrentState(false);

  lightRedPercentSensor.setName("Light Red Share");
  lightRedPercentSensor.setObjectId("terrarium_light_red_percent");
  lightRedPercentSensor.setUnitOfMeasurement("%");
  lightRedPercentSensor.setStateClass("measurement");
  lightRedPercentSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightGreenPercentSensor.setName("Light Green Share");
  lightGreenPercentSensor.setObjectId("terrarium_light_green_percent");
  lightGreenPercentSensor.setUnitOfMeasurement("%");
  lightGreenPercentSensor.setStateClass("measurement");
  lightGreenPercentSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightBluePercentSensor.setName("Light Blue Share");
  lightBluePercentSensor.setObjectId("terrarium_light_blue_percent");
  lightBluePercentSensor.setUnitOfMeasurement("%");
  lightBluePercentSensor.setStateClass("measurement");
  lightBluePercentSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightChromaticityXSensor.setName("Light Chromaticity x");
  lightChromaticityXSensor.setObjectId("terrarium_light_chromaticity_x");
  lightChromaticityXSensor.setStateClass("measurement");
  lightChromaticityXSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightChromaticityYSensor.setName("Light Chromaticity y");
  lightChromaticityYSensor.setObjectId("terrarium_light_chromaticity_y");
  lightChromaticityYSensor.setStateClass("measurement");
  lightChromaticityYSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  rtcStatusSensor.setName("RTC Test Status");
  rtcStatusSensor.setObjectId("terrarium_rtc_test_status");
  rtcStatusSensor.setIcon("mdi:alarm");
  rtcAvailableSensor.setName("RTC Available");
  rtcAvailableSensor.setObjectId("terrarium_rtc_available");
  rtcAvailableSensor.setIcon("mdi:clock-check-outline");
  rtcAvailableSensor.setCurrentState(false);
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
  lightColorTemperatureSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightLuxSensor.setName("Light Illuminance");
  lightLuxSensor.setObjectId("terrarium_light_lux");
  lightLuxSensor.setUnitOfMeasurement("lx");
  lightLuxSensor.setDeviceClass("illuminance");
  lightLuxSensor.setStateClass("measurement");
  lightLuxSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightSensorAvailableSensor.setName("Light Sensor Available");
  lightSensorAvailableSensor.setObjectId("terrarium_light_sensor_available");
  lightSensorAvailableSensor.setIcon("mdi:brightness-5");
  lightSensorAvailableSensor.setCurrentState(false);

  airTemperatureSensor.setName("Air Temperature");
  airTemperatureSensor.setObjectId("terrarium_air_temperature");
  airTemperatureSensor.setUnitOfMeasurement("\xC2\xB0" "C");
  airTemperatureSensor.setDeviceClass("temperature");
  airTemperatureSensor.setStateClass("measurement");
  airTemperatureSensor.setForceUpdate(true);
  airTemperatureSensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  airHumiditySensor.setName("Air Humidity");
  airHumiditySensor.setObjectId("terrarium_air_humidity");
  airHumiditySensor.setUnitOfMeasurement("%");
  airHumiditySensor.setDeviceClass("humidity");
  airHumiditySensor.setStateClass("measurement");
  airHumiditySensor.setForceUpdate(true);
  airHumiditySensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  sht45AvailableSensor.setName("SHT45 Available");
  sht45AvailableSensor.setObjectId("terrarium_sht45_available");
  sht45AvailableSensor.setIcon("mdi:thermometer-check");
  sht45AvailableSensor.setCurrentState(false);
  sht45StatusSensor.setName("SHT45 Measurement Status");
  sht45StatusSensor.setObjectId("terrarium_sht45_status");
  sht45StatusSensor.setIcon("mdi:thermometer-lines");

  waterTemperatureCSensor.setName("Water Temperature Celsius");
  waterTemperatureCSensor.setObjectId("terrarium_water_temperature_c");
  waterTemperatureCSensor.setUnitOfMeasurement("\xC2\xB0" "C");
  waterTemperatureCSensor.setDeviceClass("temperature");
  waterTemperatureCSensor.setStateClass("measurement");
  waterTemperatureCSensor.setForceUpdate(true);
  waterTemperatureCSensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  waterTemperatureFSensor.setName("Water Temperature Fahrenheit");
  waterTemperatureFSensor.setObjectId("terrarium_water_temperature_f");
  waterTemperatureFSensor.setUnitOfMeasurement("\xC2\xB0" "F");
  waterTemperatureFSensor.setDeviceClass("temperature");
  waterTemperatureFSensor.setStateClass("measurement");
  waterTemperatureFSensor.setExpireAfter(NTC_ENTITY_EXPIRE_SECONDS);
  waterTemperatureKSensor.setName("Water Temperature Kelvin");
  waterTemperatureKSensor.setObjectId("terrarium_water_temperature_k");
  waterTemperatureKSensor.setUnitOfMeasurement("K");
  waterTemperatureKSensor.setDeviceClass("temperature");
  waterTemperatureKSensor.setStateClass("measurement");
  waterTemperatureKSensor.setExpireAfter(NTC_ENTITY_EXPIRE_SECONDS);
  waterTempFaultSensor.setName("Water Temperature Fault");
  waterTempFaultSensor.setObjectId("terrarium_water_temp_fault");
  waterTempFaultSensor.setIcon("mdi:thermometer-alert");
  waterTempFaultSensor.setCurrentState(true);
  waterTempStatusSensor.setName("Water Temperature Status");
  waterTempStatusSensor.setObjectId("terrarium_water_temp_status");
  waterTempStatusSensor.setIcon("mdi:thermometer-lines");

  fans.setName("Terrarium Fans");
  fans.setObjectId("terrarium_fans");
  fans.setIcon("mdi:fan");
  fans.setSpeedRangeMin(fanMinEffectivePercent);
  fans.setSpeedRangeMax(100);
  fans.setCurrentState(false);
  fans.setCurrentSpeed(0);
  fans.onStateCommand(onFanStateCommand);
  fans.onSpeedCommand(onFanSpeedCommand);
  fanModeSelect.setName("Fan Mode");
  fanModeSelect.setObjectId("terrarium_fan_mode");
  fanModeSelect.setIcon("mdi:fan-auto");
  fanModeSelect.setOptions("AUTO;MANUAL");
  fanModeSelect.setCurrentState(static_cast<int8_t>(fanMode));
  fanModeSelect.onCommand(onFanModeCommand);
  fanManualPercentNumber.setName("Fan Manual Percent");
  fanManualPercentNumber.setObjectId("terrarium_fan_manual_percent");
  fanManualPercentNumber.setUnitOfMeasurement("%");
  fanManualPercentNumber.setIcon("mdi:fan-speed-1");
  fanManualPercentNumber.setMode(HANumber::ModeSlider);
  fanManualPercentNumber.setMin(0);
  fanManualPercentNumber.setMax(100);
  fanManualPercentNumber.setStep(1);
  fanManualPercentNumber.setCurrentState(selectedFanPercent);
  fanManualPercentNumber.onCommand(onFanManualPercentCommand);
  fanPwmPercentSensor.setName("Fan PWM");
  fanPwmPercentSensor.setObjectId("terrarium_fan_pwm_percent");
  fanPwmPercentSensor.setUnitOfMeasurement("%");
  fanPwmPercentSensor.setStateClass("measurement");
  fanPwmPercentSensor.setCurrentValue(static_cast<uint8_t>(0));
  fanAutoTargetPercentSensor.setName("Fan Auto Target");
  fanAutoTargetPercentSensor.setObjectId("terrarium_fan_auto_target_percent");
  fanAutoTargetPercentSensor.setUnitOfMeasurement("%");
  fanAutoTargetPercentSensor.setStateClass("measurement");
  fanAutoTargetPercentSensor.setCurrentValue(static_cast<uint8_t>(0));
  fanAutoFallbackSensor.setName("Fan Auto Fallback");
  fanAutoFallbackSensor.setObjectId("terrarium_fan_auto_fallback");
  fanAutoFallbackSensor.setIcon("mdi:fan-alert");
  fanAutoFallbackSensor.setCurrentState(false);
  fan1RpmSensor.setName("Fan 1 RPM");
  fan1RpmSensor.setObjectId("terrarium_fan1_rpm");
  fan1RpmSensor.setUnitOfMeasurement("rpm");
  fan1RpmSensor.setStateClass("measurement");
  fan2RpmSensor.setName("Fan 2 RPM");
  fan2RpmSensor.setObjectId("terrarium_fan2_rpm");
  fan2RpmSensor.setUnitOfMeasurement("rpm");
  fan2RpmSensor.setStateClass("measurement");
  fan1FaultSensor.setName("Fan 1 Fault");
  fan1FaultSensor.setObjectId("terrarium_fan1_fault");
  fan1FaultSensor.setIcon("mdi:fan-alert");
  fan1FaultSensor.setCurrentState(false);
  fan2FaultSensor.setName("Fan 2 Fault");
  fan2FaultSensor.setObjectId("terrarium_fan2_fault");
  fan2FaultSensor.setIcon("mdi:fan-alert");
  fan2FaultSensor.setCurrentState(false);
  eepromAvailableSensor.setName("EEPROM Available");
  eepromAvailableSensor.setObjectId("terrarium_eeprom_available");
  eepromAvailableSensor.setIcon("mdi:memory");
  eepromAvailableSensor.setCurrentState(false);
  eepromConfigValidSensor.setName("EEPROM Config Valid");
  eepromConfigValidSensor.setObjectId("terrarium_eeprom_config_valid");
  eepromConfigValidSensor.setIcon("mdi:file-check");
  eepromConfigValidSensor.setCurrentState(false);
  eepromStatusSensor.setName("EEPROM Status");
  eepromStatusSensor.setObjectId("terrarium_eeprom_status");
  eepromStatusSensor.setIcon("mdi:database-cog");
  eepromWriteCountSensor.setName("EEPROM Write Count");
  eepromWriteCountSensor.setObjectId("terrarium_eeprom_write_count");
  eepromWriteCountSensor.setStateClass("total_increasing");
  eepromWriteCountSensor.setCurrentValue(static_cast<uint32_t>(0));

  eepromReloadConfigButton.setName("EEPROM Reload Config");
  eepromReloadConfigButton.setObjectId("terrarium_eeprom_reload_config");
  eepromReloadConfigButton.setIcon("mdi:database-refresh");
  eepromReloadConfigButton.onCommand(onEepromReloadConfigCommand);
  eepromDefaultsButton.setName("EEPROM Defaults");
  eepromDefaultsButton.setObjectId("terrarium_eeprom_defaults");
  eepromDefaultsButton.setIcon("mdi:restore");
  eepromDefaultsButton.onCommand(onEepromDefaultsCommand);
  pumpEnableSwitch.setName("Pump Maintenance Enable");
  pumpEnableSwitch.setObjectId("terrarium_pump_enable");
  pumpEnableSwitch.setIcon("mdi:water-pump");
  pumpEnableSwitch.setCurrentState(false);
  pumpEnableSwitch.onCommand(onPumpEnableCommand);
  pumpCutoffActiveSensor.setName("Pump Cutoff Active");
  pumpCutoffActiveSensor.setObjectId("terrarium_pump_cutoff_active");
  pumpCutoffActiveSensor.setIcon("mdi:water-pump-off");
  pumpCutoffActiveSensor.setCurrentState(false);
  pumpActualStateSensor.setName("Pump Actual State");
  pumpActualStateSensor.setObjectId("terrarium_pump_actual_state");
  pumpActualStateSensor.setIcon("mdi:pump");
  pumpActualStateSensor.setCurrentState(false);
  waterSensorUnavailableWarningSensor.setName("Water Sensor Unavailable Warning");
  waterSensorUnavailableWarningSensor.setObjectId("terrarium_water_sensor_unavailable_warning");
  waterSensorUnavailableWarningSensor.setIcon("mdi:waves-alert");
  waterSensorUnavailableWarningSensor.setCurrentState(true);

  manualIrCommandSelect.setName("Manual IR Command");
  manualIrCommandSelect.setObjectId("terrarium_manual_ir_command");
  manualIrCommandSelect.setIcon("mdi:remote");
  manualIrCommandSelect.setOptions(IR_COMMAND_OPTIONS);
  manualIrCommandSelect.setCurrentState(selectedIrCommandIndex);
  manualIrCommandSelect.onCommand(onManualIrCommand);
  manualIrSendButton.setName("Send Manual IR Command");
  manualIrSendButton.setObjectId("terrarium_manual_ir_send");
  manualIrSendButton.setIcon("mdi:send");
  manualIrSendButton.onCommand(onManualIrSendCommand);
  irQueueTestButton.setName("IR Queue Test Sequence");
  irQueueTestButton.setObjectId("terrarium_ir_queue_test");
  irQueueTestButton.setIcon("mdi:format-list-checks");
  irQueueTestButton.onCommand(onIrQueueTestCommand);
  irLastCommandSensor.setName("IR Last Command");
  irLastCommandSensor.setObjectId("terrarium_ir_last_command");
  irLastCommandSensor.setIcon("mdi:remote-tv");
  irSendStatusSensor.setName("IR Send Status");
  irSendStatusSensor.setObjectId("terrarium_ir_send_status");
  irSendStatusSensor.setIcon("mdi:list-status");
  irQueueDepthSensor.setName("IR Queue Depth");
  irQueueDepthSensor.setObjectId("terrarium_ir_queue_depth");
  irQueueDepthSensor.setIcon("mdi:format-list-numbered");
  irQueueDepthSensor.setCurrentValue(static_cast<uint8_t>(0));
  irQueueOverflowCountSensor.setName("IR Queue Overflow Count");
  irQueueOverflowCountSensor.setObjectId("terrarium_ir_queue_overflow_count");
  irQueueOverflowCountSensor.setIcon("mdi:alert-circle-outline");
  irQueueOverflowCountSensor.setStateClass("total_increasing");
  irQueueOverflowCountSensor.setCurrentValue(static_cast<uint32_t>(0));

  lightRgbwModelSensor.setName("Light RGBW Model");
  lightRgbwModelSensor.setObjectId("terrarium_light_rgbw_model");
  lightRgbwModelSensor.setIcon("mdi:palette-outline");

  fadeActiveSensor.setName("Fade Active");
  fadeActiveSensor.setObjectId("terrarium_fade_active");
  fadeActiveSensor.setIcon("mdi:transition");
  fadeActiveSensor.setCurrentState(false);
  fadeProgressSensor.setName("Fade Progress");
  fadeProgressSensor.setObjectId("terrarium_fade_progress");
  fadeProgressSensor.setUnitOfMeasurement("%");
  fadeProgressSensor.setIcon("mdi:progress-clock");
  fadeProgressSensor.setCurrentValue(static_cast<uint8_t>(0));
  fadeStatusSensor.setName("Fade Status");
  fadeStatusSensor.setObjectId("terrarium_fade_status");
  fadeStatusSensor.setIcon("mdi:list-status");

  lightModeSelect.setName("Light Mode");
  lightModeSelect.setObjectId("terrarium_light_mode");
  lightModeSelect.setIcon("mdi:theme-light-dark");
  lightModeSelect.setOptions(LIGHT_MODE_OPTIONS);
  lightModeSelect.setCurrentState(static_cast<int8_t>(lightMode));
  lightModeSelect.onCommand(onLightModeCommand);

  HANumber* standaloneTimeNumbers[] = {
    &standaloneDayHourNumber,
    &standaloneDayMinuteNumber,
    &standaloneNightHourNumber,
    &standaloneNightMinuteNumber
  };
  const char* standaloneTimeNames[] = {
    "Standalone Day Hour",
    "Standalone Day Minute",
    "Standalone Night Hour",
    "Standalone Night Minute"
  };
  const char* standaloneTimeObjectIds[] = {
    "terrarium_standalone_day_time_hour",
    "terrarium_standalone_day_time_minute",
    "terrarium_standalone_night_time_hour",
    "terrarium_standalone_night_time_minute"
  };
  const uint8_t standaloneTimeMaximums[] = {23, 59, 23, 59};
  const uint8_t standaloneTimeValues[] = {
    standaloneDayHour,
    standaloneDayMinute,
    standaloneNightHour,
    standaloneNightMinute
  };
  for (uint8_t index = 0; index < 4; index++) {
    standaloneTimeNumbers[index]->setName(standaloneTimeNames[index]);
    standaloneTimeNumbers[index]->setObjectId(standaloneTimeObjectIds[index]);
    standaloneTimeNumbers[index]->setIcon("mdi:clock-outline");
    standaloneTimeNumbers[index]->setMode(HANumber::ModeBox);
    standaloneTimeNumbers[index]->setMin(0);
    standaloneTimeNumbers[index]->setMax(standaloneTimeMaximums[index]);
    standaloneTimeNumbers[index]->setStep(1);
    standaloneTimeNumbers[index]->setCurrentState(standaloneTimeValues[index]);
    standaloneTimeNumbers[index]->onCommand(onStandaloneTimeCommand);
  }

  standaloneDayPresetSelect.setName("Standalone Day Preset");
  standaloneDayPresetSelect.setObjectId("terrarium_standalone_day_preset");
  standaloneDayPresetSelect.setIcon("mdi:white-balance-sunny");
  standaloneDayPresetSelect.setOptions(SCHEDULE_PRESET_OPTIONS);
  standaloneDayPresetSelect.setCurrentState(static_cast<int8_t>(standaloneDayPreset));
  standaloneDayPresetSelect.onCommand(onStandalonePresetCommand);
  standaloneNightPresetSelect.setName("Standalone Night Preset");
  standaloneNightPresetSelect.setObjectId("terrarium_standalone_night_preset");
  standaloneNightPresetSelect.setIcon("mdi:weather-night");
  standaloneNightPresetSelect.setOptions(SCHEDULE_PRESET_OPTIONS);
  standaloneNightPresetSelect.setCurrentState(static_cast<int8_t>(standaloneNightPreset));
  standaloneNightPresetSelect.onCommand(onStandalonePresetCommand);

  standaloneFadeDurationNumber.setName("Standalone Fade Duration");
  standaloneFadeDurationNumber.setObjectId("terrarium_standalone_fade_duration");
  standaloneFadeDurationNumber.setUnitOfMeasurement("s");
  standaloneFadeDurationNumber.setIcon("mdi:timer-outline");
  standaloneFadeDurationNumber.setMode(HANumber::ModeBox);
  standaloneFadeDurationNumber.setMin(0);
  standaloneFadeDurationNumber.setMax(FADE_MAX_DURATION_SECONDS);
  standaloneFadeDurationNumber.setStep(1);
  standaloneFadeDurationNumber.setCurrentState(standaloneFadeDurationSeconds);
  standaloneFadeDurationNumber.onCommand(onStandaloneFadeDurationCommand);

  haScheduleTargetPresetSelect.setName("HA Schedule Target Preset");
  haScheduleTargetPresetSelect.setObjectId("terrarium_ha_schedule_target_preset");
  haScheduleTargetPresetSelect.setIcon("mdi:lightbulb-auto-outline");
  haScheduleTargetPresetSelect.setOptions(SCHEDULE_PRESET_OPTIONS);
  haScheduleTargetPresetSelect.setCurrentState(static_cast<int8_t>(haScheduleTargetPreset));
  haScheduleTargetPresetSelect.onCommand(onHaSchedulePresetCommand);
  haScheduleFadeDurationNumber.setName("HA Schedule Fade Duration");
  haScheduleFadeDurationNumber.setObjectId("terrarium_ha_schedule_fade_duration");
  haScheduleFadeDurationNumber.setUnitOfMeasurement("s");
  haScheduleFadeDurationNumber.setIcon("mdi:timer-play-outline");
  haScheduleFadeDurationNumber.setMode(HANumber::ModeBox);
  haScheduleFadeDurationNumber.setMin(0);
  haScheduleFadeDurationNumber.setMax(FADE_MAX_DURATION_SECONDS);
  haScheduleFadeDurationNumber.setStep(1);
  haScheduleFadeDurationNumber.setCurrentState(haScheduleFadeDurationSeconds);
  haScheduleFadeDurationNumber.onCommand(onHaScheduleFadeDurationCommand);
  haScheduleTriggerNowButton.setName("HA Schedule Trigger Now");
  haScheduleTriggerNowButton.setObjectId("terrarium_ha_schedule_trigger_now");
  haScheduleTriggerNowButton.setIcon("mdi:play-circle-outline");
  haScheduleTriggerNowButton.onCommand(onHaScheduleTriggerNowCommand);
  lightScheduleStatusSensor.setName("Light Schedule Status");
  lightScheduleStatusSensor.setObjectId("terrarium_light_schedule_status");
  lightScheduleStatusSensor.setIcon("mdi:calendar-clock");
  lightManualOverrideSensor.setName("Light Manual Override");
  lightManualOverrideSensor.setObjectId("terrarium_light_manual_override");
  lightManualOverrideSensor.setIcon("mdi:hand-back-right-outline");
  lightManualOverrideSensor.setCurrentState(false);

  mqtt.onConnected(onMqttConnected);
  mqtt.onDisconnected(onMqttDisconnected);
  mqtt.onStateChanged(onMqttStateChanged);
}

bool configureLiquidSensor() {
  pinMode(PIN_LIQUID_SENSOR, INPUT_PULLUP);
  if (!pinSupportsExternalInterrupt(PIN_LIQUID_SENSOR)) {
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.println(F("ERROR: A1 does not map to an external interrupt."));
    }
    return false;
  }

  attachInterrupt(PIN_LIQUID_SENSOR, liquidPulseIsr, FALLING);
  liquidMeasurementStartedMs = millis();
  lastLiquidPulseTotal = readPulseCount();

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.println(F("IRremote sender initialized on D3 with active-HIGH external driver."));
  }
}

void configureTcsSensor() {
  detachInterrupt(PIN_TCS_INT);
  tcsInterruptAvailable = false;
  resetTcsHardwareInterruptHeartbeat();
  digitalWrite(PIN_TCS_LED, LOW);
  pinMode(PIN_TCS_LED, OUTPUT);
  pinMode(PIN_TCS_INT, INPUT_PULLUP);

  uint8_t sensorId = 0;
  bool idAvailable =
    readTcsRegister(TCS34725_ID, sensorId) &&
    (sensorId == 0x44 || sensorId == 0x4D || sensorId == 0x10);
  bool initialized = idAvailable && tcs.begin(I2C_ADDRESS_TCS34725, &Wire);
  uint8_t enable = 0;

  if (initialized) {
    initialized = writeTcsRegisterChecked(TCS34725_PERS, TCS34725_PERS_NONE);
  }
  if (initialized) {
    initialized = readTcsRegister(TCS34725_ENABLE, enable);
  }
  if (initialized) {
    initialized = writeTcsRegisterChecked(
      TCS34725_ENABLE,
      enable | TCS34725_ENABLE_AIEN
    );
  }
  if (initialized) {
    initialized = clearTcsInterruptChecked();
  }
  if (initialized) {
    initialized = pinSupportsExternalInterrupt(PIN_TCS_INT);
  }

  if (initialized) {
    attachInterrupt(PIN_TCS_INT, tcsDataReadyIsr, FALLING);
    tcsInterruptAvailable = true;
    tcsConsecutiveFailures = 0;
    latestTcsReadingMs = millis();
    lastTcsHealthCheckMs = latestTcsReadingMs;
    calibrationLiveResumeSequence = tcsReadingSequence;
  }

  setTcsAvailable(initialized && tcsInterruptAvailable);
  lightSensorAvailableSensor.setCurrentState(tcsAvailable);

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("TCS34725 initialization: "));
    Serial.println(tcsAvailable ? F("ok") : F("failed"));
    Serial.print(F("TCS34725 ID=0x"));
    Serial.println(sensorId, HEX);
    Serial.print(F("TCS34725 D4 commanded LOW; digital readback="));
    Serial.println(digitalRead(PIN_TCS_LED) == LOW ? F("LOW") : F("HIGH"));
    Serial.print(F("TCS34725 A7 data-ready interrupt: "));
    Serial.println(tcsInterruptAvailable ? F("attached on A7") : F("unavailable"));
  }
}
void updateTcsHealth() {
  if (!i2cInitialized) {
    return;
  }

  unsigned long nowMs = millis();
  if (tcsAvailable) {
    if (nowMs - lastTcsHealthCheckMs < TCS_HEALTH_CHECK_INTERVAL_MS) {
      return;
    }
    lastTcsHealthCheckMs = nowMs;

    bool stale = nowMs - latestTcsReadingMs >= TCS_STALE_TIMEOUT_MS;
    uint8_t sensorId = 0;
    uint8_t status = 0;
    bool idOk =
      readTcsRegister(TCS34725_ID, sensorId) &&
      (sensorId == 0x44 || sensorId == 0x4D || sensorId == 0x10);
    bool statusOk = readTcsRegister(TCS34725_STATUS, status);
    bool sampleLatched = statusOk &&
      (status & TCS34725_STATUS_AINT) != 0 &&
      (status & TCS34725_STATUS_AVALID) != 0;

    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.print(F("TCS34725,health,id_ok="));
      Serial.print(idOk ? F("1") : F("0"));
      Serial.print(F(",status_ok="));
      Serial.print(statusOk ? F("1") : F("0"));
      Serial.print(F(",avalid="));
      Serial.print(statusOk && (status & TCS34725_STATUS_AVALID) ? F("1") : F("0"));
      Serial.print(F(",aint="));
      Serial.println(statusOk && (status & TCS34725_STATUS_AINT) ? F("1") : F("0"));
    }

    if (!idOk || !statusOk) {
      recordTcsCycleFailure("HEALTH_REGISTER_READ_FAILED");
    } else if (stale && sampleLatched) {
      markTcsInterruptPending();
      if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
        Serial.println(F("TCS34725 recovered a latched interrupt."));
      }
    } else if (stale) {
      recordTcsCycleFailure("HEALTH_DATA_STALE");
    }

    if (!tcsAvailable) {
      lastTcsRecoveryAttemptMs = nowMs;
    }
    return;
  }

  if (nowMs - lastTcsRecoveryAttemptMs < TCS_RECOVERY_INTERVAL_MS) {
    return;
  }

  lastTcsRecoveryAttemptMs = nowMs;
  configureTcsSensor();
}
void startSht45Initialization(unsigned long nowMs) {
  lastSht45InitAttemptMs = nowMs;
  sht45.begin(Wire, SHT45_ADDRESS);

  int16_t error = sht45.softReset();
  if (error != 0) {
    sht45InitState = SHT45_READY_TO_INITIALIZE;
    setSht45Available(false);
    setSht45Status("INIT_ERROR", error);
    printSht45Error(F("soft_reset"), error);
    return;
  }

  sht45ResetStartedMs = nowMs;
  sht45InitState = SHT45_WAITING_AFTER_RESET;
  setSht45Status("INITIALIZING");
}

void configureSht45Sensor() {
  startSht45Initialization(millis());
}

void updateSht45Initialization(unsigned long nowMs) {
  if (sht45InitState == SHT45_READY_TO_INITIALIZE) {
    if (nowMs - lastSht45InitAttemptMs >= SHT45_RETRY_INTERVAL_MS) {
      startSht45Initialization(nowMs);
    }
    return;
  }

  if (sht45InitState != SHT45_WAITING_AFTER_RESET ||
      nowMs - sht45ResetStartedMs < SHT45_RESET_WAIT_MS) {
    return;
  }

  uint32_t serialNumber = 0;
  int16_t error = sht45.serialNumber(serialNumber);
  if (error != 0) {
    sht45InitState = SHT45_READY_TO_INITIALIZE;
    lastSht45InitAttemptMs = nowMs;
    setSht45Available(false);
    setSht45Status("INIT_ERROR", error);
    printSht45Error(F("serial_number"), error);
    return;
  }

  sht45InitState = SHT45_READY;
  setSht45Available(true);
  setSht45Status("READY");
  lastSht45MeasurementMs = nowMs - SHT45_MEASUREMENT_INTERVAL_MS;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("SHT45,serial_number="));
    Serial.println(serialNumber);
  }
}

void updateSht45Measurement() {
  unsigned long nowMs = millis();
  updateSht45Initialization(nowMs);

  if (sht45InitState != SHT45_READY ||
      nowMs - lastSht45MeasurementMs < SHT45_MEASUREMENT_INTERVAL_MS) {
    return;
  }

  lastSht45MeasurementMs = nowMs;
  float temperatureC = 0.0f;
  float humidityPercent = 0.0f;
  int16_t error = sht45.measureHighPrecision(temperatureC, humidityPercent);
  if (error != 0) {
    sht45InitState = SHT45_READY_TO_INITIALIZE;
    lastSht45InitAttemptMs = nowMs;
    setSht45Available(false);
    setSht45Status("READ_ERROR", error);
    updateFanControl(true);
    printSht45Error(F("measure_high_precision"), error);
    return;
  }

  bool firstReading = !hasSht45Reading;
  latestAirTemperatureC = temperatureC;
  latestAirHumidityPercent = humidityPercent;
  hasSht45Reading = true;
  setSht45Available(true);
  setSht45Status("OK");
  if (firstReading) {
    pendingSht45Publish = true;
  }
  updateFanControl(true);

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("SHT45,temperature_c="));
    Serial.print(latestAirTemperatureC, 1);
    Serial.print(F(",humidity_percent="));
    Serial.println(latestAirHumidityPercent, 1);
  }
}

bool publishSht45Values(bool force) {
  if (!mqtt.isConnected()) {
    return false;
  }

  sht45AvailableSensor.setState(sht45Available, force);
  sht45StatusSensor.setValue(sht45Status);

  if (hasSht45Reading && sht45Available) {
    airTemperatureSensor.setValue(latestAirTemperatureC, force);
    airHumiditySensor.setValue(latestAirHumidityPercent, force);
  }

  return true;
}

void updateSht45Publish() {
  unsigned long nowMs = millis();
  if (!pendingSht45Publish &&
      nowMs - lastSht45PublishMs < SHT45_PUBLISH_INTERVAL_MS) {
    return;
  }

  bool force = true;
  if (publishSht45Values(force)) {
    pendingSht45Publish = false;
    lastSht45PublishMs = nowMs;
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

DateTime nextDailyAlarm(const DateTime& now, uint8_t hour, uint8_t minute) {
  DateTime target(now.year(), now.month(), now.day(), hour, minute, 0);
  if (target.unixtime() <= now.unixtime()) {
    target = DateTime(target.unixtime() + SECONDS_PER_DAY);
  }
  return target;
}

bool configureDailyAlarms() {
  detachInterrupt(PIN_RTC_INT);
  rtcInterruptAvailable = false;
  clearRtcAlarmInterruptPending();

  if (!rtcAvailable) {
    rtcAlarmsConfigured = false;
    return false;
  }

  DateTime now;
  if (!readRtcDateTime(now)) {
    setRtcAvailable(false, "RTC_READ_FAILED");
    return false;
  }

  rtc.disableAlarm(1);
  rtc.disableAlarm(2);
  rtc.clearAlarm(1);
  rtc.clearAlarm(2);
  rtc.writeSqwPinMode(DS3231_OFF);

  if (lightMode != LIGHT_MODE_STANDALONE) {
    rtcAlarmsConfigured = false;
    bool interruptReady = attachRtcAlarmInterrupt();
    if (!interruptReady) {
      setRtcStatus("RTC_INTERRUPT_STUCK_LOW");
    }
    return interruptReady;
  }

  if (standaloneTimesEqual()) {
    rtcAlarmsConfigured = false;
    attachRtcAlarmInterrupt();
    setLightScheduleStatus("REJECTED_EQUAL_TIMES");
    return false;
  }

  morningAlarmTarget = nextDailyAlarm(now, standaloneDayHour, standaloneDayMinute);
  afternoonAlarmTarget = nextDailyAlarm(now, standaloneNightHour, standaloneNightMinute);

  bool morningOk = rtc.setAlarm1(morningAlarmTarget, DS3231_A1_Date);
  bool afternoonOk = rtc.setAlarm2(afternoonAlarmTarget, DS3231_A2_Date);
  rtcAlarmsConfigured = morningOk && afternoonOk;

  if (!rtcAlarmsConfigured) {
    rtc.disableAlarm(1);
    rtc.disableAlarm(2);
    rtc.clearAlarm(1);
    rtc.clearAlarm(2);
  }

  bool interruptReady = attachRtcAlarmInterrupt();
  if (!interruptReady) {
    rtcAlarmsConfigured = false;
  }

  return rtcAlarmsConfigured && interruptReady;
}

void printAlarmTargets() {
  if (!Serial) {
    return;
  }

  Serial.print(F("RTC Alarm1 day target: "));
  printRtcDateTime(morningAlarmTarget);
  Serial.println();
  Serial.print(F("RTC Alarm2 night target: "));
  printRtcDateTime(afternoonAlarmTarget);
  Serial.println();
}

void configureRtcForNtp() {
  pinMode(PIN_RTC_INT, INPUT_PULLUP);
  detachInterrupt(PIN_RTC_INT);
  rtcInterruptAvailable = false;
  rtcAlarmsConfigured = false;

  bool connected =
    probeI2cAddress(I2C_ADDRESS_RTC) &&
    rtc.begin(&Wire);
  setRtcAvailable(connected, connected ? nullptr : "RTC_NOT_FOUND");

  if (!connected) {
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

  if (!attachRtcAlarmInterrupt()) {
    setRtcStatus("RTC_INTERRUPT_STUCK_LOW");
    return;
  }
  ntpSyncState = NTP_WAITING_FOR_WIFI;
  lastSyncedUtcEpoch = 0;
  bool timeInvalid = true;
  if (!readRtcLostPowerChecked(timeInvalid)) {
    setRtcAvailable(false, "RTC_STATUS_READ_FAILED");
    return;
  }
  if (!timeInvalid && lightMode == LIGHT_MODE_STANDALONE &&
      configureDailyAlarms()) {
    setRtcStatus("WAITING_FOR_ALARMS_NTP_PENDING");
    if (standaloneReconcilePending) {
      reconcileStandaloneNow();
    }
  } else {
    setRtcStatus(timeInvalid ? "RTC_TIME_INVALID" : "WAITING_FOR_NTP");
  }

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("RTC connection: ok, lost_power="));
    Serial.println(timeInvalid ? F("yes") : F("no"));
    Serial.println(F("RTC D2 alarm interrupt attached on falling edges."));
  }
}

void updateRtcRecovery() {
  if (!i2cInitialized || rtcAvailable) {
    return;
  }

  unsigned long nowMs = millis();
  if (nowMs - lastRtcRecoveryAttemptMs < RTC_RECOVERY_INTERVAL_MS) {
    return;
  }

  lastRtcRecoveryAttemptMs = nowMs;
  configureRtcForNtp();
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

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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
    DateTime confirmedTime;
    if (!readRtcDateTime(confirmedTime)) {
      stopNtpUdp();
      setRtcAvailable(false, "RTC_SYNC_VERIFY_FAILED");
      return;
    }

    lastSyncedUtcEpoch = utcEpoch;
    lastSuccessfulNtpSyncMs = nowMs;
    stopNtpUdp();

    if (!configureDailyAlarms() &&
        !(lightMode == LIGHT_MODE_STANDALONE && standaloneTimesEqual())) {
      ntpSyncState = NTP_READY_TO_REQUEST;
      setRtcStatus("ALARM_SETUP_FAILED");
      return;
    }

    ntpSyncState = NTP_SYNCED;
    setRtcStatus(
      lightMode == LIGHT_MODE_STANDALONE
        ? (standaloneTimesEqual() ? "ALARM_CONFIG_INVALID" : "WAITING_FOR_ALARMS")
        : "TIME_SYNCED"
    );
    if (standaloneReconcilePending && lightMode == LIGHT_MODE_STANDALONE) {
      reconcileStandaloneNow();
    }

    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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
  if (mqttStarted && !mqtt.isConnected()) {
    mqttDisconnectedSinceMs = millis();
  }

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("MQTT begin: "));
    Serial.println(mqttStarted ? F("ok") : F("failed"));
  }
}

void hardRecoverMqtt() {
  mqtt.disconnect();
  wifiClient.stop();
  mqttStarted = false;
  mqttConnectedSinceMs = 0;
  mqttDisconnectedSinceMs = 0;
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.println(F("MQTT hard reinitialization after 60 s disconnected."));
  }
}

void updateMqtt() {
  if (WiFi.status() != WL_CONNECTED) {
    mqttDisconnectedSinceMs = 0;
    return;
  }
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
  calibrationOnOtaStart();
  disableWatchdog();
}

void onOtaError(int code, const char* message) {
  (void)code;
  (void)message;
  enableWatchdog();
  feedWatchdog();
}

void beforeOtaApply() {
  // InternalStorage applies the sketch with interrupts disabled. Keep the
  // watchdog stopped until the flash copy resets into the new sketch.
  disableWatchdog();
}

void ensureOtaStarted() {
  if (otaStarted || WiFi.status() != WL_CONNECTED) {
    return;
  }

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

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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
  firstPumpWaterCheckDone = true;

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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

// Read STATUS and all four channels in one auto-increment transaction.
bool getRawData_noDelay(TcsReading& reading) {
  uint8_t status = 0;
  if (!readTcsAtomicSample(reading, status)) {
    clearTcsInterruptChecked();
    recordTcsCycleFailure("SAMPLE_READ_FAILED");
    return false;
  }

  bool aint = (status & TCS34725_STATUS_AINT) != 0;
  bool avalid = (status & TCS34725_STATUS_AVALID) != 0;
  if (!aint || !avalid) {
    clearTcsInterruptChecked();
    recordTcsCycleFailure(!aint && !avalid
      ? "SAMPLE_AINT_AVALID_MISSING"
      : (!aint ? "SAMPLE_AINT_MISSING" : "SAMPLE_AVALID_MISSING"));
    return false;
  }
  if (!clearTcsInterruptChecked()) {
    recordTcsCycleFailure("SAMPLE_CLEAR_FAILED");
    return false;
  }

  recordTcsCycleSuccess();
  return true;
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
  TcsReading reading = latestTcsReading;
  if (!getRawData_noDelay(reading)) {
    return;
  }

  calculateTcsColorMetrics(reading);
  reading.colorTemperatureK = tcs.calculateColorTemperature_dn40(
    reading.red,
    reading.green,
    reading.blue,
    reading.clear
  );
  reading.lux = tcs.calculateLux(reading.red, reading.green, reading.blue);
  latestTcsReading = reading;
  hasTcsReading = true;
  latestTcsReadingMs = millis();
  tcsReadingSequence++;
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
                           uint32_t baselineSequence,
                           bool allowFadeSteps) {
  lampVerificationAction = action;
  lampVerificationBaselineClear = baselineClear;
  lampVerificationBaselineLux = baselineLux;
  lampVerificationBaselineSequence = baselineSequence;
  lampVerificationStartedMs = millis();
  lampVerificationPending = true;
  lampVerificationAllowsFadeSteps = allowFadeSteps;
  setLampActualState("UNKNOWN");

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("TCS,lamp_verify_started,expected="));
    Serial.print(
      action == IR_ACTION_EXPECT_ON ? F("ON") :
      action == IR_ACTION_EXPECT_OFF ? F("OFF") :
      F("DIRECTION")
    );
    Serial.print(F(",baseline_clear="));
    Serial.print(baselineClear);
    Serial.print(F(",baseline_lux="));
    Serial.println(baselineLux);
  }
}

void updateIrOutput() {
  if (irQueueCount == 0) {
    return;
  }

  unsigned long nowMs = millis();
  if (lastIrSendMs != 0 &&
      nowMs - lastIrSendMs < IR_COMMAND_MIN_INTERVAL_MS) {
    return;
  }

  QueuedIrCommand queuedCommand = {};
  if (!dequeueIrCommand(queuedCommand) ||
      queuedCommand.commandIndex >= IR_COMMAND_COUNT) {
    setIrSendStatus("INVALID_COMMAND");
    return;
  }

  const IrCommandDefinition& command =
    IR_COMMANDS[queuedCommand.commandIndex];
  PendingIrAction sendAction =
    queuedCommand.expectedAction == IR_ACTION_DETECT_TOGGLE
      ? expectedManualPowerAction()
      : queuedCommand.expectedAction;
  bool schedulePowerAction =
    queuedCommand.fadeCommandKind == FADE_COMMAND_NONE &&
    (queuedCommand.expectedAction == IR_ACTION_EXPECT_ON ||
     queuedCommand.expectedAction == IR_ACTION_EXPECT_OFF);
  bool directionalVerification = sendAction != IR_ACTION_NONE;
  bool canVerify =
    directionalVerification &&
    hasTcsReading &&
    tcsAvailable &&
    tcsInterruptAvailable;
  uint16_t baselineClear = latestTcsReading.clear;
  uint16_t baselineLux = latestTcsReading.lux;
  uint32_t baselineSequence = tcsReadingSequence;

  lastIrSendMs = nowMs;
  feedWatchdog();
  IrSender.sendNEC(
    IR_TOGGLE_ADDRESS,
    command.command,
    IR_TOGGLE_REPEATS
  );
  feedWatchdog();

  irLastCommand = command.name;
  pendingIrStatePublish = true;
  setIrSendStatus("SENT");
  updateRgbwModelAfterSend(
    queuedCommand.commandIndex,
    queuedCommand.fadeCommandKind
  );
  if (queuedCommand.commandIndex == IR_COMMAND_POWER_TOGGLE &&
      queuedCommand.fadeCommandKind == FADE_COMMAND_NONE) {
    if (sendAction == IR_ACTION_EXPECT_ON) {
      commandedPowerState = COMMANDED_POWER_ON;
    } else if (sendAction == IR_ACTION_EXPECT_OFF) {
      commandedPowerState = COMMANDED_POWER_OFF;
    }
  }

  if (directionalVerification) {
    if (schedulePowerAction) {
      setLampExpectedState(
        sendAction == IR_ACTION_EXPECT_ON ? "ON" : "OFF"
      );
    }

    if (canVerify) {
      startLampVerification(
        sendAction,
        baselineClear,
        baselineLux,
        baselineSequence,
        queuedCommand.fadeCommandKind == FADE_COMMAND_POWER_ON ||
          queuedCommand.fadeCommandKind == FADE_COMMAND_POWER_OFF
      );
    } else {
      lampVerificationPending = false;
      lampVerificationAllowsFadeSteps = false;
      lampVerificationAction = IR_ACTION_NONE;
      setLampActualState("UNKNOWN");
      setIrSendStatus("LAMP_VERIFY_NO_TCS");
    }
  } else if (!(lampVerificationPending &&
               lampVerificationAllowsFadeSteps &&
               queuedCommand.fadeCommandKind == FADE_COMMAND_STEP)) {
    lampVerificationPending = false;
    lampVerificationAllowsFadeSteps = false;
    lampVerificationAction = IR_ACTION_NONE;
  }

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("IR,protocol=NEC,address=0x"));
    Serial.print(IR_TOGGLE_ADDRESS, HEX);
    Serial.print(F(",command=0x"));
    Serial.print(command.command, HEX);
    Serial.print(F(",name="));
    Serial.print(command.name);
    Serial.print(F(",repeats="));
    Serial.print(IR_TOGGLE_REPEATS);
    Serial.print(F(",queue_depth="));
    Serial.println(irQueueCount);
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
      lampVerificationAllowsFadeSteps = false;
      lampVerificationAction = IR_ACTION_NONE;
      setIrSendStatus("LAMP_VERIFY_NO_TCS_DATA");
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

  PendingIrAction verificationAction = lampVerificationAction;
  bool detectDirection = verificationAction == IR_ACTION_DETECT_TOGGLE;
  bool expectedOn = verificationAction == IR_ACTION_EXPECT_ON;
  bool increased = clearDelta >= static_cast<int32_t>(threshold);
  bool decreased = clearDelta <= -static_cast<int32_t>(threshold);
  bool verified = detectDirection
    ? (increased || decreased)
    : (expectedOn ? increased : decreased);

  lampVerificationPending = false;
  lampVerificationAllowsFadeSteps = false;
  lampVerificationAction = IR_ACTION_NONE;

  const char* verifiedState = "UNKNOWN";
  const char* verificationStatus = "LAMP_TOGGLE_VERIFY_FAILED";
  if (verified) {
    bool verifiedOn = detectDirection ? increased : expectedOn;
    verifiedState = verifiedOn ? "ON" : "OFF";
    commandedPowerState = verifiedOn
      ? COMMANDED_POWER_ON
      : COMMANDED_POWER_OFF;
    verificationStatus =
      verifiedOn ? "LAMP_ON_VERIFIED" : "LAMP_OFF_VERIFIED";
  } else if (!detectDirection) {
    verificationStatus =
      expectedOn ? "LAMP_ON_VERIFY_FAILED" : "LAMP_OFF_VERIFY_FAILED";
  }

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("TCS,lamp_verify_result,expected="));
    Serial.print(
      detectDirection ? F("DIRECTION") :
      expectedOn ? F("ON") :
      F("OFF")
    );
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

  setIrSendStatus(verificationStatus);
  setLampActualState(verifiedState);
}

void reconcileStandaloneNow() {
  if (lightMode != LIGHT_MODE_STANDALONE || !rtcAvailable) {
    return;
  }

  DateTime now;
  if (!readRtcDateTime(now)) {
    setLightScheduleStatus("REJECTED_RTC_UNAVAILABLE");
    return;
  }

  uint16_t dayStart =
    static_cast<uint16_t>(standaloneDayHour) * 60U + standaloneDayMinute;
  uint16_t nightStart =
    static_cast<uint16_t>(standaloneNightHour) * 60U + standaloneNightMinute;
  if (standaloneTimesEqual()) {
    setLightScheduleStatus("REJECTED_EQUAL_TIMES");
    return;
  }

  uint16_t nowMinute = static_cast<uint16_t>(now.hour()) * 60U + now.minute();
  bool dayActive = dayStart < nightStart
    ? nowMinute >= dayStart && nowMinute < nightStart
    : nowMinute >= dayStart || nowMinute < nightStart;
  standaloneReconcilePending = false;
  executeSchedulePreset(
    dayActive ? standaloneDayPreset : standaloneNightPreset,
    standaloneFadeDurationSeconds,
    dayActive ? "STANDALONE_DAY_RECONCILED" : "STANDALONE_NIGHT_RECONCILED"
  );
}

void updateRtcAlarms() {
  if (!rtcAvailable || !rtcInterruptAvailable || !rtcAlarmsConfigured ||
      !consumeRtcAlarmInterrupt()) {
    return;
  }

  uint8_t rtcStatusRegister = 0;
  if (!readI2cRegisters(I2C_ADDRESS_RTC, 0x0F, &rtcStatusRegister, 1)) {
    setRtcAvailable(false, "RTC_ALARM_READ_FAILED");
    return;
  }

  bool morningFired = (rtcStatusRegister & 0x01) != 0;
  bool afternoonFired = (rtcStatusRegister & 0x02) != 0;

  if (!morningFired && !afternoonFired) {
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.println(F("RTC,interrupt_without_alarm_flag=1"));
    }
    return;
  }

  rtc.clearAlarm(1);
  rtc.clearAlarm(2);

  const char* alarmStatus = "STANDALONE_AMBIGUOUS_ALARMS";
  if (morningFired && afternoonFired) {
    alarmStatus = "STANDALONE_AMBIGUOUS_ALARMS";
    setLampExpectedState("UNKNOWN");
    setLightScheduleStatus("REJECTED_AMBIGUOUS_ALARMS");
  } else if (morningFired) {
    bool accepted = executeSchedulePreset(
      standaloneDayPreset,
      standaloneFadeDurationSeconds,
      "STANDALONE_DAY_ACCEPTED"
    );
    alarmStatus = accepted ? "STANDALONE_DAY_ALARM" : "SCHEDULE_REJECTED";
  } else if (afternoonFired) {
    bool accepted = executeSchedulePreset(
      standaloneNightPreset,
      standaloneFadeDurationSeconds,
      "STANDALONE_NIGHT_ACCEPTED"
    );
    alarmStatus = accepted ? "STANDALONE_NIGHT_ALARM" : "SCHEDULE_REJECTED";
  }

  if (!configureDailyAlarms()) {
    setRtcStatus("ALARM_REARM_FAILED");
    return;
  }

  setRtcStatus(alarmStatus);

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("RTC alarm interrupt: alarm1="));
    Serial.print(morningFired ? F("set") : F("not_set"));
    Serial.print(F(", alarm2="));
    Serial.print(afternoonFired ? F("set") : F("not_set"));
    Serial.print(F(", D2_after_clear="));
    Serial.println(digitalRead(PIN_RTC_INT) == HIGH ? F("HIGH") : F("LOW"));
    printAlarmTargets();
  }
}

bool restartI2cSubsystem(const char* reason) {
  i2cSubsystemConfigured = false;
  stopNtpUdp();
  setSht45Available(false);
  setSht45Status(reason);
  sht45InitState = SHT45_READY_TO_INITIALIZE;
  setTcsAvailable(false);
  setRtcAvailable(false, reason);
  eepromAvailable = false;
  setEepromStatus(reason);

  if (!recoverAndStartI2cBus()) {
    setSht45Status("I2C_BUS_STUCK");
    setRtcAvailable(false, "I2C_BUS_STUCK");
    eepromAvailable = false;
    setEepromStatus("I2C_BUS_STUCK");
    return false;
  }

  configureEepromPersistence();
  configureSht45Sensor();
  configureTcsSensor();
  configureRtcForNtp();
  i2cSubsystemConfigured = true;
  allI2cUnavailableSinceMs = 0;
  return true;
}

void updateI2cRuntimeRecovery() {
  if (!i2cInitialized || !i2cSubsystemConfigured) {
    return;
  }

  unsigned long nowMs = millis();
  if (sht45Available || tcsAvailable || rtcAvailable) {
    allI2cUnavailableSinceMs = 0;
    return;
  }

  if (allI2cUnavailableSinceMs == 0) {
    allI2cUnavailableSinceMs = nowMs;
    return;
  }

  if (nowMs - allI2cUnavailableSinceMs < I2C_ALL_UNAVAILABLE_RECOVERY_MS ||
      nowMs - lastI2cBusRecoveryMs < I2C_STARTUP_RETRY_MS) {
    return;
  }

  lastI2cBusRecoveryMs = nowMs;
  lastI2cInitAttemptMs = nowMs;
  restartI2cSubsystem("I2C_BUS_RECOVERING");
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
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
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
    Serial.print(lampActualState);
    Serial.print(F(",sht45_available="));
    Serial.print(sht45Available ? F("1") : F("0"));
    Serial.print(F(",sht45_status="));
    Serial.print(sht45Status);
    Serial.print(F(",ntc_fault="));
    Serial.print(ntcFault ? F("1") : F("0"));
    Serial.print(F(",ntc_status="));
    Serial.print(ntcStatus);
    Serial.print(F(",fan_mode="));
    Serial.print(fanModeText());
    Serial.print(F(",fan_pwm="));
    Serial.print(effectiveFanPercent);
    Serial.print(F(",fan_auto_target="));
    Serial.print(fanAutoTargetPercent);
    Serial.print(F(",fan_auto_fallback="));
    Serial.print(fanAutoFallback ? F("1") : F("0"));
    Serial.print(F(",eeprom_available="));
    Serial.print(eepromAvailable ? F("1") : F("0"));
    Serial.print(F(",eeprom_config_valid="));
    Serial.print(eepromConfigValid ? F("1") : F("0"));
    Serial.print(F(",eeprom_status="));
    Serial.print(eepromStatus);
    Serial.print(F(",eeprom_boot_count="));
    Serial.print(eepromBootCount);
    Serial.print(F(",eeprom_write_count="));
    Serial.print(eepromWriteCount);
    Serial.print(F(",pump_request="));
    Serial.print(pumpEnableRequested ? F("1") : F("0"));
    Serial.print(F(",pump_actual="));
    Serial.print(pumpActualState ? F("1") : F("0"));
    Serial.print(F(",pump_cutoff="));
    Serial.print(pumpCutoffActive ? F("1") : F("0"));
    Serial.print(F(",water_sensor_unavailable="));
    Serial.print(waterSensorUnavailableWarning ? F("1") : F("0"));
    Serial.print(F(",ir_queue_depth="));
    Serial.print(irQueueCount);
    Serial.print(F(",ir_status="));
    Serial.print(irSendStatus);
    Serial.print(F(",rgbw_model="));
    Serial.print(rgbwModelText);
    Serial.print(F(",commanded_power="));
    Serial.print(commandedPowerText());
    Serial.print(F(",fade_active="));
    Serial.print(fadeActive ? F("1") : F("0"));
    Serial.print(F(",fade_status="));
    Serial.print(fadeStatus);
    Serial.print(F(",light_mode="));
    Serial.print(lightModeText());
    Serial.print(F(",schedule_status="));
    Serial.print(lightScheduleStatus);
    Serial.print(F(",manual_override="));
    Serial.println(lightManualOverride ? F("1") : F("0"));
  }
}

void updateI2cInitialization() {
  if (i2cInitialized) {
    return;
  }

  unsigned long nowMs = millis();
  bool networkReady =
    WiFi.status() == WL_CONNECTED &&
    otaStarted &&
    mqttStarted &&
    mqtt.isConnected() &&
    mqttConnectedSinceMs != 0 &&
    nowMs - mqttConnectedSinceMs >= I2C_AFTER_MQTT_GRACE_MS;
  bool startupGraceExpired = nowMs >= I2C_STARTUP_GRACE_MS;
  if ((!networkReady && !startupGraceExpired) ||
      (lastI2cInitAttemptMs != 0 &&
       nowMs - lastI2cInitAttemptMs < I2C_STARTUP_RETRY_MS)) {
    return;
  }

  lastI2cInitAttemptMs = nowMs;
  if (!restartI2cSubsystem("I2C_INITIALIZING")) {
    return;
  }

  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.println(F("I2C subsystem initialized after network readiness or 20 s rescue window."));
  }
}

void configureSafePinStates() {
  digitalWrite(PIN_IR_SEND, LOW);
  pinMode(PIN_IR_SEND, OUTPUT);
  digitalWrite(PIN_TCS_LED, LOW);
  pinMode(PIN_TCS_LED, OUTPUT);
  digitalWrite(PIN_FAN_PWM, HIGH);
  pinMode(PIN_FAN_PWM, OUTPUT);
  digitalWrite(PIN_PUMP_RELAY, PUMP_RELAY_OFF_LEVEL);
  pinMode(PIN_PUMP_RELAY, OUTPUT);
  pinMode(PIN_RTC_32KHZ, INPUT_PULLUP);
  pinMode(PIN_RTC_INT, INPUT_PULLUP);
  pinMode(PIN_TCS_INT, INPUT_PULLUP);
}

void setup() {
  captureResetDiagnostics();
  configureSafePinStates();
  setLoopPhase(LOOP_PHASE_SETUP);
  fanTachInterruptsAvailable = configureFanHardware();
  configurePumpRelay();

  Serial.begin(115200);
  unsigned long serialStartMs = millis();
  while (!Serial && millis() - serialStartMs < AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS) {
    // Keep standalone boot and OTA reachability independent from Serial.
  }

  if (Serial) {
    Serial.print(F("BOOT sketch="));
    Serial.print(SKETCH_IDENTITY);
    Serial.print(F(",reset="));
    Serial.print(bootResetCause);
    Serial.print(F(",watchdog_phase="));
    Serial.println(bootWatchdogPhase);
#ifdef AUTOTERRA_USING_EXAMPLE_CREDENTIALS
    Serial.println(F("WARNING credentials=example"));
#endif
  }
  analogReadResolution(NTC_ADC_RESOLUTION_BITS);
  pinMode(PIN_NTC, INPUT);
  configureHomeAssistant();
  configureIrOutput();
  liquidInterruptAvailable = configureLiquidSensor();

  if (WiFi.status() == WL_NO_MODULE) {
    wifiModuleAvailable = false;
    if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.println(F("FATAL: WiFiNINA module was not found. WiFi, MQTT, and OTA are unavailable."));
    }
  }

  enableWatchdog();
  feedWatchdog();
  beginWifiAttempt(millis());
  setLoopPhase(LOOP_PHASE_IDLE);
}

void loop() {
  feedWatchdog();

  setLoopPhase(LOOP_PHASE_WIFI);
  updateWifi();
  setLoopPhase(LOOP_PHASE_OTA);
  updateOta();
  setLoopPhase(LOOP_PHASE_MQTT);
  ensureMqttStarted();
  updateMqtt();

  setLoopPhase(LOOP_PHASE_SENSORS);
  updateLiquidSensor();
  updatePumpSafety();
  updateNtcMeasurement();
  updateFanRpm();

  setLoopPhase(LOOP_PHASE_I2C);
  updateI2cInitialization();
  updateTcsHardwareInterruptHeartbeat();

  if (i2cInitialized) {
    setLoopPhase(LOOP_PHASE_SENSORS);
    if (!calibrationOwnsLight()) {
      updateTcsSensor();
      updateTcsHealth();
    }
    updateSht45Measurement();
    updateRtcRecovery();
    updateEepromRecovery();
    if (!calibrationOwnsLight()) {
      updateLampVerification();
      updateRtcAlarms();
    }
    setLoopPhase(LOOP_PHASE_RTC);
    updateNtpSync();
    setLoopPhase(LOOP_PHASE_I2C);
    updateI2cRuntimeRecovery();
  }

  setLoopPhase(LOOP_PHASE_CALIBRATION);
  updateCalibrationRunner();
  if (!calibrationOwnsLight()) {
    updateFade();
    updateIrOutput();
  }

  setLoopPhase(LOOP_PHASE_PUBLISH);
  printPeriodicSerialStatus();

  setLoopPhase(LOOP_PHASE_IDLE);
  feedWatchdog();
}
