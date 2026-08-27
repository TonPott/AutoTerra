#include "model-data.h"

constexpr unsigned long MODEL_CONTEXT_STALE_MS = 10UL * 60UL * 1000UL;
constexpr unsigned long MODEL_DIAGNOSTIC_PUBLISH_MS = 10000UL;
constexpr uint32_t MODEL_SEARCH_SLICE_US = 50000UL;
constexpr uint16_t MODEL_CANDIDATE_COUNT = 14641;

HASwitch modelRoomLightContextSwitch("model_context_room_light");
HANumber modelOutsideLuxContextNumber("model_context_outside_lux");
HASwitch modelWindowOpenContextSwitch("model_context_window_open");
HASwitch modelRollerClosedContextSwitch("model_context_roller_closed");
HASensor modelIdentitySensor("model_identity");
HASensor modelEstimatedPowerSensor("model_estimated_power");
HASensorNumber modelEstimatedRedSensor("model_estimated_red");
HASensorNumber modelEstimatedGreenSensor("model_estimated_green");
HASensorNumber modelEstimatedBlueSensor("model_estimated_blue");
HASensorNumber modelEstimatedWhiteSensor("model_estimated_white");
HASensor modelVerificationSensor("model_verification");
HASensorNumber modelConfidenceSensor(
  "model_confidence", HABaseDeviceType::PrecisionP1
);
HASensorNumber modelResidualSensor(
  "model_residual", HABaseDeviceType::PrecisionP3
);
HASensorNumber modelCandidateMarginSensor(
  "model_candidate_margin", HABaseDeviceType::PrecisionP3
);
HASensor modelBaselineStatusSensor("model_baseline_status");
HASensorNumber modelBaselineAgeSensor("model_baseline_age_s");
HASensor modelContextStatusSensor("model_context_status");
HASensorNumber modelEvaluatedCountSensor("model_evaluated_count");
HASensorNumber modelExactCountSensor("model_exact_count");
HASensorNumber modelWithinOneCountSensor("model_within_one_count");
HASensorNumber modelMismatchCountSensor("model_mismatch_count");
HASensorNumber modelInconclusiveCountSensor("model_inconclusive_count");
HASensorNumber modelNegativeFalseMatchCountSensor(
  "model_negative_false_match_count"
);

struct ModelContextValue {
  bool known;
  bool binaryValue;
  float numericValue;
  unsigned long updatedMs;
};

struct ModelResult {
  bool valid;
  bool estimateValid;
  bool countersCommitted;
  RgbwState target;
  RgbwState estimate;
  const char* verification;
  const char* estimatedPower;
  float residual;
  float candidateMargin;
  float confidence;
  bool negativeFalseMatch;
};
bool modelContextFresh(const ModelContextValue& context);
void calibrationOnDiscreteContextChanged();


ModelContextValue modelRoomLightContext = {};
ModelContextValue modelOutsideLuxContext = {};
ModelContextValue modelWindowOpenContext = {};
ModelContextValue modelRollerClosedContext = {};
CalRawReading modelBaseline = {};
bool modelBaselineValid = false;
unsigned long modelBaselineCapturedMs = 0;
const char* modelBaselinePhase = "IDLE";
ModelResult modelResult = {};
bool modelSearchActive = false;
uint16_t modelNextCandidate = 0;
float modelBestSquaredResidual = 1.0e30f;
float modelSecondSquaredResidual = 1.0e30f;
RgbwState modelBestCandidate = {};
float modelObservedDelta[4] = {};
uint32_t modelEvaluatedCount = 0;
uint32_t modelExactCount = 0;
uint32_t modelWithinOneCount = 0;
uint32_t modelMismatchCount = 0;
uint32_t modelInconclusiveCount = 0;
uint32_t modelNegativeFalseMatchCount = 0;
unsigned long modelLastDiagnosticPublishMs = 0;
bool modelDiagnosticPublishPending = true;

bool modelContextFresh(const ModelContextValue& context) {
  return context.known && millis() - context.updatedMs <= MODEL_CONTEXT_STALE_MS;
}

const char* modelContextStatus() {
  uint8_t known = 0;
  uint8_t fresh = 0;
  const ModelContextValue* contexts[] = {
    &modelRoomLightContext, &modelOutsideLuxContext,
    &modelWindowOpenContext, &modelRollerClosedContext
  };
  for (const ModelContextValue* context : contexts) {
    known += context->known ? 1 : 0;
    fresh += modelContextFresh(*context) ? 1 : 0;
  }
  if (fresh == 4) return "FULL_FRESH";
  if (fresh > 0) return "PARTIAL_FRESH";
  if (known > 0) return "STALE";
  return "NOT_PROVIDED";
}

float modelContextConfidenceFactor() {
  const char* status = modelContextStatus();
  if (strcmp(status, "FULL_FRESH") == 0) return 1.0f;
  if (strcmp(status, "PARTIAL_FRESH") == 0) return 0.95f;
  if (strcmp(status, "STALE") == 0) return 0.90f;
  return 0.90f;
}

const char* modelBaselineStatus() {
  if (!modelBaselineValid) return "MISSING";
  if (strcmp(modelBaselinePhase, calPhaseState) != 0) return "PHASE_MISMATCH";
  if (modelBaseline.clear < TcsRgbwModelData::BASELINE_CLEAR_MIN ||
      modelBaseline.clear > TcsRgbwModelData::BASELINE_CLEAR_MAX) {
    return "OUTSIDE_TRAINING_RANGE";
  }
  return "FRESH";
}

void modelFeatures(const RgbwState& state, float values[15]) {
  float r = state.red / 10.0f;
  float g = state.green / 10.0f;
  float b = state.blue / 10.0f;
  float w = state.white / 10.0f;
  values[0] = 1.0f;
  values[1] = r;
  values[2] = g;
  values[3] = b;
  values[4] = w;
  values[5] = r * r;
  values[6] = g * g;
  values[7] = b * b;
  values[8] = w * w;
  values[9] = r * g;
  values[10] = r * b;
  values[11] = r * w;
  values[12] = g * b;
  values[13] = g * w;
  values[14] = b * w;
}

void modelPredict(const RgbwState& state, float predicted[4]) {
  float input[TcsRgbwModelData::FEATURE_COUNT] = {};
  modelFeatures(state, input);
  for (uint8_t channel = 0; channel < 4; channel++) {
    predicted[channel] = 0.0f;
    for (uint8_t feature = 0;
         feature < TcsRgbwModelData::FEATURE_COUNT; feature++) {
      predicted[channel] +=
        TcsRgbwModelData::COEFFICIENTS[channel][feature] * input[feature];
    }
  }
}

float modelExpectedNorm(const RgbwState& state) {
  float predicted[4] = {};
  modelPredict(state, predicted);
  float sum = 0.0f;
  for (uint8_t channel = 0; channel < 4; channel++) {
    float normalized = predicted[channel] /
      TcsRgbwModelData::RESIDUAL_SCALE[channel];
    sum += normalized * normalized;
  }
  return sqrtf(sum / 4.0f);
}

float modelSquaredResidualFor(const RgbwState& state) {
  float predicted[4] = {};
  modelPredict(state, predicted);
  float sum = 0.0f;
  for (uint8_t channel = 0; channel < 4; channel++) {
    float normalized = (modelObservedDelta[channel] - predicted[channel]) /
      TcsRgbwModelData::RESIDUAL_SCALE[channel];
    sum += normalized * normalized;
  }
  return sum / 4.0f;
}

float modelResidualFor(const RgbwState& state) {
  return sqrtf(modelSquaredResidualFor(state));
}

RgbwState modelCandidateFromIndex(uint16_t index) {
  RgbwState candidate = {};
  candidate.red = index % 11;
  index /= 11;
  candidate.green = index % 11;
  index /= 11;
  candidate.blue = index % 11;
  index /= 11;
  candidate.white = index % 11;
  return candidate;
}

RgbwState modelNegativeCandidate(const RgbwState& target) {
  RgbwState candidate = {
    static_cast<uint8_t>(10 - target.red),
    static_cast<uint8_t>(10 - target.green),
    static_cast<uint8_t>(10 - target.blue),
    static_cast<uint8_t>(10 - target.white)
  };
  if (rgbwStatesEqual(candidate, target)) {
    candidate.red = 0;
  }
  return candidate;
}

bool modelIsInconclusive(const char* status) {
  return strncmp(status, "INCONCLUSIVE_", 13) == 0 ||
    strcmp(status, "SATURATED") == 0 ||
    strcmp(status, "TCS_UNAVAILABLE") == 0 ||
    strcmp(status, "UNSUPPORTED") == 0;
}

void modelSetBaseline(const CalRawReading& reading, const char* phase) {
  modelBaseline = reading;
  modelBaselineValid = true;
  modelBaselineCapturedMs = millis();
  modelBaselinePhase = phase;
  modelDiagnosticPublishPending = true;
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("MODEL_BASELINE,phase="));
    Serial.print(phase);
    Serial.print(F(",rgbc="));
    Serial.print(reading.red);
    Serial.print(',');
    Serial.print(reading.green);
    Serial.print(',');
    Serial.print(reading.blue);
    Serial.print(',');
    Serial.println(reading.clear);
  }
}

void modelInvalidateBaseline() {
  modelBaselineValid = false;
  modelBaselinePhase = "IDLE";
  modelSearchActive = false;
  modelResult.valid = false;
  modelResult.estimateValid = false;
  modelDiagnosticPublishPending = true;
}

void modelBeginEvaluation(const CalTarget& target,
                          const CalRawReading& reading,
                          bool saturated) {
  modelResult = {};
  modelResult.target = target.rgbw;
  modelResult.estimatedPower = "UNKNOWN";
  modelResult.verification = "INCONCLUSIVE_BASELINE";
  for (uint8_t channel = 0; channel < 4; channel++) {
    const uint16_t raw[] = {reading.red, reading.green, reading.blue, reading.clear};
    const uint16_t baseline[] = {
      modelBaseline.red, modelBaseline.green,
      modelBaseline.blue, modelBaseline.clear
    };
    modelObservedDelta[channel] = static_cast<float>(raw[channel]) - baseline[channel];
  }

  modelSearchActive = false;
  modelResult.residual = 0.0f;
  modelResult.candidateMargin = 0.0f;
  modelResult.confidence = 0.0f;
  if (!modelBaselineValid || strcmp(modelBaselinePhase, calPhaseState) != 0) {
    modelResult.valid = true;
    return;
  }
  if (strcmp(modelBaselineStatus(), "OUTSIDE_TRAINING_RANGE") == 0) {
    modelResult.verification = "INCONCLUSIVE_BASELINE_RANGE";
    modelResult.valid = true;
    return;
  }
  if (!tcsAvailable) {
    modelResult.verification = "TCS_UNAVAILABLE";
    modelResult.valid = true;
    return;
  }
  if (saturated) {
    modelResult.verification = "SATURATED";
    modelResult.valid = true;
    return;
  }

  float expectedNorm = modelExpectedNorm(target.rgbw);
  modelResult.residual = modelResidualFor(target.rgbw);
  if (expectedNorm < TcsRgbwModelData::MIN_EXPECTED_NORM) {
    modelResult.verification = "INCONCLUSIVE_LOW_SIGNAL";
  } else if (modelResult.residual <= TcsRgbwModelData::MATCH_THRESHOLD) {
    modelResult.verification = "MATCH";
  } else if (modelResult.residual >= TcsRgbwModelData::MISMATCH_THRESHOLD) {
    modelResult.verification = "MISMATCH";
  } else {
    modelResult.verification = "INCONCLUSIVE_AMBIGUOUS";
  }

  RgbwState negative = modelNegativeCandidate(target.rgbw);
  float negativeResidual = modelResidualFor(negative);
  modelResult.negativeFalseMatch =
    modelExpectedNorm(negative) >= TcsRgbwModelData::MIN_EXPECTED_NORM &&
    negativeResidual <= TcsRgbwModelData::MATCH_THRESHOLD;

  modelNextCandidate = 0;
  modelBestSquaredResidual = 1.0e30f;
  modelSecondSquaredResidual = 1.0e30f;
  modelBestCandidate = {};
  modelSearchActive = true;
}

bool modelUpdateEvaluation() {
  if (!modelSearchActive) {
    return modelResult.valid;
  }

  uint32_t sliceStartedUs = micros();
  while (modelNextCandidate < MODEL_CANDIDATE_COUNT &&
         static_cast<uint32_t>(micros() - sliceStartedUs) <
           MODEL_SEARCH_SLICE_US) {
    RgbwState candidate = modelCandidateFromIndex(modelNextCandidate++);
    float squaredResidual = modelSquaredResidualFor(candidate);
    if (squaredResidual < modelBestSquaredResidual) {
      modelSecondSquaredResidual = modelBestSquaredResidual;
      modelBestSquaredResidual = squaredResidual;
      modelBestCandidate = candidate;
    } else if (squaredResidual < modelSecondSquaredResidual) {
      modelSecondSquaredResidual = squaredResidual;
    }
  }
  if (modelNextCandidate < MODEL_CANDIDATE_COUNT) {
    return false;
  }

  modelSearchActive = false;
  modelResult.valid = true;
  modelResult.estimateValid = true;
  modelResult.estimate = modelBestCandidate;
  float bestResidual = sqrtf(modelBestSquaredResidual);
  float secondResidual = sqrtf(modelSecondSquaredResidual);
  modelResult.candidateMargin = fmaxf(0.0f, secondResidual - bestResidual);
  float observedNorm = 0.0f;
  for (uint8_t channel = 0; channel < 4; channel++) {
    float normalized = modelObservedDelta[channel] /
      TcsRgbwModelData::RESIDUAL_SCALE[channel];
    observedNorm += normalized * normalized;
  }
  observedNorm = sqrtf(observedNorm / 4.0f);
  modelResult.estimatedPower = observedNorm >= TcsRgbwModelData::MIN_EXPECTED_NORM
    ? "ON" : "UNKNOWN";

  float separation = modelResult.candidateMargin /
    fmaxf(0.1f, bestResidual + modelResult.candidateMargin);
  float fit = 1.0f - fminf(1.0f,
    bestResidual / (TcsRgbwModelData::MISMATCH_THRESHOLD * 1.5f));
  modelResult.confidence = 100.0f * separation * fit *
    modelContextConfidenceFactor();
  return true;
}

bool modelChannelsWithinOne(const RgbwState& left, const RgbwState& right) {
  return abs(static_cast<int>(left.red) - right.red) <= 1 &&
    abs(static_cast<int>(left.green) - right.green) <= 1 &&
    abs(static_cast<int>(left.blue) - right.blue) <= 1 &&
    abs(static_cast<int>(left.white) - right.white) <= 1;
}

void modelCommitCounters() {
  if (modelResult.countersCommitted) return;
  modelResult.countersCommitted = true;
  modelEvaluatedCount++;
  if (modelResult.estimateValid &&
      rgbwStatesEqual(modelResult.estimate, modelResult.target)) {
    modelExactCount++;
  }
  if (modelResult.estimateValid &&
      modelChannelsWithinOne(modelResult.estimate, modelResult.target)) {
    modelWithinOneCount++;
  }
  if (strcmp(modelResult.verification, "MISMATCH") == 0) {
    modelMismatchCount++;
  }
  if (modelIsInconclusive(modelResult.verification)) {
    modelInconclusiveCount++;
  }
  if (modelResult.negativeFalseMatch) {
    modelNegativeFalseMatchCount++;
  }
}

bool modelPublishSampleFields() {
  if (!modelResult.valid || !mqtt.isConnected()) return false;

  const bool pendingCommit = !modelResult.countersCommitted;
  const uint32_t pendingEvaluatedCount =
    modelEvaluatedCount + (pendingCommit ? 1 : 0);
  const uint32_t pendingExactCount = modelExactCount +
    (pendingCommit && modelResult.estimateValid &&
     rgbwStatesEqual(modelResult.estimate, modelResult.target) ? 1 : 0);
  const uint32_t pendingWithinOneCount = modelWithinOneCount +
    (pendingCommit && modelResult.estimateValid &&
     modelChannelsWithinOne(modelResult.estimate, modelResult.target) ? 1 : 0);
  const uint32_t pendingMismatchCount = modelMismatchCount +
    (pendingCommit &&
     strcmp(modelResult.verification, "MISMATCH") == 0 ? 1 : 0);
  const uint32_t pendingInconclusiveCount = modelInconclusiveCount +
    (pendingCommit && modelIsInconclusive(modelResult.verification) ? 1 : 0);
  const uint32_t pendingNegativeFalseMatchCount =
    modelNegativeFalseMatchCount +
    (pendingCommit && modelResult.negativeFalseMatch ? 1 : 0);

  bool published = modelEstimatedPowerSensor.setValue(
    modelResult.estimatedPower
  );
  if (modelResult.estimateValid) {
    published = modelEstimatedRedSensor.setValue(
      modelResult.estimate.red, true
    ) && published;
    published = modelEstimatedGreenSensor.setValue(
      modelResult.estimate.green, true
    ) && published;
    published = modelEstimatedBlueSensor.setValue(
      modelResult.estimate.blue, true
    ) && published;
    published = modelEstimatedWhiteSensor.setValue(
      modelResult.estimate.white, true
    ) && published;
  }
  published = modelVerificationSensor.setValue(
    modelResult.verification
  ) && published;
  published = modelConfidenceSensor.setValue(
    modelResult.confidence, true
  ) && published;
  published = modelResidualSensor.setValue(
    modelResult.residual, true
  ) && published;
  published = modelCandidateMarginSensor.setValue(
    modelResult.candidateMargin, true
  ) && published;
  published = modelBaselineStatusSensor.setValue(
    modelBaselineStatus()
  ) && published;
  published = modelBaselineAgeSensor.setValue(
    modelBaselineValid ? (millis() - modelBaselineCapturedMs) / 1000UL : 0,
    true
  ) && published;
  published = modelContextStatusSensor.setValue(
    modelContextStatus()
  ) && published;
  published = modelEvaluatedCountSensor.setValue(
    pendingEvaluatedCount, true
  ) && published;
  published = modelExactCountSensor.setValue(
    pendingExactCount, true
  ) && published;
  published = modelWithinOneCountSensor.setValue(
    pendingWithinOneCount, true
  ) && published;
  published = modelMismatchCountSensor.setValue(
    pendingMismatchCount, true
  ) && published;
  published = modelInconclusiveCountSensor.setValue(
    pendingInconclusiveCount, true
  ) && published;
  published = modelNegativeFalseMatchCountSensor.setValue(
    pendingNegativeFalseMatchCount, true
  ) && published;
  return published;
}

void onModelRoomLightContextCommand(bool state, HASwitch* sender) {
  bool changed = modelRoomLightContext.known &&
    modelRoomLightContext.binaryValue != state;
  modelRoomLightContext = {true, state, state ? 1.0f : 0.0f, millis()};
  sender->setState(state);
  modelDiagnosticPublishPending = true;
  if (changed) calibrationOnDiscreteContextChanged();
}

void onModelOutsideLuxContextCommand(HANumeric number, HANumber* sender) {
  float value = fmaxf(0.0f, number.toFloat());
  modelOutsideLuxContext = {true, false, value, millis()};
  sender->setState(value);
  modelDiagnosticPublishPending = true;
}

void onModelWindowContextCommand(bool state, HASwitch* sender) {
  bool changed = modelWindowOpenContext.known &&
    modelWindowOpenContext.binaryValue != state;
  modelWindowOpenContext = {true, state, state ? 1.0f : 0.0f, millis()};
  sender->setState(state);
  modelDiagnosticPublishPending = true;
  if (changed) calibrationOnDiscreteContextChanged();
}

void onModelRollerContextCommand(bool state, HASwitch* sender) {
  bool changed = modelRollerClosedContext.known &&
    modelRollerClosedContext.binaryValue != state;
  modelRollerClosedContext = {true, state, state ? 1.0f : 0.0f, millis()};
  sender->setState(state);
  modelDiagnosticPublishPending = true;
  if (changed) calibrationOnDiscreteContextChanged();
}

void modelConfigureHomeAssistant() {
  modelRoomLightContextSwitch.setName("Model Context Room Light");
  modelRoomLightContextSwitch.setObjectId("terrarium_model_context_room_light");
  modelRoomLightContextSwitch.setIcon("mdi:ceiling-light");
  modelRoomLightContextSwitch.onCommand(onModelRoomLightContextCommand);
  modelOutsideLuxContextNumber.setName("Model Context Outside Lux");
  modelOutsideLuxContextNumber.setObjectId("terrarium_model_context_outside_lux");
  modelOutsideLuxContextNumber.setIcon("mdi:weather-sunny");
  modelOutsideLuxContextNumber.setMode(HANumber::ModeBox);
  modelOutsideLuxContextNumber.setMin(0);
  modelOutsideLuxContextNumber.setMax(200000);
  modelOutsideLuxContextNumber.setStep(1);
  modelOutsideLuxContextNumber.onCommand(onModelOutsideLuxContextCommand);
  modelWindowOpenContextSwitch.setName("Model Context Window Open");
  modelWindowOpenContextSwitch.setObjectId("terrarium_model_context_window_open");
  modelWindowOpenContextSwitch.setIcon("mdi:window-open-variant");
  modelWindowOpenContextSwitch.onCommand(onModelWindowContextCommand);
  modelRollerClosedContextSwitch.setName("Model Context Roller Closed");
  modelRollerClosedContextSwitch.setObjectId("terrarium_model_context_roller_closed");
  modelRollerClosedContextSwitch.setIcon("mdi:blinds-horizontal-closed");
  modelRollerClosedContextSwitch.onCommand(onModelRollerContextCommand);

  modelIdentitySensor.setName("RGBW Model Identity");
  modelIdentitySensor.setObjectId("terrarium_rgbw_model_identity");
  modelEstimatedPowerSensor.setName("RGBW Estimated Power");
  modelEstimatedPowerSensor.setObjectId("terrarium_rgbw_estimated_power");
  HASensorNumber* estimates[] = {
    &modelEstimatedRedSensor, &modelEstimatedGreenSensor,
    &modelEstimatedBlueSensor, &modelEstimatedWhiteSensor
  };
  const char* estimateNames[] = {
    "RGBW Estimated Red", "RGBW Estimated Green",
    "RGBW Estimated Blue", "RGBW Estimated White"
  };
  const char* estimateIds[] = {
    "terrarium_rgbw_estimated_red", "terrarium_rgbw_estimated_green",
    "terrarium_rgbw_estimated_blue", "terrarium_rgbw_estimated_white"
  };
  for (uint8_t index = 0; index < 4; index++) {
    estimates[index]->setName(estimateNames[index]);
    estimates[index]->setObjectId(estimateIds[index]);
  }
  modelVerificationSensor.setName("RGBW Verification");
  modelVerificationSensor.setObjectId("terrarium_rgbw_verification");
  modelConfidenceSensor.setName("RGBW Estimate Confidence");
  modelConfidenceSensor.setObjectId("terrarium_rgbw_estimate_confidence");
  modelConfidenceSensor.setUnitOfMeasurement("%");
  modelResidualSensor.setName("RGBW Expected Residual");
  modelResidualSensor.setObjectId("terrarium_rgbw_expected_residual");
  modelCandidateMarginSensor.setName("RGBW Candidate Margin");
  modelCandidateMarginSensor.setObjectId("terrarium_rgbw_candidate_margin");
  modelBaselineStatusSensor.setName("RGBW Baseline Status");
  modelBaselineStatusSensor.setObjectId("terrarium_rgbw_baseline_status");
  modelBaselineAgeSensor.setName("RGBW Baseline Age");
  modelBaselineAgeSensor.setObjectId("terrarium_rgbw_baseline_age");
  modelBaselineAgeSensor.setUnitOfMeasurement("s");
  modelContextStatusSensor.setName("RGBW Context Status");
  modelContextStatusSensor.setObjectId("terrarium_rgbw_context_status");

  HASensorNumber* counters[] = {
    &modelEvaluatedCountSensor, &modelExactCountSensor,
    &modelWithinOneCountSensor, &modelMismatchCountSensor,
    &modelInconclusiveCountSensor, &modelNegativeFalseMatchCountSensor
  };
  const char* counterNames[] = {
    "RGBW Evaluated Count", "RGBW Exact Count", "RGBW Within One Count",
    "RGBW Mismatch Count", "RGBW Inconclusive Count",
    "RGBW Negative False Match Count"
  };
  const char* counterIds[] = {
    "terrarium_rgbw_evaluated_count", "terrarium_rgbw_exact_count",
    "terrarium_rgbw_within_one_count", "terrarium_rgbw_mismatch_count",
    "terrarium_rgbw_inconclusive_count",
    "terrarium_rgbw_negative_false_match_count"
  };
  for (uint8_t index = 0; index < 6; index++) {
    counters[index]->setName(counterNames[index]);
    counters[index]->setObjectId(counterIds[index]);
    counters[index]->setStateClass("total_increasing");
  }
}

void modelPublishDiagnostics(bool force) {
  if (!mqtt.isConnected()) return;
  modelBaselineStatusSensor.setValue(modelBaselineStatus());
  modelBaselineAgeSensor.setValue(
    modelBaselineValid ? (millis() - modelBaselineCapturedMs) / 1000UL : 0,
    force
  );
  modelContextStatusSensor.setValue(modelContextStatus());
  modelEvaluatedCountSensor.setValue(modelEvaluatedCount, force);
  modelExactCountSensor.setValue(modelExactCount, force);
  modelWithinOneCountSensor.setValue(modelWithinOneCount, force);
  modelMismatchCountSensor.setValue(modelMismatchCount, force);
  modelInconclusiveCountSensor.setValue(modelInconclusiveCount, force);
  modelNegativeFalseMatchCountSensor.setValue(
    modelNegativeFalseMatchCount, force
  );
}

void modelOnMqttConnected() {
  modelDiagnosticPublishPending = true;
  modelIdentitySensor.setValue(TcsRgbwModelData::MODEL_VERSION);
  modelPublishDiagnostics(true);
  if (modelResult.valid) {
    modelPublishSampleFields();
  }
}

void modelUpdateRuntime() {
  unsigned long nowMs = millis();
  if (!modelDiagnosticPublishPending &&
      nowMs - modelLastDiagnosticPublishMs < MODEL_DIAGNOSTIC_PUBLISH_MS) {
    return;
  }
  if (mqtt.isConnected()) {
    modelPublishDiagnostics(modelDiagnosticPublishPending);
    modelDiagnosticPublishPending = false;
    modelLastDiagnosticPublishMs = nowMs;
  }
}
void modelPrintSerialFields() {
  Serial.print(F(",verification="));
  Serial.print(modelResult.verification);
  Serial.print(F(",estimate="));
  if (modelResult.estimateValid) {
    Serial.print(modelResult.estimate.red);
    Serial.print(',');
    Serial.print(modelResult.estimate.green);
    Serial.print(',');
    Serial.print(modelResult.estimate.blue);
    Serial.print(',');
    Serial.print(modelResult.estimate.white);
  } else {
    Serial.print(F("NA"));
  }
  Serial.print(F(",confidence="));
  Serial.println(modelResult.confidence, 1);
}