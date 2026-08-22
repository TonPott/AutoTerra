# TCS RGBW model pipeline

This folder contains the reproducible offline pipeline for the Test 19 lamp
model. Home Assistant CSV exports are input data and must not be committed.

The trainer treats `Calibration Measurement Sequence` as the commit marker for
one complete target/RGBC record. Sequence values are only monotonic within one
boot. Runs and ROOM_ON/ROOM_OFF phases are separated before each phase's OFF
`BASE` vector is subtracted from the 154 ms RGBC sample.

The generated model is a quadratic forward mapping from commanded RGBW levels
(0-10) to baseline-corrected RGBC counts. Leave-one-run-out residuals determine
normalization and MATCH/MISMATCH thresholds. Short exposure data remains a
saturation and acquisition-quality check; it is not an estimator input.

Run from the repository root:

```powershell
python analysis/tcs-rgbw-model/train_model.py `
  "D:/Users/Florian/Downloads/history(1).csv" `
  --output sketches/system-tests/19_ha-tcs-rgbw-model-challenge/model-data.h `
  --holdout-source sketches/system-tests/19_ha-tcs-rgbw-model-challenge/challenge-profile.ino `
  --report analysis/tcs-rgbw-model/model-report.json
```

`model-data.h` and `model-report.json` are reviewable generated inputs to Test
19. The report contains no raw samples. Do not train on Test 19 holdout runs.
Humidity is intentionally excluded because the collected SHT45 readings above
100 percent are not physically credible and are irrelevant to the optical
forward model.