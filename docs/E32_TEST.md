# E32 validation

Logic-only: physical HV supply disconnected, stored energy discharged, external collector/calibration supply disconnected for automated soak. Flash both Debug builds without bulk erasing persistent settings. HMI 2.1.16, Main 2.0.12, MAIN CAPS 00FFH. Verify retained calibration/capacitance/limits and all diagnostics. With Main off and output inhibited, verify NO UART LINK, then restore Main. Check SET page 2/3 is retained after navigating away and back.

With all three limits OFF (zero thresholds), run from HMI repository:

```bash
PORT=/dev/serial/by-id/usb-STMicroelectronics_STM32_Virtual_ComPort_208C39735931-if00
python3 scripts/e24_overnight.py --port "$PORT" --hv-isolated --e32 --profiles 1,4,5 --seconds-per-profile 60
```

Save JSON, including quantized_zero_reports (counts telemetry reports, not unique pulses). Check MEAS cap energy/power availability; real invalid data remains unavailable. After normal disable, last width should remain while fresh Main link/no Main fault; frequency becomes unavailable. Repeat previously validated low-voltage collector DISARM only if needed to check shortened width telemetry; no HV test at this stage. Protective evaluation remains conservative for quantized reversal; do not rely on displayed zero as proof that protection data is valid. Overnight soak deferred, HV collector accuracy/turn-off transient validation pending.
