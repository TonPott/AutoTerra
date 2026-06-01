#include <math.h>
#include <NTC_Thermistor.h>

const char TEST_NAME[] = "AutoTerra NTC water temperature hardware test";
const int PIN_NTC = A0;

const unsigned long SERIAL_WAIT_TIMEOUT_MS = 4000;
const unsigned long MEASUREMENT_INTERVAL_MS = 2000;

// NTC_Thermistor 1.1.4 uses a fixed 10-bit ADC maximum internally.
const uint8_t ADC_RESOLUTION_BITS = 10;
const int ADC_MAX_COUNT = (1 << ADC_RESOLUTION_BITS) - 1;
const int RAW_SAMPLE_COUNT = 20;
const int THERMISTOR_READINGS_NUMBER = 10;
const long THERMISTOR_READING_DELAY_MS = 5;

const double REFERENCE_RESISTOR_OHM = 8200.0;
const double NOMINAL_RESISTANCE_OHM = 10000.0;
const double NOMINAL_TEMPERATURE_C = 25.0;
const double B_COEFFICIENT = 3950.0;

const int RAIL_WARNING_COUNT = 5;

NTC_Thermistor thermistor(
  PIN_NTC,
  REFERENCE_RESISTOR_OHM,
  NOMINAL_RESISTANCE_OHM,
  NOMINAL_TEMPERATURE_C,
  B_COEFFICIENT,
  THERMISTOR_READINGS_NUMBER,
  THERMISTOR_READING_DELAY_MS
);

unsigned long lastMeasurementMs = 0;
unsigned long measurementCounter = 0;

void waitForSerial() {
  const unsigned long startMs = millis();
  while (!Serial && (millis() - startMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Wait briefly for native USB Serial, then continue for unattended runs.
  }
}

void printStartupBanner() {
  Serial.println();
  Serial.println(F("============================================================"));
  Serial.println(TEST_NAME);
  Serial.println(F("Board: Arduino Nano 33 IoT"));
  Serial.println(F("Sensor: B3950 10K NTC thermistor"));
  Serial.println(F("ADC pin: A0"));
  Serial.println(F("Divider: 3.3 V -> 8.2 kOhm fixed resistor -> A0 -> B3950 10K NTC -> GND"));
  Serial.println(F("AREF: not connected; no external AREF is used"));
  Serial.println(F("Analog reference: Nano 33 IoT default analog reference"));
  Serial.print(F("ADC resolution: "));
  Serial.print(ADC_RESOLUTION_BITS);
  Serial.print(F(" bit, max count "));
  Serial.println(ADC_MAX_COUNT);
  Serial.println(F("Library: NTC_Thermistor 1.1.4 compatible 10-bit ADC path"));
  Serial.println(F("Temperature units: one NTC_Thermistor Kelvin reading converted to Celsius and Fahrenheit for a consistent line."));
  Serial.print(F("Reference resistor: "));
  Serial.print(REFERENCE_RESISTOR_OHM, 1);
  Serial.println(F(" ohm"));
  Serial.print(F("Nominal NTC resistance: "));
  Serial.print(NOMINAL_RESISTANCE_OHM, 1);
  Serial.println(F(" ohm"));
  Serial.print(F("Nominal temperature: "));
  Serial.print(NOMINAL_TEMPERATURE_C, 1);
  Serial.println(F(" deg C"));
  Serial.print(F("B coefficient: "));
  Serial.println(B_COEFFICIENT, 1);
  Serial.println(F("Wiring behavior: warming the NTC should increase reported temperature."));
  Serial.println(F("With this divider, warming lowers NTC resistance and should generally lower raw ADC."));
  Serial.println(F("Manual check: touch or warm the NTC and watch Celsius rise while raw ADC falls."));
  Serial.println(F("============================================================"));
}

double readAverageRawAdc() {
  unsigned long sum = 0;
  for (int sample = 0; sample < RAW_SAMPLE_COUNT; sample++) {
    sum += analogRead(PIN_NTC);
    delayMicroseconds(250);
  }
  return static_cast<double>(sum) / RAW_SAMPLE_COUNT;
}

bool calculateNtcResistance(const double rawAdc, double &resistanceOhm) {
  if (rawAdc <= 0.0 || rawAdc >= ADC_MAX_COUNT) {
    resistanceOhm = NAN;
    return false;
  }

  resistanceOhm = REFERENCE_RESISTOR_OHM * rawAdc / (ADC_MAX_COUNT - rawAdc);
  return isfinite(resistanceOhm) && resistanceOhm > 0.0;
}

void printRailWarningIfNeeded(const double rawAdc) {
  if (rawAdc <= RAIL_WARNING_COUNT) {
    Serial.println(F("WARNING: raw ADC is near 0. Check for short to GND, missing upper resistor, or wiring fault."));
  } else if (rawAdc >= (ADC_MAX_COUNT - RAIL_WARNING_COUNT)) {
    Serial.println(F("WARNING: raw ADC is near max. Check for open NTC, short to 3.3 V, or wiring fault."));
  }
}

void printMeasurement() {
  measurementCounter++;

  const double rawAdc = readAverageRawAdc();
  const double voltageRatio = rawAdc / ADC_MAX_COUNT;

  double resistanceOhm = NAN;
  const bool resistanceValid = calculateNtcResistance(rawAdc, resistanceOhm);

  // Use one library conversion per line so C/F/K describe the same averaged reading.
  const double temperatureK = thermistor.readKelvin();
  const double temperatureC = temperatureK - 273.15;
  const double temperatureF = temperatureC * 1.8 + 32.0;

  Serial.println();
  Serial.print(F("#"));
  Serial.print(measurementCounter);
  Serial.print(F(" raw_adc="));
  Serial.print(rawAdc, 2);
  Serial.print(F(" / "));
  Serial.print(ADC_MAX_COUNT);
  Serial.print(F(", voltage_ratio="));
  Serial.print(voltageRatio, 4);

  Serial.print(F(", ntc_resistance_ohm="));
  if (resistanceValid) {
    Serial.print(resistanceOhm, 1);
  } else {
    Serial.print(F("invalid"));
  }

  Serial.print(F(", celsius="));
  Serial.print(temperatureC, 2);
  Serial.print(F(", fahrenheit="));
  Serial.print(temperatureF, 2);
  Serial.print(F(", kelvin="));
  Serial.println(temperatureK, 2);

  printRailWarningIfNeeded(rawAdc);

  if (!resistanceValid) {
    Serial.println(F("WARNING: diagnostic NTC resistance is invalid for the current raw ADC value."));
  }
}

void setup() {
  Serial.begin(115200);
  waitForSerial();

  analogReadResolution(ADC_RESOLUTION_BITS);
  pinMode(PIN_NTC, INPUT);

  printStartupBanner();
}

void loop() {
  const unsigned long nowMs = millis();

  if (measurementCounter == 0 || nowMs - lastMeasurementMs >= MEASUREMENT_INTERVAL_MS) {
    lastMeasurementMs = nowMs;
    printMeasurement();
  }
}
