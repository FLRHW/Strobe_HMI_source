# HMI UI review — mock-up revision 4 (2026-12-18)

Status: review proposal only, not approved for implementation yet. No embedded firmware or protocol changes in this revision. Based on the approved 240 × 320 HMI style and successive interactive mock-up reviews. Open [the interactive mock-up](ui/strobe-hmi-review-v4.html) in a local browser; no hardware access. The example readings and fault codes are illustrative, and the pulse simulator is not a model of the lamp. JavaScript interaction logic tested with a DOM stub; physical LCD/font fit and real hardware behavior remain unverified.

## HOME
- Setpoint rows SUPPLY / FREQUENCY / WIDTH independently green when Main acknowledges the requested value, yellow pending or not accepted, grey when unknown/offline. Underline selected encoder digit. No CFG: ACK row.
- BUS continuous 100.35 ms raw-ADC average calibrated to voltage; IPEAK latest valid completed pulse.
- LIMITS OK / warning button turns red for active or latched warning. No alarm-driven page changes, including while editing. Clear and acknowledge separately; no auto re-enable.
- ENABLE OUTPUT (white disabled; grey offline/unknown), DISABLE OUTPUT (yellow enabled), immediately below limits. Immediate disable; enable requires explicit confirmation/valid Main state, not automatic. Remove OUTPUT RUNNING/OUTPUT INHIBITED row. Retain locked indication.
- Confirmation: “Ensure the calibration source is disconnected and the lamp circuit is restored before continuing.” KEEP OFF / ENABLE OUTPUT.
- Preserve the validated pulse generation logic and existing interlock; UI change is not protection validation.

## MEAS (three pages)
1. PULSE MEASUREMENTS: BUS PRE, BUS POST, IPEAK, VCOL ON, VCOL OFF, WIDTH, FREQ. Timing readings measured, not requested. LAST PULSE (elapsed seconds since last completed pulse measurement) at bottom.
2. ENERGY ESTIMATES: BUS PRE, BUS POST, CAP ΔE, LAMP E, NEXT E, CAP POWER, LAMP POWER. AVG WINDOW at bottom. No EST suffix or legend. BUS PRE/POST shared between pages. CAP ΔE positive capacitor energy lost; LAMP E integral I*(BUS−COL); NEXT E advisory prediction from recent residual history. CAP POWER and LAMP POWER use the same trailing frequency-dependent window max(1 s, 2/f), with pulse energy sums divided by window duration; valid zero once idle and window expires. Lamp-power averaging still to be implemented in firmware. No duplicate POWER/ENERGY rows on pulse page.
3. SUPPLY MEASUREMENTS: previously approved VIN/IIN/VOUT/IOUT simulated readings clearly marked SIM; SUP AGE at bottom.
- Remove MAIN CONFIGURATION and separate PULSE/TIMING page. Remove all “Next: …” hints; retain page counters. Tap header/blank area or active footer tab to cycle. Do not intercept SET button presses, keypad or encoder editing.

## SET (three pages)
1. LOCK PARAM / UNLOCK PARAM; CAPACITANCE (green/yellow/grey ACK convention, automatic persistence after committed edit with no separate save or unexpected restart; storage on HMI acceptable); CALIBRATE V / I (green when BUS and COL have valid fits and current zero calibration is valid; optional current gain not required; yellow invalid/incomplete, grey unknown/offline); CALIBRATE TOUCH.
2. MAX ENERGY, MAX POWER, MAX COL ON, COL BLANK, LIMIT REACTIONS. Values directly on buttons, no EDIT suffix.
3. Limit policies WARN or DISARM. Collector violation should interrupt current pulse after configurable blanking; subsequent operation depends on chosen reaction. Actual watchdog, limit enforcement and reaction validation remain planned, not proven in E17.
- Unlock confirmation “Tap WIDTH to confirm” / “Tap SUPPLY to cancel”; remove “Edit lock only”.

## Calibration hierarchy
- Enter CALIBRATE V / I: output inhibited; explicit re-enable required afterwards. No redundant OUTPUT DISABLED row.
- V/I CALIBRATION: one empty row, VOLTAGE and CURRENT buttons, BACK at bottom.
- VOLT CAL (2-10 PT): CHANNEL (BUS + COL / BUS / COL), ADD REFERENCE with 00/10 counter, REVIEW / SAVE FIT, BACK. If combined channel counts differ the mock shows individual Bxx/Cxx counts; actual firmware layout to confirm.
- CURRENT CALIBRATION: ADD REFERENCE, REVIEW / SAVE FIT, BACK. No channel selector. Zero-only fit valid with nominal gain; one optional nonzero reference. The 0 V/0 A reference captures zero; no separate RESET + CAPTURE ZERO. Fresh draft on entering; existing saved calibration remains until review/save. Reject missing zero, duplicate/too many points, reference out of range; show feedback. User can finish voltage calibration with 2–10 points including zero.
- Review confirms selected channel(s), point counts and reference range; save/restart as before, no automatic output enable.

## DIAG
Preserve five previously approved pages. RX indicator on page counter row, FAULT CODE (numeric internal fault, not legacy bitmask), actual completed PULSE COUNT on page 5/5, RX AGE at bottom. Persistent editable bulb lifetime count low priority and may be omitted if flash constrained.

## Hardware and implementation status
E17AB2 report e17-run-20261218-184606.json passed: six pulses, IV records valid for six, prediction valid for four, 39 windows checked, 29 valid average-power windows, peak block 59,774/76,800 cycles, DMA lag 1, zero drops/edge/RX/TX errors. HV-off workload only; does not establish energy accuracy under HV or validate protective cutoffs. Paired branch dev2-check/e17ab. Native/target builds previously passed. HMI 93.6% flash use last target build. The UI mock-up itself is not flashed and no limits, new averaging, or automatic capacitance-persistence changes are implemented by this documentation commit.
