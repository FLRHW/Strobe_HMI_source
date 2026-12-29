# E35 paired logic-only validation

**HV source physically disconnected, stored energy verified discharged, external calibration and 10 V collector source disconnected.** Output disabled while flashing, Debug build using existing CubeIDE configuration, preserve persistent data; no mass erase. Branch `dev2-check/e35` in Main and HMI.

## A — startup

HMI FW 2.1.19, Main FW 2.0.15, MAIN CAPS 00FFH. All DIAG pages populated, previous persistent capacitance, calibration and limits retained, no Main fault. Unlock parameters, set all three maximum limits to 0/OFF (reaction settings retained internally), confirm output inhibited. No HMI-only restart needed.

## B — automated three-profile rehearsal

From StrobeHMI repo:

```bash
PORT=/dev/serial/by-id/usb-STMicroelectronics_STM32_Virtual_ComPort_208C39735931-if00
python3 scripts/e24_overnight.py --port "$PORT" --hv-isolated --e35 --profiles 1,4,5 --seconds-per-profile 60
```

No interaction after start. Verify physical HV isolation for full run. Profiles: 1 Hz/400 ms, 200 Hz/2 ms, 200 Hz/10 us. Check pulse timing/progress, measured timing, no new communication errors or loss, max block < 87040 cycles; after warmup NEXT E BUSY count <= max(2,1% reports). Genuine unavailable measurements remain possible. Send entire JSON report; compare peak work with E34 and NEXT E reason distribution. If failed, keep HV disconnected and verify inhibited. No overnight test or collector/HV test requested now.
