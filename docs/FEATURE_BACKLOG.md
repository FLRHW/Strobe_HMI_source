# Feature backlog — Strobe HMI

Created 2026-12-12 from the four-repository static review and H01–H55 shortlist. User accepted stages 1–4 except H09/H10, which need explanation and decision. No feature below has been newly implemented or tested in this session. Status is Planned for stages 1–4, Pending decision for H09/H10, Deferred otherwise. Update status per item (implemented, offline-tested, hardware-validated, blocked) with commit/test evidence. Revisit deferred items after stages 1–4; no main-board change in this phase.

| ID | Feature | Scope / constraint | Stage |
|---|---|---|---|
| H01 | Touchscreen driver | Coordinates, calibration, touch events; verify fitted controller/jumpers. | 2 |
| H02 | USB CDC communication | Application-level serial interface, read-only default. | 2 |
| H03 | OLED display support | Optional I2C display, verify fitted hardware. | Deferred |
| H04 | Status LED | HMI and link status; not safety indicator. | 2 |
| H05 | Multiple display pages | Dashboard, measurements, settings, diagnostics. | 3 |
| H06 | Touchscreen numeric keypad | Direct parameter entry, same validation. | 3 |
| H07 | Encoder acceleration | Faster adjustment at rapid rotation. | 2 |
| H08 | Parameter locking | Prevent accidental edits; not output interlock. | 3 |
| H09 | Duty-cycle indication | Requested duty ratio only; informational. | Pending |
| H10 | Duty-cycle limit indication | Warn of expected main-side width clipping; no change to TX. | Pending |
| H11 | Automatic unit scaling | Scale us/ms, W/kW as appropriate. | 3 |
| H12 | Display orientation | Portrait/landscape. | Deferred |
| H13 | Screen sleep | Display controller sleep on inactivity. | Deferred |
| H14 | Display themes | Colour schemes/high contrast. | Deferred |
| H15 | Contextual help | Explain settings/measurement limits. | Deferred |
| H16 | Measurement history | Bounded RAM ring buffer; timestamp valid packets. | 4 |
| H17 | Graphical measurement display | Plot available periodic telemetry, not waveforms. | 4 |
| H18 | Measurement statistics | Min/max/average over selected interval. | 4 |
| H19 | Peak hold | Maximum reported readings, not true unsampled peaks. | 4 |
| H20 | Capacitor-bank voltage drop | BUS minus BRES where dev telemetry available. | Deferred |
| H21 | Measurement overrange indication | Replace silent clipping with explicit validity. | 4 |
| H22 | Measurement validity | Unavailable/stale indications. | 4 |
| H23 | Communication diagnostics | CRC, packet count/rate, age. | 4 |
| H24 | HMI self-diagnostics | ADC/encoder state, uptime, reset cause, version. | 4 |
| H25 | Persistent HMI preferences | Flash storage, capacity/endurance checks. | 4 |
| H26 | Operating presets | Manual recall only, no auto-apply. | 4 |
| H27 | Factory reset | Restore HMI config; no automatic output changes. | 4 |
| H28 | Encoder/touch calibration | Retain coefficients; validate fit. | 4 |
| H29 | Lifetime HMI operating hours | Persistent cumulative time. | Deferred |
| H30 | Persistent diagnostic history | Selected communication errors/reset events. | Deferred |
| H31 | USB measurement streaming | Forward available valid telemetry. | 4 |
| H32 | USB parameter configuration | Supervised opt-in, legacy parameter validation. | 4 |
| H33 | USB diagnostic interface | Retrieve diagnostics. | 4 |
| H34 | USB protocol documentation | Stable documented host interface; basic interface documentation included with H02/H31–33, broader work deferred. | Deferred |
| H35 | Configuration import/export | HMI preferences/presets. | Deferred |
| H36 | USB firmware update | Bootloader or supported entry mechanism. | Deferred |
| H37 | Extensible UART architecture | Keep legacy TX untouched, prepare internal extension points. | 1 |
| H38 | Main-board capability detection | Conservative 10/19-byte receive format detection; future extensions inactive. | 1 |
| H39 | Requested vs applied parameters | Separate storage/UI; applied unknown on legacy. | Deferred |
| H40 | Arm/disarm UI preparation | Disabled/unavailable until supported; no false safety promise. | Deferred |
| H41 | Fault management UI | Infrastructure for future fault telemetry. | Deferred |
| H42 | Power-supply monitoring page | Future data, unavailable on legacy. | Deferred |
| H43 | Waveform display infrastructure | Future buffered ADC data, no fabricated waveform. | Deferred |
| H44 | Lamp statistics infrastructure | Future confirmed flash/misfire counts. | Deferred |
| H45 | Optical measurement interface | Future sensor telemetry. | Deferred |
| H46 | Fix uninitialised inserted | Eliminate undefined behaviour. | 1 |
| H47 | Resolve touchscreen/OLED pin conflicts | Remove/reassign debug GPIO safely; no absent-module dependency. | 1 |
| H48 | UART RX buffering | Prevent DMA/parser races. | 1 |
| H49 | Nonblocking UART recovery | Bounded resynchronisation, legacy compatibility. | 1 |
| H50 | Rollover-safe timing | Wrap-safe elapsed-time logic. | 1 |
| H51 | HMI watchdog | Deferred until reset behaviour safe. | Deferred |
| H52 | Remove fictitious measurements | Invalid until valid telemetry. | 1 |
| H53 | Encoder decoding/debounce improvements | Further improvements beyond fixes/acceleration. | Deferred |
| H54 | Modular firmware architecture | Split responsibilities, preserve behaviour. | 1 |
| H55 | Offline unit tests | Protocol, parameter handling, timing/input tests as applicable. | 1 |

## Delivery stages (agreed)

1. Foundations: H54, H46–H50, H52, H37–H38, H55. Preserve wire protocol, add host tests and verify target build.
2. Hardware utilisation: H01, H02, H04, H07. Confirm fitted module, jumper population, SPI sharing; offline and bench validation before enabling new UI.
3. UI: H05, H06, H08, H11. H09/H10 awaiting user decision; do not implement yet.
4. Instrumentation: H16–H19, H21–H24, H25–H28, H31–H33. Bounded memory and storage; no automatic preset application. No main firmware dependency for active features.

## Wider review inventory (outside approved HMI-only stages)

This preserves the rest of the original feature audit, including hardware/main-board dependent ideas, to avoid losing context. Existing dev telemetry BUS, POWER (estimated capacitor discharge power), IPEAK, ENERGY, BRES, VCOL is implemented in source, not validated here; do not re-list as missing.

| ID | Feature / finding | Dependency / disposition |
|---|---|---|
| S01 | Actual adjustable DC supply and closed-loop supply request | Planned supply/main integration; HMI request already encoded |
| S02 | Power supply input/output voltage/current and actual input power | Future supply hardware and main firmware; H42 UI |
| S03 | Collector-voltage protection | Explicit main firmware placeholder; main-owned |
| S04 | Hardware-timed PWM | Explicit main firmware intention; verify routing |
| S05 | External trigger mode and status | Existing main hardware path; firmware/UI future |
| S06 | Light sensing and optical output | External sensor/main firmware; H45 |
| S07 | Actual applied parameter acknowledgement | Main protocol; H39 |
| S08 | Safe startup, explicit arm/disarm and communication-loss shutdown | Main-owned, H40 UI only when supported |
| S09 | Overcurrent/overvoltage, fault latching, deliberate reset, independent protection | Main and independent hardware as appropriate; H41 |
| S10 | Main watchdog and reset cause/version reporting | Main firmware |
| S11 | Main ADC1 startup regression | Potential main dev startup stall, separate fix |
| S12 | Actual pulse duration/frequency and misfire detection | Main acquisition/event telemetry or optical sensor |
| S13 | Per-flash statistics, cumulative discharge energy, lifetime confirmed flash count, maintenance reminders | Accurate main event telemetry; H44 |
| S14 | Peak collector voltage after pulse | Main tracks internally; not transmitted |
| S15 | Waveform acquisition and visualisation | Main ADC buffering/telemetry; H43 |
| S16 | Measurement calibration and uncertainty | HMI display infrastructure; actual main calibration needs coordinated changes |
| S17 | PC dashboard, CSV logging, Linux configuration utility, diagnostic terminal, automated supervised bench reports | Host-side software after H31–H34 |
| S18 | Firmware version of both boards; USB-to-main diagnostics | HMI version possible now; main version/diagnostics need protocol support |
| S19 | Lamp/IGBT/capacitor temperature | External sensing hardware |
| S20 | Backlight adjustment | Verify module/control connection first |
| S21 | Audible alarm, SD storage, Wi-Fi/Bluetooth/Ethernet | Additional hardware or suitable connected interface |
| S22 | Battery-backed date/time and independent hardware interlocks | Additional hardware |
| S23 | On-screen HV warning, self-test, disconnected encoder detection | HMI candidates for future backlog review; cannot prove safety |
| S24 | Historical maximum readings retained across resets | Extension to H19/H30 |
| S25 | Main documentation discrepancies and coarse energy quantisation | Main review; HMI label/validity handled in H22 |

Additional known issues: see PROJECT_HANDOVER.md. No changes to main repositories authorised.
