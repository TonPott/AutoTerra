constexpr unsigned long CAL_ACK_TIMEOUT_MS = 60000UL;
constexpr unsigned long CAL_TARGET_SETTLE_MS = 250UL;
constexpr unsigned long CAL_EXPOSURE_TIMEOUT_MS = 4000UL;
constexpr unsigned long CAL_STATE_PUBLISH_MS = 10000UL;
constexpr unsigned long CAL_RTC_POLL_MS = 10000UL;
constexpr unsigned long CAL_TCS_RECOVERY_MS = 10000UL;
constexpr uint8_t CAL_DISCARD_CYCLES = 2;
constexpr uint8_t CAL_AVERAGE_CYCLES = 5;
constexpr uint16_t CAL_SHORT_SATURATION = 10240;
constexpr uint16_t CAL_LONG_SATURATION = 65535;
constexpr uint16_t CAL_PROFILE_SAMPLE_COUNT = 175;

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
  CAL_PREPARE_TARGET,
  CAL_APPLY_TARGET,
  CAL_SETTLE_TARGET,
  CAL_MEASURE_EXPOSURE,
  CAL_END_PHASE
};

enum CalPowerDelta {
  CAL_POWER_DELTA_WAITING,
  CAL_POWER_DELTA_POSITIVE,
  CAL_POWER_DELTA_NEGATIVE,
  CAL_POWER_DELTA_TIMEOUT
};

CalTarget calRelativeTarget(const RgbwState& rgbw, const char* code);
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
bool calPresetSent = false;
bool calLongExposure = false;
const char* calStatus = "DISARMED";
unsigned long calStateEnteredMs = 0;
unsigned long calRoomRequestStartedMs = 0;
unsigned long calExposureStartedMs = 0;
unsigned long calLastPublishMs = 0;
unsigned long calLastRtcPollMs = 0;
unsigned long calRunStartedMs = 0;
unsigned long calLastTcsRecoveryMs = 0;
unsigned long calArmVerificationStartedMs = 0;
uint32_t calAckSequence = 0;
uint32_t calRequestAckSequence = 0;
uint32_t calRunId = 0;
uint32_t calLastScheduledKey = 0;
uint16_t calSampleId = 0;
uint16_t calProfileIndex = 0;
uint8_t calRoomPhase = 0;
RgbwState calCurrentRgbw = {0, 0, 0, 10};
CalTarget calCurrentTarget = {};
CalExposure calExposure = {};
CalRawReading calShortReading = {};
CalRawReading calLongReading = {};
bool calShortSaturated = false;
bool calLongSaturated = false;
char calLatestRecord[192] = "NO_SAMPLE";
DateTime calLatestRtcTime;
bool calHasRtcTime = false;
uint8_t calRtcReadFailures = 0;
uint16_t calArmBaselineClear = 0;
uint32_t calArmBaselineSequence = 0;

static_assert(sizeof(calLatestRecord) < 256,
              "Calibration sample must fit Home Assistant state limits");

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
  if (Serial) {
    Serial.print(F("CAL,status="));
    Serial.println(status);
  }
}

void calSetBootStatus() {
#if defined(ARDUINO_ARCH_SAMD)
  uint8_t cause = PM->RCAUSE.reg;
  if ((cause & PM_RCAUSE_WDT) != 0) {
    calSetStatus("BOOT_WATCHDOG_RESET");
  } else if ((cause & PM_RCAUSE_BOD33) != 0 ||
             (cause & PM_RCAUSE_BOD12) != 0) {
    calSetStatus("BOOT_BROWNOUT_RESET");
  } else if ((cause & PM_RCAUSE_EXT) != 0) {
    calSetStatus("BOOT_EXTERNAL_RESET");
  } else if ((cause & PM_RCAUSE_SYST) != 0) {
    calSetStatus("BOOT_SYSTEM_RESET");
  } else {
    calSetStatus("BOOT_POWER_ON");
  }
#else
  calSetStatus("BOOT_RESET");
#endif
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

void calDisableStandaloneAlarms() {
  if (!rtcAvailable) {
    return;
  }
  rtc.disableAlarm(1);
  rtc.disableAlarm(2);
  rtc.clearAlarm(1);
  rtc.clearAlarm(2);
  rtcAlarmsConfigured = false;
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
  if (Serial) {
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

void calAbort(const char* reason) {
  calForceLampOff();
  if (!calLampStateKnown) {
    commandedPowerState = COMMANDED_POWER_UNKNOWN;
    setLampActualState("UNKNOWN");
  }
  calActive = false;
  calArmed = false;
  calRoomRequested = false;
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
  calDisableStandaloneAlarms();
  calLampOn = false;
  calLampStateKnown = false;
  calArmed = false;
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
  calibrationRtcTimeSensor.setName("Calibration RTC Time");
  calibrationRtcTimeSensor.setObjectId("terrarium_calibration_rtc_time");
  calibrationRtcTimeSensor.setIcon("mdi:clock-outline");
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
  calibrationRoomRequestSensor.setObjectId("terrarium_calibration_room_light_request");
  calibrationRoomRequestSensor.setIcon("mdi:ceiling-light-outline");
  calibrationRoomRequestSensor.setCurrentState(false);
  calibrationRoomAckSwitch.setName("Calibration Room Light ACK");
  calibrationRoomAckSwitch.setObjectId("terrarium_calibration_room_light_ack");
  calibrationRoomAckSwitch.setIcon("mdi:check-circle-outline");
  calibrationRoomAckSwitch.setCurrentState(false);
  calibrationRoomAckSwitch.onCommand(onCalibrationRoomAckCommand);
  calibrationSampleSensor.setName("Calibration Sample Record");
  calibrationSampleSensor.setObjectId("terrarium_calibration_sample_record");
  calibrationSampleSensor.setIcon("mdi:database-export-outline");
  calibrationSampleSensor.setForceUpdate(true);
  sketchIdentitySensor.setName("Calibration Sketch");
  sketchIdentitySensor.setObjectId("terrarium_calibration_sketch");
  sketchIdentitySensor.setIcon("mdi:chip");
}
void calibrationOnMqttConnected() {
  calPendingPublish = true;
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

CalTarget calProfileTarget(uint16_t index) {
  if (index == 0) {
    return {{0, 0, 0, 0}, "BASE", IR_COMMAND_COUNT, true};
  }
  index--;

  if (index < 76) {
    uint8_t channel = index / 19;
    uint8_t position = index % 19;
    uint8_t level = position < 10 ? position + 1 : 19 - position;
    RgbwState state = {0, 0, 0, 0};
    calSetChannel(state, channel, level);
    const char* codes[] = {"R", "G", "B", "W"};
    return calRelativeTarget(state, codes[channel]);
  }
  index -= 76;

  constexpr uint8_t pairs[6][2] = {
    {0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}
  };
  const char* pairCodes[] = {"RG", "RB", "RW", "GB", "GW", "BW"};
  if (index < 60) {
    uint8_t pair = index / 10;
    uint8_t level = (index % 10) + 1;
    RgbwState state = {0, 0, 0, 0};
    calSetChannel(state, pairs[pair][0], level);
    calSetChannel(state, pairs[pair][1], level);
    return calRelativeTarget(state, pairCodes[pair]);
  }
  index -= 60;

  if (index < 10) {
    uint8_t level = index + 1;
    return calRelativeTarget({level, level, level, level}, "ALL");
  }
  index -= 10;

  constexpr uint8_t unequal[3][2] = {{2, 8}, {5, 10}, {8, 2}};
  if (index < 18) {
    uint8_t pair = index / 3;
    uint8_t point = index % 3;
    RgbwState state = {0, 0, 0, 0};
    calSetChannel(state, pairs[pair][0], unequal[point][0]);
    calSetChannel(state, pairs[pair][1], unequal[point][1]);
    return calRelativeTarget(state, pairCodes[pair]);
  }
  index -= 18;

  constexpr RgbwState presetRgbw[10] = {
    {1, 1, 1, 4}, {1, 3, 1, 6}, {1, 4, 1, 8}, {0, 1, 2, 1},
    {10, 0, 0, 0}, {3, 3, 10, 0}, {10, 0, 10, 0},
    {0, 0, 0, 10}, {10, 10, 3, 0}, {0, 0, 10, 0}
  };
  constexpr uint8_t presetCommands[10] = {
    IR_COMMAND_USER_PRESET_1, IR_COMMAND_USER_PRESET_2,
    IR_COMMAND_USER_PRESET_3, IR_COMMAND_USER_PRESET_4,
    IR_COMMAND_COLOR_RED, IR_COMMAND_COLOR_LIGHT_BLUE,
    IR_COMMAND_COLOR_PURPLE, IR_COMMAND_COLOR_WHITE,
    IR_COMMAND_COLOR_YELLOW, IR_COMMAND_COLOR_BLUE
  };
  const char* presetCodes[] = {
    "P1", "P2", "P3", "P4", "RED", "LBLUE", "PURPLE",
    "WHITE", "YELLOW", "BLUE"
  };
  uint8_t preset = index < 10 ? index : 9;
  return {presetRgbw[preset], presetCodes[preset],
          presetCommands[preset], false};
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

  if (calCurrentTarget.presetCommandIndex < IR_COMMAND_COUNT && !calPresetSent) {
    if (!calSendIrWhenReady(calCurrentTarget.presetCommandIndex,
                            calCurrentTarget.code)) {
      return false;
    }
    calCurrentRgbw = calCurrentTarget.rgbw;
    setRgbwModel(calCurrentRgbw);
    calPresetSent = true;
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
    clearTcsInterruptChecked();
    recordTcsCycleFailure(!aint && !avalid
      ? "CAL_SAMPLE_AINT_AVALID_MISSING"
      : (!aint ? "CAL_SAMPLE_AINT_MISSING" : "CAL_SAMPLE_AVALID_MISSING"));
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
uint32_t calCurrentUtcEpoch() {
  if (!calHasRtcTime) {
    return 0;
  }
  uint32_t localEpoch = calLatestRtcTime.unixtime();
  return localEpoch > TEST_LOCAL_UTC_OFFSET_SECONDS
    ? localEpoch - TEST_LOCAL_UTC_OFFSET_SECONDS
    : 0;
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
  uint32_t utcEpoch = calRunId +
    ((millis() - calRunStartedMs) / 1000UL);
  int length = snprintf(
    calLatestRecord, sizeof(calLatestRecord),
    "v1,%lu,%u,%lu,%u,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
    static_cast<unsigned long>(calRunId), calSampleId,
    static_cast<unsigned long>(utcEpoch), calRoomPhase == 0 ? 1 : 0,
    calCurrentTarget.code, calCurrentTarget.rgbw.red,
    calCurrentTarget.rgbw.green, calCurrentTarget.rgbw.blue,
    calCurrentTarget.rgbw.white, calShortReading.red,
    calShortReading.green, calShortReading.blue, calShortReading.clear,
    calLongReading.red, calLongReading.green, calLongReading.blue,
    calLongReading.clear, calShortSaturated ? 1 : 0,
    calLongSaturated ? 1 : 0
  );
  if (length < 0 || static_cast<size_t>(length) >= sizeof(calLatestRecord) ||
      length > 255) {
    calAbort("ABORTED_RECORD_TOO_LONG");
    return false;
  }
  if (!mqtt.isConnected() || !calibrationSampleSensor.setValue(calLatestRecord)) {
    calAbort("ABORTED_SAMPLE_PUBLISH_FAILED");
    return false;
  }
  if (Serial) {
    Serial.print(F("CAL_SAMPLE,"));
    Serial.println(calLatestRecord);
  }
  calSampleId++;
  return true;
}

void calBeginRoomRequest(bool requested) {
  calRoomRequested = requested;
  calRequestAckSequence = calAckSequence;
  calRoomRequestStartedMs = millis();
  calState = CAL_WAIT_ROOM_ACK;
  calSetStatus(requested ? "WAITING_ROOM_ON_ACK" : "WAITING_ROOM_OFF_ACK");
}

void calBeginPhase() {
  calProfileIndex = 0;
  calState = CAL_PREPARE_TARGET;
  calSetStatus(calRoomPhase == 0
    ? "MEASURING_ROOM_ON"
    : "MEASURING_ROOM_OFF");
}

void calStartRun() {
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
  calRunId = calCurrentUtcEpoch();
  if (calRunId == 0) {
    calSetStatus("START_REJECTED_RTC");
    return;
  }
  calSampleId = 0;
  calRunStartedMs = millis();
  calRoomPhase = 0;
  calActive = true;
  calPendingPublish = true;
  calBeginRoomRequest(true);
}

void calFinishRun() {
  calForceLampOff();
  calRoomRequested = false;
  calActive = false;
  calState = CAL_IDLE;
  calRestoreTcsDefault();
  calSetStatus("COMPLETE");
}

bool calPublishStates(bool force) {
  if (!mqtt.isConnected()) {
    return false;
  }
  char timeText[24] = "UNAVAILABLE";
  if (calHasRtcTime) {
    snprintf(timeText, sizeof(timeText), "%04u-%02u-%02u %02u:%02u:%02u",
             calLatestRtcTime.year(), calLatestRtcTime.month(),
             calLatestRtcTime.day(), calLatestRtcTime.hour(),
             calLatestRtcTime.minute(), calLatestRtcTime.second());
  }
  bool published = true;
  published = calibrationRtcStatusSensor.setValue(rtcStatus) && published;
  published = calibrationRtcTimeSensor.setValue(timeText) && published;
  published = calibrationTcsAvailableSensor.setState(
    tcsHardwareInterruptHealthy(), force) && published;
  published = calibrationArmSwitch.setState(calArmEntityState(), force) && published;
  published = calibrationActiveSensor.setState(calActive, force) && published;
  published = calibrationStatusSensor.setValue(calStatus) && published;
  published = calibrationRoomRequestSensor.setState(calRoomRequested, force) && published;
  published = calibrationRoomAckSwitch.setState(calRoomAcknowledged, force) && published;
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
        calArmBaselineSequence = tcsReadingSequence;
        calArmVerificationStartedMs = millis();
        calState = CAL_ARM_WAIT_WHITE;
        calSetStatus("ARMING_WAIT_WHITE_SAMPLE");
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
          calBeginRoomRequest(false);
        } else {
          calFinishRun();
          calSetStatus("COMPLETE_ROOM_OFF_SKIPPED");
        }
        return;
      }
      if (calAckSequence != calRequestAckSequence &&
          calRoomAcknowledged == calRoomRequested) {
        calBeginPhase();
      }
      return;
    case CAL_PREPARE_TARGET:
      if (calProfileIndex >= CAL_PROFILE_SAMPLE_COUNT) {
        calState = CAL_END_PHASE;
        return;
      }
      calCurrentTarget = calProfileTarget(calProfileIndex);
      calPresetSent = false;
      calState = CAL_APPLY_TARGET;
      return;
    case CAL_APPLY_TARGET:
      if (calApplyTarget()) {
        calStateEnteredMs = nowMs;
        calState = CAL_SETTLE_TARGET;
      }
      return;
    case CAL_SETTLE_TARGET:
      if (nowMs - calStateEnteredMs >= CAL_TARGET_SETTLE_MS) {
        calStartExposure(false);
      }
      return;
    case CAL_MEASURE_EXPOSURE:
      if (!calUpdateExposure()) {
        return;
      }
      if (!calLongExposure) {
        calStartExposure(true);
      } else if (calPublishSample()) {
        calProfileIndex++;
        calState = CAL_PREPARE_TARGET;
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
        calBeginRoomRequest(false);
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
}
