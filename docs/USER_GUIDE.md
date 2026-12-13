# Strobe HMI — development user guide

This is an engineering-development guide, not a production operating/safety manual. The current main firmware does not implement a validated output inhibit, arm/disarm or communication-loss shutdown. Use independent hardware inhibit and isolate/discharge HV and verify safe before programming, calibration, reset or fault testing. No screen indication establishes electrical safety.

## Navigation

Touch the lower HOME, MEAS, SET or DIAG button to select a main page. Hold SUP for one second to advance through the main pages. On MEAS and DIAG, tap anywhere above the footer, or briefly press SUP, to cycle subpages. HOME touch on a setpoint opens its keypad. HOME encoder press selects/advances digit; rotate to adjust by the full selected digit step (no change if outside the allowed range), lock prevents edits. SET short SUP or calibration row opens touch calibration; WIDTH press or lock row requests lock/unlock. Follow calibration crosses and release after each. Calibration success is persisted if flash save succeeds; a failure is explicitly reported. Calibration does not itself disable pulse generation; settings heartbeat remains unchanged.

## Configuration

Requested width is limited by the same integer 50% duty rule as main: min(999999 us, 50*floor(1000000/frequency_cHz)). Keypad shows the current maximum, rejects excessive width; increasing frequency can automatically reduce width, decreasing frequency does not restore it. HMI edit limits 999.999 ms and 299.99 Hz are preparation for a future main update only: current main accepts <=800 ms and <=200 Hz. CFG REJECTED indicates a rejected request; main may continue using previous settings. Do not use this as an output stop. CFG ACK means software configuration confirmed, not measured output; HOME hides a normal ACK after five seconds while CONFIG remains available. Capacitance is currently RAM-only; 400 uF after complete restart.

## Measurements

MEAS pulse page shows BUS, POWER, IPEAK, ENERGY, BRES, and VCOL ON (sampled collector maximum during pulse). Timing page includes off-pulse collector maximum, width and frequency; supply page has input/output voltage and current. Seven fields are currently simulated (yellow SIM), not physical measurements. POWER/ENERGY are computed estimates from capacitor voltages, capacitance and configured repetition frequency; wire provenance retained. Dashes mean unavailable/stale, not zero. Sample age is source acquisition age plus local time since receipt; separate from RX age. CONFIG displays last reported software settings and transaction status. OUTPUT UNKNOWN, fault mask -- and drive count -- mean unsupported reporting; never assume disabled/no faults/zero pulses.

## Diagnostics

DIAG has five pages. RX green indicates recent valid telemetry, yellow indicates stale or recovering; not a safety indication. HMI/MAIN uptime since respective boot, telemetry rate in Hz, RX age since last accepted telemetry. Reset and capability values are hexadecimal masks (H suffix). HMI reset bits: 0 power/brownout, 1 NRST pin, 2 software, 3 IWDG, 4 WWDG, 5 low-power; multiple can be set. MAIN RESET -- means no valid reporting. MAIN CAPS bits: 0 explicit arm/disarm, 1 fault reset, 2 adjustable physical supply control, 3 real output-state reporting, 4 real fault reporting, 5 real completed-drive counter. 0000 means none of these declared, not no faults. Fault mask bits: 0 collector OV, 1 overcurrent, 2 bus OV, 3 bus UV, 4 supply fault, 5 link-loss inhibit, 6 internal fault; valid bit required. Drive count is completed drive pulse events, not verified flashes. See [frozen interface](https://github.com/FLRHW/Strobe_main_source/blob/dev2/docs/PROTOCOL_DRAFT.md) for full semantics.
