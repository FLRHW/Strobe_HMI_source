# E34 logic-only validation

Use paired Debug firmware on branch dev2-check/e34 (Main 2.0.14/HMI 2.1.18; caps 00FFH). Do not mass erase persistent data. Do not regenerate CubeMX code. HV source physically disconnected, stored energy verified discharged, external calibration/collector supply disconnected throughout. Probe only logic-side LAMP_EN if doing scope test; do not connect a grounded scope to an energized high-voltage circuit.

## A — boot and configuration
- Confirm HOME shows ENABLE OUTPUT, Main/HMI uptime advance at approximately real elapsed time, all DIAG pages valid, fault zero, existing persistent cap/cal/limits retained. Set all three maximum limits OFF (zero) for logic-only soak, unlock parameter editing, navigate HOME. No HMI-only restart necessary.
- If any anomaly, stop and record DIAG; do not proceed to output.

## B — compare with E33
From HMI repo, with stable USB path:
```bash
PORT=/dev/serial/by-id/usb-STMicroelectronics_STM32_Virtual_ComPort_208C39735931-if00
python3 scripts/e24_overnight.py --port "$PORT" --hv-isolated --e34 --profiles 1,4,5 --seconds-per-profile 60
```
Three profiles 1 Hz/400 ms, 200 Hz/2 ms, 200 Hz/10 us. Send full JSON. PASS requires measured width/frequency checks, no new errors/sequence gaps, DMA block <87040 cycles, final inhibited with pin low, rises=falls. Compare measured peak and fraction of deadline against E33 73818/76800. No automatic rearm after failure.

## C — physical timing (logic only)
After B, scope LAMP_EN only. Using the same three profiles check pulse width, rising-to-rising period and jitter on repeated pulses. Nominal 400 ms/1 s, 2 ms/5 ms, 10 us/5 ms. The existing 400 ns nominal ARR compensation and interrupt latency mean widths need not exactly equal setpoints to a fraction of a microsecond; compare firmware and scope data against existing 2 us timing discrepancy criterion, accounting for scope sample rate/timebase uncertainty. Optionally run 0.05 Hz/800 ms to exercise 20 s period across DWT wrap (several periods); disable output at end. Report measurements and any faults. Do not proceed to HV or overnight without further review.
