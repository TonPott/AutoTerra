#include <Arduino.h>
#include <SensirionI2cSht4x.h>
#include <Wire.h>

#ifdef NO_ERROR
#undef NO_ERROR
#endif
#define NO_ERROR 0

namespace {

constexpr uint32_t SERIAL_BAUD = 115200;
constexpr uint32_t SERIAL_WAIT_TIMEOUT_MS = 3000;
constexpr uint32_t REPORT_INTERVAL_MS = 2000;
constexpr uint8_t SHT45_ADDRESS = SHT45_I2C_ADDR_44;

SensirionI2cSht4x sht45;

char errorMessage[96];
uint32_t measurementCount = 0;
uint32_t consecutiveReadErrors = 0;
uint32_t lastSuccessfulReadAtMs = 0;
bool sensorInitialized = false;
bool sensorAvailable = false;

void printErrorDetail(const __FlashStringHelper* operation, int16_t error) {
  errorToString(error, errorMessage, sizeof(errorMessage));

  Serial.print(operation);
  Serial.print(F(" failed, error code "));
  Serial.print(error);
  Serial.print(F(": "));
  Serial.println(errorMessage);
}

bool addressResponds(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

void printHeader() {
  Serial.println();
  Serial.println(F("AutoTerra manual hardware test: SHT45 / SHT4x"));
  Serial.println(F("Board: Arduino Nano 33 IoT"));
  Serial.println(F("Sensor: Sensirion SHT45 / SHT4x air temperature and humidity"));
  Serial.print(F("I2C address: 0x"));
  Serial.println(SHT45_ADDRESS, HEX);
  Serial.println(F("Library: Sensirion arduino-i2c-sht4x"));
  Serial.println(F("SDA: A4, SCL: A5, 3.3 V safe I2C bus required"));
  Serial.println(F("No SHT31-style alert/register limit logic is used."));
  Serial.println(F("Heater testing is not part of this basic sensor test."));
  Serial.println();
}

void initializeSensor() {
  Serial.print(F("Checking address 0x"));
  Serial.print(SHT45_ADDRESS, HEX);
  Serial.print(F(": "));
  if (addressResponds(SHT45_ADDRESS)) {
    Serial.println(F("responding"));
  } else {
    Serial.println(F("not responding"));
    Serial.println(F("Initialization failed: expected SHT45 address was not acknowledged."));
    Serial.println(F("Availability: no"));
    return;
  }

  sht45.begin(Wire, SHT45_ADDRESS);

  int16_t error = sht45.softReset();
  if (error != NO_ERROR) {
    printErrorDetail(F("softReset()"), error);
    Serial.println(F("Initialization failed."));
    Serial.println(F("Availability: no"));
    return;
  }

  delay(10);

  uint32_t serialNumber = 0;
  error = sht45.serialNumber(serialNumber);
  if (error != NO_ERROR) {
    printErrorDetail(F("serialNumber()"), error);
    Serial.println(F("Initialization failed."));
    Serial.println(F("Availability: no"));
    return;
  }

  sensorInitialized = true;
  sensorAvailable = true;

  Serial.println(F("Initialization: ok"));
  Serial.print(F("Sensor serial number: "));
  Serial.println(serialNumber);
  Serial.println(F("Availability: yes"));
  Serial.println();
}

void printSuccessfulMeasurement(float temperatureC, float relativeHumidity) {
  measurementCount++;
  consecutiveReadErrors = 0;
  lastSuccessfulReadAtMs = millis();

  Serial.print(F("Measurement #"));
  Serial.print(measurementCount);
  Serial.print(F(" | Availability: yes"));
  Serial.print(F(" | Temperature: "));
  Serial.print(temperatureC, 1);
  Serial.print(F(" °C"));
  Serial.print(F(" | Relative humidity: "));
  Serial.print(relativeHumidity, 1);
  Serial.print(F(" %"));
  Serial.print(F(" | Consecutive errors: "));
  Serial.print(consecutiveReadErrors);
  Serial.println();
}

void printFailedMeasurement(int16_t error) {
  measurementCount++;
  consecutiveReadErrors++;

  if (sensorAvailable) {
    sensorAvailable = false;
    Serial.println(F("Availability changed: no"));
  }

  Serial.print(F("Measurement #"));
  Serial.print(measurementCount);
  Serial.print(F(" | Availability: no"));
  Serial.print(F(" | Consecutive errors: "));
  Serial.print(consecutiveReadErrors);

  if (lastSuccessfulReadAtMs > 0) {
    Serial.print(F(" | Last successful reading age: "));
    Serial.print((millis() - lastSuccessfulReadAtMs) / 1000UL);
    Serial.print(F(" s"));
  } else {
    Serial.print(F(" | Last successful reading age: never"));
  }

  Serial.println();
  printErrorDetail(F("measureHighPrecision()"), error);
}

void runMeasurement() {
  if (!sensorInitialized) {
    Serial.println(F("Sensor not initialized; no fake readings will be printed."));
    return;
  }

  float temperatureC = 0.0F;
  float relativeHumidity = 0.0F;
  int16_t error = sht45.measureHighPrecision(temperatureC, relativeHumidity);

  if (error == NO_ERROR) {
    if (!sensorAvailable) {
      Serial.println(F("Availability recovered: yes"));
      sensorAvailable = true;
    }
    printSuccessfulMeasurement(temperatureC, relativeHumidity);
    return;
  }

  printFailedMeasurement(error);
}

}  // namespace

void setup() {
  Serial.begin(SERIAL_BAUD);

  const uint32_t waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
  }

  Wire.begin();

  printHeader();
  initializeSensor();
}

void loop() {
  static uint32_t lastReportAtMs = 0;
  const uint32_t nowMs = millis();

  if (lastReportAtMs == 0 || nowMs - lastReportAtMs >= REPORT_INTERVAL_MS) {
    lastReportAtMs = nowMs;
    runMeasurement();
  }
}
