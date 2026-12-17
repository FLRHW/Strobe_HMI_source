# E07 paired firmware acceptance test

E07 is a diagnostic-only integration stage: Main v6 + HMI v4, both on `dev2-check/e07`. E06 hardware acceptance is preserved. Do not use these test branches for normal lamp operation. Main LAMP_EN is held low; PA8 is the dummy timing signal. Keep the HV supply isolated and discharged independently. No voltage or current stimulus is required. Existing production pulse-generation logic is not replaced by this diagnostic.

## One-time preparation for this test
1. Switch/pull the same branch in **both** local source repositories (StrobeMain and StrobeHMI):
   ```sh
   git fetch origin
   git switch dev2-check/e07
   git pull --ff-only
   ```
2. Clean and build Main in STM32CubeIDE with its usual Debug configuration. With ST-LINK connected to Main, program it. If using Debug, resume past the main breakpoint and terminate the debugging session. Switch Main's independent low-voltage power OFF before moving ST-LINK.
3. Move ST-LINK to HMI. Leave Main OFF. Disconnect the HMI USB data cable during HMI programming. Clean/build/flash HMI with the usual Debug configuration. Resume (F8) past main and leave the HMI running; its test page says E07 SHADOW TEST. Keep the ST-LINK providing HMI power. Connect the HMI USB data cable to the PC. Prefer a direct USB port if practical. There is no need to move ST-LINK again.

## Run (one terminal)
With Main OFF, in the StrobeHMI checkout:
```sh
python3 scripts/e07_capture.py
```
The script first checks the HMI USB round trip. Only after it prints **Ready. Power Main ON now; leave HMI running.**, switch Main's low-voltage supply ON. Keep both boards running and leave ST-LINK and USB connected. Do not suspend the HMI or use GDB. No touch/encoder input is required. Wait until the script exits; then switch Main OFF. Default timeout is 120 s; use `--port /dev/ttyACM1` if that is your HMI's actual device.

A timestamped `e07-run-YYYYMMDD-HHMMSS.json` contains the acceptance verdict, PC/HMI per-profile statistics, Main dump/header, decoded Main timing/ADC/work summaries, and USB diagnostics. Send the JSON, keep the accompanying .wire.bin and .main.bin files if deeper diagnosis is needed. No second debug session or GDB extraction is required in a normal run.

## Expected
- pass_all = true; main version 6, HMI version 4; done = 1, fatal = 0, index = 5.
- All five profiles match across Main/HMI/PC; Main dump valid.
- Profiles 1–4 have ack_mask = 127. Profile 0 is the legacy 115200-baud probe baseline. The remaining profiles exercise normal request, duplicate, conflict, range, duty-limit, stale-ID and real HMI parameter request paths without changing physical pulse generation.
- The deliberately overloaded waveform profile may shed low-priority source waveform data; no other unaccounted UART/USB losses are permitted. No HMI USB backlog/drop errors.

If the script fails before Ready, leave Main OFF and check HMI running, correct USB port, cable and enumeration; reconnect data USB and retry. The script saves diagnostics even in the event of a USB I/O failure. If a run was started and Main powered, start a new test by switching Main OFF and restarting HMI via the normal debug configuration; let the HMI resume and repeat the command with a fresh timestamp. Do not attempt a live HMI debugger attach merely for routine results.

Calibration is not implemented in E07. Proposed protocol extension: separate request type with request ID, channel mask (bus/collector/both) and measured reference voltage in mV, raw ADC statistics plus proposed gain/offset, explicit confirm/commit and verified persistence. Entered reference describes a manually applied voltage, never a power-supply command.
