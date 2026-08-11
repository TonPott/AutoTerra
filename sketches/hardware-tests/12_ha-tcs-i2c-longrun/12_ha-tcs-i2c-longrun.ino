#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFiNINA.h>
#include <ArduinoOTA.h>
#include <ArduinoHA.h>
#include <Adafruit_TCS34725.h>
#include <string.h>
#if __has_include("Credentials.h")
#include "Credentials.h"
#else
#include "../../../Credentials.example.h"
#define AUTOTERRA_USING_EXAMPLE_CREDENTIALS 1
#endif
constexpr uint8_t PIN_TCS_LED = 4, PIN_TCS_INT = A7, PIN_IR_SEND = 3,
                  PIN_FAN_PWM = 6, PIN_PUMP_RELAY = 11;
constexpr bool PUMP_RELAY_ACTIVE_HIGH = true;
constexpr uint8_t PUMP_RELAY_OFF_LEVEL = PUMP_RELAY_ACTIVE_HIGH ? LOW : HIGH;
constexpr uint8_t I2C_ADDRESS_TCS34725 = 0x29,
                  TCS_COMMAND_AUTO_INCREMENT = 0x20,
                  TCS_COMMAND_CLEAR_INTERRUPT = 0x66;
constexpr uint8_t HA_ENTITY_COUNT = 25;
constexpr uint16_t TCS_ENTITY_EXPIRE_SECONDS = 30;
constexpr unsigned long TCS_PUBLISH_INTERVAL_MS = 10000UL,
                        TCS_STALE_WINDOW_MS = 2000UL,
                        TCS_RECOVERY_INTERVAL_MS = 10000UL,
                        I2C_STARTUP_GRACE_MS = 20000UL,
                        MQTT_STABLE_BEFORE_I2C_MS = 5000UL,
                        MQTT_HARD_RECOVERY_MS = 60000UL;
constexpr uint8_t TCS_FAILURE_CONFIRMATIONS = 3;
constexpr float TCS_CPL = (153.6f * 1.0f) / (310.0f * 1.0f * 1.0f);
constexpr const char *TCS_LONGRUN_HA_UNIQUE_ID = "autoterra_tcs_i2c_longrun";
constexpr const char *TCS_LONGRUN_HA_DEVICE_NAME = "AutoTerra TCS I2C Longrun";
constexpr const char *SKETCH_IDENTITY = "12_ha-tcs-i2c-longrun.ino - 1r4";
constexpr const char *SKETCH_SOFTWARE_VERSION = "12_ha-tcs-i2c-longrun-1r4";
constexpr const char *LEGACY_SAMPLE_RECORD_OBJECT_ID = "tcs_sample_record";
constexpr uint32_t WATCHDOG_BREADCRUMB_MAGIC = 0xA57E0000UL;
enum LoopPhase : uint8_t {
  LOOP_PHASE_IDLE = 0,
  LOOP_PHASE_SETUP,
  LOOP_PHASE_WIFI,
  LOOP_PHASE_OTA,
  LOOP_PHASE_MQTT_START,
  LOOP_PHASE_MQTT_LOOP,
  LOOP_PHASE_LEGACY_CLEANUP,
  LOOP_PHASE_I2C_STARTUP,
  LOOP_PHASE_TCS_MEASUREMENT,
  LOOP_PHASE_TCS_STALE_MONITOR,
  LOOP_PHASE_TCS_RECOVERY,
  LOOP_PHASE_HA_PUBLISH,
  LOOP_PHASE_SERIAL_STATUS
};
struct RetainedLoopPhaseWords {
  uint32_t word;
  uint32_t inverseWord;
};
volatile RetainedLoopPhaseWords retainedLoopPhaseWords
    __attribute__((section(".noinit")));
struct TcsReading {
  uint16_t red, green, blue, clear, colorTemperatureK;
  uint32_t lux;
  uint8_t statusRegister;
};
WiFiClient wifiClient;
HADevice device(TCS_LONGRUN_HA_UNIQUE_ID);
HAMqtt mqtt(wifiClient, device, HA_ENTITY_COUNT);
HASensorNumber uptimeSensor("uptime_seconds");
HASensor resetCauseSensor("reset_cause"),
    sketchIdentitySensor("sketch_identity"),
    lastWatchdogPhaseSensor("last_watchdog_phase");
HABinarySensor tcsAvailableSensor("tcs_available");
HASensor tcsStatusSensor("tcs_status");
HASensorNumber tcsStatusRegisterSensor("tcs_status_register"),
    tcsInterruptCountSensor("tcs_interrupt_count"),
    tcsSampleCountSensor("tcs_sample_count"),
    tcsStaleCountSensor("tcs_stale_count"),
    tcsI2cErrorCountSensor("tcs_i2c_error_count"),
    tcsRecoveryCountSensor("tcs_recovery_count"),
    tcsAintMissingCountSensor("tcs_aint_missing_count"),
    tcsAvalidMissingCountSensor("tcs_avalid_missing_count"),
    mqttRecoveryCountSensor("mqtt_recovery_count"),
    wifiDisconnectCountSensor("wifi_disconnect_count"),
    mqttDisconnectCountSensor("mqtt_disconnect_count");
HASensor tcsLastErrorSensor("tcs_last_error");
HASensorNumber lightRedSensor("light_red_raw"),
    lightGreenSensor("light_green_raw"), lightBlueSensor("light_blue_raw"),
    lightClearSensor("light_clear_raw"), lightLuxSensor("light_lux"),
    lightColorTemperatureSensor("light_color_temperature"),
    tcsSampleAgeSensor("tcs_sample_age_ms");
Adafruit_TCS34725 tcs(TCS34725_INTEGRATIONTIME_154MS, TCS34725_GAIN_1X);
volatile bool tcsInterruptPending = false;
volatile uint32_t tcsInterruptCount = 0;
bool wifiModuleAvailable = true, mqttStarted = false, otaStarted = false,
     i2cStarted = false, i2cStartupAttempted = false, tcsAvailable = false,
     tcsInterruptAvailable = false, hasTcsReading = false,
     pendingRepublish = true, legacyTopicCleanupPending = false,
     legacyTopicsCleaned = false;
int lastWifiStatus = WL_IDLE_STATUS;
uint32_t tcsSampleCount = 0, tcsStaleCount = 0, tcsI2cErrorCount = 0,
         tcsRecoveryCount = 0, tcsAintMissingCount = 0,
         tcsAvalidMissingCount = 0, mqttRecoveryCount = 0,
         wifiDisconnectCount = 0, mqttDisconnectCount = 0;
uint8_t tcsConsecutiveFailures = 0, lastTcsStatusRegister = 0;
unsigned long lastWifiAttemptMs = 0, mqttConnectedSinceMs = 0,
              mqttDisconnectedSinceMs = 0, lastPublishMs = 0,
              lastSerialStatusMs = 0, lastTcsReadingMs = 0,
              lastTcsStaleCheckMs = 0, lastTcsRecoveryMs = 0;
TcsReading latestTcsReading = {};
const char *bootResetCause = "BOOT_RESET";
const char *lastWatchdogPhase = "NOT_WATCHDOG_RESET";
const char *tcsStatus = "NOT_STARTED";
char tcsLastError[80] = "NONE";
const char *optionalCredential(const char *v) {
  return v && strlen(v) > 0 ? v : nullptr;
}
void waitForWatchdogSync() {
#if defined(ARDUINO_ARCH_SAMD)
  while (WDT->STATUS.bit.SYNCBUSY) {
  }
#endif
}
void enableWatchdog() {
#if defined(ARDUINO_ARCH_SAMD)
  // OSCULP32K / 64 and a 16K-cycle period yield approximately 32 seconds.
  GCLK->GENDIV.reg = GCLK_GENDIV_ID(2) | GCLK_GENDIV_DIV(5);
  while (GCLK->STATUS.bit.SYNCBUSY) {
  }
  GCLK->GENCTRL.reg = GCLK_GENCTRL_ID(2) | GCLK_GENCTRL_SRC_OSCULP32K |
                      GCLK_GENCTRL_DIVSEL | GCLK_GENCTRL_GENEN;
  while (GCLK->STATUS.bit.SYNCBUSY) {
  }
  GCLK->CLKCTRL.reg =
      GCLK_CLKCTRL_ID_WDT | GCLK_CLKCTRL_GEN_GCLK2 | GCLK_CLKCTRL_CLKEN;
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
const char *loopPhaseName(uint8_t phase) {
  switch (phase) {
  case LOOP_PHASE_IDLE:
    return "IDLE";
  case LOOP_PHASE_SETUP:
    return "SETUP";
  case LOOP_PHASE_WIFI:
    return "WIFI";
  case LOOP_PHASE_OTA:
    return "OTA";
  case LOOP_PHASE_MQTT_START:
    return "MQTT_START";
  case LOOP_PHASE_MQTT_LOOP:
    return "MQTT_LOOP";
  case LOOP_PHASE_LEGACY_CLEANUP:
    return "LEGACY_CLEANUP";
  case LOOP_PHASE_I2C_STARTUP:
    return "I2C_STARTUP";
  case LOOP_PHASE_TCS_MEASUREMENT:
    return "TCS_MEASUREMENT";
  case LOOP_PHASE_TCS_STALE_MONITOR:
    return "TCS_STALE_MONITOR";
  case LOOP_PHASE_TCS_RECOVERY:
    return "TCS_RECOVERY";
  case LOOP_PHASE_HA_PUBLISH:
    return "HA_PUBLISH";
  case LOOP_PHASE_SERIAL_STATUS:
    return "SERIAL_STATUS";
  default:
    return "UNKNOWN_PHASE";
  }
}
void setLoopPhase(LoopPhase phase) {
  uint8_t value = static_cast<uint8_t>(phase);
  uint32_t word = WATCHDOG_BREADCRUMB_MAGIC |
                  (static_cast<uint32_t>(value) << 8) |
                  static_cast<uint8_t>(~value);
  retainedLoopPhaseWords.word = word;
  retainedLoopPhaseWords.inverseWord = ~word;
}
const char *decodeRetainedLoopPhase(bool watchdogReset) {
  if (!watchdogReset)
    return "NOT_WATCHDOG_RESET";
  uint32_t word = retainedLoopPhaseWords.word;
  uint8_t value = static_cast<uint8_t>((word >> 8) & 0xFF),
          inverse = static_cast<uint8_t>(word & 0xFF);
  if (retainedLoopPhaseWords.inverseWord != ~word ||
      (word & 0xFFFF0000UL) != WATCHDOG_BREADCRUMB_MAGIC ||
      static_cast<uint8_t>(~value) != inverse)
    return "INVALID_BREADCRUMB";
  return loopPhaseName(value);
}
bool pinSupportsExternalInterrupt(uint8_t pin) {
  EExt_Interrupts e = g_APinDescription[pin].ulExtInt;
  return e != EXTERNAL_INT_NONE && e != EXTERNAL_INT_NMI;
}
void tcsDataReadyIsr() {
  tcsInterruptCount++;
  tcsInterruptPending = true;
}
bool readTcsInterruptPending() {
  noInterrupts();
  bool p = tcsInterruptPending;
  interrupts();
  return p;
}
void clearTcsInterruptPending() {
  noInterrupts();
  tcsInterruptPending = false;
  interrupts();
}
uint32_t readTcsInterruptCount() {
  noInterrupts();
  uint32_t c = tcsInterruptCount;
  interrupts();
  return c;
}
void setTcsStatus(const char *s) {
  tcsStatus = s;
  if (Serial) {
    Serial.print(F("TCS,status="));
    Serial.println(s);
  }
}
void setTcsLastError(const char *e) {
  strncpy(tcsLastError, e, sizeof(tcsLastError) - 1);
  tcsLastError[sizeof(tcsLastError) - 1] = '\0';
  if (Serial) {
    Serial.print(F("TCS,last_error="));
    Serial.println(tcsLastError);
  }
}
const char *wireErrorDetail(uint8_t c) {
  switch (c) {
  case 1:
    return "DATA_TOO_LONG";
  case 2:
    return "ADDRESS_NACK";
  case 3:
    return "DATA_NACK";
  case 4:
    return "OTHER";
  case 5:
    return "TIMEOUT";
  default:
    return "UNKNOWN";
  }
}
void recordI2cError(const char *op, const char *d) {
  tcsI2cErrorCount++;
  char m[sizeof(tcsLastError)];
  snprintf(m, sizeof(m), "%s_%s", op, d);
  setTcsLastError(m);
}
void recordI2cReadLengthError(const char *op, size_t got, size_t expected) {
  tcsI2cErrorCount++;
  char m[sizeof(tcsLastError)];
  snprintf(m, sizeof(m), "%s_READ_SHORT_%u_OF_%u", op, (unsigned)got,
           (unsigned)expected);
  setTcsLastError(m);
}
const char *decodeResetCause() {
#if defined(ARDUINO_ARCH_SAMD)
  uint8_t c = PM->RCAUSE.reg;
  if (c & PM_RCAUSE_WDT)
    return "BOOT_WATCHDOG_RESET";
  if (c & PM_RCAUSE_SYST)
    return "BOOT_SYSTEM_RESET";
  if (c & PM_RCAUSE_EXT)
    return "BOOT_EXTERNAL_RESET";
  if (c & PM_RCAUSE_BOD33 || c & PM_RCAUSE_BOD12)
    return "BOOT_BROWNOUT_RESET";
  if (c & PM_RCAUSE_POR)
    return "BOOT_POWER_ON";
#endif
  return "BOOT_RESET";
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
  pinMode(PIN_TCS_INT, INPUT_PULLUP);
}
bool recoverAndStartI2cBus() {
  if (i2cStarted) {
    Wire.end();
    i2cStarted = false;
  }
  pinMode(PIN_WIRE_SDA, INPUT_PULLUP);
  pinMode(PIN_WIRE_SCL, INPUT_PULLUP);
  delayMicroseconds(10);
  if (digitalRead(PIN_WIRE_SCL) == LOW)
    return false;
  for (uint8_t p = 0; p < 9 && digitalRead(PIN_WIRE_SDA) == LOW; p++) {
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
  if (digitalRead(PIN_WIRE_SDA) == LOW || digitalRead(PIN_WIRE_SCL) == LOW)
    return false;
  Wire.begin();
  i2cStarted = true;
  return true;
}
bool readTcsRegisters(uint8_t start, uint8_t *data, size_t length,
                      const char *op) {
  if (!i2cStarted || !data || length == 0 || length > UINT8_MAX) {
    recordI2cError(op, "INVALID_READ");
    return false;
  }
  uint8_t cmd = TCS34725_COMMAND_BIT | start;
  if (length > 1)
    cmd |= TCS_COMMAND_AUTO_INCREMENT;
  Wire.beginTransmission(I2C_ADDRESS_TCS34725);
  if (Wire.write(cmd) != 1) {
    recordI2cError(op, "REGISTER_POINTER_WRITE_FAILED");
    Wire.endTransmission(true);
    return false;
  }
  uint8_t result = Wire.endTransmission(false);
  if (result) {
    recordI2cError(op, wireErrorDetail(result));
    return false;
  }
  size_t got =
      Wire.requestFrom(I2C_ADDRESS_TCS34725, (uint8_t)length, (uint8_t) true);
  if (got != length) {
    while (Wire.available())
      Wire.read();
    recordI2cReadLengthError(op, got, length);
    return false;
  }
  for (size_t i = 0; i < length; i++) {
    if (!Wire.available()) {
      recordI2cError(op, "READ_EMPTY");
      return false;
    }
    data[i] = (uint8_t)Wire.read();
  }
  return true;
}
bool readTcsRegister(uint8_t reg, uint8_t &value, const char *op) {
  return readTcsRegisters(reg, &value, 1, op);
}
bool writeTcsRegister(uint8_t reg, uint8_t value, const char *op) {
  if (!i2cStarted) {
    recordI2cError(op, "BUS_NOT_STARTED");
    return false;
  }
  Wire.beginTransmission(I2C_ADDRESS_TCS34725);
  if (Wire.write(TCS34725_COMMAND_BIT | reg) != 1 || Wire.write(value) != 1) {
    recordI2cError(op, "REGISTER_WRITE_FAILED");
    Wire.endTransmission(true);
    return false;
  }
  uint8_t result = Wire.endTransmission(true);
  if (result) {
    recordI2cError(op, wireErrorDetail(result));
    return false;
  }
  return true;
}
bool clearTcsInterruptChecked(const char *op) {
  if (!i2cStarted) {
    recordI2cError(op, "BUS_NOT_STARTED");
    return false;
  }
  Wire.beginTransmission(I2C_ADDRESS_TCS34725);
  if (Wire.write(TCS34725_COMMAND_BIT | TCS_COMMAND_CLEAR_INTERRUPT) != 1) {
    recordI2cError(op, "COMMAND_WRITE_FAILED");
    Wire.endTransmission(true);
    return false;
  }
  uint8_t result = Wire.endTransmission(true);
  if (result) {
    recordI2cError(op, wireErrorDetail(result));
    return false;
  }
  return true;
}
bool readTcsAtomicSample(TcsReading &r) {
  uint8_t d[9] = {};
  if (!readTcsRegisters(TCS34725_STATUS, d, sizeof(d), "SAMPLE"))
    return false;
  r.statusRegister = d[0];
  r.clear = d[1] | ((uint16_t)d[2] << 8);
  r.red = d[3] | ((uint16_t)d[4] << 8);
  r.green = d[5] | ((uint16_t)d[6] << 8);
  r.blue = d[7] | ((uint16_t)d[8] << 8);
  return true;
}
uint32_t calculateDn40Lux(const TcsReading &r) {
  float ir = ((float)r.red + r.green + r.blue - r.clear) / 2.0f;
  if (ir < 0)
    ir = 0;
  float lux = (0.136f * ((float)r.red - ir) + ((float)r.green - ir) -
               0.444f * ((float)r.blue - ir)) /
              TCS_CPL;
  return lux <= 0 ? 0 : (uint32_t)(lux + 0.5f);
}
void setTcsAvailable(bool available) {
  if (tcsAvailable == available)
    return;
  tcsAvailable = available;
  if (!available) {
    detachInterrupt(PIN_TCS_INT);
    tcsInterruptAvailable = false;
    clearTcsInterruptPending();
  }
  pendingRepublish = true;
  if (Serial) {
    Serial.print(F("TCS,available="));
    Serial.println(available ? F("1") : F("0"));
  }
}
void recordTcsCycleFailure(const char *s) {
  setTcsStatus(s);
  if (tcsConsecutiveFailures < UINT8_MAX)
    tcsConsecutiveFailures++;
  if (tcsConsecutiveFailures >= TCS_FAILURE_CONFIRMATIONS) {
    setTcsStatus("TCS_FAILURE_CONFIRMED");
    setTcsAvailable(false);
  }
}
void configureTcsSensor() {
  detachInterrupt(PIN_TCS_INT);
  tcsInterruptAvailable = false;
  clearTcsInterruptPending();
  digitalWrite(PIN_TCS_LED, LOW);
  pinMode(PIN_TCS_LED, OUTPUT);
  pinMode(PIN_TCS_INT, INPUT_PULLUP);
  uint8_t id = 0;
  bool idRead = readTcsRegister(TCS34725_ID, id, "CONFIG_ID");
  bool idOk = idRead && (id == 0x44 || id == 0x4D || id == 0x10);
  bool initialized = idOk && tcs.begin(I2C_ADDRESS_TCS34725, &Wire);
  if (!idRead)
    setTcsStatus("TCS_ID_READ_FAILED");
  else if (!idOk) {
    setTcsStatus("TCS_ID_UNEXPECTED");
    setTcsLastError("CONFIG_ID_UNEXPECTED");
  } else if (!initialized) {
    recordI2cError("CONFIG_BEGIN", "FAILED");
    setTcsStatus("TCS_BEGIN_FAILED");
  } else if (!pinSupportsExternalInterrupt(PIN_TCS_INT)) {
    setTcsStatus("TCS_INT_PIN_UNAVAILABLE");
    setTcsLastError("TCS_INT_PIN_UNAVAILABLE");
    initialized = false;
  }
  uint8_t enable = 0;
  if (initialized &&
      !writeTcsRegister(TCS34725_PERS, TCS34725_PERS_NONE, "CONFIG_PERS")) {
    setTcsStatus("TCS_PERS_WRITE_FAILED");
    initialized = false;
  }
  if (initialized &&
      !readTcsRegister(TCS34725_ENABLE, enable, "CONFIG_ENABLE_READ")) {
    setTcsStatus("TCS_ENABLE_READ_FAILED");
    initialized = false;
  }
  if (initialized &&
      !writeTcsRegister(TCS34725_ENABLE, enable | TCS34725_ENABLE_AIEN,
                        "CONFIG_ENABLE_WRITE")) {
    setTcsStatus("TCS_ENABLE_WRITE_FAILED");
    initialized = false;
  }
  if (initialized && !clearTcsInterruptChecked("CONFIG_CLEAR")) {
    setTcsStatus("TCS_CLEAR_FAILED");
    initialized = false;
  }
  if (initialized) {
    attachInterrupt(PIN_TCS_INT, tcsDataReadyIsr, FALLING);
    tcsInterruptAvailable = true;
    tcsConsecutiveFailures = 0;
    lastTcsReadingMs = millis();
    lastTcsStaleCheckMs = lastTcsReadingMs;
    setTcsStatus("TCS_READY");
  }
  setTcsAvailable(initialized && tcsInterruptAvailable);
  if (Serial) {
    Serial.print(F("TCS34725 initialization: "));
    Serial.println(tcsAvailable ? F("ok") : F("failed"));
    Serial.print(F("TCS34725 ID=0x"));
    Serial.println(id, HEX);
    Serial.print(F("TCS34725 D4 commanded LOW; readback="));
    Serial.println(digitalRead(PIN_TCS_LED) == LOW ? F("LOW") : F("HIGH"));
    Serial.print(F("TCS34725 A7 data-ready interrupt: "));
    Serial.println(tcsInterruptAvailable ? F("attached") : F("unavailable"));
  }
}
void updateI2cStartup() {
  if (i2cStartupAttempted || WiFi.status() != WL_CONNECTED || !otaStarted ||
      !mqttStarted || !mqtt.isConnected() || mqttConnectedSinceMs == 0)
    return;
  unsigned long now = millis();
  if (now < I2C_STARTUP_GRACE_MS ||
      now - mqttConnectedSinceMs < MQTT_STABLE_BEFORE_I2C_MS)
    return;
  i2cStartupAttempted = true;
  if (!recoverAndStartI2cBus()) {
    setTcsStatus("I2C_BUS_STUCK");
    recordI2cError("STARTUP", "I2C_BUS_STUCK");
    lastTcsRecoveryMs = now;
    return;
  }
  setTcsStatus("I2C_STARTED");
  configureTcsSensor();
  lastTcsRecoveryMs = now;
}
void updateTcsRecovery() {
  if (!i2cStartupAttempted || tcsAvailable)
    return;
  unsigned long now = millis();
  if (now - lastTcsRecoveryMs < TCS_RECOVERY_INTERVAL_MS)
    return;
  lastTcsRecoveryMs = now;
  tcsRecoveryCount++;
  setTcsStatus("TCS_RECOVERY_ATTEMPT");
  if (!recoverAndStartI2cBus()) {
    setTcsStatus("I2C_BUS_STUCK");
    recordI2cError("RECOVERY", "I2C_BUS_STUCK");
    return;
  }
  configureTcsSensor();
}
void updateTcsStaleMonitor() {
  if (!i2cStarted || !tcsAvailable || !tcsInterruptAvailable)
    return;
  unsigned long now = millis();
  if (now - lastTcsReadingMs < TCS_STALE_WINDOW_MS ||
      now - lastTcsStaleCheckMs < TCS_STALE_WINDOW_MS)
    return;
  lastTcsStaleCheckMs = now;
  tcsStaleCount++;
  uint8_t status = 0;
  if (readTcsRegister(TCS34725_STATUS, status, "STALE_STATUS")) {
    lastTcsStatusRegister = status;
    bool sampleLatched = (status & TCS34725_STATUS_AINT) &&
                         (status & TCS34725_STATUS_AVALID);
    if (sampleLatched) {
      noInterrupts();
      tcsInterruptPending = true;
      interrupts();
      setTcsStatus("TCS_LATCHED_INTERRUPT_RECOVERED");
    } else {
      recordTcsCycleFailure((status & TCS34725_STATUS_AINT)
                                ? "TCS_INTERRUPT_STALE"
                                : "TCS_DATA_STALE");
    }
  } else
    recordTcsCycleFailure("TCS_STALE_STATUS_READ_FAILED");
}
void updateTcsMeasurement() {
  if (!i2cStarted || !tcsAvailable || !tcsInterruptAvailable ||
      !readTcsInterruptPending())
    return;
  clearTcsInterruptPending();
  TcsReading r = latestTcsReading;
  if (!readTcsAtomicSample(r)) {
    clearTcsInterruptChecked("FAILED_SAMPLE_CLEAR");
    recordTcsCycleFailure("TCS_SAMPLE_READ_FAILED");
    return;
  }
  lastTcsStatusRegister = r.statusRegister;
  bool aint = r.statusRegister & TCS34725_STATUS_AINT,
       avalid = r.statusRegister & TCS34725_STATUS_AVALID;
  if (!aint)
    tcsAintMissingCount++;
  if (!avalid)
    tcsAvalidMissingCount++;
  if (!aint || !avalid) {
    bool cleared = clearTcsInterruptChecked("REJECTED_SAMPLE_CLEAR");
    if (!cleared)
      recordTcsCycleFailure("TCS_REJECT_CLEAR_FAILED");
    else if (!aint && !avalid)
      recordTcsCycleFailure("TCS_AINT_AVALID_MISSING");
    else if (!aint)
      recordTcsCycleFailure("TCS_AINT_MISSING");
    else
      recordTcsCycleFailure("TCS_AVALID_MISSING");
    return;
  }
  if (!clearTcsInterruptChecked("SAMPLE_CLEAR")) {
    recordTcsCycleFailure("TCS_SAMPLE_CLEAR_FAILED");
    return;
  }
  r.colorTemperatureK =
      tcs.calculateColorTemperature_dn40(r.red, r.green, r.blue, r.clear);
  r.lux = calculateDn40Lux(r);
  latestTcsReading = r;
  hasTcsReading = true;
  tcsSampleCount++;
  tcsConsecutiveFailures = 0;
  lastTcsReadingMs = millis();
  lastTcsStaleCheckMs = lastTcsReadingMs;
  setTcsStatus("TCS_SAMPLE_OK");
  if (Serial) {
    Serial.print(F("TCS,sample="));
    Serial.print(tcsSampleCount);
    Serial.print(F(",irq="));
    Serial.print(readTcsInterruptCount());
    Serial.print(F(",r="));
    Serial.print(r.red);
    Serial.print(F(",g="));
    Serial.print(r.green);
    Serial.print(F(",b="));
    Serial.print(r.blue);
    Serial.print(F(",c="));
    Serial.print(r.clear);
    Serial.print(F(",lux="));
    Serial.print(r.lux);
    Serial.print(F(",ct_k="));
    Serial.print(r.colorTemperatureK);
    Serial.print(F(",status=0x"));
    Serial.println(r.statusRegister, HEX);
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
bool publishEmptyRetained(const char *topic) {
  if (!mqtt.beginPublish(topic, 0, true))
    return false;
  return mqtt.endPublish();
}
void updateLegacyTopicCleanup() {
  if (!legacyTopicCleanupPending || legacyTopicsCleaned || !mqtt.isConnected())
    return;
  char discovery[160], state[160];
  snprintf(discovery, sizeof(discovery), "%s/sensor/%s/%s/config",
           mqtt.getDiscoveryPrefix(), TCS_LONGRUN_HA_UNIQUE_ID,
           LEGACY_SAMPLE_RECORD_OBJECT_ID);
  snprintf(state, sizeof(state), "%s/%s/%s/stat_t", mqtt.getDataPrefix(),
           TCS_LONGRUN_HA_UNIQUE_ID, LEGACY_SAMPLE_RECORD_OBJECT_ID);
  legacyTopicsCleaned =
      publishEmptyRetained(discovery) && publishEmptyRetained(state);
  legacyTopicCleanupPending = !legacyTopicsCleaned;
  if (Serial) {
    Serial.print(F("Legacy Sample Record topics cleared: "));
    Serial.println(legacyTopicsCleaned ? F("yes") : F("retry pending"));
  }
}
void publishAllStates(bool force, bool identity = false) {
  unsigned long now = millis();
  uint32_t age = hasTcsReading ? (uint32_t)(now - lastTcsReadingMs) : 0;
  // Measurement payloads precede Sample Count, which acts as the commit marker.
  if (hasTcsReading && tcsAvailable) {
    lightRedSensor.setValue((uint32_t)latestTcsReading.red, force);
    lightGreenSensor.setValue((uint32_t)latestTcsReading.green, force);
    lightBlueSensor.setValue((uint32_t)latestTcsReading.blue, force);
    lightClearSensor.setValue((uint32_t)latestTcsReading.clear, force);
    lightLuxSensor.setValue(latestTcsReading.lux, force);
    lightColorTemperatureSensor.setValue(
        (uint32_t)latestTcsReading.colorTemperatureK, force);
  }
  uptimeSensor.setValue((uint32_t)(now / 1000UL), force);
  resetCauseSensor.setValue(bootResetCause);
  if (identity)
    sketchIdentitySensor.setValue(SKETCH_IDENTITY);
  tcsAvailableSensor.setState(tcsAvailable && tcsInterruptAvailable, force);
  tcsStatusSensor.setValue(tcsStatus);
  tcsStatusRegisterSensor.setValue((uint32_t)lastTcsStatusRegister, force);
  tcsInterruptCountSensor.setValue(readTcsInterruptCount(), force);
  tcsStaleCountSensor.setValue(tcsStaleCount, force);
  tcsI2cErrorCountSensor.setValue(tcsI2cErrorCount, force);
  tcsRecoveryCountSensor.setValue(tcsRecoveryCount, force);
  tcsAintMissingCountSensor.setValue(tcsAintMissingCount, force);
  tcsAvalidMissingCountSensor.setValue(tcsAvalidMissingCount, force);
  mqttRecoveryCountSensor.setValue(mqttRecoveryCount, force);
  wifiDisconnectCountSensor.setValue(wifiDisconnectCount, force);
  mqttDisconnectCountSensor.setValue(mqttDisconnectCount, force);
  lastWatchdogPhaseSensor.setValue(lastWatchdogPhase);
  tcsLastErrorSensor.setValue(tcsLastError);
  tcsSampleAgeSensor.setValue(age, force);
  tcsSampleCountSensor.setValue(tcsSampleCount, force);
}
void printPeriodicSerialStatus() {
  unsigned long now = millis();
  if (now - lastSerialStatusMs < 30000UL)
    return;
  lastSerialStatusMs = now;
  if (!Serial)
    return;
  Serial.print(F("STATUS,uptime_s="));
  Serial.print(now / 1000UL);
  Serial.print(F(",wifi_status="));
  Serial.print(WiFi.status());
  Serial.print(F(",mqtt_connected="));
  Serial.print(mqtt.isConnected() ? F("1") : F("0"));
  Serial.print(F(",mqtt_recoveries="));
  Serial.print(mqttRecoveryCount);
  Serial.print(F(",wifi_disconnects="));
  Serial.print(wifiDisconnectCount);
  Serial.print(F(",mqtt_disconnects="));
  Serial.print(mqttDisconnectCount);
  Serial.print(F(",ota_started="));
  Serial.print(otaStarted ? F("1") : F("0"));
  Serial.print(F(",i2c_started="));
  Serial.print(i2cStarted ? F("1") : F("0"));
  Serial.print(F(",tcs_available="));
  Serial.print(tcsAvailable ? F("1") : F("0"));
  Serial.print(F(",samples="));
  Serial.print(tcsSampleCount);
  Serial.print(F(",stale="));
  Serial.print(tcsStaleCount);
  Serial.print(F(",i2c_errors="));
  Serial.println(tcsI2cErrorCount);
}
void onMqttConnected() {
  mqttConnectedSinceMs = millis();
  mqttDisconnectedSinceMs = 0;
  device.setAvailability(true);
  pendingRepublish = true;
  if (!legacyTopicsCleaned)
    legacyTopicCleanupPending = true;
  if (Serial)
    Serial.println(F("MQTT connected; queued TCS longrun republish."));
}
void onMqttDisconnected() {
  mqttDisconnectCount++;
  mqttConnectedSinceMs = 0;
  if (mqttDisconnectedSinceMs == 0)
    mqttDisconnectedSinceMs = millis();
  if (Serial)
    Serial.println(F("MQTT disconnected."));
}
void onMqttStateChanged(HAMqtt::ConnectionState state) {
  if (Serial) {
    Serial.print(F("MQTT state changed: "));
    Serial.println((int)state);
  }
}
void configureHomeAssistant() {
  device.enableExtendedUniqueIds();
  device.enableSharedAvailability();
  device.enableLastWill();
  device.setName(TCS_LONGRUN_HA_DEVICE_NAME);
  device.setManufacturer(AUTOTERRA_HA_MANUFACTURER);
  device.setModel("Nano 33 IoT isolated TCS34725 longrun test");
  device.setSoftwareVersion(SKETCH_SOFTWARE_VERSION);
  uptimeSensor.setName("TCS Longrun Uptime");
  uptimeSensor.setObjectId("terrarium_tcs_longrun_uptime_seconds");
  uptimeSensor.setIcon("mdi:timer-outline");
  uptimeSensor.setUnitOfMeasurement("s");
  uptimeSensor.setDeviceClass("duration");
  uptimeSensor.setStateClass("total_increasing");
  resetCauseSensor.setName("TCS Longrun Reset Cause");
  resetCauseSensor.setObjectId("terrarium_tcs_longrun_reset_cause");
  resetCauseSensor.setIcon("mdi:restart-alert");
  lastWatchdogPhaseSensor.setName("TCS Longrun Last Watchdog Phase");
  lastWatchdogPhaseSensor.setObjectId(
      "terrarium_tcs_longrun_last_watchdog_phase");
  lastWatchdogPhaseSensor.setIcon("mdi:timeline-clock-outline");
  sketchIdentitySensor.setName("TCS Longrun Sketch");
  sketchIdentitySensor.setObjectId("terrarium_tcs_longrun_sketch");
  sketchIdentitySensor.setIcon("mdi:chip");
  tcsAvailableSensor.setName("TCS Longrun Available");
  tcsAvailableSensor.setObjectId("terrarium_tcs_longrun_available");
  tcsAvailableSensor.setIcon("mdi:chip");
  tcsAvailableSensor.setCurrentState(false);
  tcsStatusSensor.setName("TCS Longrun Status");
  tcsStatusSensor.setObjectId("terrarium_tcs_longrun_status");
  tcsStatusSensor.setIcon("mdi:message-alert-outline");
  tcsStatusRegisterSensor.setName("TCS Status Register");
  tcsStatusRegisterSensor.setObjectId("terrarium_tcs_longrun_status_register");
  tcsStatusRegisterSensor.setIcon("mdi:register");
  tcsInterruptCountSensor.setName("TCS Interrupt Count");
  tcsInterruptCountSensor.setObjectId("terrarium_tcs_longrun_interrupt_count");
  tcsInterruptCountSensor.setStateClass("total_increasing");
  tcsSampleCountSensor.setName("TCS Sample Count");
  tcsSampleCountSensor.setObjectId("terrarium_tcs_longrun_sample_count");
  tcsSampleCountSensor.setStateClass("total_increasing");
  tcsStaleCountSensor.setName("TCS Stale Count");
  tcsStaleCountSensor.setObjectId("terrarium_tcs_longrun_stale_count");
  tcsStaleCountSensor.setStateClass("total_increasing");
  tcsI2cErrorCountSensor.setName("TCS I2C Error Count");
  tcsI2cErrorCountSensor.setObjectId("terrarium_tcs_longrun_i2c_error_count");
  tcsI2cErrorCountSensor.setStateClass("total_increasing");
  tcsRecoveryCountSensor.setName("TCS Recovery Count");
  tcsRecoveryCountSensor.setObjectId("terrarium_tcs_longrun_recovery_count");
  tcsRecoveryCountSensor.setStateClass("total_increasing");
  tcsAintMissingCountSensor.setName("TCS AINT Missing Count");
  tcsAintMissingCountSensor.setObjectId(
      "terrarium_tcs_longrun_aint_missing_count");
  tcsAintMissingCountSensor.setStateClass("total_increasing");
  tcsAvalidMissingCountSensor.setName("TCS AVALID Missing Count");
  tcsAvalidMissingCountSensor.setObjectId(
      "terrarium_tcs_longrun_avalid_missing_count");
  tcsAvalidMissingCountSensor.setStateClass("total_increasing");
  mqttRecoveryCountSensor.setName("TCS Longrun MQTT Recovery Count");
  mqttRecoveryCountSensor.setObjectId(
      "terrarium_tcs_longrun_mqtt_recovery_count");
  mqttRecoveryCountSensor.setStateClass("total_increasing");
  wifiDisconnectCountSensor.setName("TCS Longrun WiFi Disconnect Count");
  wifiDisconnectCountSensor.setObjectId(
      "terrarium_tcs_longrun_wifi_disconnect_count");
  wifiDisconnectCountSensor.setStateClass("total_increasing");
  mqttDisconnectCountSensor.setName("TCS Longrun MQTT Disconnect Count");
  mqttDisconnectCountSensor.setObjectId(
      "terrarium_tcs_longrun_mqtt_disconnect_count");
  mqttDisconnectCountSensor.setStateClass("total_increasing");
  tcsLastErrorSensor.setName("TCS Last Error");
  tcsLastErrorSensor.setObjectId("terrarium_tcs_longrun_last_error");
  tcsLastErrorSensor.setIcon("mdi:alert-circle-outline");
  lightRedSensor.setName("TCS Raw Red");
  lightRedSensor.setObjectId("terrarium_tcs_longrun_red_raw");
  lightRedSensor.setStateClass("measurement");
  lightRedSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightGreenSensor.setName("TCS Raw Green");
  lightGreenSensor.setObjectId("terrarium_tcs_longrun_green_raw");
  lightGreenSensor.setStateClass("measurement");
  lightGreenSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightBlueSensor.setName("TCS Raw Blue");
  lightBlueSensor.setObjectId("terrarium_tcs_longrun_blue_raw");
  lightBlueSensor.setStateClass("measurement");
  lightBlueSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightClearSensor.setName("TCS Raw Clear");
  lightClearSensor.setObjectId("terrarium_tcs_longrun_clear_raw");
  lightClearSensor.setStateClass("measurement");
  lightClearSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightLuxSensor.setName("TCS Illuminance");
  lightLuxSensor.setObjectId("terrarium_tcs_longrun_lux");
  lightLuxSensor.setUnitOfMeasurement("lx");
  lightLuxSensor.setDeviceClass("illuminance");
  lightLuxSensor.setStateClass("measurement");
  lightLuxSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  lightColorTemperatureSensor.setName("TCS Color Temperature");
  lightColorTemperatureSensor.setObjectId(
      "terrarium_tcs_longrun_color_temperature");
  lightColorTemperatureSensor.setUnitOfMeasurement("K");
  lightColorTemperatureSensor.setIcon("mdi:temperature-kelvin");
  lightColorTemperatureSensor.setStateClass("measurement");
  lightColorTemperatureSensor.setExpireAfter(TCS_ENTITY_EXPIRE_SECONDS);
  tcsSampleAgeSensor.setName("TCS Sample Age");
  tcsSampleAgeSensor.setObjectId("terrarium_tcs_longrun_sample_age_ms");
  tcsSampleAgeSensor.setUnitOfMeasurement("ms");
  tcsSampleAgeSensor.setIcon("mdi:timer-sand");
  mqtt.onConnected(onMqttConnected);
  mqtt.onDisconnected(onMqttDisconnected);
  mqtt.onStateChanged(onMqttStateChanged);
}
void beginWifiAttempt(unsigned long now) {
  if (!wifiModuleAvailable)
    return;
  lastWifiAttemptMs = now;
  if (Serial) {
    Serial.print(F("Starting WiFi connection attempt for SSID: "));
    Serial.println(AUTOTERRA_WIFI_SSID);
  }
  WiFi.begin(AUTOTERRA_WIFI_SSID, AUTOTERRA_WIFI_PASSWORD);
}
void updateWifi() {
  if (!wifiModuleAvailable)
    return;
  unsigned long now = millis();
  int status = WiFi.status();
  if (status != lastWifiStatus) {
    if (lastWifiStatus == WL_CONNECTED && status != WL_CONNECTED)
      wifiDisconnectCount++;
    lastWifiStatus = status;
    if (Serial) {
      Serial.print(F("WiFi status changed: "));
      Serial.println(status);
      if (status == WL_CONNECTED)
        printWifiStatus();
    }
  }
  if (status == WL_CONNECTED)
    return;
  if (lastWifiAttemptMs == 0 ||
      now - lastWifiAttemptMs >= AUTOTERRA_WIFI_RECONNECT_INTERVAL_MS)
    beginWifiAttempt(now);
}
void ensureMqttStarted() {
  if (mqttStarted || WiFi.status() != WL_CONNECTED)
    return;
  mqttStarted = mqtt.begin(AUTOTERRA_MQTT_HOST, AUTOTERRA_MQTT_PORT,
                           optionalCredential(AUTOTERRA_MQTT_USERNAME),
                           optionalCredential(AUTOTERRA_MQTT_PASSWORD));
  if (mqttStarted && !mqtt.isConnected())
    mqttDisconnectedSinceMs = millis();
  if (Serial) {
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
  mqttRecoveryCount++;
  pendingRepublish = true;
  if (Serial)
    Serial.println(F("MQTT hard reinitialization after 60 s disconnected."));
}
void updateMqtt() {
  if (WiFi.status() != WL_CONNECTED) {
    mqttDisconnectedSinceMs = 0;
    return;
  }
  if (!mqttStarted)
    return;
  mqtt.loop();
  if (mqtt.isConnected()) {
    mqttDisconnectedSinceMs = 0;
    return;
  }
  unsigned long now = millis();
  if (mqttDisconnectedSinceMs == 0)
    mqttDisconnectedSinceMs = now;
  else if (now - mqttDisconnectedSinceMs >= MQTT_HARD_RECOVERY_MS)
    hardRecoverMqtt();
}
void onOtaStart() { disableWatchdog(); }
void onOtaError(int code, const char *message) {
  (void)code;
  (void)message;
  enableWatchdog();
  feedWatchdog();
}
void beforeOtaApply() { disableWatchdog(); }
void ensureOtaStarted() {
  if (otaStarted || WiFi.status() != WL_CONNECTED)
    return;
  ArduinoOTA.onStart(onOtaStart);
  ArduinoOTA.onError(onOtaError);
  ArduinoOTA.beforeApply(beforeOtaApply);
  ArduinoOTA.begin(WiFi.localIP(), AUTOTERRA_OTA_HOSTNAME,
                   AUTOTERRA_OTA_PASSWORD, InternalStorage);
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
    if (Serial)
      Serial.println(F("ArduinoOTA stopped because WiFi disconnected."));
    return;
  }
  ensureOtaStarted();
  if (otaStarted)
    ArduinoOTA.poll();
}
void updatePublish() {
  if (!mqtt.isConnected())
    return;
  unsigned long now = millis();
  if (pendingRepublish) {
    pendingRepublish = false;
    lastPublishMs = now;
    publishAllStates(true, true);
    return;
  }
  if (now - lastPublishMs >= TCS_PUBLISH_INTERVAL_MS) {
    lastPublishMs = now;
    publishAllStates(true);
  }
}
void setup() {
  configureSafePinStates();
  bootResetCause = decodeResetCause();
  lastWatchdogPhase = decodeRetainedLoopPhase(
      strcmp(bootResetCause, "BOOT_WATCHDOG_RESET") == 0);
  setLoopPhase(LOOP_PHASE_SETUP);
  Serial.begin(115200);
  unsigned long serialStart = millis();
  while (!Serial && millis() - serialStart < AUTOTERRA_SERIAL_WAIT_TIMEOUT_MS) {
  }
  if (Serial) {
    Serial.println();
    Serial.println(F("AutoTerra isolated TCS I2C/RGBC longrun test"));
    Serial.print(F("Sketch: "));
    Serial.println(SKETCH_IDENTITY);
    Serial.println(F("Target board: Arduino Nano 33 IoT"));
    Serial.print(F("Reset cause: "));
    Serial.println(bootResetCause);
    Serial.print(F("Last watchdog phase: "));
    Serial.println(lastWatchdogPhase);
    Serial.println(F("Safe pins: D3 LOW, D4 LOW, D6 HIGH, D11 relay off"));
#ifdef AUTOTERRA_USING_EXAMPLE_CREDENTIALS
    Serial.println(F("WARNING: Using Credentials.example.h fallback. Create "
                     "local Credentials.h before upload."));
#endif
  }
  if (WiFi.status() == WL_NO_MODULE) {
    wifiModuleAvailable = false;
    if (Serial)
      Serial.println(F("FATAL: WiFiNINA module was not found. WiFi, MQTT, and "
                       "OTA are unavailable."));
  }
  configureHomeAssistant();
  enableWatchdog();
  feedWatchdog();
  setLoopPhase(LOOP_PHASE_WIFI);
  beginWifiAttempt(millis());
  setLoopPhase(LOOP_PHASE_IDLE);
}
void loop() {
  feedWatchdog();
  setLoopPhase(LOOP_PHASE_WIFI);
  updateWifi();
  setLoopPhase(LOOP_PHASE_OTA);
  updateOta();
  setLoopPhase(LOOP_PHASE_MQTT_START);
  ensureMqttStarted();
  setLoopPhase(LOOP_PHASE_MQTT_LOOP);
  updateMqtt();
  setLoopPhase(LOOP_PHASE_LEGACY_CLEANUP);
  updateLegacyTopicCleanup();
  setLoopPhase(LOOP_PHASE_I2C_STARTUP);
  updateI2cStartup();
  setLoopPhase(LOOP_PHASE_TCS_MEASUREMENT);
  updateTcsMeasurement();
  setLoopPhase(LOOP_PHASE_TCS_STALE_MONITOR);
  updateTcsStaleMonitor();
  setLoopPhase(LOOP_PHASE_TCS_RECOVERY);
  updateTcsRecovery();
  setLoopPhase(LOOP_PHASE_HA_PUBLISH);
  updatePublish();
  setLoopPhase(LOOP_PHASE_SERIAL_STATUS);
  printPeriodicSerialStatus();
  setLoopPhase(LOOP_PHASE_IDLE);
  feedWatchdog();
}
