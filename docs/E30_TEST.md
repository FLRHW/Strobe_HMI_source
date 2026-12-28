## E30 target CI passed — 2026-12-28

Exact source commit `358dbe3eaecdbd9281c8a8530ebed2a7becddd1f`, [Actions 52345557561](https://github.com/FLRHW/Strobe_HMI_source/actions/runs/52345557561): all native regressions, pinned Arm target compile/link and memory checks PASS, zero compiler/linker warnings. Linker FLASH 61,220 / 63,488 B (2,268 B free); static RAM 27,952 / 32,768 B (4,816 B free) (not runtime peak stack). Main has only 476 B flash remaining, prioritize size reduction before significant additional code. E30 paired logic-only flash candidate ready for tests in E30_TEST.md; physical acquisition deadline/cutoff and displayed peaks remain unvalidated. Intermittent energy/power invalidity has diagnostic instrumentation, not proven fixed. No HV release. Overnight deferred.

# E30 paired firmware — 2026-12-28

HMI 2.1.14 / Main 2.0.10, caps 00FFH. Branch dev2-check/e30 on both repositories. Paired logic-only validation candidate; do not mix with E29 or downgrade while relying on E30 limit settings. This is not an HV release.

## Changes

- Collector reactions: WARN indicates violation only (watchdog IRQ disabled for remainder of that pulse after recording the trip), LIMIT terminates current pulse but preserves repetition period (old E29 WARN), DISARM terminates and inhibits (old E29 DISARM). Short blanking/no-window and energy/power policy unchanged.
- Legacy E29 persisted WARN zero bit maps to LIMIT without a flash write, DISARM bit 2 unchanged. Advisory WARN policy bit 3, encoded in bit 31 of packed collector journal/status word; request policy word already has spare bits. Old record layout retained. Main rejects contradictory mode bits/range. Out-of-range legacy collector values are capped to 20 V/200 us for review with storage invalid and arming denied until explicit save; retain calibration/capacitance and energy/power. Do not silently write flash during migration. HMI requires matching Main version for edit/sync/arm. Downgrade after new WARN record is unsupported. 
- VCOL ON: watchdog ISR snapshots TIM4 and DMA remaining before lamp falling edge. Only a completed conversion after gate marker with raw above watchdog threshold is retained and merged into postblank peak. No read of ADC DR, no assumption threshold is exact value; if no trustworthy sample, still unavailable. Saturated/out-of-range samples invalid. Timing impact must be measured on target.
- VCOL OFF: sampled maximum of 50 scans beginning after falling GPIO-command bracket. Delayed work block already has next half available. Reject overlap with next rise and out-of-calibration maximum; no change to BUS POST or protection. Peak is informational, not guaranteed true switching overshoot. Compare to scope later; redesign divider only if needed.
- Intermittent MEAS2 unavailable values: not conclusively reproduced. Existing display retains reports until replacement/receipt expiry, but Main explicitly rejects BUS POST > BUS PRE, invalid calibration/range or invalid integral, and rolling windows with invalid pulses. Noise near zero is a plausible cause, not confirmed. No arbitrary tolerance or suppression of genuine invalid flags (would weaken DISARM). E30 adds raw BUS PRE/POST and latest pulse IV bad sample count in op28 formerly reserved words 13–15; op25 flags and op26 rolling validity are still authoritative. Automated worker records latest reports (words starting at word 4), first invalid report per measurement and invalid report counts (not unique pulse counts). Match pulse IDs before correlating. Further correction depends on captured evidence.
- SET2 MAX ENERGY, E REACTION, MAX POWER, P REACTION (full reaction labels don't fit 21-character row). SET3 MAX VON, BLANKING, REACTION. DIAG normal RX hidden, RX LOST remains yellow and counter turquoise. Range 0–20.0 V and 0–200 us both ends. All other UI unchanged.
- Worker/supervisor support --e30 (paired versions and all three limits OFF preflight). Overnight deferred.

## Validation

Local native tests: e25 policy, e26 journal interruptions, e29 updated threshold/migration/window tests, actual watchdog IRQ + completion register-mock regression (three modes, no false sample/duplicate edge), actual work_block replay, HMI keypad/dashboard render, Python worker monitor/start readiness and supervisor retry tests. Target CI must pass before flashing; static memory and runtime deadline margin need separate checks. No physical E30 testing yet.

After paired Debug builds pass, with HV supply physically isolated and stored energy discharged, check version/persistence, settings limits and reaction cycle, title/counters, and confirm all DIAG populated. Restore all limits OFF for automated 3-minute regression:
```sh
PORT=/dev/serial/by-id/usb-STMicroelectronics_STM32_Virtual_ComPort_208C39735931-if00
python3 scripts/e24_overnight.py --port "$PORT" --hv-isolated --e30 --profiles 1,4,5 --seconds-per-profile 60
```
Send report including measurement validity. No HMI-only power cycle needed. Separately repeat low-voltage collector C3/C4/C5 using previously agreed bench configuration: WARN unchanged requested width and continued pulses, LIMIT shortened pulses with continued frequency, DISARM shortened first pulse then inhibited. Check DIAG fault 0, LIMIT stop cause only for DISARM, compare VCOL ON and OFF against scope and record values. Confirm insufficient-window remains allowed but no measurement. Do not enable HV during these tests. Later controlled HV validation and overnight qualification outstanding; remind operator of missing/unvalidated functions before release.
