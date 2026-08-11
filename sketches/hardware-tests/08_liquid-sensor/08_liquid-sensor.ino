#include <Arduino.h>

const uint8_t PIN_LIQUID_SENSOR = A1;
const char* PIN_LIQUID_SENSOR_NAME = "A1";

const unsigned long SERIAL_WAIT_TIMEOUT_MS = 3000;
const unsigned long MEASUREMENT_WINDOW_MS = 2000;
const float LEVEL_TOLERANCE_PERCENT = 10.0f;

const float SENSOR_TOTAL_HEIGHT_MM = 78.2f;
const float LEVEL4_DEPTH_FROM_TOP_MM = 24.4f;
const float LEVEL_SPACING_MM = 16.0f;

// Manual test setup calibration: measured distance from the sensor top edge to
// the tank bottom. Production firmware will receive this calibration from Home
// Assistant and store it in EEPROM.
const float SENSOR_TOP_TO_TANK_BOTTOM_MM = 155.0f;

const uint8_t FILTER_SAMPLE_COUNT = 4;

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

const LevelDefinition LEVEL_DEFINITIONS[] = {
  {LEVEL_NO_LIQUID, "NO_LIQUID", 20.0f, false, 0.0f},
  {LEVEL_1, "LEVEL_1", 50.0f, true, LEVEL4_DEPTH_FROM_TOP_MM + (3.0f * LEVEL_SPACING_MM)},
  {LEVEL_2, "LEVEL_2", 100.0f, true, LEVEL4_DEPTH_FROM_TOP_MM + (2.0f * LEVEL_SPACING_MM)},
  {LEVEL_3, "LEVEL_3", 200.0f, true, LEVEL4_DEPTH_FROM_TOP_MM + LEVEL_SPACING_MM},
  {LEVEL_4, "LEVEL_4", 400.0f, true, LEVEL4_DEPTH_FROM_TOP_MM},
};
const uint8_t LEVEL_DEFINITION_COUNT = sizeof(LEVEL_DEFINITIONS) / sizeof(LEVEL_DEFINITIONS[0]);

volatile unsigned long liquidPulseCount = 0;

unsigned long measurementStartedMs = 0;
unsigned long lastPulseTotal = 0;
float filterSamples[FILTER_SAMPLE_COUNT];
uint8_t filterCount = 0;
uint8_t filterIndex = 0;
LiquidLevel lastStableLevel = LEVEL_UNKNOWN;
unsigned long stableCount = 0;
bool fatalError = false;

void liquidPulseIsr() {
  liquidPulseCount++;
}

unsigned long readPulseCount() {
  noInterrupts();
  unsigned long pulses = liquidPulseCount;
  interrupts();
  return pulses;
}

float absoluteFloat(float value) {
  return value < 0.0f ? -value : value;
}

float clampToZero(float value) {
  return value < 0.0f ? 0.0f : value;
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

float deviationPercent(float measuredHz, float nominalHz) {
  if (nominalHz <= 0.0f) {
    return 0.0f;
  }
  return ((measuredHz - nominalHz) * 100.0f) / nominalHz;
}

float waterHeightForDepth(float depthFromTopMm) {
  return clampToZero(SENSOR_TOP_TO_TANK_BOTTOM_MM - depthFromTopMm);
}

Classification classifyFrequency(float frequencyHz) {
  const LevelDefinition* bestDefinition = &LEVEL_DEFINITIONS[0];
  float bestAbsDeviation = absoluteFloat(deviationPercent(frequencyHz, bestDefinition->nominalFrequencyHz));

  for (uint8_t i = 1; i < LEVEL_DEFINITION_COUNT; i++) {
    float currentAbsDeviation = absoluteFloat(deviationPercent(frequencyHz, LEVEL_DEFINITIONS[i].nominalFrequencyHz));
    if (currentAbsDeviation < bestAbsDeviation) {
      bestDefinition = &LEVEL_DEFINITIONS[i];
      bestAbsDeviation = currentAbsDeviation;
    }
  }

  float signedDeviation = deviationPercent(frequencyHz, bestDefinition->nominalFrequencyHz);
  bool withinTolerance = bestAbsDeviation <= LEVEL_TOLERANCE_PERCENT;

  Classification result;
  result.level = withinTolerance ? bestDefinition->level : LEVEL_UNKNOWN;
  result.name = withinTolerance ? bestDefinition->name : "UNKNOWN";
  result.nominalFrequencyHz = bestDefinition->nominalFrequencyHz;
  result.deviationPercent = signedDeviation;
  result.withinTolerance = withinTolerance;
  result.hasWaterHeight = false;
  result.waterHeightMm = 0.0f;

  if (withinTolerance) {
    if (bestDefinition->level == LEVEL_NO_LIQUID) {
      result.hasWaterHeight = true;
      result.waterHeightMm = 0.0f;
    } else if (bestDefinition->hasDepth) {
      result.hasWaterHeight = true;
      result.waterHeightMm = waterHeightForDepth(bestDefinition->depthFromTopMm);
    }
  }

  return result;
}

void updateStableCount(LiquidLevel level) {
  if (stableCount == 0 || level != lastStableLevel) {
    lastStableLevel = level;
    stableCount = 1;
  } else {
    stableCount++;
  }
}

void printFloatCsv(float value, uint8_t decimals) {
  Serial.print(value, decimals);
}

void printWaterHeightCsv(const Classification& classification) {
  if (classification.hasWaterHeight) {
    printFloatCsv(classification.waterHeightMm, 1);
  }
}

void printStartupBanner() {
  Serial.println();
  Serial.println(F("AutoTerra manual hardware test: liquid level sensor"));
  Serial.println(F("Target board: Arduino Nano 33 IoT"));
  Serial.println(F("Sensor: CQRobot multi-point photoelectric liquid level sensor"));
  Serial.print(F("Signal pin: "));
  Serial.print(PIN_LIQUID_SENSOR_NAME);
  Serial.println(F(" configured as INPUT_PULLUP"));
  Serial.println(F("Sensor output type: frequency signal, not I2C"));
  Serial.println(F("Interrupt edge counted: FALLING"));
  Serial.print(F("Measurement window: "));
  Serial.print(MEASUREMENT_WINDOW_MS);
  Serial.println(F(" ms"));
  Serial.print(F("Classification tolerance: +/-"));
  Serial.print(LEVEL_TOLERANCE_PERCENT, 1);
  Serial.println(F("% from nominal frequency"));
  Serial.println(F("Expected nominal frequencies: NO_LIQUID=20 Hz, LEVEL_1=50 Hz, LEVEL_2=100 Hz, LEVEL_3=200 Hz, LEVEL_4=400 Hz"));
  Serial.print(F("Sensor total height: "));
  Serial.print(SENSOR_TOTAL_HEIGHT_MM, 1);
  Serial.println(F(" mm"));
  Serial.print(F("Level depths from sensor top: L4="));
  Serial.print(LEVEL4_DEPTH_FROM_TOP_MM, 1);
  Serial.print(F(" mm, L3="));
  Serial.print(LEVEL4_DEPTH_FROM_TOP_MM + LEVEL_SPACING_MM, 1);
  Serial.print(F(" mm, L2="));
  Serial.print(LEVEL4_DEPTH_FROM_TOP_MM + (2.0f * LEVEL_SPACING_MM), 1);
  Serial.print(F(" mm, L1="));
  Serial.print(LEVEL4_DEPTH_FROM_TOP_MM + (3.0f * LEVEL_SPACING_MM), 1);
  Serial.println(F(" mm"));
  Serial.print(F("Test-only sensor-top-to-tank-bottom calibration: "));
  Serial.print(SENSOR_TOP_TO_TANK_BOTTOM_MM, 1);
  Serial.println(F(" mm"));
  Serial.print(F("WARNING: Verify the sensor output is 3.3 V safe before connecting it to "));
  Serial.print(PIN_LIQUID_SENSOR_NAME);
  Serial.println(F("."));
  Serial.println(F("WARNING: Common GND is required."));
  Serial.println(F("WARNING: This test does not control the pump relay."));
  Serial.println(F("Production pump cutoff is local and based on NO_LIQUID / 20 Hz."));
  Serial.println(F("Production will debounce noncritical level changes over 6 hours; this test only prints a short stable_count."));
  Serial.println();
  Serial.println(F("LIQUID_RESULT,elapsed_ms,pulses,frequency_hz,filtered_frequency_hz,level,nominal_hz,deviation_percent,within_tolerance,water_height_mm,stable_count"));
}

bool configureLiquidInterrupt() {
  int interruptNumber = digitalPinToInterrupt(PIN_LIQUID_SENSOR);

  if (interruptNumber == NOT_AN_INTERRUPT) {
    Serial.print(F("FATAL: "));
    Serial.print(PIN_LIQUID_SENSOR_NAME);
    Serial.println(F(" does not map to an external interrupt on this board."));
    Serial.println(F("Frequency data will not be faked. Stop and verify the board target before testing."));
    return false;
  }

  attachInterrupt(interruptNumber, liquidPulseIsr, FALLING);
  Serial.print(F("Liquid sensor interrupt attached on "));
  Serial.print(PIN_LIQUID_SENSOR_NAME);
  Serial.println(F(" falling edges."));
  return true;
}

void printHumanReport(unsigned long elapsedMs,
                      unsigned long pulses,
                      float rawFrequencyHz,
                      float filteredHz,
                      const Classification& classification) {
  Serial.print(F("elapsed_ms="));
  Serial.print(elapsedMs);
  Serial.print(F(", pulses="));
  Serial.print(pulses);
  Serial.print(F(", raw_frequency_hz="));
  Serial.print(rawFrequencyHz, 1);
  Serial.print(F(", filtered_frequency_hz="));
  Serial.print(filteredHz, 1);
  Serial.print(F(", level="));
  Serial.print(classification.name);
  Serial.print(F(", nearest_nominal_hz="));
  Serial.print(classification.nominalFrequencyHz, 1);
  Serial.print(F(", deviation_percent="));
  Serial.print(classification.deviationPercent, 1);
  Serial.print(F(", within_tolerance="));
  Serial.print(classification.withinTolerance ? F("yes") : F("no"));
  Serial.print(F(", water_height_mm="));
  if (classification.hasWaterHeight) {
    Serial.print(classification.waterHeightMm, 1);
  } else {
    Serial.print(F("unavailable"));
  }
  Serial.print(F(", stable_count="));
  Serial.print(stableCount);

  if (!classification.withinTolerance) {
    Serial.print(F(" WARNING: frequency is outside tolerance"));
  }

  Serial.println();
}

void printCsvReport(unsigned long elapsedMs,
                    unsigned long pulses,
                    float rawFrequencyHz,
                    float filteredHz,
                    const Classification& classification) {
  Serial.print(F("LIQUID_RESULT,"));
  Serial.print(elapsedMs);
  Serial.print(F(","));
  Serial.print(pulses);
  Serial.print(F(","));
  printFloatCsv(rawFrequencyHz, 1);
  Serial.print(F(","));
  printFloatCsv(filteredHz, 1);
  Serial.print(F(","));
  Serial.print(classification.name);
  Serial.print(F(","));
  printFloatCsv(classification.nominalFrequencyHz, 1);
  Serial.print(F(","));
  printFloatCsv(classification.deviationPercent, 1);
  Serial.print(F(","));
  Serial.print(classification.withinTolerance ? F("1") : F("0"));
  Serial.print(F(","));
  printWaterHeightCsv(classification);
  Serial.print(F(","));
  Serial.println(stableCount);
}

void setup() {
  pinMode(PIN_LIQUID_SENSOR, INPUT_PULLUP);

  Serial.begin(115200);
  unsigned long serialStartMs = millis();
  while (!Serial && (millis() - serialStartMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Wait briefly for Serial Monitor without blocking standalone operation forever.
  }

  printStartupBanner();

  if (!configureLiquidInterrupt()) {
    fatalError = true;
    return;
  }

  measurementStartedMs = millis();
  lastPulseTotal = readPulseCount();
}

void loop() {
  if (fatalError) {
    return;
  }

  unsigned long nowMs = millis();
  unsigned long elapsedMs = nowMs - measurementStartedMs;

  if (elapsedMs < MEASUREMENT_WINDOW_MS) {
    return;
  }

  unsigned long pulseTotal = readPulseCount();
  unsigned long pulses = pulseTotal - lastPulseTotal;
  float windowSeconds = static_cast<float>(elapsedMs) / 1000.0f;
  float rawFrequencyHz = static_cast<float>(pulses) / windowSeconds;

  addFilterSample(rawFrequencyHz);
  float filteredHz = filteredFrequencyHz();
  Classification classification = classifyFrequency(rawFrequencyHz);
  updateStableCount(classification.level);

  printHumanReport(elapsedMs, pulses, rawFrequencyHz, filteredHz, classification);
  printCsvReport(elapsedMs, pulses, rawFrequencyHz, filteredHz, classification);

  measurementStartedMs = nowMs;
  lastPulseTotal = pulseTotal;
}
