# E36 consolidated logic-only acceptance

**Physically disconnect HV and collector/calibration sources, verify stored energy discharged.** Logic-only, no mass erase. No separate E35 flash. Both repositories `dev2-check/e36`; Main 2.0.16, HMI 2.1.21, MAIN CAPS 00FFH. Clean/rebuild Debug after checkout (Main Debug now uses -Os; HMI remains unchanged). Preserve persistent data.

## A — startup and inhibited journal write
Check FW versions, capabilities, all DIAG populated, Main fault 0, calibration and capacitance retained. No unexplained uptime rollback. Unlock parameters, set all three maximum limits OFF (zero), keep output disabled until automated test. If all were already OFF, temporarily change MAX ENERGY and restore to OFF to cover one persistent save/restart cycle; verify write succeeds, stored settings remain valid, no unexpected IWDG reset. No HMI-only restart. Leave Main on HOME.

## B — consolidated E35/E36 automated timing and load
From HMI repo:
```bash
PORT=/dev/serial/by-id/usb-STMicroelectronics_STM32_Virtual_ComPort_208C39735931-if00
python3 scripts/e24_overnight.py --port "$PORT" --hv-isolated --e36 --profiles 1,4,5,7 --seconds-per-profile 60
```
Profiles 1 Hz/400 ms, 200 Hz/2 ms, 200 Hz/10 us, 0.5 Hz/800 ms. Last profile ensures watchdog refresh is independent of pulse length. Test automatically arms only in logic-isolated setup, checks timing/progress, UART and ADC errors, block max <87,040 cycles, steady NEXT E BUSY <= max(2,1% of reports), and inhibits on success/failure. Genuine invalid measurement flags distinct. Send complete JSON. No overnight run.

## C — scope during B if practical, otherwise repeat only necessary individual profiles
Observe LAMP_EN logic-only (same isolated conditions), compare physical period and high width against E34. Capture 1 Hz/400 ms, 200 Hz/2 ms and 200 Hz/10 us; for 10 us send min/avg/max (scope persistence optional). Long 800 ms profile duration also confirm no abnormal reset or interruption; can rely on B if observed timing valid. Global -Os changes ISR code generation, so scope validation required before acceptance; no timer mode change. Do not claim a worst-case timing bound from finite scope samples.

## D — IWDG reset only with Main physically isolated and output inhibited
After B, verify HOME ENABLE OUTPUT, no pulse activity, no external HV/10V/calibration supply connected, LAMP_EN low. Connect ST-LINK specifically to Main, not HMI. First confirm normal inhibited connection (DIAG Main reset/uptime). In a terminal:
```bash
CLI=$(find /opt/st -type f -name STM32_Programmer_CLI -print -quit)
"$CLI" -c port=SWD mode=HOTPLUG freq=1000 -halt
```
The official CubeProgrammer -halt command halts the core; wait a few seconds for IWDG reset and automatic link recovery, not a manual reset. Do not manually reset before reading cause. Debugger/probe could resume too quickly or override watchdog freeze, so failure to observe IWDG is inconclusive until the actual halt/freeze state is checked. If communication fails to recover, keep isolated and report; never attempt this while output enabled. Read-only verification:
```bash
python3 scripts/e24_overnight.py --port "$PORT" --hv-isolated --e36 --read-limits --expect-watchdog-reset
```
Expected IWDG flag 0x20 set in shifted Main reset flags, uptime restarted, zero pulses/rises/falls, no Main fault, PA11 low and output inhibited, settings retained. Other reset flags may coexist. Test must not arm; send report. Scope LAMP_EN during halt if convenient (low throughout). This validates reset recovery only, not active-pulse protection, reset-time electrical safety or HV eligibility. If debugger halts after reset, report and disconnect/resume safely with isolated hardware; do not interpret absence of reset flag as success. No automatic rearm.

References: ST DS12589 Table 44, RM0440 IWDG chapter, UM2237 STM32CubeProgrammer CLI -halt. R02 independent hardware fail-low review remains open.

**Correction:** if upgrading from initial E36 (HMI 2.1.20), reflash only HMI 2.1.21; Main 2.0.16 unchanged. Main/HMI pairing correction validated offline; previous HMI 2.1.20 greyed controls due to stale required Main version. Use updated host script.
