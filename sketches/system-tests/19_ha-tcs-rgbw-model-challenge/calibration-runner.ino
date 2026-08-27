constexpr unsigned long CAL_ACK_TIMEOUT_MS = 60000UL;
constexpr unsigned long CAL_RELATIVE_TARGET_SETTLE_MS = 250UL;
constexpr unsigned long CAL_PRESET_TARGET_SETTLE_MS = 1500UL;
constexpr unsigned long CAL_EXPOSURE_TIMEOUT_MS = 4000UL;
constexpr unsigned long CAL_STATE_PUBLISH_MS = 10000UL;
constexpr unsigned long CAL_RTC_POLL_MS = 10000UL;
constexpr unsigned long CAL_TCS_RECOVERY_MS = 10000UL;
constexpr unsigned long CAL_MEASUREMENT_PUBLISH_RETRY_MS = 500UL;
constexpr unsigned long CAL_MEASUREMENT_PUBLISH_TIMEOUT_MS = 10000UL;
constexpr uint8_t CAL_DISCARD_CYCLES = 2;
constexpr uint8_t CAL_AVERAGE_CYCLES = 5;
constexpr uint16_t CAL_SHORT_SATURATION = 10240;
constexpr uint16_t CAL_LONG_SATURATION = 62258;
constexpr uint16_t CAL_PROFILE_SAMPLE_COUNT = 80;
constexpr uint8_t CAL_BASELINE_CHECKPOINT_TARGETS = 8;
constexpr uint8_t CAL_TARGET_PERMUTATION_STRIDE = 37;

struct CalTarget {
  RgbwState rgbw;
  const char* code;
  uint8_t presetCommandIndex;
  bool lampOff;
};

struct CalRawReading {
  uint16_t red;
  uint16_t green;
  uint16_t blue;
  uint16_t clear;
};

struct CalExposure {
  uint32_t red;
  uint32_t green;
  uint32_t blue;
  uint32_t clear;
  uint8_t discarded;
  uint8_t samples;
  bool saturated;
};
CalTarget challengeProfileTarget(uint16_t index);
void modelConfigureHomeAssistant();
void modelOnMqttConnected();
void modelInvalidateBaseline();
void modelSetBaseline(const CalRawReading& reading, const char* phase);
void modelBeginEvaluation(const CalTarget& target,
                          const CalRawReading& reading,
                          bool saturated);
bool modelUpdateEvaluation();
bool modelPublishSampleFields();
void modelCommitCounters();
void modelPrintSerialFields();
void modelUpdateRuntime();

enum CalState {
  CAL_IDLE,
  CAL_ARM_TOGGLE_PROBE,
  CAL_ARM_WAIT_PROBE,
  CAL_ARM_POWER_ON,
  CAL_ARM_WAIT_ON,
  CAL_ARM_WHITE,
  CAL_ARM_WAIT_WHITE,
  CAL_ARM_POWER_OFF,
  CAL_ARM_WAIT_OFF,
  CAL_WAIT_ROOM_ACK,
  CAL_RELEASE_ROOM_REQUEST,
  CAL_PREPARE_TARGET,
  CAL_APPLY_TARGET,
  CAL_SETTLE_TARGET,
  CAL_MEASURE_EXPOSURE,
  CAL_EVALUATE_MODEL,
  CAL_END_PHASE
};

enum CalPowerDelta {
  CAL_POWER_DELTA_WAITING,
  CAL_POWER_DELTA_POSITIVE,
  CAL_POWER_DELTA_NEGATIVE,
  CAL_POWER_DELTA_TIMEOUT
};

enum CalBaselineReason {
  CAL_BASELINE_INITIAL,
  CAL_BASELINE_CHECKPOINT,
  CAL_BASELINE_CONTEXT_CHANGE
};

void calBeginBaselineCapture(CalBaselineReason reason);

CalTarget calRelativeTarget(const RgbwState& rgbw, const char* code);
CalTarget calPresetTarget(
  const RgbwState& rgbw, const char* code, uint8_t commandIndex
);
CalTarget calWhiteResetTarget();
CalTarget calProfileTarget(uint16_t index);
bool calGetRawData(CalRawReading& reading);
CalPowerDelta calReadPowerDelta();

CalState calState = CAL_IDLE;
bool calArmed = false;
bool calActive = false;
bool calRoomRequested = false;
bool calRoomAcknowledged = false;
bool calLampOn = false;
bool calLampStateKnown = false;
bool calPendingPublish = true;
bool calLongExposure = false;
const char* calStatus = "DISARMED";
const char* calRoomRequestState = "IDLE";
const char* calPhaseState = "IDLE";
unsigned long calStateEnteredMs = 0;
unsigned long calRoomRequestStartedMs = 0;
unsigned long calExposureStartedMs = 0;
unsigned long calLastPublishMs = 0;
unsigned long calLastEnvironmentPublishMs = 0;
unsigned long calLastLivePublishMs = 0;
unsigned long calLastRtcPollMs = 0;
unsigned long calLastTcsRecoveryMs = 0;
unsigned long calArmVerificationStartedMs = 0;
unsigned long calMeasurementPublishRetryStartedMs = 0;
unsigned long calLastMeasurementPublishAttemptMs = 0;
uint32_t calAckSequence = 0;
uint32_t calRequestAckSequence = 0;
uint32_t calLastScheduledKey = 0;
uint32_t calMeasurementSequence = 0;
uint16_t calProfileIndex = 0;
uint8_t calRoomPhase = 0;
uint8_t calTargetOffset = 0;
uint8_t calPresetSendCount = 0;
uint8_t calArmWhiteSendCount = 0;
RgbwState calCurrentRgbw = {0, 0, 0, 10};
CalTarget calCurrentTarget = {};
CalTarget calPendingTarget = {};
bool calTargetAnchorComplete = false;
bool calCapturingBaseline = false;
bool calContextBaselinePending = false;
bool calRoomOnFirst = true;

CalExposure calExposure = {};
CalRawReading calShortReading = {};
CalRawReading calLongReading = {};
bool calShortSaturated = false;
bool calLongSaturated = false;
DateTime calLatestRtcTime;
bool calHasRtcTime = false;
uint8_t calRtcReadFailures = 0;
uint16_t calArmBaselineClear = 0;
uint32_t calArmBaselineSequence = 0;
uint32_t calObservedLiveResumeSequence = 0;
bool calEnvironmentPublishPending = true;
bool calLivePublishPending = true;
bool calHasPublishedWaterLevel = false;
bool calLastPublishedWaterLevelUnknown = true;

void calibrationRtcStatusChanged() {
  calPendingPublish = true;
}

bool calRoomOnForPhase(uint8_t phaseIndex) {
  return phaseIndex == 0 ? calRoomOnFirst : !calRoomOnFirst;
}

const char* calChallengeStatus() {
  return calRoomOnForPhase(calRoomPhase)
    ? "CHALLENGE_ROOM_ON"
    : "CHALLENGE_ROOM_OFF";
}

void calibrationOnDiscreteContextChanged() {
  if (!calActive) {
    return;
  }
  if (calState >= CAL_PREPARE_TARGET && calState <= CAL_EVALUATE_MODEL) {
    calContextBaselinePending = true;
  }
}
bool calibrationOwnsLight() {
  return calArmed || calActive || calState != CAL_IDLE;
}

bool calArmEntityState() {
  switch (calState) {
    case CAL_ARM_TOGGLE_PROBE:
    case CAL_ARM_WAIT_PROBE:
    case CAL_ARM_POWER_ON:
    case CAL_ARM_WAIT_ON:
    case CAL_ARM_WHITE:
    case CAL_ARM_WAIT_WHITE:
    case CAL_ARM_POWER_OFF:
    case CAL_ARM_WAIT_OFF:
      return true;
    default:
      return calArmed;
  }
}

void calSetStatus(const char* status) {
  calStatus = status;
  calPendingPublish = true;
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("CAL,status="));
    Serial.println(status);
  }
}

void calSetBootStatus() {
  static char bootStatus[48] = {};
  if (strcmp(bootResetCause, "BOOT_WATCHDOG_RESET") == 0) {
    snprintf(
      bootStatus, sizeof(bootStatus),
      "BOOT_WATCHDOG_%s", bootWatchdogPhase
    );
    calSetStatus(bootStatus);
  } else {
    calSetStatus(bootResetCause);
  }
}

void calClearCompetingLightWork() {
  cancelFade("CALIBRATION_OWNS_LIGHT");
  irQueueHead = 0;
  irQueueTail = 0;
  irQueueCount = 0;
  lampVerificationPending = false;
  lampVerificationAction = IR_ACTION_NONE;
  pendingIrStatePublish = true;
}

bool calDisableStandaloneAlarms() {
  if (!rtcAvailable) {
    return false;
  }
  uint8_t control = 0;
  uint8_t status = 0;
  bool ok =
    readI2cRegisters(I2C_ADDRESS_RTC, 0x0E, &control, 1) &&
    readI2cRegisters(I2C_ADDRESS_RTC, 0x0F, &status, 1) &&
    writeI2cRegisterChecked(
      I2C_ADDRESS_RTC, 0x0E, control & static_cast<uint8_t>(~0x03)
    ) &&
    writeI2cRegisterChecked(
      I2C_ADDRESS_RTC, 0x0F, status & static_cast<uint8_t>(~0x03)
    );
  rtcAlarmsConfigured = false;
  if (!ok) {
    setRtcAvailable(false, "RTC_ALARM_DISABLE_FAILED");
  }
  return ok;
}

void calRestoreTest15LightControl() {
  if (rtcAvailable && lightMode == LIGHT_MODE_STANDALONE) {
    configureDailyAlarms();
  }
}

void calRestoreTcsDefault() {
  if (!tcsAvailable || !tcsInterruptAvailable) {
    return;
  }
  clearTcsInterruptPending();
  bool restored = writeTcsRegisterChecked(
      TCS34725_ATIME,
      static_cast<uint8_t>(TCS34725_INTEGRATIONTIME_154MS)) &&
    clearTcsInterruptChecked();
  if (!restored) {
    recordTcsCycleFailure("CAL_RESTORE_TCS_FAILED");
  } else {
    calibrationLiveResumeSequence = tcsReadingSequence;
  }
  latestTcsReadingMs = millis();
}
void calSendIrNow(uint8_t commandIndex, const char* label) {
  if (commandIndex >= IR_COMMAND_COUNT) {
    return;
  }
  feedWatchdog();
  IrSender.sendNEC(
    IR_TOGGLE_ADDRESS,
    IR_COMMANDS[commandIndex].command,
    IR_TOGGLE_REPEATS
  );
  feedWatchdog();
  lastIrSendMs = millis();
  irLastCommand = IR_COMMANDS[commandIndex].name;
  if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
    Serial.print(F("CAL_IR,name="));
    Serial.print(label);
    Serial.print(F(",command=0x"));
    Serial.println(IR_COMMANDS[commandIndex].command, HEX);
  }
}

bool calSendIrWhenReady(uint8_t commandIndex, const char* label) {
  unsigned long nowMs = millis();
  if (lastIrSendMs != 0 &&
      nowMs - lastIrSendMs < IR_COMMAND_MIN_INTERVAL_MS) {
    return false;
  }
  calSendIrNow(commandIndex, label);
  return true;
}

void calForceLampOff() {
  if (!calLampStateKnown || !calLampOn) {
    return;
  }
  calSendIrNow(IR_COMMAND_POWER_TOGGLE, "POWER_ABORT_OFF");
  calLampOn = false;
  calLampStateKnown = true;
  commandedPowerState = COMMANDED_POWER_OFF;
}

void calReleaseLightOwnership() {
  calRestoreTcsDefault();
  calRestoreTest15LightControl();
}

void calResetMeasurementPublishRetry() {
  calMeasurementPublishRetryStartedMs = 0;
  calLastMeasurementPublishAttemptMs = 0;
}

void calAbort(const char* reason) {
  calResetMeasurementPublishRetry();
  calForceLampOff();
  if (!calLampStateKnown) {
    commandedPowerState = COMMANDED_POWER_UNKNOWN;
    setLampActualState("UNKNOWN");
  }
  calActive = false;
  calContextBaselinePending = false;
  modelInvalidateBaseline();
  calArmed = false;
  calRoomRequested = false;
  calRoomRequestState = "IDLE";
  calPhaseState = "IDLE";
  calState = CAL_IDLE;
  calSetStatus(reason);
  calReleaseLightOwnership();
}
void onCalibrationRoomAckCommand(bool state, HASwitch* sender) {
  calRoomAcknowledged = state;
  calAckSequence++;
  sender->setState(state);
  calPendingPublish = true;
}

void onCalibrationArmCommand(bool state, HASwitch* sender) {
  if (!state) {
    calAbort("DISARMED");
    sender->setState(false);
    return;
  }
  if (calibrationOwnsLight()) {
    sender->setState(calArmEntityState());
    return;
  }
  if (!mqtt.isConnected() || !rtcAvailable || ntpSyncState != NTP_SYNCED ||
      !tcsAvailable || !tcsInterruptAvailable) {
    calSetStatus("ARM_REJECTED_PREREQUISITE");
    sender->setState(false);
    return;
  }
  if (!tcsHardwareInterruptHealthy()) {
    calSetStatus("ARM_REJECTED_TCS_INTERRUPT");
    sender->setState(false);
    return;
  }
  bool freshTcsReading = hasTcsReading &&
    millis() - latestTcsReadingMs < TCS_STALE_TIMEOUT_MS;
  if (!freshTcsReading) {
    calSetStatus("ARM_REJECTED_PREREQUISITE");
    sender->setState(false);
    return;
  }

  calClearCompetingLightWork();
  if (!calDisableStandaloneAlarms()) {
    calAbort("ARM_FAILED_RTC_ALARM_DISABLE");
    sender->setState(false);
    return;
  }
  calLampOn = false;
  calLampStateKnown = false;
  calArmed = false;
  calArmWhiteSendCount = 0;
  calState = CAL_ARM_TOGGLE_PROBE;
  calStateEnteredMs = millis();
  calSetStatus("ARMING_POWER_PROBE");
  sender->setState(true);
}
void calStartRun();

void onCalibrationStartCommand(HAButton* sender) {
  (void)sender;
  if (!calArmed) {
    calSetStatus("START_REJECTED_NOT_ARMED");
    return;
  }
  if (calActive || calState != CAL_IDLE) {
    calSetStatus("START_REJECTED_BUSY");
    return;
  }
  calStartRun();
}

void configureCalibrationHomeAssistant() {
  calSetBootStatus();
  calibrationRtcStatusSensor.setName("Calibration RTC Status");
  calibrationRtcStatusSensor.setObjectId("terrarium_calibration_rtc_status");
  calibrationRtcStatusSensor.setIcon("mdi:clock-check-outline");

  calibrationTcsAvailableSensor.setName("Calibration TCS Available");
  calibrationTcsAvailableSensor.setObjectId("terrarium_calibration_tcs_available");
  calibrationTcsAvailableSensor.setIcon("mdi:brightness-5");
  calibrationTcsAvailableSensor.setCurrentState(false);
  calibrationArmSwitch.setName("Calibration Arm");
  calibrationArmSwitch.setObjectId("terrarium_calibration_arm");
  calibrationArmSwitch.setIcon("mdi:shield-check-outline");
  calibrationArmSwitch.setCurrentState(false);
  calibrationArmSwitch.onCommand(onCalibrationArmCommand);
  calibrationStartButton.setName("Calibration Start Now");
  calibrationStartButton.setObjectId("terrarium_calibration_start_now");
  calibrationStartButton.setIcon("mdi:play");
  calibrationStartButton.onCommand(onCalibrationStartCommand);
  calibrationActiveSensor.setName("Calibration Active");
  calibrationActiveSensor.setObjectId("terrarium_calibration_active");
  calibrationActiveSensor.setIcon("mdi:chart-timeline-variant-shimmer");
  calibrationActiveSensor.setCurrentState(false);
  calibrationStatusSensor.setName("Calibration Status");
  calibrationStatusSensor.setObjectId("terrarium_calibration_status");
  calibrationStatusSensor.setIcon("mdi:list-status");
  calibrationRoomRequestSensor.setName("Calibration Room Light Request");
  calibrationRoomRequestSensor.setObjectId(
    "terrarium_calibration_room_light_request_state"
  );
  calibrationRoomRequestSensor.setIcon("mdi:ceiling-light-outline");
  calibrationRoomRequestSensor.setForceUpdate(true);
  calibrationRoomAckSwitch.setName("Calibration Room Light ACK");
  calibrationRoomAckSwitch.setObjectId("terrarium_calibration_room_light_ack");
  calibrationRoomAckSwitch.setIcon("mdi:check-circle-outline");
  calibrationRoomAckSwitch.setCurrentState(false);
  calibrationRoomAckSwitch.onCommand(onCalibrationRoomAckCommand);
  sketchIdentitySensor.setName("Calibration Sketch");
  sketchIdentitySensor.setObjectId("terrarium_calibration_sketch");
  sketchIdentitySensor.setIcon("mdi:chip");

  calibrationPhaseSensor.setName("Calibration Phase");
  calibrationPhaseSensor.setObjectId("terrarium_calibration_phase");
  calibrationPhaseSensor.setIcon("mdi:lightbulb-group-outline");
  calibrationPhaseSensor.setForceUpdate(true);
  calibrationTargetKindSensor.setName("Calibration Target Kind");
  calibrationTargetKindSensor.setObjectId("terrarium_calibration_target_kind");
  calibrationTargetKindSensor.setIcon("mdi:palette-outline");
  calibrationTargetKindSensor.setForceUpdate(true);
  calibrationTargetPowerSensor.setName("Calibration Target Power");
  calibrationTargetPowerSensor.setObjectId("terrarium_calibration_target_power");
  calibrationTargetPowerSensor.setIcon("mdi:power");
  calibrationTargetRedSensor.setName("Calibration Target Red");
  calibrationTargetRedSensor.setObjectId("terrarium_calibration_target_red");
  calibrationTargetRedSensor.setIcon("mdi:alpha-r-box-outline");
  calibrationTargetGreenSensor.setName("Calibration Target Green");
  calibrationTargetGreenSensor.setObjectId("terrarium_calibration_target_green");
  calibrationTargetGreenSensor.setIcon("mdi:alpha-g-box-outline");
  calibrationTargetBlueSensor.setName("Calibration Target Blue");
  calibrationTargetBlueSensor.setObjectId("terrarium_calibration_target_blue");
  calibrationTargetBlueSensor.setIcon("mdi:alpha-b-box-outline");
  calibrationTargetWhiteSensor.setName("Calibration Target White");
  calibrationTargetWhiteSensor.setObjectId("terrarium_calibration_target_white");
  calibrationTargetWhiteSensor.setIcon("mdi:alpha-w-box-outline");

  calibrationShortRedSensor.setName("Calibration Short Raw Red");
  calibrationShortRedSensor.setObjectId("terrarium_calibration_short_raw_red");
  calibrationShortGreenSensor.setName("Calibration Short Raw Green");
  calibrationShortGreenSensor.setObjectId("terrarium_calibration_short_raw_green");
  calibrationShortBlueSensor.setName("Calibration Short Raw Blue");
  calibrationShortBlueSensor.setObjectId("terrarium_calibration_short_raw_blue");
  calibrationShortClearSensor.setName("Calibration Short Raw Clear");
  calibrationShortClearSensor.setObjectId("terrarium_calibration_short_raw_clear");
  calibrationLongRedSensor.setName("Calibration Long Raw Red");
  calibrationLongRedSensor.setObjectId("terrarium_calibration_long_raw_red");
  calibrationLongGreenSensor.setName("Calibration Long Raw Green");
  calibrationLongGreenSensor.setObjectId("terrarium_calibration_long_raw_green");
  calibrationLongBlueSensor.setName("Calibration Long Raw Blue");
  calibrationLongBlueSensor.setObjectId("terrarium_calibration_long_raw_blue");
  calibrationLongClearSensor.setName("Calibration Long Raw Clear");
  calibrationLongClearSensor.setObjectId("terrarium_calibration_long_raw_clear");
  calibrationShortSaturatedSensor.setName("Calibration Short Saturated");
  calibrationShortSaturatedSensor.setObjectId(
    "terrarium_calibration_short_saturated"
  );
  calibrationShortSaturatedSensor.setIcon("mdi:brightness-7");
  calibrationLongSaturatedSensor.setName("Calibration Long Saturated");
  calibrationLongSaturatedSensor.setObjectId(
    "terrarium_calibration_long_saturated"
  );
  calibrationLongSaturatedSensor.setIcon("mdi:brightness-7");
  calibrationMeasurementSequenceSensor.setName(
    "Calibration Measurement Sequence"
  );
  calibrationMeasurementSequenceSensor.setObjectId(
    "terrarium_calibration_measurement_sequence"
  );
  calibrationMeasurementSequenceSensor.setIcon("mdi:counter");
  calibrationMeasurementSequenceSensor.setStateClass("total_increasing");

  calibrationLiveRedSensor.setName("Calibration Live Raw Red");
  calibrationLiveRedSensor.setObjectId("terrarium_calibration_live_raw_red");
  calibrationLiveRedSensor.setStateClass("measurement");
  calibrationLiveRedSensor.setForceUpdate(true);
  calibrationLiveRedSensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  calibrationLiveGreenSensor.setName("Calibration Live Raw Green");
  calibrationLiveGreenSensor.setObjectId("terrarium_calibration_live_raw_green");
  calibrationLiveGreenSensor.setStateClass("measurement");
  calibrationLiveGreenSensor.setForceUpdate(true);
  calibrationLiveGreenSensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  calibrationLiveBlueSensor.setName("Calibration Live Raw Blue");
  calibrationLiveBlueSensor.setObjectId("terrarium_calibration_live_raw_blue");
  calibrationLiveBlueSensor.setStateClass("measurement");
  calibrationLiveBlueSensor.setForceUpdate(true);
  calibrationLiveBlueSensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  calibrationLiveClearSensor.setName("Calibration Live Raw Clear");
  calibrationLiveClearSensor.setObjectId("terrarium_calibration_live_raw_clear");
  calibrationLiveClearSensor.setStateClass("measurement");
  calibrationLiveClearSensor.setForceUpdate(true);
  calibrationLiveClearSensor.setExpireAfter(CAL_MONITOR_ENTITY_EXPIRE_SECONDS);
  modelConfigureHomeAssistant();
}
void calRemoveLegacyEntity(const char* component, const char* uniqueId) {
  char topic[160] = {};
  snprintf(
    topic, sizeof(topic), "homeassistant/%s/%s/%s/config",
    component, CALIBRATION_HA_UNIQUE_ID, uniqueId
  );
  mqtt.publish(topic, "", true);
  snprintf(
    topic, sizeof(topic), "aha/%s/%s/stat_t",
    CALIBRATION_HA_UNIQUE_ID, uniqueId
  );
  mqtt.publish(topic, "", true);
}

void calibrationOnMqttConnected() {
  calRemoveLegacyEntity("sensor", "cal_sample_record");
  calRemoveLegacyEntity("sensor", "cal_rtc_time");
  calRemoveLegacyEntity("binary_sensor", "cal_room_light_request");
  calPendingPublish = true;
  calEnvironmentPublishPending = true;
  calLivePublishPending = true;
  modelOnMqttConnected();
}

void calibrationOnMqttDisconnected() {
  if (calibrationOwnsLight()) {
    calAbort("ABORTED_MQTT_LOST");
  }
}

void calibrationOnOtaStart() {
  if (calibrationOwnsLight()) {
    calAbort("ABORTED_OTA");
  }
}

uint8_t calChannel(const RgbwState& state, uint8_t channel) {
  return rgbwChannel(state, channel);
}

void calSetChannel(RgbwState& state, uint8_t channel, uint8_t value) {
  setRgbwChannel(state, channel, value);
}

CalTarget calRelativeTarget(const RgbwState& rgbw, const char* code) {
  return {rgbw, code, IR_COMMAND_COUNT, false};
}

CalTarget calPresetTarget(const RgbwState& rgbw,
                          const char* code,
                          uint8_t commandIndex) {
  return {rgbw, code, commandIndex, false};
}

CalTarget calWhiteResetTarget() {
  return calPresetTarget(
    {0, 0, 0, 10}, "RESET_WHITE", IR_COMMAND_COLOR_WHITE
  );
}

CalTarget calProfileTarget(uint16_t index) {
  uint16_t mappedIndex = (
    index * CAL_TARGET_PERMUTATION_STRIDE +
    calTargetOffset + calRoomPhase * 17U
  ) % CAL_PROFILE_SAMPLE_COUNT;
  return challengeProfileTarget(mappedIndex);
}

bool calApplyTarget() {
  if (calCurrentTarget.lampOff) {
    if (calLampOn) {
      if (!calSendIrWhenReady(IR_COMMAND_POWER_TOGGLE, "POWER_TARGET_OFF")) {
        return false;
      }
      calLampOn = false;
      calLampStateKnown = true;
      commandedPowerState = COMMANDED_POWER_OFF;
    }
    return true;
  }

  if (!calLampOn) {
    if (!calSendIrWhenReady(IR_COMMAND_POWER_TOGGLE, "POWER_TARGET_ON")) {
      return false;
    }
    calLampOn = true;
    calLampStateKnown = true;
    commandedPowerState = COMMANDED_POWER_ON;
    return false;
  }

  if (calCurrentTarget.presetCommandIndex < IR_COMMAND_COUNT) {
    if (calPresetSendCount < 2) {
      if (!calSendIrWhenReady(calCurrentTarget.presetCommandIndex,
                              calCurrentTarget.code)) {
        return false;
      }
      calPresetSendCount++;
      if (calPresetSendCount < 2) {
        return false;
      }
      calCurrentRgbw = calCurrentTarget.rgbw;
      setRgbwModel(calCurrentRgbw);
    }
    return true;
  }

  if (rgbwStatesEqual(calCurrentRgbw, calCurrentTarget.rgbw)) {
    return true;
  }

  constexpr uint8_t minusCommands[] = {
    IR_COMMAND_RED_MINUS, IR_COMMAND_GREEN_MINUS,
    IR_COMMAND_BLUE_MINUS, IR_COMMAND_WHITE_MINUS
  };
  constexpr uint8_t plusCommands[] = {
    IR_COMMAND_RED_PLUS, IR_COMMAND_GREEN_PLUS,
    IR_COMMAND_BLUE_PLUS, IR_COMMAND_WHITE_PLUS
  };
  const char* minusNames[] = {"R-", "G-", "B-", "W-"};
  const char* plusNames[] = {"R+", "G+", "B+", "W+"};

  for (uint8_t channel = 0; channel < 4; channel++) {
    uint8_t current = calChannel(calCurrentRgbw, channel);
    uint8_t target = calChannel(calCurrentTarget.rgbw, channel);
    if (current == target) {
      continue;
    }
    bool increase = target > current;
    if (!calSendIrWhenReady(
          increase ? plusCommands[channel] : minusCommands[channel],
          increase ? plusNames[channel] : minusNames[channel])) {
      return false;
    }
    calSetChannel(calCurrentRgbw, channel,
                  increase ? current + 1 : current - 1);
    setRgbwModel(calCurrentRgbw);
    return false;
  }
  return true;
}

bool calGetRawData(CalRawReading& reading) {
  TcsReading sample = {};
  uint8_t status = 0;
  if (!readTcsAtomicSample(sample, status)) {
    clearTcsInterruptChecked();
    recordTcsCycleFailure("CAL_SAMPLE_READ_FAILED");
    return false;
  }

  bool aint = (status & TCS34725_STATUS_AINT) != 0;
  bool avalid = (status & TCS34725_STATUS_AVALID) != 0;
  if (!aint || !avalid) {
    if (!clearTcsInterruptChecked()) {
      recordTcsCycleFailure("CAL_SAMPLE_CLEAR_FAILED");
    } else if (!avalid) {
      recordTcsCycleFailure("CAL_SAMPLE_AVALID_MISSING");
    } else if (VERBOSE_SERIAL_DIAGNOSTICS && Serial) {
      Serial.println(F("CAL_TCS,discarded already-cleared duplicate interrupt"));
    }
    return false;
  }
  if (!clearTcsInterruptChecked()) {
    recordTcsCycleFailure("CAL_SAMPLE_CLEAR_FAILED");
    return false;
  }

  reading.red = sample.red;
  reading.green = sample.green;
  reading.blue = sample.blue;
  reading.clear = sample.clear;
  recordTcsCycleSuccess();
  return true;
}

void calStartExposure(bool longExposure) {
  calLongExposure = longExposure;
  calExposure = {};
  clearTcsInterruptPending();
  uint8_t integrationTime = static_cast<uint8_t>(longExposure
    ? TCS34725_INTEGRATIONTIME_154MS
    : TCS34725_INTEGRATIONTIME_24MS);
  if (!writeTcsRegisterChecked(TCS34725_ATIME, integrationTime) ||
      !clearTcsInterruptChecked()) {
    recordTcsCycleFailure("CAL_EXPOSURE_CONFIG_FAILED");
    calAbort("ABORTED_TCS_CONFIG_FAILED");
    return;
  }
  calExposureStartedMs = millis();
  calState = CAL_MEASURE_EXPOSURE;
}

bool calUpdateExposure() {
  if (millis() - calExposureStartedMs >= CAL_EXPOSURE_TIMEOUT_MS) {
    calAbort("ABORTED_TCS_TIMEOUT");
    return false;
  }
  if (!tcsInterruptIsPending()) {
    return false;
  }
  clearTcsInterruptPending();

  CalRawReading reading = {};
  if (!calGetRawData(reading)) {
    if (!tcsAvailable) {
      calAbort("ABORTED_TCS_READ_FAILED");
    }
    return false;
  }
  latestTcsReadingMs = millis();
  tcsReadingSequence++;

  if (calExposure.discarded < CAL_DISCARD_CYCLES) {
    calExposure.discarded++;
    return false;
  }

  uint16_t saturation = calLongExposure
    ? CAL_LONG_SATURATION
    : CAL_SHORT_SATURATION;
  calExposure.saturated = calExposure.saturated ||
    reading.red >= saturation || reading.green >= saturation ||
    reading.blue >= saturation || reading.clear >= saturation;
  calExposure.red += reading.red;
  calExposure.green += reading.green;
  calExposure.blue += reading.blue;
  calExposure.clear += reading.clear;
  calExposure.samples++;

  if (calExposure.samples < CAL_AVERAGE_CYCLES) {
    return false;
  }

  CalRawReading averaged = {
    static_cast<uint16_t>(calExposure.red / CAL_AVERAGE_CYCLES),
    static_cast<uint16_t>(calExposure.green / CAL_AVERAGE_CYCLES),
    static_cast<uint16_t>(calExposure.blue / CAL_AVERAGE_CYCLES),
    static_cast<uint16_t>(calExposure.clear / CAL_AVERAGE_CYCLES)
  };
  if (calLongExposure) {
    calLongReading = averaged;
    calLongSaturated = calExposure.saturated;
    latestTcsReading.red = averaged.red;
    latestTcsReading.green = averaged.green;
    latestTcsReading.blue = averaged.blue;
    latestTcsReading.clear = averaged.clear;
    calculateTcsColorMetrics(latestTcsReading);
    latestTcsReading.colorTemperatureK = tcs.calculateColorTemperature_dn40(
      averaged.red, averaged.green, averaged.blue, averaged.clear
    );
    latestTcsReading.lux = tcs.calculateLux(
      averaged.red, averaged.green, averaged.blue
    );
    hasTcsReading = true;
  } else {
    calShortReading = averaged;
    calShortSaturated = calExposure.saturated;
  }
  return true;
}
void calDrainTcs() {
  unsigned long nowMs = millis();
  if (calState == CAL_MEASURE_EXPOSURE) {
    return;
  }

  if (!tcsAvailable || !tcsInterruptAvailable) {
    if (calActive || (!calArmed && calState != CAL_IDLE)) {
      calAbort("ABORTED_TCS_UNAVAILABLE");
      return;
    }
    if (calArmed && !calActive &&
        nowMs - calLastTcsRecoveryMs >= CAL_TCS_RECOVERY_MS) {
      calLastTcsRecoveryMs = nowMs;
      configureTcsSensor();
      if (tcsAvailable && tcsInterruptAvailable) {
        calSetStatus("ARMED_TCS_RECOVERED");
      }
    }
    return;
  }

  if (!tcsInterruptIsPending()) {
    if (nowMs - latestTcsReadingMs >= TCS_STALE_TIMEOUT_MS &&
        nowMs - calLastTcsRecoveryMs >= TCS_STALE_TIMEOUT_MS) {
      calLastTcsRecoveryMs = nowMs;
      uint8_t status = 0;
      bool statusOk = readTcsRegister(TCS34725_STATUS, status);
      bool sampleLatched = statusOk &&
        (status & TCS34725_STATUS_AINT) != 0 &&
        (status & TCS34725_STATUS_AVALID) != 0;
      if (sampleLatched) {
        markTcsInterruptPending();
      } else {
        recordTcsCycleFailure(statusOk
          ? "CAL_TCS_DATA_STALE"
          : "CAL_TCS_STATUS_READ_FAILED");
      }
      if (!tcsAvailable) {
        if (calActive || (!calArmed && calState != CAL_IDLE)) {
          calAbort("ABORTED_TCS_STALE");
        } else {
          calSetStatus("ARMED_TCS_RECOVERING");
        }
      }
    }
    return;
  }

  clearTcsInterruptPending();
  CalRawReading reading = {};
  if (!calGetRawData(reading)) {
    if (!tcsAvailable && (calActive || (!calArmed && calState != CAL_IDLE))) {
      calAbort("ABORTED_TCS_READ_FAILED");
    }
    return;
  }

  latestTcsReading.red = reading.red;
  latestTcsReading.green = reading.green;
  latestTcsReading.blue = reading.blue;
  latestTcsReading.clear = reading.clear;
  calculateTcsColorMetrics(latestTcsReading);
  latestTcsReading.colorTemperatureK = tcs.calculateColorTemperature_dn40(
    reading.red, reading.green, reading.blue, reading.clear
  );
  latestTcsReading.lux = tcs.calculateLux(
    reading.red, reading.green, reading.blue
  );
  hasTcsReading = true;
  latestTcsReadingMs = nowMs;
  tcsReadingSequence++;
}
void calUpdateRtcCache(bool force = false) {
  unsigned long nowMs = millis();
  if (!rtcAvailable) {
    calHasRtcTime = false;
    return;
  }
  if (!force && nowMs - calLastRtcPollMs < CAL_RTC_POLL_MS) {
    return;
  }
  calLastRtcPollMs = nowMs;

  DateTime now;
  if (readRtcDateTime(now)) {
    calLatestRtcTime = now;
    calHasRtcTime = true;
    calRtcReadFailures = 0;
    return;
  }

  if (calRtcReadFailures < 255) {
    calRtcReadFailures++;
  }
  if (calRtcReadFailures >= 3) {
    calHasRtcTime = false;
    setRtcAvailable(false, "RTC_READ_FAILED_CONFIRMED");
  }
}

bool calPublishSample() {
  unsigned long nowMs = millis();
  if (!mqtt.isConnected()) {
    calAbort("ABORTED_MQTT_LOST");
    return false;
  }
  if (calMeasurementPublishRetryStartedMs != 0) {
    if (nowMs - calMeasurementPublishRetryStartedMs >=
        CAL_MEASUREMENT_PUBLISH_TIMEOUT_MS) {
      calAbort("ABORTED_MEASUREMENT_PUBLISH_TIMEOUT");
      return false;
    }
    if (nowMs - calLastMeasurementPublishAttemptMs <
        CAL_MEASUREMENT_PUBLISH_RETRY_MS) {
      return false;
    }
  }
  calLastMeasurementPublishAttemptMs = nowMs;

  bool published = true;
  published = calibrationPhaseSensor.setValue(calPhaseState) && published;
  published = calibrationTargetKindSensor.setValue(
    calCurrentTarget.code
  ) && published;
  published = calibrationTargetPowerSensor.setState(
    !calCurrentTarget.lampOff, true
  ) && published;
  published = calibrationTargetRedSensor.setValue(
    calCurrentTarget.rgbw.red, true
  ) && published;
  published = calibrationTargetGreenSensor.setValue(
    calCurrentTarget.rgbw.green, true
  ) && published;
  published = calibrationTargetBlueSensor.setValue(
    calCurrentTarget.rgbw.blue, true
  ) && published;
  published = calibrationTargetWhiteSensor.setValue(
    calCurrentTarget.rgbw.white, true
  ) && published;
  published = calibrationShortRedSensor.setValue(
    calShortReading.red, true
  ) && published;
  published = calibrationShortGreenSensor.setValue(
    calShortReading.green, true
  ) && published;
  published = calibrationShortBlueSensor.setValue(
    calShortReading.blue, true
  ) && published;
  published = calibrationShortClearSensor.setValue(
    calShortReading.clear, true
  ) && published;
  published = calibrationLongRedSensor.setValue(
    calLongReading.red, true
  ) && published;
  published = calibrationLongGreenSensor.setValue(
    calLongReading.green, true
  ) && published;
  published = calibrationLongBlueSensor.setValue(
    calLongReading.blue, true
  ) && published;
  published = calibrationLongClearSensor.setValue(
    calLongReading.clear, true
  ) && published;
  published = calibrationShortSaturatedSensor.setState(
    calShortSaturated, true
  ) && published;
  published = calibrationLongSaturatedSensor.setState(
    calLongSaturated, true
  ) && published;
  published = modelPublishSampleFields() && published;

  uint32_t nextSequence = calMeasurementSequence + 1;
  bool sequencePublished = published &&
    calibrationMeasurementSequenceSensor.setValue(nextSequence, true);
  if (!sequencePublished) {
    if (calMeasurementPublishRetryStartedMs == 0) {
      calMeasurementPublishRetryStartedMs = nowMs;
      calSetStatus("MEASUREMENT_PUBLISH_RETRY");
    }
    return false;
  }

  bool recovered = calMeasurementPublishRetryStartedMs != 0;
  calMeasurementSequence = nextSequence;
  modelCommitCounters();
  calResetMeasurementPublishRetry();
  if (recovered) {
    calSetStatus(calChallengeStatus());
  }

  if (Serial) {
    Serial.print(F("SAMPLE n="));
    Serial.print(calMeasurementSequence);
    Serial.print(F(",kind="));
    Serial.print(calCurrentTarget.code);
    Serial.print(F(",target="));
    Serial.print(calCurrentTarget.rgbw.red);
    Serial.print(',');
    Serial.print(calCurrentTarget.rgbw.green);
    Serial.print(',');
    Serial.print(calCurrentTarget.rgbw.blue);
    Serial.print(',');
    Serial.print(calCurrentTarget.rgbw.white);
    Serial.print(F(",short="));
    Serial.print(calShortReading.red);
    Serial.print(',');
    Serial.print(calShortReading.green);
    Serial.print(',');
    Serial.print(calShortReading.blue);
    Serial.print(',');
    Serial.print(calShortReading.clear);
    Serial.print(F(",long="));
    Serial.print(calLongReading.red);
    Serial.print(',');
    Serial.print(calLongReading.green);
    Serial.print(',');
    Serial.print(calLongReading.blue);
    Serial.print(',');
    Serial.print(calLongReading.clear);
    modelPrintSerialFields();
  }
  return true;
}

void calSetRoomRequestState(const char* state) {
  calRoomRequestState = state;
  calPendingPublish = true;
}

void calBeginRoomRequest(bool requested) {
  calRoomRequested = requested;
  calRequestAckSequence = calAckSequence;
  calRoomRequestStartedMs = millis();
  calSetRoomRequestState(requested ? "REQUEST_ON" : "REQUEST_OFF");
  calState = CAL_WAIT_ROOM_ACK;
  calSetStatus(requested ? "WAITING_ROOM_ON_ACK" : "WAITING_ROOM_OFF_ACK");
}

void calBeginBaselineCapture(CalBaselineReason reason) {
  calResetMeasurementPublishRetry();
  modelInvalidateBaseline();
  calContextBaselinePending = false;

  calCapturingBaseline = true;
  calTargetAnchorComplete = true;
  calCurrentTarget = {{0, 0, 0, 0}, "BASELINE", IR_COMMAND_COUNT, true};
  calPresetSendCount = 0;
  calState = CAL_APPLY_TARGET;
  if (reason == CAL_BASELINE_CONTEXT_CHANGE) {
    calSetStatus("REBASELINE_CONTEXT_CHANGE");
  } else if (reason == CAL_BASELINE_CHECKPOINT) {
    calSetStatus("REBASELINE_CHECKPOINT");
  } else {
    calSetStatus(calRoomOnForPhase(calRoomPhase)
      ? "CAPTURING_BASELINE_ROOM_ON"
      : "CAPTURING_BASELINE_ROOM_OFF");
  }
}

void calBeginPhase() {
  calSetRoomRequestState("IDLE");
  calPhaseState = calRoomOnForPhase(calRoomPhase) ? "ROOM_ON" : "ROOM_OFF";
  calProfileIndex = 0;
  calBeginBaselineCapture(CAL_BASELINE_INITIAL);
}

void calStartRun() {
  calResetMeasurementPublishRetry();
  if (!calArmed || !calLampStateKnown || calLampOn ||
      !mqtt.isConnected() || !rtcAvailable ||
      ntpSyncState != NTP_SYNCED || !tcsAvailable ||
      !tcsInterruptAvailable) {
    calSetStatus("START_REJECTED_PREREQUISITE");
    return;
  }
  if (!tcsHardwareInterruptHealthy()) {
    calSetStatus("START_REJECTED_TCS_INTERRUPT");
    return;
  }
  modelInvalidateBaseline();
  calRoomPhase = 0;
  calPhaseState = "IDLE";
  uint32_t runSlot = calHasRtcTime
    ? calLatestRtcTime.unixtime() / (6UL * 60UL * 60UL)
    : millis() / (6UL * 60UL * 60UL * 1000UL);
  calRoomOnFirst = (runSlot & 1U) == 0;
  uint32_t orderHash = runSlot * 2654435761UL;
  calTargetOffset = orderHash % CAL_PROFILE_SAMPLE_COUNT;
  calContextBaselinePending = false;
  calActive = true;
  calPendingPublish = true;
  calBeginRoomRequest(calRoomOnForPhase(calRoomPhase));
}

void calFinishRun() {
  calResetMeasurementPublishRetry();
  calForceLampOff();
  calRoomRequested = false;
  calSetRoomRequestState("IDLE");
  calPhaseState = "IDLE";
  calActive = false;
  calContextBaselinePending = false;
  modelInvalidateBaseline();
  calState = CAL_IDLE;
  calRestoreTcsDefault();
  calSetStatus("COMPLETE");
}

bool calPublishStates(bool force) {
  if (!mqtt.isConnected()) {
    return false;
  }
  bool published = true;
  published = calibrationRtcStatusSensor.setValue(rtcStatus) && published;
  published = calibrationTcsAvailableSensor.setState(
    tcsHardwareInterruptHealthy(), force) && published;
  published = calibrationArmSwitch.setState(calArmEntityState(), force) && published;
  published = calibrationActiveSensor.setState(calActive, force) && published;
  published = calibrationStatusSensor.setValue(calStatus) && published;
  published = calibrationRoomRequestSensor.setValue(
    calRoomRequestState
  ) && published;
  published = calibrationRoomAckSwitch.setState(
    calRoomAcknowledged, force
  ) && published;
  published = calibrationPhaseSensor.setValue(calPhaseState) && published;
  bool freshTcsReading = hasTcsReading && tcsAvailable &&
    millis() - latestTcsReadingMs < TCS_STALE_TIMEOUT_MS;
  if (freshTcsReading) {
    published = lightLuxSensor.setValue(latestTcsReading.lux, force) && published;
  }
  if (force) {
    published = sketchIdentitySensor.setValue(SKETCH_IDENTITY) && published;
  }
  return published;
}

void calUpdatePublish() {
  unsigned long nowMs = millis();
  if (!calPendingPublish &&
      nowMs - calLastPublishMs < CAL_STATE_PUBLISH_MS) {
    return;
  }
  bool force = calPendingPublish;
  if (calPublishStates(force)) {
    calPendingPublish = false;
    calLastPublishMs = nowMs;
  }
}
bool calWaterLevelUnknown() {
  return !liquidInterruptAvailable || !hasLiquidReading ||
    latestRawFrequencyHz < PUMP_SENSOR_MIN_SIGNAL_HZ ||
    !latestClassification.withinTolerance;
}

bool calLiveTcsReady() {
  return calState == CAL_IDLE && !calActive &&
    tcsAvailable && tcsInterruptAvailable && hasTcsReading &&
    millis() - latestTcsReadingMs < TCS_STALE_TIMEOUT_MS &&
    tcsReadingSequence != calibrationLiveResumeSequence;
}

void calUpdateEnvironmentMonitoring() {
  if (!mqtt.isConnected()) {
    return;
  }

  unsigned long nowMs = millis();
  bool waterUnknown = calWaterLevelUnknown();
  if (calHasPublishedWaterLevel &&
      !calLastPublishedWaterLevelUnknown && waterUnknown) {
    if (waterLevelSensor.setValue("UNKNOWN")) {
      calLastPublishedWaterLevelUnknown = true;
    }
  }

  if (!calEnvironmentPublishPending &&
      nowMs - calLastEnvironmentPublishMs < CAL_MONITOR_PUBLISH_INTERVAL_MS) {
    return;
  }

  bool published = waterLevelSensor.setValue(
    waterUnknown ? "UNKNOWN" : latestClassification.name
  );
  if (hasSht45Reading && sht45Available) {
    published = airTemperatureSensor.setValue(
      latestAirTemperatureC, true
    ) && published;
    published = airHumiditySensor.setValue(
      latestAirHumidityPercent, true
    ) && published;
  }
  if (hasNtcReading && !ntcFault) {
    published = waterTemperatureCSensor.setValue(
      latestWaterTemperatureC, true
    ) && published;
  }

  if (published) {
    calEnvironmentPublishPending = false;
    calLastEnvironmentPublishMs = nowMs;
    calHasPublishedWaterLevel = true;
    calLastPublishedWaterLevelUnknown = waterUnknown;
  }
}

void calUpdateLiveTcsMonitoring() {
  if (calObservedLiveResumeSequence != calibrationLiveResumeSequence) {
    calObservedLiveResumeSequence = calibrationLiveResumeSequence;
    calLivePublishPending = true;
  }
  if (!mqtt.isConnected() || !calLiveTcsReady()) {
    return;
  }

  unsigned long nowMs = millis();
  if (!calLivePublishPending &&
      nowMs - calLastLivePublishMs < CAL_MONITOR_PUBLISH_INTERVAL_MS) {
    return;
  }

  bool published = calibrationLiveRedSensor.setValue(
    latestTcsReading.red, true
  );
  published = calibrationLiveGreenSensor.setValue(
    latestTcsReading.green, true
  ) && published;
  published = calibrationLiveBlueSensor.setValue(
    latestTcsReading.blue, true
  ) && published;
  published = calibrationLiveClearSensor.setValue(
    latestTcsReading.clear, true
  ) && published;
  if (published) {
    calLivePublishPending = false;
    calLastLivePublishMs = nowMs;
  }
}

void calUpdateMonitoringPublish() {
  calUpdateEnvironmentMonitoring();
  calUpdateLiveTcsMonitoring();
}
void calUpdateSchedule() {
  if (!calArmed || calActive || calState != CAL_IDLE ||
      !rtcAvailable || ntpSyncState != NTP_SYNCED) {
    return;
  }
  if (!calHasRtcTime || calLatestRtcTime.minute() != 0) {
    return;
  }
  bool scheduledHour = calLatestRtcTime.hour() == 0 ||
                       calLatestRtcTime.hour() == 6 ||
                       calLatestRtcTime.hour() == 12 ||
                       calLatestRtcTime.hour() == 18;
  if (!scheduledHour) {
    return;
  }
  uint32_t key =
    static_cast<uint32_t>(calLatestRtcTime.year()) * 1000000UL +
    static_cast<uint32_t>(calLatestRtcTime.month()) * 10000UL +
    static_cast<uint32_t>(calLatestRtcTime.day()) * 100UL +
    calLatestRtcTime.hour();
  if (key == calLastScheduledKey) {
    return;
  }
  calLastScheduledKey = key;
  calStartRun();
}

void calCapturePowerBaseline() {
  calArmBaselineClear = latestTcsReading.clear;
  calArmBaselineSequence = tcsReadingSequence;
  calArmVerificationStartedMs = millis();
}

CalPowerDelta calReadPowerDelta() {
  unsigned long elapsedMs = millis() - calArmVerificationStartedMs;
  bool hasNewReading = hasTcsReading &&
    tcsReadingSequence != calArmBaselineSequence;
  bool hasSettledReading = hasNewReading &&
    latestTcsReadingMs - calArmVerificationStartedMs >= LAMP_VERIFY_SETTLE_MS;
  if (hasSettledReading) {
    int32_t delta = static_cast<int32_t>(latestTcsReading.clear) -
      static_cast<int32_t>(calArmBaselineClear);
    uint16_t threshold = lampVerificationThreshold(calArmBaselineClear);
    if (delta >= static_cast<int32_t>(threshold)) {
      return CAL_POWER_DELTA_POSITIVE;
    }
    if (delta <= -static_cast<int32_t>(threshold)) {
      return CAL_POWER_DELTA_NEGATIVE;
    }
  }
  return elapsedMs >= LAMP_VERIFY_TIMEOUT_MS
    ? CAL_POWER_DELTA_TIMEOUT
    : CAL_POWER_DELTA_WAITING;
}

bool calWhiteAnchorSettled() {
  bool hasNewReading = hasTcsReading &&
    tcsReadingSequence != calArmBaselineSequence;
  return hasNewReading &&
    latestTcsReadingMs - calArmVerificationStartedMs >= LAMP_VERIFY_SETTLE_MS;
}
void calUpdateStateMachine() {
  unsigned long nowMs = millis();
  if (calContextBaselinePending && calActive &&
      calState >= CAL_PREPARE_TARGET && calState <= CAL_EVALUATE_MODEL) {
    calBeginBaselineCapture(CAL_BASELINE_CONTEXT_CHANGE);
    return;
  }
  switch (calState) {
    case CAL_IDLE:
      return;
    case CAL_ARM_TOGGLE_PROBE:
      calCapturePowerBaseline();
      if (calSendIrWhenReady(IR_COMMAND_POWER_TOGGLE, "POWER_ARM_PROBE")) {
        calLampStateKnown = false;
        commandedPowerState = COMMANDED_POWER_UNKNOWN;
        calState = CAL_ARM_WAIT_PROBE;
        calSetStatus("ARMING_VERIFY_PROBE");
      }
      return;
    case CAL_ARM_WAIT_PROBE: {
      CalPowerDelta delta = calReadPowerDelta();
      if (delta == CAL_POWER_DELTA_POSITIVE) {
        calLampOn = true;
        calLampStateKnown = true;
        commandedPowerState = COMMANDED_POWER_ON;
        setLampActualState("ON");
        calState = CAL_ARM_WHITE;
        calSetStatus("ARMING_PROBE_FOUND_ON");
      } else if (delta == CAL_POWER_DELTA_NEGATIVE) {
        calLampOn = false;
        calLampStateKnown = true;
        commandedPowerState = COMMANDED_POWER_OFF;
        setLampActualState("OFF");
        calState = CAL_ARM_POWER_ON;
        calSetStatus("ARMING_PROBE_FOUND_OFF");
      } else if (delta == CAL_POWER_DELTA_TIMEOUT) {
        calAbort("ARM_FAILED_POWER_PROBE");
      }
      return;
    }
    case CAL_ARM_POWER_ON:
      calCapturePowerBaseline();
      if (calSendIrWhenReady(IR_COMMAND_POWER_TOGGLE, "POWER_ARM_ON")) {
        calLampStateKnown = false;
        commandedPowerState = COMMANDED_POWER_UNKNOWN;
        calState = CAL_ARM_WAIT_ON;
        calSetStatus("ARMING_VERIFY_ON");
      }
      return;
    case CAL_ARM_WAIT_ON: {
      CalPowerDelta delta = calReadPowerDelta();
      if (delta == CAL_POWER_DELTA_POSITIVE) {
        calLampOn = true;
        calLampStateKnown = true;
        commandedPowerState = COMMANDED_POWER_ON;
        setLampActualState("ON");
        calState = CAL_ARM_WHITE;
        calSetStatus("ARMING_ON_VERIFIED");
      } else if (delta == CAL_POWER_DELTA_NEGATIVE ||
                 delta == CAL_POWER_DELTA_TIMEOUT) {
        calAbort("ARM_FAILED_ON_VERIFY");
      }
      return;
    }
    case CAL_ARM_WHITE:
      if (calSendIrWhenReady(IR_COMMAND_COLOR_WHITE, "WHITE_ARM_ANCHOR")) {
        calArmWhiteSendCount++;
        if (calArmWhiteSendCount >= 2) {
          calArmBaselineSequence = tcsReadingSequence;
          calArmVerificationStartedMs = millis();
          calState = CAL_ARM_WAIT_WHITE;
          calSetStatus("ARMING_WAIT_WHITE_SAMPLE");
        }
      }
      return;
    case CAL_ARM_WAIT_WHITE:
      if (calWhiteAnchorSettled()) {
        calCurrentRgbw = {0, 0, 0, 10};
        setRgbwModel(calCurrentRgbw);
        calState = CAL_ARM_POWER_OFF;
        calSetStatus("ARMING_WHITE_ANCHORED");
      } else if (nowMs - calArmVerificationStartedMs >=
                 LAMP_VERIFY_TIMEOUT_MS) {
        calAbort("ARM_FAILED_WHITE_SAMPLE");
      }
      return;
    case CAL_ARM_POWER_OFF:
      calCapturePowerBaseline();
      if (calSendIrWhenReady(IR_COMMAND_POWER_TOGGLE, "POWER_ARM_OFF")) {
        calLampStateKnown = false;
        commandedPowerState = COMMANDED_POWER_UNKNOWN;
        calState = CAL_ARM_WAIT_OFF;
        calSetStatus("ARMING_VERIFY_OFF");
      }
      return;
    case CAL_ARM_WAIT_OFF: {
      CalPowerDelta delta = calReadPowerDelta();
      if (delta == CAL_POWER_DELTA_NEGATIVE) {
        calLampOn = false;
        calLampStateKnown = true;
        commandedPowerState = COMMANDED_POWER_OFF;
        setLampActualState("OFF");
        calArmed = true;
        calState = CAL_IDLE;
        calSetStatus("ARMED");
      } else if (delta == CAL_POWER_DELTA_POSITIVE ||
                 delta == CAL_POWER_DELTA_TIMEOUT) {
        calAbort("ARM_FAILED_OFF_VERIFY");
      }
      return;
    }
    case CAL_WAIT_ROOM_ACK:
      if (nowMs - calRoomRequestStartedMs >= CAL_ACK_TIMEOUT_MS) {
        if (calRoomPhase == 0) {
          calRoomPhase = 1;
          calPhaseState = "IDLE";
          calSetRoomRequestState("IDLE");
          calStateEnteredMs = nowMs;
          calState = CAL_RELEASE_ROOM_REQUEST;
          calSetStatus("PHASE_SKIPPED_RELEASING_REQUEST");
        } else {
          calFinishRun();
          calSetStatus("COMPLETE_PHASE_SKIPPED");
        }
        return;
      }
      if (calAckSequence != calRequestAckSequence &&
          calRoomAcknowledged == calRoomRequested) {
        calBeginPhase();
      }
      return;
    case CAL_RELEASE_ROOM_REQUEST:
      if (!calPendingPublish &&
          nowMs - calStateEnteredMs >= IR_COMMAND_MIN_INTERVAL_MS) {
        calBeginRoomRequest(calRoomOnForPhase(calRoomPhase));
      }
      return;
    case CAL_PREPARE_TARGET:
      if (calProfileIndex >= CAL_PROFILE_SAMPLE_COUNT) {
        calState = CAL_END_PHASE;
        return;
      }
      calPendingTarget = calProfileTarget(calProfileIndex);
      calCurrentTarget = calWhiteResetTarget();
      calTargetAnchorComplete = false;
      calPresetSendCount = 0;
      calState = CAL_APPLY_TARGET;
      return;
    case CAL_APPLY_TARGET:
      if (calApplyTarget()) {
        if (!calTargetAnchorComplete) {
          calCurrentTarget = calPendingTarget;
          calTargetAnchorComplete = true;
          calPresetSendCount = 0;
          return;
        }
        calStateEnteredMs = nowMs;
        calState = CAL_SETTLE_TARGET;
      }
      return;
    case CAL_SETTLE_TARGET: {
      unsigned long settleMs =
        calCurrentTarget.presetCommandIndex < IR_COMMAND_COUNT
          ? CAL_PRESET_TARGET_SETTLE_MS
          : CAL_RELATIVE_TARGET_SETTLE_MS;
      if (nowMs - calStateEnteredMs >= settleMs) {
        calStartExposure(false);
      }
      return;
    }
    case CAL_MEASURE_EXPOSURE:
      if (!calUpdateExposure()) {
        return;
      }
      if (!calLongExposure) {
        calStartExposure(true);
      } else if (calCapturingBaseline) {
        modelSetBaseline(calLongReading, calPhaseState);
        calCapturingBaseline = false;
        calState = CAL_PREPARE_TARGET;
        calSetStatus(calChallengeStatus());
      } else {
        modelBeginEvaluation(
          calCurrentTarget, calLongReading, calLongSaturated
        );
        calState = CAL_EVALUATE_MODEL;
      }
      return;
    case CAL_EVALUATE_MODEL:
      if (modelUpdateEvaluation() && calPublishSample()) {
        calProfileIndex++;
        if (calProfileIndex < CAL_PROFILE_SAMPLE_COUNT &&
            calProfileIndex % CAL_BASELINE_CHECKPOINT_TARGETS == 0) {
          calBeginBaselineCapture(CAL_BASELINE_CHECKPOINT);
        } else {
          calState = CAL_PREPARE_TARGET;
        }
      }
      return;
    case CAL_END_PHASE:
      if (calLampOn) {
        if (!calSendIrWhenReady(IR_COMMAND_POWER_TOGGLE, "POWER_PHASE_END")) {
          return;
        }
        calLampOn = false;
        calLampStateKnown = true;
        commandedPowerState = COMMANDED_POWER_OFF;
      }
      if (calRoomPhase == 0) {
        calRoomPhase = 1;
        calPhaseState = "IDLE";
        calBeginRoomRequest(calRoomOnForPhase(calRoomPhase));
      } else {
        calFinishRun();
      }
      return;
  }
}

void updateCalibrationRunner() {
  static bool interruptHealthInitialized = false;
  static bool lastInterruptHealthy = false;
  bool interruptHealthy = tcsHardwareInterruptHealthy();
  if (!interruptHealthInitialized ||
      interruptHealthy != lastInterruptHealthy) {
    interruptHealthInitialized = true;
    lastInterruptHealthy = interruptHealthy;
    calPendingPublish = true;
  }

  if (calibrationOwnsLight() && !mqtt.isConnected()) {
    calAbort("ABORTED_MQTT_LOST");
  }
  if (calibrationOwnsLight() && tcsAvailable && tcsInterruptAvailable &&
      tcsHardwareInterruptFailureConfirmed()) {
    calAbort("ABORTED_TCS_INTERRUPT_STALE");
  }
  if (calibrationOwnsLight()) {
    calDrainTcs();
  }
  calUpdateRtcCache();
  calUpdateSchedule();
  calUpdateStateMachine();
  calUpdatePublish();
  calUpdateMonitoringPublish();
  modelUpdateRuntime();
}
