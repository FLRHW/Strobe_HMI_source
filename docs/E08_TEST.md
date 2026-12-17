# E08 paired disabled-output timer-application test

**Diagnostic branches only:** `dev2-check/e08` in both firmware repositories. Main test version 7, HMI test version 5. E07 remains the hardware-validated shadow-only checkpoint. E08 adds actual parameter activation on the **PA8 dummy timing output**, not physical lamp or supply control. PA11 LAMP_EN remains GPIO-low throughout; independently isolate/discharge HV and verify safe containment. Do not apply HV or current stimulus for this test. Do not deploy as production firmware.

## Complete bench procedure

1. From each local checkout (StrobeMain and StrobeHMI):
   ```sh
   git fetch origin
   git switch dev2-check/e08
   git pull --ff-only
   ```
2. With ST-LINK on Main, clean/build/program in usual CubeIDE Debug configuration. If using Debug, resume past `main`, then terminate the debug session. Switch Main independent low-voltage power OFF before moving ST-LINK.
3. Connect ST-LINK to HMI, keep Main OFF, disconnect HMI USB data cable during programming. Clean/build/program HMI using usual Debug configuration, resume past main (F8), leave HMI executing and ST-LINK providing power. Test screen reads E08 TIMER TEST. Reconnect HMI USB data cable, preferably directly to PC. Do not suspend or reset HMI during collection.
4. In StrobeHMI checkout, with Main OFF, run:
   ```sh
   python3 scripts/e08_capture.py
   ```
   If needed specify the actual HMI USB device with `--port /dev/ttyACM1`. The default is /dev/ttyACM0.
5. Only after the collector prints **Ready. Power Main ON now; leave HMI running.**, switch Main low-voltage power ON. Wait for the script to finish (default timeout 120 s). No user interface actions, probes, GDB extraction or second debug session required. Switch Main OFF afterward.
6. Send the timestamped `e08-run-YYYYMMDD-HHMMSS.json`; keep the corresponding .wire.bin and .main.bin for further investigation.

If preflight fails keep Main OFF and check HMI USB enumeration and whether HMI is running; retry. If restarting after a Main run, switch Main OFF and restart the HMI with the normal debug configuration, resume, then run the script again with fresh timestamped files. Never use the E07 collector on E08 firmware.

## Test and acceptance

- Profile 0: existing 115200 baseline. Main still produces 400 dummy pulses at 200 Hz/10 us without settings transactions.
- Profile 1: 1 Mbaud, 10 kscan/s waveform, 400 dummy pulses. Settings select 200 Hz/10 us initially, then request 800 ms at 199 Hz (limited to 2500 us), then revert to 200 Hz/10 us. This deliberately tests a frequency **and** width change while acquisition runs.
- Profiles 2/3: 600 dummy pulses, 200 Hz, initial and final 2475 us; intermediate requested 800 ms is limited to 2500 us. 10/20 kscan/s waveform targets respectively; profile 3 deliberately overloads low-priority waveform only.
- Profile 4: 3 dummy pulses at 0.5 Hz/800 ms. Accepted requests change only supply/capacitance metadata after initial timer plan. Invalid, conflicting and stale IDs must not change the applied timer. No real supply output command.
- Main retains the prior dev2 steady-state TIM2 ARR arithmetic and edge ordering; applies complete pending plan at rising boundary, not the old forced mid-cycle update. A period spanning a transition is checked against the preceding pulse's plan, high duration against that pulse's active plan. Accepted timing changes confirmed only after actual ARR write; metadata-only transactions require matching active timing. Actual UI tuple path was separately validated in E07; E08 uses a deterministic fixture to guarantee reproducible timing/counts, so UI edits do not drive test commands.
- All five profiles pass, all 2003 dummy pulse widths and 1998 intervals checked, maximum errors <=300 core cycles, no ARR/edge/stage errors. Profiles 1–4 ACK masks 127, applied request mask 15, four commits, three timing activations in profiles 1–3 (initial, change, revert), one in profile 4. Expected nonzero alternate pulses in profiles 1–3. 500 kscan/s ADC, no high-priority/capture/USB loss. Only expected profile-3 source waveform drop.
- Main diagnostic 7728 bytes; original E07 fields preserved with appended 5 x 64 byte actual timing/application records. PC independent acknowledgement, timing and summary checks: `pass_all: true`, `timer_application_valid: true`. Exact counts and hashes match through all three endpoints. Diagnostic nominal duration/frequency columns describe initial profile; measured aggregate extrema include alternate plans.
- No physical lamp timing or actual metrology, calibrated measurement, real UI-driven live settings, power/energy limit enforcement, link-loss inhibit or production safety qualification is implied. Production dev2/main branches are not modified.
