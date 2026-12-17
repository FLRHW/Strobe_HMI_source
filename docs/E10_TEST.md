# E10 continuous integration — bench only

Matching branches: `dev2-check/e10` on Main and HMI. E09 is preserved. **PA11 LAMP_EN is always commanded low; PA8 dummy is the only pulsed output.** No supply interface commands, flash coefficient writes, actual lamp operation, or production protection claim. Keep HV supply off, independently isolated/discharged for this test. Logic power only.

## One-command acceptance (single ST-LINK)
1. In both firmware repositories: `git fetch origin`; `git switch dev2-check/e10`; `git pull --ff-only`; build normal Debug.
2. Flash Main with ST-LINK, terminate its debug session, power Main OFF.
3. Move ST-LINK to HMI, flash HMI and resume F8. Connect HMI USB data cable; leave HMI running.
4. From the **StrobeHMI** repository root run:

   ```bash
   python3 scripts/e10_capture.py
   ```

5. At `Ready. Power Main ON now`, turn Main logic power ON. There are **no further required operator actions**. Leave default WIDTH 20 us and FREQ 1 Hz for this test. Script sends explicit dummy-only commands, captures a zero-reference ADC preview, arms for 35 seconds, simulates a missing HMI heartbeat, verifies inhibited state, resumes communication and verifies no automatic re-arm, then explicitly re-arms and disarms. Firmware keeps running after the script ends; script attempts disarm even on error. Physical PA11 remains low. Approximate test duration 50 seconds after Main power-on.
6. Share JSON terminal output or timestamped .json file. Power Main OFF. To rerun, reset HMI with Main OFF, resume, run command and power Main on at Ready. No moving ST-LINK or GDB commands. If USB port differs, use `--port /dev/ttyACM1` (actual HMI device).

The HMI SET page has an explicit ARM/DISARM DUMMY button (or short SUP encoder press in SET). It replaces the disabled touch-calibration button in this experimental branch. Physical output remains disabled regardless. The HOME page shows actual recent BUS, I and COL ADC means in counts, not volts/amperes. Measured timing appears in MEAS timing as dummy timing only. Other uncalibrated engineering-unit readings are unavailable.

## Protocol
Same COBS/CRC envelope, fixed 1 Mbaud, unchanged raw waveform/pulse/capture layouts, 500 kscan/s continuous, 10 ksample/s waveform while peer established, 20 Hz settings. SW_CONTROL (0x34, 64 bytes) is E10-only. First 4 little-endian u32 fields are magic 0x30314c45, op, peer session token, request ID. HELLO=1, ARM=2 (arg0=confirmed settings ID), DISARM=3, CAL_CAPTURE=4 (arg0 channel mask 5 = BUS+COL, arg1 reference mV, 0..1000000). STATUS=16, RAW=17, CAL_RESULT=18, METRICS=19, USB_STATUS=32. Calibration captures a full 50,176-scan window after request receipt; response contains reference, raw means in milli-counts, minimum/maximum raw codes and sample count. Requires inhibited state; no gain/offset calculation, persistence, voltage-source command, calibrated engineering values or HMI numeric reference entry yet. PC test uses reference 0 mV without applied voltage. This is a protocol preview only; future calibration apply/commit and reference entry require independent validation.

Main initially WAIT, receives explicit HELLO → INHIBITED, acknowledges valid settings while inhibited, ARM must refer to latest configured ID with no pending settings, then RUNNING on PA8. RUNNING updates staged at natural rising edges using tested timer arithmetic. DISARM and 500 ms missing-valid-settings heartbeat prevent new rising edges; already-high dummy interval ends naturally (up to the bench width limit); STOPPING until low. ADC processing and link diagnostics continue while inhibited. New HELLO never arms. ADC/timing/queue faults latch FAULT and stop the timers; no automatic recovery from those faults. HMI re-establishes ownership automatically after connection loss, never re-arms. The automated pause simulates heartbeat loss without physically unplugging/rebooting either board; physical power-cycle cases remain for a separate hardware check. Bench range remains 0.05–200 Hz, 10–800000 us, existing duty rule. DWT and scan-index rollover paths exercised offline; long-run hardware acceptance limited to the recorded test duration.

HMI RX DMA ring is 4096 bytes instead of 2048; UART serviced before and after UI work. This increases backlog tolerance, not a guaranteed reduction of worst individual LCD burst latency. No production branch changes. 
