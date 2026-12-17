# E12 hardware acceptance — 2026-12-17

**PASS — actual voltage calibration, save/restart, capacitance and unchanged fit retention across both-board power cycle.** Read-only report `e12-run-20261217-194412.json`: pass_all=true, errors=[], cycle1_verified=true, cycle2_verified=true, operator_confirmed_power_cycle=true, main_uptime_restart_observed=true, hmi_uptime_decreased=true. Exact Main flash record recovered before and after: generation=3, slots_used=3, cap=5 uF, saved_mask=5 (BUS/COL), BUS zero=7/high=218412 milli-counts/ref=60500 mV; COL zero=4/high=237061 milli-counts/ref=60500 mV. HMI configured cap=5 and accepted=true, connected=true both cycles, fresh session. No extra save, calibration events, pulses/rises/falls or PA11 readback mismatch. Main uptime restarted from first frame 0 ms in both cycles; HMI observed uptime before/after decreased from 549350 to 6918 ms. Main fault=0, DMA lag <=1, edge/TX/drop/RX-loss counters 0; HMI RX bad cumulative 3 and 1 at end of respective cycles but no sequence/TX/USB drop/fail counters. The preceding read-only attempt `e12-run-20261217-194342.json` was rejected because Main was already running (487954 ms first uptime); its stored record was identical. The successful rerun used the existing collector unchanged. Owner's earlier double calibration explains changed generation in the original test; later exact read-only comparison confirms genuine persistence. No source changes needed.

This closes E12 background calibration/persistence acceptance for tested 60.5 V reference. Not a validation of absolute voltage accuracy over the entire operating range, current calibration, lamp energy/power, flash power-loss at programming instant, or safety interlock. Calibration UI remains engineering-only and needs production polish per owner feedback. Test capacitance 5 uF must be confirmed/restored to actual hardware capacitance before lamp operation. Proposed next stage: calibrated voltage and per-pulse measurement/validity integration while preserving validated E11 timing logic; current-dependent quantities stay invalid until a trustworthy current calibration. Power/energy limiting and GUI integration follow.

---

# E12 — voltage calibration and persistent capacitance acceptance

Both Main and HMI: branch `dev2-check/e12`. E11 remains the validated logic-level output checkpoint. E12 is **measurement-only**: no ARM request can start TIM2, and PA11 is driven low after GPIO initialization. PA8 remains low and supply UART is inactive. This is not a hardware interlock; electrical pin state during reset/power-up is hardware-dependent. Use your independent bench safeguards. No lamp operation or power/energy validation is part of E12.

## Read-only follow-up (existing E12 firmware, no reflash)

Use this after a successful calibration save, to validate persistence without changing settings or consuming another journal slot. Owner confirmed the previous calibration was performed twice, explaining the changed generation observed between snapshots.

1. Pull the HMI `dev2-check/e12` branch. Keep HV off, Main logic OFF, HMI running and USB connected. Do not touch the HMI controls.
2. From the HMI checkout run `python3 scripts/e12_capture.py --read-only`.
3. When Ready appears, power Main logic ON. After three seconds of connected stable reports, the collector records the stored calibration, cap and generation/slot count.
4. When prompted, turn Main logic OFF, fully power-cycle HMI (including ST-LINK power), restore HMI power and USB data, leave Main OFF and press Enter.
5. At the second Ready, power Main logic ON. The collector checks the full fit record, journal generation/slot count and acknowledged cap; it should print PASS. Share the timestamped JSON. No calibration, cap edits, GDB or flash/programmer operations. Both valid saved channel fits are required for this follow-up. If the USB node changes, select a stable by-id path before the initial run.

Only host USB streaming is started/stopped. The test requires fresh matching reports, records startup Main uptime and reports HMI uptime comparison separately; the physical HMI power cycle is operator-confirmed. This is persistence evidence, not independent calibration accuracy or a hardware interlock. The previous recorded test capacitance is 5 uF, to be restored to the actual value before eventual operating tests if it was a test value.

## Full test, one ST-LINK and one collector terminal

1. Ensure voltage stimulus absent, Main logic off until needed. Fetch/switch/pull **both** repositories to `dev2-check/e12`. Build Main in CubeIDE normally. Flash Main with logic power on, terminate the debug session, turn Main logic off. Preserve the reserved flash page (ordinary sector erase, not mass erase) if you want existing E11 values retained.
2. Move ST-LINK to HMI, build/flash matching HMI, resume it (F8). Keep it powered and running with USB data connected to PC. Leave Main off. If not debugging, disconnect the IDE session only if it does not remove HMI power.
3. From the StrobeHMI checkout, run:

   ```bash
   python3 scripts/e12_capture.py
   ```

   Use `--port /dev/ttyACM1` if necessary, or a stable `/dev/serial/by-id/...` pathname. If calibrating later, add `--cap-only` instead (no voltage stimulus).
4. At **Ready**, power Main logic on. Collector checks connection, fresh settings ACK, stored record and ARM rejection. It displays initial saved capacitance.
5. On HMI SET: unlock parameters if needed; edit CAPACITANCE to a non-400 uF value different from previously stored value. Use the correct actual capacitance when practical; if deliberately using a test-only value, restore correct capacitance before any future lamp operation. Wait for acknowledgement. Do not save yet.
6. Full calibration: with zero voltage independently verified on both inputs, SET > CALIBRATE VOLTAGE > CHANNEL: BUS + COL > CAPTURE ZERO. Wait for ZERO OK. Enter independently measured reference voltage through ENTER REFERENCE (V), with stable externally established test stimulus. If both channels have the same measured reference, select BUS + COL; otherwise use CHANNEL: BUS / CHANNEL: COL separately and enter each corresponding reference. The collector prints each capture's mean and fit mask. The 10–1000 V input range is firmware metadata, not a test-voltage recommendation. Candidate gates inherited from E11: 50,176-scan window, range <=16 ADC counts, zero <=20 counts, high-minus-zero >=50 counts, no saturation. If rejected, retry after diagnosing the signal. Do not substitute an assumed voltage for a measured reference. If the divider has yet to be repaired, cap-only mode remains useful.
7. After terminal confirms both valid fits and changed cap, remove the stimulus and verify zero before saving. Select BUS + COL and tap SAVE CAL + CAP. In cap-only mode wait for the terminal's save prompt, then tap SAVE CAP + RESTART in SET. Main writes one new record and resets automatically. Do not reset HMI at this stage. The collector checks the exact saved calibration raw points, references and capacitance and waits for a fresh, fully connected HMI with acknowledged recovered cap for three seconds.
8. At the next terminal prompt, switch Main **logic OFF**, fully power-cycle HMI (including its ST-LINK supplied power; end the debug session first if needed, restore HMI power and USB data connection, ensure HMI running), leave Main off and press Enter in the same terminal. The collector reopens USB; at Ready switch Main logic ON. It verifies persisted record and configured cap again. No GDB or second debugger is needed, no reflash between restarts. If the device node changes, use stable USB serial device path for the initial run.
9. Send timestamped `e12-run-*.json` report. Two respective raw wire files are kept for diagnostics. Script timeout default 900 seconds per running stage; use `--timeout` to extend. Ctrl-C records a failure/partial report.

No independent post-fit accuracy measurement is claimed: the captures establish actual zero/reference raw points, software save/reboot, recovery of identical stored coefficients and capacitance, and full power-cycle recovery (operator-confirmed HMI power cycle). Recheck at another known voltage after divider replacement before using engineering-unit values for energy/power decisions. Current calibration remains pending.

## Implementation and protocol

E12 versioned control magic 0x32314c45, Main/USB boot tags 0xe1200001/0xe1200002. E11 flash layout and calibration math unchanged. E12 rejects ARM even over USB; output toggle on HMI disabled. Timer IRQ stops timer and drives PA11 low. ADC, UART, raw wave and reporting remain active; telemetry output code always inhibited. Explicit CAL_SAVE atomically includes the configured capacitance; CAP_SAVE retains coefficients. Save semantics and append-only no-auto-erase flash journal inherited from E11. User still makes the physical reference measurements and enters the metadata. No automatic re-arm or supply control. E11 pulse logic is not changed on its branch.

Offline: E12 collector self-test and actual work_block native replay pass. **Target CI build passed** for E12 source commit `608d7be0f5cd218d01bf561144ec5a64bd19795e` (workflow run 50137761420, conclusion success). Bench acceptance not yet performed; no independent calibration accuracy claim. This docs-only update does not modify firmware.
