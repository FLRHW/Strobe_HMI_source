# Feature backlog — Strobe HMI

## 2026-12-13 — owner hardware check of HMI recovery/startup update

Owner reports new firmware: Invalid B/I still 4; remaining diagnostics zero, OK or counting normally. This is preliminary evidence the startup ring-full/loss issue has been eliminated (owner did not enumerate each counter). Invalid B/I counts accepted telemetry frames lacking either genuine BUS or IPEAK validity bit, not ADC fault events; four startup frames before first coherent pulse acquisition are plausible, not confirmed by trace. At nominal 20 Hz four frames correspond to about 200 ms of telemetry, not necessarily time since power-on. If count remains at four while measurements are valid, no change warranted; monitor for increments after startup. Transient NE recovery not yet hardware-confirmed; no new firmware changes or tests. Formal interface freeze gate remains pending.

---

## 2026-12-13 — approved HMI recovery/startup firmware integrated (offline acceptance)

Owner agreed transient-loss handling because noise event infrequent/difficult to reproduce. HMI source 55622babb7562e9f6c13123f2639d7b267054f4b on dev2-check/rxrecover; exact CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49102703300 completed success, native ASan/UBSan + full pinned ARM build/link, zero compiler/linker warnings, tracked-file check passed. FLASH 54,912/63,488 B (86.49%, 8,576 free, +176 vs diagnostic build); SRAM 20,504/32,768 B (62.57%, 12,264 free, unchanged). Calibration page no ELF load overlap. Static RAM not peak stack. Fast-forwarded verified candidate to dev2; shared strobe_wire.h ec9f8e6e09822db8bf38ccfa4ef6d2dbcbfe982e still identical. No main source change, no protocol field/rate/baud changes, no generated binaries.

On transport loss: discard damaged data and resync, retain latest accepted snapshot only within original 1000 ms freshness deadline, RX RECOVERING yellow, count loss; no error refreshes freshness. Pause outgoing settings/DIAG until new accepted telemetry; maintain sequence tracking across soft loss, reset on timeout as before. New telemetry replaces snapshot incl invalid flags; peer token change immediately clears old snapshot, even if previously recovering. CRC/frame invalid packets discarded and counted as before. HMI1 format unchanged; returns last accepted values while fresh, NA on timeout; no new USB freshness field. Startup disables USART before blocking init, starts RX after LCD/touch, flushes old data/flags and waits for delimiter. First frame may be skipped intentionally. Native tests cover repeated soft loss, original deadline, recovery, peer change, invalid masks, HMI1, rollover, startup partial frame and corrupt packet recovery; not hardware timing validation. Main protection/actuation untouched.

Next owner flashes HMI only; check startup ring-full/loss counts after cold boot, fresh measurements/ACK, ordinary safe setpoint adjustment, compare counters if NE recurs, confirm no brief blanks from isolated NE while diagnostics still count. Do not deliberately energize to reproduce; HV isolated/discharged verified safe with independent inhibit. Physical NE cause not resolved, startup fix not yet bench verified, full host simulator and formal pre-freeze gate pending. Do not interpret UI freshness as safety assurance. Existing S26/automatic startup/link-loss issues remain open.

---

## 2026-12-13 — runtime UART noise event identified

Owner reports that after ~10 s of changing requested frequency, BUS and IPEAK briefly displayed "--"; RX indicator may have disappeared before yellow redraw (uncertain). HMI overview RX errors 1, HMI UART NE 1, local aggregate loss events 1380 on both UART/frames pages. Prior startup baseline ring full 1379, aggregate loss 1379, UART NE 0 and all other error counters zero or OK. Delta +1 NE, +1 aggregate loss and +1 RX error notification is strong evidence that this particular runtime measurement blank coincided with USART1 receiver noise detection on HMI, which invokes existing transport loss/resync/measurement invalidation path. Not a confirmed physical EMI source or root cause of every prior occurrence; frequency-change correlation observed again. Ring full value after event not explicitly supplied, so unchanged inferred from aggregate delta, not measured. No evidence here of overrun or reset. NE is a UART sampling/noise flag, not proof of external electrical interference; investigate signal integrity/clock/timing and correlation with operating setpoint changes, without assuming specific mechanism. Keep UART 115200 and packet format unchanged for now. Compare post-startup NE/aggregate/ring/peer/timeout counter deltas during safe isolated testing at steady settings vs frequency editing; report if other counters increment. Do not energize solely to reproduce, disconnect live wiring, or bridge isolation with grounded probes. Startup overflow remains a separate likely initialization ordering issue. Possible later HMI-only handling refinement: on isolated corrupt frame/loss discard damaged data/resync, maintain last known valid telemetry only within explicit freshness policy and indicate communication error separately; immediate invalidation unchanged until reviewed. No firmware source changes or new tests; interface freeze still pending targeted acceptance and M04.
---

## 2026-12-13 — initial HMI diagnostics hardware observations

Owner reports shortly after power-up: Invalid B/I 4; HMI UART ring full 1379 and loss events 1379; HMI frame valid RX 974 increasing, loss events 1379; main valid RX 765 increasing; other counters zero or OK. Mapping to pages inferred from displayed labels; exact uptime/counter sampling times and whether ring full count changes after startup not yet supplied. Four invalid B/I accepted telemetry frames are not four independent ADC faults; startup before first coherent pulse sample is plausible. Repeated local Loss events label intentionally displays same sw_stats[4] on UART and frame views; main view independent peer counters.

Source inspection: HMI hmi_config calls hmi_uart_init before hmi_screen_init and hmi_touch_init; first sw_poll occurs only in main loop afterwards. Active ILI9341_Init contains delays 100+20+120+120+120+120=600 ms, plus commands/fill/touch startup. 512-slot ring has 511 usable bytes; nominal main 2576 B/s fills it in ~198 ms without foreground consumption. Thus observed ring full=loss events is consistent with a burst of startup RX queue overflow, and aggregate loss events count dropped bytes for this cause, not lost packets. Overview RX errors counts loss notifications while recent, so startup losses may leave RX errors zero. Need compare post-startup baseline to later occurrence, not assume earlier runtime issue has same cause. No observed nonzero UART ORE/FE/NE/PE, DMA TE, peer changes or CRC errors at reported snapshot. Proposed separate HMI startup improvement: defer/cleanly enable UART RX after blocking initialization and discard partial frame until next delimiter, or bounded receive servicing during initialization; avoid merely clearing counters. Check actual hardware setup and fresh synchronization; no main protocol or source changes needed. Do not require extra flash solely for startup until runtime evidence/next planned increment. No source change or new test performed in this review. Continue safe isolated low-voltage testing and retain pre-freeze gate.
---

## 2026-12-13 — HMI diagnostic firmware offline validated and integrated

HMI exact source 008eaa6b580786c9e0cb2a39a6b0660e432c8968 on dev2-check/rxdiag, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49101102619 SUCCESS native ASan/UBSan and full pinned ARM compile/link, zero compiler/linker warnings, tracked-file gate passed; app FLASH 54,736/63,488 B (86.21%, 8,752 free, +1,228 B vs draft B), SRAM 20,504/32,768 B (62.57%, 12,264 free, +160 B). Calibration page no ELF load overlap; static RAM not peak stack. Fast-forwarded tested candidate to HMI dev2. No main firmware source change, protocol layout unchanged; strobe_wire.h identical across repos. HMI strobe_link_hw.h intentionally differs only for local diagnostics instrumentation. No changes to IRQ priority, DMA rearm, link invalidation policy, USB command format or physical output/protection. No generated binaries committed.

DIAG four views: Overview (HMI and main uptime in seconds, RX errors/timeouts, peer changes, Invalid B/I frames, encoder ADC readings), HMI UART (ORE/FE/NE/PE, RX/TX DMA transfer errors, ring full, aggregate loss events), HMI frames (eight local wire counters), MAIN link (eight received main counters, unavailable if stale/no current-session diagnostic). Tap second display row or short SUP press to cycle; long SUP retains normal top-level navigation. Main uptime uses last accepted fresh TELEMETRY header, no extrapolation, 32-bit ms wraps at 49.7 days, unavailable on stale link. HMI counters since HMI boot; main counters since main boot, no persistence. Peer change counts observed token changes, not definitive physical reset; no initial observation counted. Invalid B/I counts accepted frames missing either genuine BUS/IPEAK bit, not independent acquisition failures or pulses. UART flags may overlap and aggregate callback count need not equal individual event counts. Main diag cache requires recent telemetry and receipt less than 3 s ago (display snapshot refresh 200 ms). Native tests cover token transitions, invalid mask and freshness/wrap, tab hit/cycle, existing regressions; hardware error classification, display/navigation and actual fault occurrence not yet tested. Owner should flash HMI only, observe counters after recurrence during safe isolated testing, no energized disconnect. Existing S26/startup/link-loss safety limitations remain unresolved. Interface freeze pending M04 and targeted acceptance; no new protocol change indicated at this point.


---

## 2026-12-13 — second RX loss during frequency change

Owner reports second brief measurement blank while changing frequency, HMI RX errors now 2 (previous report 1). Recurrence and counter increment strengthen transport-loss/peer boot change hypothesis; exact cause not confirmed. Frequency changes common to both reports. Promote from parked to active targeted investigation before interface freeze. Prioritise HMI-only diagnostic instrumentation to distinguish UART ORE/FE/NE/PE, RX DMA TE, TX DMA TE, ring overflow, peer boot changes, CRC/frame errors and timeouts, without changing packet layout or masking invalid measurements. Review HMI ISR priorities and DMA rearm latency and foreground receive service; main timer update/TX timing correlation remains to investigate. No source changes or new tests performed. Safe isolated low-voltage test only; no energized disconnect or deliberate fault injection on operating equipment.

---

## 2026-12-13 — intermittent measurement blank recurrence

Owner reports one recurrence while changing requested frequency/duration; HMI DIAG RX errors displayed 1. This is evidence consistent with a transport-loss notification or peer boot-token change, rather than solely a main measurement-validity change. Counter baseline and RX timeout counter not explicitly reported; causality and exact loss type not established. Existing HMI loss callback increments RX errors and immediately invalidates snapshot; a subsequent accepted telemetry frame restores display. A CRC failure alone is counted separately at transport level and does not directly invoke the loss callback. Frequency/duration adjustment correlation is observed once, not proven causal. No firmware changes; retain issue open/monitor and incorporate into targeted pre-freeze transport/session conformance and HMI diagnostics work. No protocol field changes indicated by this evidence alone. If recurrent, capture RX error and timeout deltas and whether main uptime/boot token resets, using safe low-voltage testing only. No energized disconnection or deliberate reproduction on energized equipment.

---

## 2026-12-13 — owner follow-up and proposed interface freeze gate

Owner reports intermittent BUS/IPEAK blanks no longer reproducible, including after power off/on; normal behaviour observed. Park investigation until recurrence, not root-caused or closed. No firmware changes for this symptom. Existing diagnostics guidance retained. Preliminary paired communication/main functionality/capacitance acceptance and normal joint power cycle recorded; exact reset sequence, settings, duration and counter values not supplied.

Proposed remaining targeted gate before freezing Draft B (not yet owner-approved completion): final field/units/range/provenance review against remaining HMI and main backlog, including future fault/state/count/control semantics, no extra fields without concrete requirement; native host endpoint integration/conformance exercise (M04 minimum) for golden frames, all four settings and accepted tuple, duplicate/rejected requests, sessions/reset, dropped/corrupt frames and stale recovery, genuine/synthetic/unavailable values, boundary/overflow. Full feature scenario simulator may continue during Stage 4 if minimum conformance passes. Controlled low-voltage bench with HV isolated/discharged verified safe and independent physical inhibit: normal valid setpoint changes/ACK including capacitance, main-only and HMI-only restart if safely possible (otherwise host simulation), check no unexpected output/timer behaviour relative to established baseline, link stability/diagnostic counter deltas at representative settings including slow/long pulse cadence, no energized disconnection. Verify exact flashed source revisions if possible. Check 400 uF both-reset fallback and retained runtime capacitance on one-sided restart; persistence is later work. Do not deliberately reproduce the parked symptom with energized testing. Freeze byte layout, units, IDs, validity/ACK semantics and compatibility rules, not production safety or immutable implementation; existing automatic startup/link-loss/S26 remain unresolved and future active CONTROL requires separate safety review. Record residual issues and actual results before declaring freeze. No firmware source changes or new tests performed by assistant in this documentation update.

---

## 2026-12-13 — owner preliminary draft B joint hardware report

Owner reports: communication seems to work with new protocol; existing main functionality seems retained; main accepts new capacitance; occasional very brief HMI HOME BUS and IPEAK display "--". Record as positive preliminary joint smoke test, not completed formal acceptance. Exact flashed SHA/build sizes, capacitance values, test duration, supply conditions, operating settings, timing/measurement accuracy and full conformance not supplied. No assumption of safe energized testing or certification.

Open intermittent measurement validity issue (both repos): HMI HOME only shows BUS/IPEAK measurements; both use link.recent and measurement-valid bit. Current HMI invalidates snapshot immediately on transport loss callback (UART/DMA/ring loss or peer boot change), or after 1000 ms without accepted telemetry; accepted main frames can also clear genuine validity bits. Main sample_valid is cleared on ADC2 overrun/DMA TE; OVR is only explicitly cleared at startup and DMA error recovery remains unimplemented, so persistent hardware flags would more likely cause sustained invalidation than a brief self-clearing symptom. Capacitance change only invalidates ENERGY/POWER and cannot directly explain BUS/IPEAK blanks. Main defers TX during pulse/post-pulse acquisition. Likely transient transport loss; not confirmed. HMI row-by-row rendering can make short invalidation visible. No source changes or new tests in this update.

Next: note HMI DIAG RX errors and RX timeout counters before/after occurrence, whether RX status changes and MEAS page other fields affected, normal operating settings at occurrence (do not energize or disconnect to reproduce). If counters not explanatory, HMI-only diagnostics increment with persistent-since-boot counts of received invalid BUS/IPEAK masks, local UART/DMA/queue losses, CRC/framing/sequence errors, peer resets and timeout transitions; distinguish cached main transport diagnostics and sample generation/age. Keep validity semantics intact; do not hide missing samples with stale display. Main ADC error recovery/instrumentation only after evidence and reviewed changes. M04 full host simulator and formal isolated low-voltage acceptance still pending; freeze not yet declared. Existing S26/automatic startup/link-loss issues unresolved. HV isolated/discharged verified safe, independent physical inhibit, no energized inter-board disconnect. 

---

## 2026-12-13 — Draft B capacitance firmware integrated (offline acceptance only)

Exact tested sources: main 4d0e7f79ff52d06ceb260c3d72bb75c60951b55e, HMI 69c8655b2850a57d1b3e372968c7c2fb6bd54c6a. Both dev2-check/capacitance candidates passed native regression and pinned ARM compile/link/size, then fast-forwarded to dev2 using the prior head as lease. Main CI https://github.com/FLRHW/Strobe_main_source/actions/runs/49094929916 : FLASH 20,952/65,536 B (31.97%, 44,584 free, +988 vs A); SRAM 3,600/32,768 B (10.99%, +16). HMI CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49094998971 : FLASH 53,508/63,488 B (84.28%, 9,980 free, +764); SRAM 20,344/32,768 B (62.08%, +8). HMI calibration page no ELF load overlap. Static RAM not peak stack. Shared codec, hardware transport and shared wire-test blob hashes identical between repos. No font cuts or generated binaries.

Owner range 1–60000 uF, integer, 400 uF nominal default. Exactly two capacitance fields, SETTINGS format 0x35 18 B payload/34 B wire, TELEMETRY format 0x36 110 B payload/126 B wire, offset 108 configured uF; DIAG unchanged. Main validates transaction, calculates mJ/mW with checked 64-bit intermediates, invalidates stale estimates after accepted cap change, rejects invalid voltage ordering or unrepresentable power; cap-only change does not restage physical timer. Bit6 capacitance available, bit7 main has accepted an HMI configuration (may be default, NOT physical confirmation). No added protection or output changes. HMI SET CAP REQ opens integer keypad, lock applies, CAP MAIN/ACK reflects available main value and matching accepted setting. HMI-only reset adopts first main config before TX unless already edited; both reset returns to 400 uF; main-only reset gets HMI's retained runtime request. No NVM capacitance persistence yet; future implementation needs review. Raw mJ/mW kept in snapshot, existing display whole J/W resolution and legacy HMI1 clipped integer values retained, display overrange for POWER/ENERGY. UI rendering, timing, acquisition and reset behavior not bench tested. Native tests cover range ends/invalid values, lock, duplicate transaction, wire golden vector, arithmetic at extremes and power overflow. Full host simulator still pending. Do not mix protocol A/B or legacy boards. No energized testing; HV isolated/discharged verified safe, independent physical inhibit, unresolved S26/startup/link loss. Next M04 and joint isolated acceptance before interface freeze; retain existing safety review requirements. No new safety claims.

---

## 2026-12-13 — owner requirement: main-owned capacitance (proposed draft B, not implemented)

Owner clarified that the main board must know the configured physical discharge-bank capacitance for its own energy/power estimates and possible future refined protection. This supersedes the earlier H56 HMI-only calculation/no-TX plan. Incorporate into both firmware candidates and protocol conformance tests BEFORE paired bench acceptance and interface freeze. Draft A remains the currently built wire contract, not the proposed revised contract.

Proposed compact extension: u16 capacitance in uF, 1 uF resolution; nonzero representable values are not an approved physical range. Owner-approved initial configuration range 1–60000 uF inclusive; not a validated protection range. New incompatible SETTINGS and TELEMETRY format IDs (proposed 0x35/0x36), no parallel compatibility parser. SETTINGS append requested_capacitance_uF at offset 16, payload 18, wire 34 B. TELEMETRY reuse reserved offset 108 for configured_capacitance_uF, payload remains 110, wire remains 126 B. Owner explicitly declined a separate per-sample capacitance field on 2026-12-13 because capacitance changes are infrequent. DIAGNOSTICS unchanged; maximum wire buffer remains 128 B. Main TX 2576 B/s (22.36%), HMI 396 B/s (3.44%). Proposed state-valid bit6 configured capacitance available, bit7 accepted HMI configuration rather than nominal fallback (not physical verification).

Main owns accepted configuration and energy/power estimates; HMI requests and displays acknowledged value. Validate transaction atomically, invalid leaves prior setting unchanged, duplicate heartbeat idempotent, no timer restaging solely for capacitance change. Capacitance is an infrequently changed configuration parameter, not per-sample telemetry. On accepted change, invalidate existing energy/power estimates until a new coherent acquisition using the new configuration is available; preserve historical values without retroactive recalculation. HMI may mark configuration changes in history locally; no per-sample capacitance field. Nominal 400 uF fallback initially for legacy estimates, explicitly identified, not confirmed physical capacitance or protection authority. Define reviewed reset/reconnect and persistence policy; no unrelated operating setpoint restoration or output changes. User value is a configuration assumption, not a measurement; future protection requires separately reviewed hardware-specific bounds, verification, safe invalid/unknown configuration handling and independent safeguards. No new protection/output changes authorized here.

Next: revise layouts/vectors and both firmware models, main estimate handling, HMI configuration/ACK and staged UI, boundary/invalid/duplicate/reset and estimate invalidation tests, exact native and ARM compile/link/size checks, then host and isolated joint bench conformance. Documentation-only decision; draft A CI does not validate draft B.

---

Created 2026-12-12 from the four-repository static review and H01–H55 shortlist. User accepted stages 1–4 including H09/H10, with pulse-duration-only display (no duty-cycle percentage). Stage column indicates schedule; implementation and validation status are tracked below. Update status per item (implemented, offline-tested, hardware-validated, blocked) with commit/test evidence. Revisit deferred items after stages 1–4; no main-board change in this phase.

| ID | Feature | Scope / constraint | Stage |
|---|---|---|---|
| H01 | Touchscreen driver | Coordinates, calibration, touch events; verify fitted controller/jumpers. | 2 |
| H02 | USB CDC communication | Application-level serial interface, read-only default. | 2 |
| H03 | OLED display support | Optional I2C display, verify fitted hardware. | Deferred |
| H04 | Status LED | HMI and link status; not safety indicator. | 2 |
| H05 | Multiple display pages | Dashboard, measurements, settings, diagnostics; owner accepted navigation and UI layout. | 3 (accepted) |
| H06 | Touchscreen numeric keypad | Modal direct entry, shared bounds, explicit APPLY/CANCEL; owner functional tests passed. | 3 (accepted) |
| H07 | Encoder acceleration | Deferred: digit-selection already enables coarse/fine adjustment; avoid unpredictable acceleration unless later requested. | Deferred |
| H08 | Parameter locking | Session-only edit lock and deliberate unlock; owner functional tests passed, reset behavior confirmed. Not an output interlock. | 3 (accepted) |
| H09 | Pulse duration indication | Requested WIDTH display, no duty-cycle percentage; owner hardware checks passed. | 3 (accepted) |
| H10 | Pulse duration limit indication | Estimated limit and warning; owner verified 8 ms requested at 100 Hz gives 5.000 ms estimate and warning. Not acknowledged or measured; no change to TX. | 3 (accepted) |
| H11 | Automatic unit scaling | Width/estimate us/ms and power W/kW, exact integer representation, latched width encoder/keypad unit; native/ARM CI and owner hardware checklist passed (power item conditional as submitted). | 3 (accepted) |
| H12 | Display orientation | Portrait/landscape. | Deferred |
| H13 | Screen sleep | Display controller sleep on inactivity. | Deferred |
| H14 | Display themes and semantic colour customisation | Named roles (setpoint, measurement, instruction, diagnostic, warning, title, background, tabs, RX status, muted); configurable palettes/high contrast, validated legibility and distinct status indications, restore default colours, persistence when supported. Compile-time semantic roles introduced in Stage 3; runtime customisation deferred. | Deferred |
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
| H28 | Encoder/touch calibration | Touch persistence hardware-validated (6/6 owner checks PASS) plus owner-confirmed retention across firmware reflash. Physical page rollover and interrupted-write/ECC fault injection not bench-verified. Encoder calibration remains later. | 3 (touch accepted); 4 (encoder) |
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
| H53 | Encoder decoding/debounce improvements | Startup rearm and ADC/DMA fix passed native/ARM CI; owner could not reproduce issue and H11 retest reports no recurrence. Provisionally resolved; retain ADC diagnostics and monitor recurrence. Other improvements deferred. | 3 (startup follow-up accepted provisionally); otherwise deferred |
| H54 | Modular firmware architecture | Split responsibilities, preserve behaviour. | 1 |
| H55 | Offline unit tests | Protocol, parameter handling, timing/input tests as applicable. | 1 |
| H56 | User-configurable discharge-bank capacitance | Main-owned configuration sent by HMI, acknowledged by main; main computes energy/power; no separate sample capacitance field. Nominal 400 uF fallback explicitly identified. UI/persistence staged; no new protection behaviour. | Draft B protocol and keypad implemented, native/ARM passed; bench and persistence pending |

## Delivery stages (agreed)

1. Foundations: H54, H46–H50, H52, H37–H38, H55. Preserve wire protocol, add host tests and verify target build.
2. Hardware utilisation: H01, H02, H04; H07 deferred (digit selection already available). Confirm fitted module, jumper population, SPI sharing; offline and bench validation before enabling new UI.
3. UI: H05, H06, H08, H11. H09/H10 approved: show requested and predicted limited pulse duration, not duty-cycle percentage.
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
| S26 | Intermittent frequency shifts and multiple flashes on inter-board disconnection | Owner-observed safety-relevant main/system fault; investigate during main firmware phase, no energized disconnect testing. Root cause unconfirmed. |

Additional known issues: see PROJECT_HANDOVER.md. No changes to main repositories authorised.

## Stage 1 progress — dev2

| IDs | Status | Evidence / remaining checks |
|---|---|---|
| H46, H47, H48, H49, H50, H52 | Implemented; ARM build and owner functional regression passed | Initialisation, GPIO conflicts, RX ring/nonblocking parser, wrap-safe timing, validity mask. Targeted electrical/timing checks not separately performed. |
| H37, H38 | Implemented; offline/ARM build and owner installed-board communication regression passed | Both layouts tested offline; installed-board reception/recovery passed, exact main firmware variant and separate both-format bench tests not supplied. |
| H54 | Implemented; offline/ARM build and owner functional regression passed | Dedicated UART, encoder, parameter, measurement and screen modules; hmi.c coordinates application. |
| H55 | Implemented; native regression, ARM CI and owner functional checklist passed | Host tests and 10/10 functional checks. Targeted peripheral timing and both-format bench tests not separately verified. |
| Stages 2–4 | Planned | H09/H10 now approved, duration wording only. |

### Owner smoke-test update (2026-12-12)
Owner reports dev2 firmware compiles and runs; exact local SHA, memory report and specific functional test results not provided. ST-LINK USB connection issue resolved. Stage 1 remains in progress; independent target build/size verification requested before future firmware integration, plus further modularisation and detailed hardware checks.

### Follow-up (2026-12-12)
Owner reports firmware running with supply on; basic functional testing underway, nothing extraordinary observed. Specific functional checks and conditions not yet recorded, so Stage 1 remains open. Owner approved reusing desk ARM GNU isolated build method; adapted script mock-tested, actual cross-compiler unavailable. Independent real ARM build/size gate remains outstanding. H56 added at owner request; no stage reassignment or firmware change.

### Build verification infrastructure
Owner approved GitHub Actions fallback for H55/Stage 1, with existing standalone script retained. Workflow configured with pinned compiler, source/test/build push filters, candidate branches and logs-only memory reporting; no schedule/artifacts/binary commits. First real CI run pending verification. No new runtime feature or change to stages 1–4.

First CI run 48993273827: native tests and pinned compiler installation passed; standalone checker stopped on inactive historical Modules fragment. Corrected checker to use only active Makefile includes. Real link/size verification still pending repeat run.

CI fallback verified by successful run 48993575820; full target build and native tests passed, no uploaded artifacts. Baseline FLASH 55,744 B, SRAM 18,824 B. Stage 1 follow-up: investigate four ILI9341 driver warnings (two misleading-indentation, two char-subscript); H54/H55 and detailed hardware validation remain in progress. No changes to feature priorities.

### Stage 1 latest (2026-12-12)
All ten Stage 1 backlog items implemented in source. Final CI 48994602858 (source e65d2bf9b2831de0bc01e94cae282d4da6bfb56d) passed native regression and full ARM build, 0 firmware compiler/linker warnings, FLASH 56,508 B/SRAM 18,792 B, 0 uploaded artifacts. Four previous display warnings fixed; DMA buffer and underline defects corrected. Stage 1 functional bench regression subsequently passed all ten owner-reported checks; see SESSION_STATE for scope and limitations. Stage 2 ready. Stage priorities unchanged, H56 deferred.

### Stage 1 acceptance — 2026-12-12
**Complete at agreed scope.** Owner reported 10/10 functional regression passes for latest Stage 1 checklist: display/startup, requested values, encoders, buttons/digits, underline, limits, 60 s expiry, telemetry, UART reconnection and responsiveness. No abnormal behavior reported. Exact flashed commit/conditions and separate both-format electrical/protocol checks not supplied. See SESSION_STATE for full checklist. Next stage H01/H02/H04/H07 ready on owner request; all other priorities unchanged. Documentation only.

### Stage 2 scope and main-board fault — 2026-12-12
H07 deferred by agreement in response to owner concern; retain digit selection. H01/H02/H04 proceed. New wider system item S26: intermittent unexpected flash sequence/frequency shifts when inter-board connection removed; owner observation, root cause unconfirmed. Investigate in main firmware phase, with independent safe output inhibit and low-voltage testing; do not reproduce with HV enabled. HMI reconnect PASS does not establish main-board safe link-loss behavior. No main firmware change now.

### Stage 2 increment — 2026-12-12
| ID | Status | Evidence |
|---|---|---|
| H01 | Blocked, still planned | Generic TFT module schematic does not identify fitted touch IC; need module marking/photo and jumper population. No active touch code. |
| H02 | Implemented; native and ARM CI passed | Read-only STATUS/HMI1 USB CDC, docs/USB_STATUS.md, physical USB tests pending. |
| H04 | Implemented; native and ARM CI passed | Active-low LED recent telemetry heartbeat and stale/wait blink; hardware tests pending; not safety indicator. |
| H07 | Deferred | Existing digit selection sufficient; unchanged encoder behavior. |
CI 48996224550 SUCCESS at source 160fcba1c2f5e74fc7db13342afdb7e29ca7d660; FLASH 58,160 B, SRAM 18,808 B, zero compiler/linker warnings and zero artifacts. No hardware claims for this increment. S26 is deferred to main firmware work. Stage 2 remains open; H09/H10 and H56 status unchanged.

### Stage 2 touch and USB update — 2026-12-12
| ID | Status | Evidence |
|---|---|---|
| H01 | Implemented; native/ARM CI passed, hardware pending | Desk Controller reference XPT2046-compatible touch, three-point RAM calibration, read-only coordinates, actual module/jumpers not confirmed. |
| H02 | Owner enumeration and STATUS round-trip PASS; additional tests pending | Replaced cable; /dev/ttyACM0; HMI1,419011,1,19,20,100,600,0,0,0,0,0,0 via stty/Bash. |
| H04 | Implemented; native/ARM CI passed | Physical LED test pending. |
| H07 | Deferred | Existing digit selection unchanged. |
CI 48997521367 passed exact source 463c2acc06b14203e7bbac7be9c8b948915e5f35. FLASH 65,172 B (364 B free), SRAM 18,888 B; 0 compiler/linker warnings, 0 artifacts. Optimization evaluation needed before more growth. Stage 2 open, H28 persistence later, S26 main-side fault unresolved. No safety certification.

### Stage 2 latest — touchscreen acceptance increment and build hygiene (2026-12-12)
H01 owner reports long press, three calibration crosses and TOUCH CAL OK: functional calibration PASS, coordinate accuracy and further regression pending. Overlay is temporary diagnostic UI; dedicated calibration UI later. H02 enumeration/STATUS already passed, remaining USB and LED tests pending. Owner-approved repository cleanup removes generated Debug files, ignores Debug/Release, CI source manifest replaces generated object lists. Run 48998800020 SUCCESS from clean checkout, memory unchanged (65,172 B flash/18,888 B SRAM), zero warnings/artifacts. No firmware change. Stage 2 remains open; optimization needed before Stage 3.

Owner subsequently reports successful pull, CubeIDE build, flash and initial operation after cleanup (2026-12-12). Build migration smoke test passed; exact local SHA/size, post-build git status and detailed functional checks not supplied. Remaining Stage 2 checks unchanged.

### H04 hardware result — 2026-12-12
Owner subsequently reports status LED working fine and responding to removal of UART communications (2026-12-12). H04 functional hardware check PASS: normal operation and response to communication loss. Exact blink periods, timeout, reconnection response and test supply conditions not separately measured/reported. This is a telemetry indicator, not a safety indicator; S26 unexpected main-board output on inter-board disconnection remains unresolved. Do not disconnect/reconnect inter-board wiring with HV energized.
H01 coordinate accuracy and H02 remaining tests stay open; H07 deferred. No firmware change.

### Optimization and Stage 2 USB follow-up — 2026-12-12
Owner test 2026-12-12: /dev/ttyACM0 present after requested USB reconnect procedure; INVALID, STATUSX and HELLO each ignored (1 s read timeout); following STATUS returned HMI1,238410,1,19,20,100,600,0,0,0,0,0,0. PASS for invalid-command rejection and subsequent valid communication. Reconnection procedure inferred from submitted results, physical unplug/replug not separately stated; requested values unchanged relative to prior reported STATUS. Exact local SHA and HV conditions not supplied. No unsafe output inference.
Build-only optimization comparison CI 48999542957; selected -Og Debug, -Os Release retained, no LTO. CI 48999689754 passed at candidate 72047c65b053f35c3d8f55c0e7f8f409e8c2c7ca: FLASH 40,644 B, SRAM 18,896 B, 0 warnings/artifacts. Optimized bench regression and touch accuracy pending. Owner is happy to use a simpler font if needed, but agrees no immediate change is necessary with recovered flash. Retain existing font/layout for now; optional future memory optimization: font11x23 contains 256 glyphs x 23 rows x 2 bytes = 11,776 B. Restrict character repertoire (e.g. printable ASCII 95 glyphs = 4,370 B, theoretical table saving 7,406 B before lookup/fallback overhead), or use compact bitmap packing. Preserve readable digits, required symbols and fallback glyph; verify actual linked size and screen rendering before adopting. Not a new active feature or stage priority.

Optimized local build/programming/verification passed (39.59 KB reported by CubeProgrammer); initial transient flash operation failure resolved, cause unconfirmed. See SESSION_STATE. Stage 2 optimized functional regression and coordinate accuracy still pending.

## Stage 2 functional acceptance — 2026-12-12
Owner reports on optimized (-Og) firmware: encoders work normally, touchscreen calibration works, USB works as before, and no corruption or freeze observed. Approximate re-taps of the three calibration crosses returned (12,33), (227,31), (226,280), against nominal targets (15,31), (224,31), (224,280) in Core/Src/hmi_touch.c. Differences (-3,+2), (+3,0), (+2,0) pixels; maximum radial discrepancy approximately 3.6 pixels, consistent with successful preliminary coordinate check. This measures repeatability near calibration targets, not independently measured full-screen accuracy; interior/other-edge accuracy not yet quantified. H01 functional calibration and preliminary coordinate check PASS; H02 USB enumeration/STATUS/invalid commands passed previously, optimized USB operation PASS; H04 normal and UART loss response passed before optimization, not separately re-confirmed on optimized build. Physical USB reconnect inferred from earlier submitted procedure, not separately stated. H07 deferred as agreed. Exact flashed SHA, supply conditions and test duration not explicitly reported. Stage 2 accepted at agreed functional scope, with these residual targeted checks retained; no system safety certification. S26 main-board fault remains open, do not disconnect inter-board wiring with HV energized. Stage 3 ready on owner request (H05 pages, H06 touch keypad, H08 parameter lock, H09/H10 pulse duration indication and limit warning, H11 automatic units). No code or configuration changes. Current CI baseline unchanged: -Og, no LTO, flash 40,644 B, SRAM 18,896 B, zero compiler/linker warnings; local CubeProgrammer 39.59 KB. Font optimization optional later.

### Stage 3 increment 1 — 2026-12-12
| ID | Status | Evidence |
|---|---|---|
| H05 | Implemented first page/navigation increment; native/ARM CI passed | Four pages + dedicated CAL, touch and supply-button fallback, edit gating, provisional palette, HOME wording removed. Bench pending. |
| H09/H10 | Implemented initial estimate and warning; native/ARM CI passed | Exact main main/dev formula, duration only, no applied acknowledgement or wire change. Bench pending. |
| H06/H08/H11 | Planned next increments | Keypad, parameter lock and automatic units not implemented. |
CI 49003655136 SUCCESS for 20905175b0af03287a6219b72f6686d565c37078, 42,856 B flash, 19,264 B SRAM, zero warnings/artifacts. Owner approved mock-up and changes, hardware validation pending; see UI_STAGE3.md. Stage 3 remains open.

### Stage 3 refinement — 2026-12-12
### Owner bench results — first Stage 3 increment (2026-12-12)
Owner submitted the following exact functional checklist for the first navigation increment (10 PASS, 2 NOT VERIFIED):
- NOT VERIFIED: HOME layout, colours and readability
- PASS: Normal operation of all three encoders
- PASS: Short supply-button press selects a digit
- PASS: Long supply-button press and release advances one page
- PASS: Physical navigation works without touchscreen calibration
- PASS: Encoders cannot change parameters on other pages
- PASS: Short supply-button press on SET opens calibration
- PASS: Dedicated calibration page works correctly
- PASS: Touchscreen footer buttons navigate between pages
- PASS: Returning HOME restores normal encoder operation
- PASS: USB, status LED and measurements still work
- NOT VERIFIED: No display corruption, freezes or excessive redraw delays

Subsequent feedback: intermittent RX RECENT / RX WAIT/STALE changes, apparently worse when touching; visible garbage between MEAS and SET and residual text at lower left during calibration; navigation works with pen but finger repeatability poor. HOME/MEAS/DIAG tab left padding insufficient; SET padding fine. Requested remove “Not a safety signal”, clarify RAM calibration and no output status, suppress leading zeros while preserving trailing zeros/alignment, single green/yellow RX below IPEAK, taller tabs. Exact flashed SHA, test duration and supply conditions not independently verified. Not a full acceptance; revised UI requires bench retest.

H05 first increment physical/touch page navigation and calibration PASS within checklist; display quality and stability not verified, owner-reported artifacts, RX flicker and finger repeatability addressed by candidate 9f73fc3ad7811f7cf591b8cdd82213abb27f2378. H09/H10 bench warning verification pending; H06/H08/H11 remain planned. CI 49005875879 SUCCESS, FLASH 43,448 B, SRAM 19,240 B, zero warnings/artifacts. See UI_STAGE3.md for revisions and retest. Stage 3 open.

### Stage 3 layout revision — 2026-12-12
## Current status — Stage 3 page layout and immediate hold navigation (2026-12-12)

Working branch dev2. Owner confirms revised 60x44 touch navigation is much more reliable with finger (functional improvement, not a quantified reliability test). Other revision-2 retest results (RX flicker/counters, residual graphics, numerical alignment, width estimate, full stability) not separately reported.

Owner requested immediate page advance after 1 s supply-button hold, without waiting for release; requested frequency and pulse width on MEAS; no RX on SET; reorder calibration status/physical instructions; compact DIAG with one blank row after title.

Implemented exact candidate c0182d994e883ef88d004a8c09affa33100546d1 on dev2-check/ui-layout, based on 068aa3d54ee58f4e14b2cd1b9b19d5274513f04d. hmi_ui.h: 30 ms debounced button, start time from qualified raw press edge; emit long event once when held for 1000 ms, latch until debounced release, no short event on long release. Short events still on release. If foreground polling missed threshold before release, classify by observed release edge. No repeat, rollover safe. Page change/encoder gating unchanged. hmi_screen.c: MEAS row 1 blank, row 2 requested FREQUENCY, row 3 requested WIDTH (cyan, fixed alignment and units), rows 4–9 six measurements (green/muted), RX row 10. No actual applied/acknowledged frequency/width claim; read-only page. SET row 1 Touch: calibrated/not calibrated, row 2 blank, row 3 Tap SUP to calibrate (also touch hitbox y78..101), row 4 Hold SUP: next page (shortened to fit 21-character row), no RX. DIAG row 1 blank, rows 2–7 frame, USB, touch, uptime, RX errors, RX timeout; RX bottom unchanged. HOME/CAL and footer unchanged. No UART, USB, LED, clock, main-board or requested-value/range changes.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49007091910 SUCCESS for exact candidate: native ASan/UBSan tests include 1 s threshold, no repeat, bounce, no release action, subthreshold and missed-poll release classification, rollover, moved calibration hitbox. Full ARM GCC14.3.1 -Og/no LTO compile/link: FLASH 43,572/65,536 B (66.49%, 21,964 free; +124 B), SRAM 19,240/32,768 B (58.72%, 13,528 free; unchanged), zero compiler/linker warnings/artifacts, tracked-file check. Actual revised navigation/layout pending bench test.

Next: pull/build/flash, verify immediate single long hold navigation, short press/digit and SET calibration behaviour, MEAS requested rows and off-page edit prevention, compact SET/DIAG and earlier revision-2 RX/graphics/number checks. H09/H10 targeted warning check pending. H06/H08/H11 next, Stage 3 open. HV isolated; S26 unresolved, do not disconnect inter-board wiring energized. No main changes.



### Stage 3 colour/spacing revision — 2026-12-12
## Current status — Stage 3 semantic colours and spacing (2026-12-12)

Working branch dev2. Owner requested one blank row between SETTINGS and calibration instruction, both physical instructions grey and consistent colon wording, grey DIAG body text (not title/buttons), no RX on CAL, and semantic colour naming for future UI customisation. Implemented candidate c7ac9f77ee7e4a7a5bb22d732e3e8c03a56e35fb on dev2-check/ui-colours based on 425b1152cec4ed3cd635bee40e653abeead2d8f2. SET title row 0, blank row 1, grey Tap SUP: calibrate row 2, grey Hold SUP: next page row 3, blank row 4, white calibration status row 5. Status moved below instructions to satisfy requested title spacing. Touch calibration hitbox moved to y54..77 to match instruction. DIAG body grey, title/buttons unchanged, RX remains green/yellow according to reception state. RX hidden on CAL both during calibration and result view, as on SET; underlying reception tracking and status LED unchanged. Other layouts, encoder gestures, settings, protocols, main firmware unchanged.

Renderer compile-time semantic roles UI_SETPOINT (cyan), UI_MEASUREMENT (green), UI_INSTRUCTION and UI_DIAGNOSTIC (independent grey RGB565 0x9cf3), UI_MUTED, UI_WARN, UI_TITLE, UI_BG, UI_TAB, UI_ACTIVE_TAB and independent UI_RX_RECENT/UI_RX_STALE. H14 backlog expanded for future runtime semantic palette customisation, validated contrast, meaningful status distinguishability, default reset and persistence when available. No runtime theme editor or persistent settings implemented.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49008304366 SUCCESS for exact candidate: native ASan/UBSan tests including updated calibration hitbox boundaries; ARM GCC14.3.1 -Og/no LTO FLASH 43,588/65,536 B (66.51%, 21,948 free, +16 B), SRAM 19,240/32,768 B (58.72%, 13,528 free, unchanged), zero compiler/linker warnings, zero uploaded artifacts, tracked-file check. Hardware appearance and hitbox not yet tested. Earlier revision-3 immediate hold and layout results not explicitly confirmed by owner; larger finger navigation targets confirmed improved on revision 2.

Next: pull/build/flash and check latest layouts, immediate long hold, RX flicker and counters, graphics, number formatting, calibration and width warning as previously documented. H06/H08/H11 next; H14 remains deferred. HV isolated, S26 unresolved. No main changes.


### Stage 3 alignment revision and H28 priority — 2026-12-12
## Current status — Stage 3 alignment; persistent calibration prioritised next (2026-12-12)

Working branch dev2. Owner requested right-align DIAG text values with numeric values, add colons to RX error/timeout labels, move HOME measurement rows immediately after EST WIDTH, correct capital I optical alignment and prioritise persistent touchscreen calibration in the next update.

Exact candidate 71d74d8f07036ebfba0c54eb0c5af8e08944c659 on dev2-check/ui-align based on 9d72b820dad5a37c2a1ba3c473a1a975709565c6. HOME BUS/IPEAK rows 6/7, immediately following EST WIDTH; conditional WIDTH LIMITED (EST) warning moved to row 8 so measurement positions remain fixed. RX remains row 10. MEAS layout otherwise unchanged. Font11x23 uppercase I top and bottom rows widened from 5 to 9 visible columns (0x1F00 -> 0x7FC0); same cell metrics and storage, globally affects capital I. DIAG right-aligns Frame, USB CDC and Touch values to same column 17 as numeric values, with minimum one blank after label. Uncalibrated DIAG abbreviated "not cal." to fit; full wording on SET retained. RX errors:/RX timeout: use common alignment helper, oversized counters display explicit >999999/>99999 lower bounds rather than overlapping label or truncating. Pure helper tests verify alignment, overflow and rejection of overlong strings. No protocol, clock, parameter, or calibration behavior change.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49009323558 SUCCESS for exact candidate: native ASan/UBSan regression, full ARM GCC14.3.1 -Og/no LTO compile/link FLASH 43,868/65,536 B (66.94%, 21,668 free, +280 B), SRAM 19,240/32,768 B (58.72%, 13,528 free, unchanged), zero warnings, zero artifacts, tracked-file check. Revised appearance not yet hardware tested; revision 4 feedback is requested refinement, not comprehensive acceptance.

Next priority H28 touchscreen persistence, before H06/H08/H11, per owner. Current firmware still RAM-only; no flash writes or linker reservation in this UI-only increment. Reviewed same MCU Desk_controller_source main Core/Src/touch_calibration.c and STM32G431K8TX_FLASH.ld as precedent: linker-excluded last 2 KiB erase page, versioned affine calibration record with CRC and final commit marker. For Strobe plan evaluate two reserved 2 KiB pages for preserving previous committed record across page erase/power loss, with explicit linker bounds, verified device geometry, version/dimensions/orientation, CRC and matrix validation, commit last/readback, append only on successful manual calibration, retain previous record on failure, load on startup, physical fallback if absent/corrupt. No automatic restoration of strobe requested parameters or output state. Budget 4 KiB if two-page design selected; confirm programming erase mode does not erase storage on normal firmware download; mass erase/older firmware may destroy calibration. Single-bank erase/program can stall execution and disrupt communications, so explicitly assess timing and bench test with HV isolated, no live inter-board disconnect (S26). H25/H27 and non-touch calibration remain later. H14 runtime palette deferred. No main changes. UI retest pending.


### Stage 3 encoder-button correction and H28 storage decision — 2026-12-12
## Current status — Stage 3 encoder-button reliability fix (2026-12-12)

Working branch dev2. Owner reports UI layout fine for now (acceptance of current layout, not comprehensive regression); WIDTH and SUPPLY push buttons sometimes need several attempts to respond. Hardware cause not established. Inspection found the inherited 500 ms digit-selection lockout measured from last accepted action, including rotation, and sample-count-based WIDTH/FREQUENCY button matching that can repeat while held. This combination can ignore legitimate quick presses or unexpectedly advance digits during a long hold.

Candidate a6a08a77fa06542d7cc7c1ef3a4206a8ab132235 on dev2-check/encoder-buttons based on 46e026ea63f6393162869075de99c146bf49a974: common elapsed-time 30 ms press/release debounce for all three ADC-encoded buttons, WIDTH/FREQUENCY emit once on qualified press, SUP short on release/long once at 1 s as previously. Remove redundant 500 ms action lockout; 5 ms rotary gate, digit wrap, 60 s selection timeout, parameter bounds/defaults/units and off-page edit gating remain unchanged. Rotary decoder handles only direction patterns; partial gesture histories discarded while buttons busy, no rotation generated by button bin. ADC thresholds/configuration unchanged. Refresh time before input processing. No claim that hardware symptoms are resolved until bench retest.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49014622880 SUCCESS for exact candidate: native ASan/UBSan regression covers button bounce, held button without repeats, rapid successive presses, simultaneous independent buttons, rollover, immediate press after rotation, partial rotation reset and existing navigation; ARM GCC14.3.1 -Og/no LTO full compile/link FLASH 44,068/65,536 B (67.24%, 21,468 free, +200 B), SRAM 19,264/32,768 B (58.79%, 13,504 free, +24 B), zero compiler/linker warnings/artifacts, tracked-file check. No binaries committed. Hardware validation pending.

Owner queried 2 KiB reservation size. STM32G431K8 internal flash minimum independent erase unit is 2 KiB (ST RM0440 category 2, 32 pages in 64 KiB). Reassess earlier two-page proposal: prefer one reserved final page (0x0800F800..0x0800FFFF), 62 KiB application region, append-only versioned CRC/commit records, roughly 64 B per record (32 slots before headers/other settings). Preserve prior valid record during append failure; if power lost during full-page erase/rewrite, prior calibration can be lost; physical calibration fallback makes this acceptable for infrequent calibration, pending owner agreement/implementation. Share page with future preferences through a versioned compatible format, not independent writers. No persistence or flash reservation implemented yet; H28 touch remains next priority after button fix. No restoration of strobe setpoints. Ordinary programmer erase settings must preserve reserved page; mass erase will not. Assess single-bank flash stall/communication effects with HV isolated. S26 remains unresolved, no energized inter-board disconnects.

Next: owner pull/build/flash, test short WIDTH/FREQUENCY/SUP button repeated deliberate presses at intervals below 500 ms, immediate after rotation, hold WIDTH/FREQUENCY without extra digit changes, SUP long page change and silent release, normal rotation and off-page edit prevention. Check requested values unchanged by buttons; HV isolated. If still missed presses, inspect actual ADC bin levels and sample timing rather than relax thresholds blindly. Then H28 persistent calibration, before H06/H08/H11. UI layout accepted for now, previous targeted RX/graphics/width-warning checks not individually reported. No main changes.


### H28 touch persistence — 2026-12-12
## Current status — Stage 3 persistent touchscreen calibration (2026-12-12)

Working branch dev2. Owner confirmed encoder buttons respond more consistently after revision 6 and approved single-page persistent calibration; layout previously accepted for now. This is a reported improvement, not all individual button/timing checks re-run.

Implemented candidate 270a5306cf39963e3c3386c1aa05af9a429b5775 on dev2-check/touch-persist based on b163883f003ab5c7a42806f8a9e3490e63ddbad3. Initial candidate d786e6cb1e0457bb2e9bfad0154e300a9efde014 passed native tests but target compile failed on ECC interrupt-enable macro name. Corrected to G431 device-header FLASH_ECCR_ECCIE, also abort save if unrelated ECC flags present. Final exact candidate CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49015501840 SUCCESS: native ASan/UBSan tests, full ARM GCC14.3.1 -Og/no LTO compile/link, zero compiler/linker warnings, zero uploaded artifacts, tracked-file check. FLASH image 46,600 B (+2,532 B vs 44,068), application capacity 63,488 B (62 KiB), 16,888 B free, 73.40% application usage. Physical flash 65,536 B including 2,048 B reserved NVM. SRAM 19,304/32,768 B (58.91%, 13,464 free, +40 B); not measured stack peak. Linker reports HMI_NV zero loadable bytes; independent checker verifies file-backed ELF PT_LOAD physical ranges do not intersect reserved page. No generated binary committed.

H28 touch: linker excludes last 2 KiB erase page 31, 0x0800F800..0x0800FFFF, from both Debug/Release application link (same linker script), symbols/asserts and runtime check for exact 64 KiB device/geometry. No option byte changes, no mass erase. 32 x 64 B append-only records with magic/version, width 240, height 320, MADCTL orientation 0x88, six Q16 coefficients, reserved word, CRC32 and complement, final 8 B commit marker. hmi_cal_record.c pure record validation and latest valid scan; invalid/unreadable/torn slots consumed and never filled before later occupied records. hmi_cal_store.c target HAL flash unlock/lock, doubleword programming, readback validation, skip identical stored coefficients, avoid programming all-ones doublewords, append after last occupied/attempted slot. Erase only page 31 when all slots consumed during successful explicit calibration. Reserved storage is one journal; future preferences must share compatible format, not independently erase it. H28 encoder portion deferred. No strobe setpoints or output state persisted/restored.

Boot load valid record in hmi_touch_init; invalid/absent => physical fallback unchanged. Only final qualified third target release with valid matrix invokes save. CAL result "Saved to flash" or "NOT SAVED (RAM)"; SET shows saved state; failed write leaves new usable RAM calibration, prior committed record remains if append failed (unless page erase occurred). Calibration failure/cancel preserves existing transform and does not save. Added "Isolate HV for cal" guidance on SET/CAL. Actual flash and readback/boot behavior not bench-tested. Single-bank flash programming and especially erase can stall execution and cause UART/USB interruptions or RX loss; do calibration with HV isolated/discharged and verified safe. S26 main fault remains unresolved; no energized inter-board cable disconnect. No new output interlock. A power failure during full-page erase can lose calibration; CRC protects logically torn records, not guaranteed recovery from every physical flash fault. Guarded reserved-page ECCD NMI handling (only explicit read, matching page, no CSS/system-flash flag) and corrected-ECC rejection added to prevent damaged record acceptance; actual ECC fault-injection behavior unverified, unrelated NMI retains original handler. Native simulated unreadable slot is not actual silicon ECC test. New RAM calibration may be usable but not stored when save fails.

Native tests include blank journal, valid encode/decode, each partial doubleword boundary, corrupt each word, unreadable slot, append ordering/gap, full page, erased page, invalid matrix; no on-target HAL erase/write test. Normal selective sector erase/download should preserve page 31; actual CubeIDE programmer settings need bench verification. Full chip erase or old firmware linking across reserved space can destroy calibration. Keep linker reservation if CubeMX regenerates files; build checker rejects overlap.

Next: owner pull, clean/build/flash, isolate HV, calibrate once, confirm "Saved to flash", return HOME and navigate; reset and power cycle HMI with HV isolated, verify calibrated status/navigation without recalibration, check short/long buttons, USB/LED and RX counters. Optional ordinary selective firmware reflash retention test; do not intentionally power cut during programming or force 32 recalibrations just for test. No bench claim for real erase rollover, physical power loss or ECC injection. H06/H08/H11 next after H28 touch acceptance; H25/H27/H14 and encoder calibration later. Stage 3 open. No main-board changes.


### H28 touchscreen persistence acceptance — 2026-12-12
## Current status — H28 touchscreen persistence hardware acceptance (2026-12-12)

Working branch dev2. Owner supplied the following hardware results after the persistent calibration update (6/6 PASS):

- PASS: Complete calibration and confirm 'Saved to flash'
- PASS: Return HOME and verify touchscreen navigation
- PASS: Reset the MCU and verify calibration is retained
- PASS: Power-cycle the HMI and verify calibration is retained
- PASS: Perform a second calibration and check retention again
- PASS: Verify encoder buttons, USB, status LED and RX counters

H28 touchscreen persistence accepted within the reported bench scope: successful calibration/save indication, navigation, reset and power-cycle retention, subsequent calibration/retention, and existing interface regression. No inference of exact physical slot count, coefficient values, whether the second calibration required a new flash record (identical coefficients skip a write), exact flashed SHA, local build size, individual RX counter readings, test duration or HV conditions. Encoder calibration remains deferred. No on-target page rollover/erase, interrupted-write or physical ECC fault-injection tests, or firmware-download retention test reported; native journal recovery tests and independent ELF reserved-page checks remain the evidence for those offline cases. Normal selective downloads should retain page 31; verify during next routine firmware update rather than force extra writes. Full chip erase can remove calibration.

Validated source baseline unchanged: 270a5306cf39963e3c3386c1aa05af9a429b5775, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49015501840, 46,600 B firmware in 63,488 B application FLASH, 2,048 B reserved page 31, 16,888 B available application flash; SRAM 19,304/32,768 B (13,464 B free), zero compiler/linker warnings and uploaded artifacts. This acceptance is documentation-only; no firmware, linker, calibration format or protocol changes. No build/reflash required for this documentation update.

Next Stage 3: H06 touchscreen numeric keypad, H08 parameter lock and H11 automatic units. H14 runtime themes, H25/H27 general preferences/reset and non-touch part of H28 remain later. Stage 3 remains open. S26 unresolved; isolate/discharge HV and verify safe before calibration, no energized inter-board cable disconnects. Acceptance is not output safety certification. No main-board changes.


### H06/H08 implementation and H28 reflash acceptance — 2026-12-12
## Current status — Stage 3 H06 keypad and H08 parameter lock (2026-12-12)

Working branch dev2. Owner additionally reported "reflashing tested and calibration persists" after the six H28 touch tests passed. Firmware-download retention accepted for the owner's current programming procedure; exact erased-sector log, local firmware SHA/build size and programmer settings not supplied. No hardware rollover/erase interruption or physical ECC fault injection claimed. Touch portion H28 accepted; encoder portion later. Preserve the reserved final page and existing record format.

Exact candidate 4166b54c896690e238e3f43d698ee0438191c5c0 on dev2-check/keypad-lock based on 9de6fc5e275fc7426cd77fcaba9f1c0c0bc0cab0. H06: tapping one of three HOME requested rows (y54..125, whole row, supply/frequency/width) opens dedicated modal keypad if unlocked. Existing requested value prefilled; first valid numeric key or decimal replaces it, initial DEL clears, subsequent DEL removes last character. WIDTH in ms (0.010..800.000, 3 decimal places), FREQUENCY in Hz (0.05..200.00, 2 decimal places), SUPPLY in V (400..1000, integer, decimal key disabled). Exact integer conversion to existing wire units, common bounds, no rounding/clipping, reject empty/trailing decimal/excess precision/out-of-range/oversized values. Draft length <=9 chars. Invalid APPLY displays INVALID / RANGE, stays modal; requested value unchanged. Only valid explicit APPLY commits one selected parameter; CANCEL or SUP short/long exits to HOME without changing requested value. Existing UART continues using committed requested parameters; no new commands, no automatic apply or nonvolatile setpoint storage. Off-page encoder editing remains disabled. No automatic unit scaling yet.

Keypad uses 12 cells 80x48 at y78..269 and 120x44 footer at y276..319, central 8 px inactive boundary for CANCEL/APPLY. Header uses existing 11x23 font and current semantic palette, three rows (title, NEW draft, range/error). Incremental DMA-buffer-sized clear on entering/leaving keypad to avoid old row/cell remnants; draw one strip/cell per foreground iteration, subsequent typing redraws changed header only. Touch input gated during redraw, discard contacts during not-ready period until release. Actual appearance, latency, finger reliability and regression pending bench.

H08: SET rows 7/8 (y174..221) show lock state and Tap WIDTH: lock/unlock instruction; touch either row or short WIDTH encoder press on SET. Lock immediately clears selections and resets input histories, gates both shared parameter setter and encoder event logic. Unlock requires separate modal confirmation, touch UNLOCK or new WIDTH short press; CANCEL or SUP short/long retains lock. HOME displays yellow PARAMETERS LOCKED; no setpoint row opens keypad while locked; all encoder edits blocked in model as well as coordinator. Navigation, calibration, measurements, USB STATUS and LED unchanged. Session-only lock defaults OFF on reset; not output inhibit, interlock, security authentication or persistence. No flash writes for lock/keypad and no change to calibration journal or main-board firmware. Shared minimum/maximum helpers used for rotary and direct entry; same defaults/ranges, wire order/CRC/units and nominal TX cadence. Page changes discard drafts and reset digit selections; idle encoder rearm retained.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49016750411 SUCCESS for exact candidate: native ASan/UBSan tests for valid/invalid decimal conversion, prefill, DEL, excess precision/ranges, draft isolation, locked direct and rotary edits, unlock clear selections, keypad/home/lock hitbox edges and modal navigation, all existing tests; full ARM GCC14.3.1 -Og/no LTO compile/link. FLASH 49,848/63,488 B application (78.52%, 13,640 free, +3,248 B); reserved 2,048 B page unchanged and no file-backed ELF load overlap; SRAM 19,328/32,768 B (58.98%, 13,440 free, +24 B); zero compiler/linker warnings/artifacts, tracked-file check. Native tests cover pure logic, not physical input/rendering or full peripheral integration. No generated binary committed.

Next: owner pull/build/flash; with HV isolated/discharged and verified safe, test all three keypad parameters at nominal/range boundaries, draft cancellation, invalid entries, DEL and decimal precision, compare USB STATUS before/during/cancel/after APPLY, physical cancel, no stray edits on returning HOME. Lock via touch and physical WIDTH, check every encoder and keypad blocked, navigation/measurements remain, cancel unlock then confirm via touch/physical WIDTH, normal edits restored, reset defaults lock OFF and retains calibration. Check screen clearing, responsiveness, RX/USB/LED. No live HV tests, S26 unresolved; never disconnect inter-board wiring energized. H11 next after H06/H08 hardware validation. Stage 3 open. No main changes.


### H06/H08 hardware acceptance and startup issue — 2026-12-12
## Current status — H06/H08 hardware results and intermittent startup encoder issue (2026-12-12)

Working branch dev2. Owner supplied all 16 checklist results as PASS:

- PASS: Calibration retained after firmware update
- PASS: Keypad opens for all three parameters
- PASS: Valid numerical entries applied correctly
- PASS: Invalid values and excessive precision rejected
- PASS: DEL and decimal keys work correctly
- PASS: CANCEL discards changes
- PASS: SUP button cancels keypad
- PASS: Parameter lock accessible through touch and WIDTH button
- PASS: All encoder adjustments blocked while locked
- PASS: Keypad editing blocked while locked
- PASS: Page navigation remains available while locked
- PASS: Cancelling unlock retains lock
- PASS: Confirming unlock restores normal editing
- PASS: Reset clears lock but retains calibration
- PASS: USB, measurements and RX status work normally
- PASS: No leftover graphics, freezes or excessive redraw delays

Owner added: reset clears lock, retains calibration, but does not retain last setpoints; following one reset it took over five attempts to edit setpoints using an encoder push button; another reset restored normal UI operation. H06/H08 functional checks accepted within reported scope, but intermittent post-reset encoder availability remains open and must not be treated as a clean startup regression pass. Exact affected channels, ADC values, timing, reset method, flashed SHA, local build size, test duration and HV conditions not supplied. H28 calibration reflash retention reconfirmed. No physical erase rollover or ECC fault tests reported.

Setpoint reset behavior is intentional current design, not a persistence fault: HMI_PARAMETERS_INITIAL restores WIDTH 20 us, FREQUENCY 1.00 Hz, SUPPLY 600 V; lock defaults OFF; only touch calibration persists. H26 manual recall presets remains planned; no automatic restoration/transmission of prior operating settings without an explicit reviewed startup policy, particularly since main firmware starts without an independent output interlock. Owner observation recorded, not an explicit request to change this behavior.

Inspection of hmi.c found global home_armed requires all three ADC encoder bins to be 7 simultaneously and all button debouncers idle before any HOME edit can occur. This can couple one non-idle encoder to unrelated channels; plausible contributor to startup symptom, not proven root cause. Investigate per-channel release/rearm without weakening locked/off-page gating or accepting a held button across page changes, and preserve ADC thresholds until measured evidence. If issue persists, inspect raw ADC and bin readings at startup before modifying thresholds.

Unchanged build baseline 4166b54c896690e238e3f43d698ee0438191c5c0, CI 49016750411, FLASH 49,848/63,488 B, 13,640 B free, reserved 2,048 B, SRAM 19,328/32,768 B, zero warnings/artifacts. Documentation-only acceptance. H11 automatic unit scaling remains next planned feature after startup reliability follow-up. Stage 3 open. S26 remains unresolved; HV isolated/discharged and verified safe for testing, no energized inter-board disconnects. No main changes.


### H53 startup encoder follow-up — 2026-12-12
## Current status — H53 startup encoder rearm and ADC diagnostics (2026-12-12)

Working branch dev2. H06/H08 owner 16/16 functional checks recorded in parent documentation commit 32f2de59dd23ba53577537d74c3af037b1a56c75, with post-reset encoder issue open. Owner subsequently reproduced nonresponsive encoder push buttons after another reset while touchscreen responded immediately. Exact affected channels, ADC values, duration and reset method not specified; not a global UI freeze by reported observation. Setpoint retention is not implemented by design; default requests and lock OFF after reset unchanged. H28 touchscreen calibration retention across reset/power-cycle/reflash hardware accepted.

Exact source candidate 9ddd15c242de99161c029f6b787a1d437c44b15e on dev2-check/encoder-rearm. Existing global home_armed depended on simultaneous bin 7 and released buttons across all three channels, an unnecessary coupling. Replace with independent per-channel bitmask; qualified released bins 4..7 accepted for rearm, only after processing scan events, so pending release cannot edit on same rearm scan. No threshold or direction pattern changes; clear partial decoder histories when edits disallowed/while pressed. Reset mask on page changes and lock transitions, keep lock/off-page and screen-ready gating; supply long navigation unaffected. This removes a plausible startup inhibit, not a proven explanation of observed hardware issue.

Also address ADC/DMA sampling ordering: explicitly allow 1 ms regulator settle before calibration (generated empty loop may be optimized away); clear ADC EOS/OVR at startup; disable channel 1 DMA interrupts (foreground polling), clear flags before enable. Foreground consumes complete three-channel scan only if ADC EOS and DMA TC1 and no TE1, memory barrier before copy, clear flags then launch next scan. ADC EOS alone did not guarantee final DMA write. No clock/sampling-time/threshold changes, no automatic peripheral recovery if scan stalls. ADC diagnostic in DIAG rows 8/9: ADC W/F/S: OK or STALE (no complete scan within 100 ms); raw ADC/bin fields WIDTH/FREQ/SUPPLY refreshed every 200 ms; stale retains last completed snapshot. Example 4095/7 4095/7 4095/7, released normally bins 4..7, pressed <=3. ADC OK means recent completed scans, not calibrated analogue input health. If symptom recurs, use touch to navigate DIAG without resetting, report status and all three ADC/bin fields at rest and while holding affected buttons ~1 s; test whether SUP long press navigates if practical. If stale, investigate ADC/DMA state rather than changing thresholds. If values respond but no edits, investigate gate/event path. Hardware behavior pending validation.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49018336993 SUCCESS exact candidate: native ASan/UBSan includes independent rearm with held/mid-detent channels, lock/page/readiness gating, qualified release after transition, existing tests. ARM GCC14.3.1 -Og/no LTO FLASH 50,312/63,488 B (79.25%, 13,176 free, +464 B), SRAM 19,344/32,768 B (59.03%, 13,424 free, +16 B), reserved 2,048 B page unchanged, no ELF overlap, zero compiler/linker warnings/artifacts, tracked-file check. Native tests validate pure logic, not physical ADC/DMA behavior. No binaries committed.

Next: owner pull/build/flash, with HV isolated/discharged and verified safe, repeat several resets, test all three buttons and rotations soon after HOME fully drawn, try independent channels while one held, check DIAG ADC and lock/keypad/navigation/calibration/USB regression. If problem repeats, collect DIAG details before resetting. H11 planned after startup issue resolved. Stage 3 open; S26 unresolved, no energized inter-board disconnect. No main-board changes.


### H53 startup retest — 2026-12-12
## Current status — H53 startup encoder follow-up accepted provisionally (2026-12-12)

Working branch dev2. Owner reports "I could not reproduce the issue with the latest firmware" following the independent encoder rearm and ADC/DMA completion correction. Treat the previously intermittent post-reset button nonresponse as provisionally resolved, not a proven root cause or exhaustive reliability validation. Exact flashed SHA, reset count/type, test duration, per-channel observations and HV conditions were not supplied. No new firmware changes. Retain DIAG ADC freshness/raw/bin diagnostics; if issue recurs, capture those readings before resetting, including released and held affected buttons. H53 startup follow-up no longer blocks Stage 3; other decoder improvements deferred. H06/H08 prior 16/16 functional checks accepted, H28 touch persistence including reflash accepted, UI layout accepted for now.

Source baseline remains 9ddd15c242de99161c029f6b787a1d437c44b15e, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49018336993, FLASH 50,312/63,488 B application (13,176 free), reserved 2,048 B calibration page, SRAM 19,344/32,768 B (13,424 free), zero compiler/linker warnings/artifacts. Documentation-only update; no rebuild or reflash needed. Setpoints still reset to original defaults and lock OFF by design; touch calibration persists.

Next planned Stage 3 implementation: H11 automatic unit scaling (width us/ms, power W/kW), preserve exact requested integer values, digit-selection alignment and editing behavior, keypad validation, wire units and protocol. H09/H10 targeted width-limit check not separately reported; retain in remaining validation. No automatic setpoint restoration. Stage 3 remains open. S26 unresolved; test with HV isolated/discharged and verified safe; no energized inter-board disconnect. No main-board changes.


### H11 implementation — 2026-12-12
## Current status — H11 automatic unit scaling implemented (2026-12-12)

Working branch dev2. Owner approved proceeding with H11 after provisional acceptance of startup encoder fix. Exact source candidate 10c2811f43f3cb0314af714a509610450a731869 on dev2-check/auto-units based on a52aae5758a7fe910ffd4815be257573d414f460. Automatic WIDTH on HOME/MEAS and EST WIDTH on HOME: integer us below 1000 us; ms with three decimal places at or above 1000 us. Valid POWER on MEAS: integer W below 1000 W; kW with three decimal places at or above 1000 W. Invalid/stale power shows ---- W rather than scaled stale value. Existing power clipping at 9999 W remains (H21 later); no new raw telemetry behavior. Frequency Hz and voltage V unchanged. All values remain integer wire units, no floating point or rounding. Right edge, two-character units field and suppressed leading zeros retained.

HOME WIDTH unit latched on first active digit selection and retained while selection active, including threshold crossings in either direction. Six digit indexes still correspond to powers of ten in us; underline accounts for decimal point only in ms. On timeout (existing 60 s), clear/page change/lock or successful direct set, unit auto-selects again. EST WIDTH scales independently (and remains an estimate, not applied acknowledgement); MEAS width auto-selects independently. Keypad captures HOME width unit at opening (including active encoder selection); fixed until exit. us mode integer 10..800000, disabled decimal key; ms mode 0.010..800.000, up to three fractional digits; both access full range and preserve original validation/explicit APPLY/CANCEL. Frequency and supply keypad unchanged. Byte-indexed font slot 0xB5 repurposed for micro glyph (previous bitmap was not µ); no font storage increase, no UTF-8 in TFT strings. Actual glyph legibility pending hardware. No changes to UART/USB/status/LED, lock, calibration record/reserved page, ADC acquisition, main-board or startup defaults. No additional flash writes.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49019450054 SUCCESS exact candidate: native ASan/UBSan covers width/power 999/1000 boundary, exact formatting, max power, stale display format, latched unit across both directions and timeout/clear, underline positions, keypad opening with latched unit, full range in either mode, invalid entry and lock regression. Full ARM GCC14.3.1 -Og/no LTO FLASH 50,752/63,488 B (79.94%, 12,736 free, +440 B), SRAM 19,352/32,768 B (59.06%, 13,416 free, +8 B), 2,048 B reserved calibration unchanged, no ELF overlap, zero compiler/linker warnings/artifacts, tracked-file check. No generated binaries. Actual rendering and input behavior pending bench.

Next: owner pull/build/flash, with HV isolated/discharged and verified safe, confirm default 20 us, glyph, width 999/1000 and exact integer keypad entries in both units, encoder crossing both ways with fixed unit/underline and reformat after clear/page change, cancellation and lock, calibration retained, MEAS power scaling if safe simulated telemetry available. Targeted H09/H10 estimate warning test still pending: requested 8 ms, 100 Hz -> EST WIDTH 5.000 ms, warning, requested USB value unchanged; use isolated low-voltage setup, restore normal test settings. Do not energize HV solely to exercise power display. H53 provisional startup resolution retained; if recurs collect DIAG before reset. H11 is final planned Stage 3 implementation, stage open until bench acceptance and outstanding targeted checks reviewed. S26 unresolved, no energized inter-board disconnect. No main changes.


### Stage 3 hardware acceptance — 2026-12-12
## Current status — Stage 3 hardware acceptance (2026-12-12)

Working branch dev2. Owner submitted H11 and remaining Stage 3 hardware results, all 14 marked PASS:

- PASS: Default WIDTH displays 20 µs
- PASS: Microsecond symbol is displayed correctly
- PASS: WIDTH scales correctly between µs and ms
- PASS: Encoder digit alignment and selection remain correct
- PASS: Units remain fixed during encoder adjustment
- PASS: Units rescale after selection is cleared
- PASS: Keypad works correctly in both µs and ms modes
- PASS: EST WIDTH scales correctly
- PASS: POWER scales correctly between W and kW (if suitable telemetry is available)
- PASS: Parameter lock remains functional
- PASS: Calibration retained after reflashing
- PASS: No recurrence of encoder startup issue
- PASS: No display corruption or other regressions
- PASS: At 100 Hz and requested 8 ms, EST WIDTH displays 5.000 ms and limitation warning

H11 automatic units accepted within reported scope, including µ glyph, latched editing units and keypad operation. POWER item recorded as submitted PASS with its conditional qualifier; specific telemetry values/source and test conditions not supplied. H09/H10 requested/estimated width display and limit warning hardware accepted at the reported example; not confirmation of physical pulse duration, main-board acknowledgement, or a separate USB comparison of requested value. H05/H06/H08 previously accepted; H28 touch persistence including reflash accepted, encoder portion later. H53 startup issue remains provisionally resolved (no recurrence reported again), root cause not conclusively isolated. No exact flashed SHA, local build size, test duration, number of resets, or HV conditions supplied.

Stage 3 accepted at planned functional scope; H07 encoder acceleration deferred by prior agreement. Stage 4 ready for owner direction, not started. Remaining limitations include untested physical flash rollover/interrupted-write/ECC fault injection and previously documented safety/system issues. S26 remains unresolved; isolate/discharge HV and verify safe for bench testing; no energized inter-board disconnect. No safety certification or new main-board behavior implied.

Separate development-tool issue reported by owner: intermittent STM32CubeIDE debug launch fails at GDB load of Debug/StrobeHMI.elf with "Error finishing flash operation"; worsened recently, several retries eventually succeed. Debugger screenshot shows local ST-LINK GDB server, SWD 1000 kHz requested, access port 0 Cortex-M4, connect under reset, debug in low power modes enabled, watchdog suspension no configuration. Failure stage/root cause not established; collect complete failed console output, programmer log if available and Startup tab configuration before changing settings. No firmware/programmer configuration changes or mass erase/option-byte changes made for this investigation. Preserve calibration page. Keep this issue open independently of Stage 3 functional acceptance.

Unchanged validated source baseline 10c2811f43f3cb0314af714a509610450a731869, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49019450054, FLASH 50,752/63,488 B application (79.94%, 12,736 free), reserved calibration 2,048 B, SRAM 19,352/32,768 B (59.06%, 13,416 free), zero compiler/linker warnings/artifacts. This is a documentation-only update: no rebuild/reflash required, no firmware, wire protocol, calibration format or main-board changes.


### Stage 4 prerequisite — coordinated interface freeze
## Current status — coordinated interface-first programme (2026-12-12)

Stage 3 remains accepted at 4837c39148b53845b84743ee34a839e03cbfef81. Owner authorises inter-board protocol redesign to facilitate future HMI features and minimise main-board reflashes. Main source repo FLRHW/Strobe_main_source/dev2 created from existing dev 7e4186e162bf811e9f2bf33d26a0fe06d4d7cd5f; initial documentation head e777fd5ed876a42b68978c768fe34d7b38be5bfc. Canonical draft [INTERFACE_PLAN.md](https://github.com/FLRHW/Strobe_main_source/blob/dev2/docs/INTERFACE_PLAN.md), plus main PROJECT_HANDOVER, SESSION_STATE and FEATURE_BACKLOG (M01–M21).

Owner clarified that the intermediate main build MUST retain existing physical output control and genuine measurement functionality, even when additional telemetry fields are synthetic. This supersedes any earlier proposal to replace the operational main with an output-disabled simulator. Use per-field provenance and capability flags to distinguish genuine, estimated, simulated, unavailable/stale data. Synthetic data must never overwrite genuine measurements, feed physical control/protection, falsely acknowledge physical actions or masquerade as real fault/output state. Mark simulated fields in UI and USB/history; exclude them from real statistics/lifetime counts and safety decisions. Separate host simulator for deterministic edge/fault/control-state scenarios; optional output-disabled bench simulator only as a separate tool. Production removes dummy sources.

Next: agree complete versioned wire contract (including future features, validity, units, transaction/ack/capabilities, state, framing/CRC, sessions and link semantics), establish main target build gate and source hygiene, implement/test both codecs with host conformance, migrate intermediate operational main and HMI together and verify retained behavior in isolated low-voltage bench tests, then freeze interface. HMI Stage 4A–4E continues after interface freeze; finalise main real features/protection after HMI complete. Target two planned main flashes (intermediate and final), not guarantee. No arbitrary new frames to legacy main, no silent safety-relevant changes; S26, legacy automatic start/link-loss and ADC1 mismatch remain open. HV isolated/discharged and verified safe for development tests; no energized cable disconnect. Main owns actual control/protection. No automatic setpoint restore or new remote arm/configuration without reviewed policy.

No source, protocol, hardware or build configuration changed in this planning update. HMI source baseline 10c2811f43f3cb0314af714a509610450a731869, CI 49019450054, application FLASH 50,752/63,488 B (12,736 free), SRAM 19,352/32,768 B, 2 KiB calibration page retained. Main memory baseline not newly measured. Both original main/dev branches unchanged. Exact native tests and ARM compile/link/size on both candidates before integration; no generated binaries uploaded or committed. No rebuild/reflash needed. Intermittent ST-LINK programming issue remains separate.

Proposed Stage 4 order after interface freeze: 4A H21–H24 integrity/diagnostics; 4B H31/H33 USB; 4C font storage optimisation as needed; 4D H16–H19 history/graphs/statistics; 4E H25–H27 preferences/presets; final regression and review of deferred H28 encoder/H32 USB configuration. Exact priorities subject to interface requirements review.

## Approved compact protocol direction and hardware UART review (2026-12-12)

Owner accepts the compact protocol proposals: four fixed message families (settings request, telemetry, diagnostics, reserved future control), no automatic version negotiation or multi-version compatibility stack; use format/type identifier changed for incompatible layouts, explicit coordinated firmware pairing. Firmware version and limited (proposed 16-bit) optional control capability bits in slow diagnostics, no complex discovery. Retain packet sequence, timestamps, measurement generation/event counter, validity and per-field provenance, requested/accepted/configured settings and request ID, output status, fault flags and pulse counter. Unknown actual controls/status unavailable; synthetic fields never feed real control/protection. Include existing six measurements plus provision for off-pulse collector peak, actual supply input/output voltage/current and actual measured width/frequency; derive BUS-BRES, statistics and power from appropriate genuine inputs where semantics permit, defer optical/temperature/waveform data and reserve IDs rather than implementing speculative parsers. No dummy overwrite of genuine values. Exact field widths/units, format IDs, framing/CRC parameters, reset/session semantics, transaction state and full packet sizes still to be specified; earlier 65-byte telemetry budget illustrative, not a frozen layout. Proposed CRC16, 115200 baud 8N1, 20 Hz telemetry, 10 Hz request/heartbeat, 1 Hz diagnostics; consider higher rates only with demonstrated need, measured CPU/RAM and link reliability. Separate sample generation from packet cadence; display up to 10 Hz, history/graph 2–5 Hz as initial proposals, USB up to telemetry rate. No live protocol change yet.

Owner notes 20 cm flat cable and isolation. Read-only schematic/BOM review: Strobe_main hardware main 6e4a8249ee9d539d80dabb26309ed2f584312691, dev2 1eb8e7560326436cefbc5d237468b9c14c9573ed, Optical_isolation.kicad_sch; main BOM identifies U81 TI ISO6741DWR (capacitive 3/1 digital isolator, not phototransistor optocoupler); UART LV_TX->HV_RX via R91/R90 0R, HV_TX->LV_RX via R96/R97 0R, separate SH3/SH0 and SL3/GND domains, C82/C83 100n local decoupling; U80 ISO1541 is SWD, not UART. HMI hardware main 3300193d58462528d8591c5fdaa23342084b84a2 HMI.kicad_sch J701, main Block Diagram.kicad_sch J2. HMI cable UART TX pin7 and RX pin9, GND pin5; main corresponding J2 pins7/9 connect LV side. Verify fitted parts/revisions and actual cable orientation/continuity if different. TI product https://www.ti.com/product/ISO6741/part-details/ISO6741DWR specifies 50 Mbps max, typical 11 ns propagation delay, default high variant (not F). 115200 bit 8.68 us, 434x below isolator rated signaling rate; 115200 reasonable initial design target, not whole-link qualification. Fast edges, cable return/EMI, supply/reset behaviour, receive DMA/overrun and CRC/sequence error counts still require bench validation. Do not bridge isolation with grounded scope probes or energized cable disconnection; test with HV isolated/discharged verified safe, independent inhibit. No hardware changes.

Intermediate main retains existing physical output and genuine measurement functionality as explicitly required; production features later. Exact target build/size and native tests both boards before runtime integration, no generated binaries/artifacts. HMI baseline 50,752/63,488 B app flash, 19,352/32,768 B SRAM; font reduction potential ~7,360 B before mapping overhead, not measured. Main build baseline still pending. This is a documentation-only decision record; next draft exact field table/frame contract and offline conformance/host test design, then build infrastructure. No reflash needed.

## Current status — compact UART draft A (2026-12-12)

Exact proposed layouts in [PROTOCOL_DRAFT.md](https://github.com/FLRHW/Strobe_main_source/blob/dbc367e820e4092c7c91b8872aeb755be491ba09/docs/PROTOCOL_DRAFT.md). Draft only, not frozen/implemented. 115200 8N1, 12 B common header (format ID, length, seq16, uptime32, boot token32), COBS delimiter 0, CRC16/CCITT-FALSE, bounded 128 B wire buffer. SETTINGS 16 B payload/32 B wire at 10 Hz; TELEMETRY 110 B payload/126 B wire at 20 Hz; DIAGNOSTICS 40 B payload/56 B wire at 1 Hz both directions; CONTROL_RESERVED 12 B payload/28 B wire not transmitted or dispatched. Main TX 2576 B/s (22.36%), HMI TX 376 B/s (3.26%); earlier 65 B example superseded by 13 fixed measurement fields, explicit provenance, two acquisition groups and request correlation. Existing defaults/ranges and physical functionality retained; malformed tuple rejection instead of clipping and duplicate heartbeat idempotency proposed, review timing behavior before code. HMI sends settings only after fresh compatible main telemetry with nonzero boot tokens; STM32G431K8 hardware RNG documented by ST, bounded implementation/tests pending; token failure diagnostic-only, no automatic actuation change. No negotiation, parallel legacy parser or real new control actions. Fixed-point mV/mA/mW/mJ or us/cHz; existing integer measurements scaled without claiming finer precision. Separate valid/simulated/estimated masks, pulse/supply generation/timestamps and synthetic generation, pulse counter counts completed drive pulses not optical flashes. Actual control/fault state never faked in operational intermediate. First CRC/COBS settings vector generated, native conformance tests pending. Review draft decisions including supply sample freshness, session tests and request timing; no firmware change, build or flash. Main size baseline pending; HMI baseline unchanged. Next agree draft, establish main independent build and source hygiene, then paired codec/test implementation. S26 and legacy automatic startup/link-loss remain open; HV isolated/discharged verified safe, no energized disconnect.

## Current status — paired protocol A drafts compiled (2026-12-12)

Owner directed independent main ARM build/testing infrastructure, draft firmware for both boards, actual memory checks, font reduction only if limits exceeded, then cut less important features only if necessary, without further confirmation. Main dev2 documentation head bd7d1bc8719fd800941afc8d89f0f64cd1007629; exact source main 28f9dccf64bde15e3a86a98d6ffb8e5ed975fff6, HMI a65b32e0a554dd79482d6999a8ae4a312deafd12. Both native ASan/UBSan and complete ARM GCC14.3.1 links passed: main https://github.com/FLRHW/Strobe_main_source/actions/runs/49030038517, HMI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49029758401, zero warnings/artifacts. Main retains inherited Debug -O0, baseline 15,224 B flash/1,696 B SRAM (49030027687), draft 19,964/65,536 B flash (30.46%, 45,572 free, +4,740), 3,584/32,768 B SRAM (10.94%, 29,184 free). HMI -Og/no LTO unchanged, baseline 50,752 B flash/19,352 B SRAM, draft 52,744/63,488 B flash (83.08%, 10,744 free, +1,992), 20,336/32,768 B SRAM (62.06%, 12,432 free, +984). HMI 2 KiB calibration page unchanged and no ELF load overlap. No font reduction or protocol cuts required. Static RAM includes reservations, not measured peak stack. Main build gate established, 92 generated Debug files removed, no history rewrite, both original main/dev branches unchanged.

Canonical [PROTOCOL_DRAFT.md](https://github.com/FLRHW/Strobe_main_source/blob/bd7d1bc8719fd800941afc8d89f0f64cd1007629/docs/PROTOCOL_DRAFT.md); exact shared codec/transport/test blobs match both repos. Native shared CRC/golden SETTINGS/roundtrip/malformed/oversize/gap/recovery/10k deterministic fuzz/sequence/wrap/mask tests, main pure transaction tests (valid/invalid/duplicate/pending/configured/limited/session), existing HMI regressions and raw/provenance adapter passed. Physical interoperability and full host simulator not yet tested. UART1 115200 8N1, fixed 32/126/56 B wire settings/telemetry/diagnostics, COBS+CRC16, shared 512-byte ring with 16-bit per-byte timestamp, normal one-byte DMA rearm and bounded foreground budget (main16, HMI128). Actual ISR/overrun timing at 86.8 us/byte must be checked. Hardware RNG boot tokens bounded, failure zero, no SETTINGS with unknown token, HMI no TX including DIAG before compatible telemetry. Main rejects invalid tuples and does not restage unchanged heartbeats, preserves existing timer logic and six measurement calculations, removes unconfigured ADC1 path, ADC2 EOS+DMA TC gating and settle, reports configured rather than measured settings. Main communication init precedes original timer start, prioritises acquisition, telemetry/DIAG TX deferred during pulse/post-pulse (nominal 20 Hz/1 Hz, actual cadence/jitter needs measurement). Existing physical timing/measurements not yet validated; PL1 loop-count timing sensitive. Seven supplemental measurements synthetic ramp fields only with validity+SIM flags, separate generation; never overwrite genuine values/control. Actual output/fault/pulse counter unavailable, capability mask zero, version draft 2.0.0, reset cause unavailable, no active CONTROL commands. No new physical safety shutdown; automatic startup/link-loss limitations/S26 remain open.

HMI retains Stage 3 UI/keypad/lock/calibration and HMI1 USB read-only command/field order/units. Genuine existing six values converted to legacy display-limited integer values; full raw 110-byte snapshot and provenance retained for Stage 4. DIAG/HMI1 frame count now 126 or 0 stale, no legacy runtime transport; pure old test helpers retained. Synthetic fields not displayed/exported yet; future Stage 4 must label provenance. Stale/loss invalidates snapshot. Main diagnostics cached for future UI. No graphs/new USB commands/production control implemented. No hardware flash performed. Paired drafts on dev2, not frozen, do not mix new/legacy firmware on operating equipment. With HV isolated/discharged and verified safe, independent physical inhibit, verify UART errors/boot tokens/reset/reconnect, known request/ACK, invalid/duplicate via isolated host fixture, actual PA11 timing/measurement regression, actual cadence incl long pulses, UI/USB/calibration, dummy provenance. No energized cable disconnect or bridging isolation with grounded scope probes. Host simulator/full hardware conformance pending; only then freeze interface and resume HMI Stage 4. Intermittent ST-LINK programming issue separate. No binaries uploaded/committed.


## 2026-12-13 — capacitance candidate implementation (pending CI)
Owner sets 1–60000 uF inclusive. Draft B shared codec IDs 0x35 SETTINGS (18 B payload/34 B wire), 0x36 TELEMETRY (110 B payload/126 B wire). HMI SET row CAP REQ opens integer keypad, honors lock, APPLY/CANCEL return to SET; CAP MAIN/ACK shows received main configuration and match, blank if stale. Capacitance sent in settings tuple; changes increment request ID; initial HMI-only reboot adopts main capacitance before TX, both reset default 400 uF; HMI edit before link takes priority. Bit7 accepted from HMI, not physical verification or independent proof of user selection. No sample capacitance field. HMI retains raw telemetry, explicit display overrange for power/energy; legacy HMI1 clipped units unchanged. Persistence deferred, no new protection/output behaviour. Pending native and ARM CI and isolated hardware acceptance; do not mix protocol versions. No generated binaries.


## 2026-12-13 — HMI-only receive diagnostics candidate (pending CI)
Four DIAG subpages, tap second row or short SUP to cycle: overview (local and latest fresh main uptime in seconds, loss callbacks, timeouts, peer token changes, accepted telemetry frames with BUS/IPEAK invalid, existing encoder ADC diagnostics); HMI UART (ORE/FE/NE/PE, RX/TX DMA TE, ring full, aggregate loss events); HMI frames (accepted, CRC, frame, type/len, loss events, observed seq gaps, duplicate/order, timeout); main link (same eight cached transmitted counters, unavailable if stale/no current main DIAG). Main uptime already in every frame header; display latest telemetry uptime, not extrapolated; both uint32 ms counters wrap ~49.7 days. Peer changes not proof of hardware reset; count after first known/unknown token observation including transition to/from zero. Invalid B/I counts frames not pulses, including startup. Error flag categories may overlap; counters since HMI boot, no persistent logging. Main DIAG cache age <3s and recent telemetry required. Preserve existing validity/loss behaviour; no baud, RX rearm, priorities, protocol or main source change. HMI transport header intentionally differs only for instrumentation; shared codec unchanged. No USB protocol change, existing ADC view retained. Native tests expanded for peer, validity, freshness and navigation; exact ARM CI and hardware rendering/diagnostic validation pending. No generated binaries.


## 2026-12-13 — owner-approved HMI receive recovery candidate (pending CI)
HMI-only change: after isolated transport loss (UART NE/FE/ORE/PE, DMA TE or ring full) keep last accepted measurement snapshot within original 1000 ms telemetry deadline, no freshness extension on error; RX RECOVERING yellow while recovering, existing counters retained, parser drops damaged data and resyncs at delimiter. Outgoing settings and diagnostics remain paused after transport loss until next valid telemetry (no change to main safety policy). Preserve last accepted sequence across soft loss; timeout resets sequence acceptance as before. Valid new frame replaces prior snapshot including explicit invalid bits; peer token change immediately invalidates old session snapshot even when recovering. CRC/framing failures are discarded and separately counted as before. No extrapolation or fabricated measurements; HMI1 format unchanged, retains snapshot while fresh, NA after timeout. Startup disables USART before blocking LCD/touch init, enables DMA/USART just before first poll, clears pre-init UART flags/data and discards until delimiter; no merely resetting diagnostic counters. First complete frame may be intentionally skipped to align. Native tests add soft/repeated loss freshness, recovery, immediate peer invalidation, explicit invalid bits, USB output, timeout rollover, unaligned startup/corrupt frame recovery. No changes to baud, wire format, main source, physical control/protection, ISR priorities or per-byte rearm. Root cause of physical NE not established; hardware validation pending. No generated binaries.
