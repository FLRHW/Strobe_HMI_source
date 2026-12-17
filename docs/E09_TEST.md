# E09 — live settings and continuous telemetry (bench only)

Use the matching `dev2-check/e09` branches on both Main and HMI. This is a bounded 24 s bench experiment, not a deployable lamp controller. **LAMP_EN (PA11) is commanded low in all paths; only PA8 dummy toggles.** No HV, lamp, supply-interface commands, calibration writes or physical power/energy claims. Keep HV isolated and discharged and independently verify the bench is in a safe state.

1. In both local firmware repositories: `git fetch origin`, `git switch dev2-check/e09`, `git pull --ff-only`. Build the normal Debug configurations.
2. With HV off, use the ST-LINK to flash Main in CubeIDE; terminate the debug session, power Main OFF.
3. Transfer the ST-LINK to HMI, flash HMI, connect its USB data cable to the PC, and resume the HMI (F8). Do not pause HMI while collecting. HMI is powered by the ST-LINK; no need to move it again.
4. From the **StrobeHMI** local repository root run:

   ```bash
   python3 scripts/e09_capture.py
   ```

   It opens /dev/ttyACM0 by default, automatically chooses a timestamped output prefix, and waits for a USB round trip. If a different port is assigned, use `--port /dev/ttyACM1` (or the actual HMI port).
5. Only when it prints **Ready. Power Main ON now**, turn on Main logic power, leaving HMI running.
6. At the **LIVE** prompt wait about 2 s, then use the actual HMI WIDTH encoder/keypad to make one change, e.g. default 20 us to 100 us; leave FREQ at its default 1 Hz. Once edited, leave settings stable. The HMI will send its real settings every 50 ms and Main confirms a changed timer plan only at a rising boundary. If the default value differs, pick a different valid width in the bench range. No HV stimulus.
7. Wait for JSON and command completion, then power Main OFF. Share the JSON or terminal output; no GDB commands. The script also saves .wire.bin, .main.bin, and .json. Use `--replay path.wire.bin` for offline analysis.

PASS requires an intact one-session stream, a hash-verified compact Main report, HMI-to-PC agreement and at least two confirmed timing configurations (initial and edited). If the edit is missed, pass_all is false even if acquisition/transport passed. To repeat: Main OFF, restart HMI with normal debugger reset/flash and Resume, start a new capture, then power Main ON at Ready.

E09 uses the previously tested **bench** envelope (0.05–200 Hz, 10–800000 us, 50% duty limit, supply field 400–1000 V, capacitance field 1–60000 uF), not the complete HMI production display range. Run at 1 Hz for this first acceptance. Values are settings fields only, not applied supply voltages. No measurement scaling is claimed. The Main runs 500 kscan/s with three ADC ranks, wave telemetry at 10 ksample/s, capture admission at 2 pairs/s (explicit busy skips), and 20 Hz reverse settings. A lost UART heartbeat or error stops dummy output; no automatic restart. Session ends after ~24 s, at a low state or natural falling edge. Internal timing instrumentation is not an independent oscilloscope or lamp safety protection.
