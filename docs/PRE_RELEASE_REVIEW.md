# E32 paired firmware pre-release review — 2026-12-28

## Scope and baseline

Review performed on E32 HMI 2.1.16 / Main 2.0.12, MAIN CAPS 00FFH. Exact source commits HMI 7366e9b4fc3c71d6b80e1a06feb805353be7d26c / Main 3162fdecf6a06cc946172a128275b8020140d509, subsequent docs-only heads HMI 8b01e82b76858fd7965cd1633c2b1babdbf70db7 / Main c72b1897307512d62588e313dfe3d963b51b0f34. The workspace was a partial source snapshot; key active files compared by blob SHA to those heads (Main main.c, e17_measure.h, e29_collector.h, e25_limits.h, linker; HMI main.c, hmi_screen.c, supervisor and .cproject). Both interrupt source files, both target build scripts, Main project config and current HMI USB parser were read from remote, not assumed from the snapshot. Review is focused, not a complete formal verification or PCB safety audit. No firmware/source/build changes, no new firmware tag, no target variant or hardware run during review.

E32 Tests A/B/C passed. Test B report e24-run-20261228-191844.json: 24378 equal final pulses/rises/falls, fault 0, no new observed communication or USB/transport errors, final inhibited. Peak Main block 66788/76800 cycles (86.96%, 10012 cycles headroom). C1/C2 displayed measured energy/power stable at zero; NEXT E mostly 0 at 5 Hz and mostly unavailable at 200 Hz. C3 retained 1 ms width and frequency unavailable after disarm, repeatable. Low-voltage collector WARN/LIMIT/DISARM and intended insufficient-window behavior demonstrated on E30/E31; not HV qualification.

## Confirmed findings / proposed corrections

| ID | Priority | Finding | Next action |
|---|---|---|---|
| R01 | P0, before energized validation | Unexpected missed collector gating can be treated as deliberate no-window bypass | Distinguish configured insufficient window from runtime gate scheduling failure; preserve deliberate exception; unexpected invalid observation follows configured reaction and existing conservative DISARM. Add actual col_begin/col_complete tests. |
| R02 | P0, before energized validation | Processor stall is not covered by an independent output-disable path in the reviewed firmware | Review reset/inhibit hardware including documented pull-down requirement, independent maximum-on-time/inhibit and watchdog strategy. Validate reset/failure behavior with output independently inhibited and no HV. Existing fault handlers explicitly drive LAMP_EN low; do not claim a hard fault leaves it high. |
| R03 | P1, release scope | Local HMI range exceeds Main accepted range | Owner previously selected 299.99 Hz / 999.999 ms maxima. Main and codec remain limited to 200 Hz / 800 ms (10 us minimum, 0.05 Hz minimum, duty cap). Decide whether interim limits are the first release's explicit range or validate expanded range before accepting it. No expansion without timing/resource evidence. |
| R04 | P1 | LIMIT STATUS misidentifies missing limit report as no UART link | Render NO UART LINK for unavailable link, use LIMIT DATA INVALID (or existing suitable status) when only limits unknown/stale; preserve Main fault precedence and non-arm eligibility. |
| R05 | P1 | Partial calibration suppresses otherwise independently calibrated collector observations | Prepare voltage conversion by channel independently; keep lamp-integral validity dependent on all required channels; review policy/arming prerequisites separately, do not relax DISARM on missing data without approval. |
| R06 | P1 | Production build has not been validated by CI | Both build scripts hard-code DEBUG; HMI lease/auto-arm and injection debug features intentionally exist in Debug. Legacy USB BENCH PAUSE/RESUME/DISARM and SAVE CAP parsing persists without DEBUG; decide intended production USB command whitelist. Produce actual non-DEBUG target build with verified policy, repeat regression; keep bench tool separate. |
| R07 | P1 evidence gap | Main deadline and stack headroom not established at worst case | Add map and stack reporting, then measure runtime high-water and worst-case deadlines in logic-only validation; do not infer from link success. |
| R08 | P2 observation | NEXT E availability | Current report is sampled only off-pulse with no pending edges or active pulse processing; report cadence is 5 Hz, may phase-lock to regular 5/200 Hz pulses. Residual resets when strict energy validity fails, and prediction invalid if average residual > current bus. At zero these are plausible independent causes, not individually proven for C2. Add reason/age/pulse-ID instrumentation and deterministic tests. Any display caching must not become a protection input or mask stale/invalid values. |
| R09 | P1 evidence gap | Physical accuracy and protective behavior at nonzero signals remain unvalidated | Establish separate measurement accuracy/uncertainty, sampling and limits evidence; keep HV validation deferred until safety review. VCOL OFF is maximum sampled in 100 us off-window, not true peak detector; VCOL ON may remain unavailable after early cutoff. |
| R10 | P2 scope | Supply UART, lifetime totals and other deferred interfaces | See scope list below; reconcile with owner before labeling production release. |
| R11 | P1 evidence gap | Endurance/fault recovery | Existing supervisor records/retries, resets Main via single ST-LINK, continues profiles. Cannot independently reset completely hung HMI with this setup; record as blocked rather than pretend it recovers. E32 short worker only tested all thresholds OFF; full supervisor rehearsal on E32 and extended soak deferred. Include long-time counter wrap evidence and diagnostic checkpoints. |

### Source evidence and offline reproductions

- R01: Main Core/Src/main.c col_begin sets COL_NO_WINDOW before e29_window (Core/Inc/e29_collector.h). Even when nominal window is valid, tick >= high_arr-150 returns with COL_NO_WINDOW, not COL_INVALID. The latter is distinguishable in col_complete/e29_observation: DISARM stops on COL_INVALID, intended COL_NO_WINDOW permits output. Extracted unchanged actual col_begin into native register mock and used blank_us=100, high_arr=e29_gate_tick(100)+200, timer CNT=0 then 51. First schedules gate and marks invalid until observation; second reports feasible=1, scheduled=0, result=3 (COL_NO_WINDOW). This is confirmed control-flow behavior, not a measured hardware failure frequency. Exact boundary and delayed compare cases must be separated from intentional user no-window exception; retain the existing behavior when configured pulse genuinely has no observation window.
- R02: Main Core/Src/main.c comm_service checks heartbeat in foreground; timer IRQ directly toggles LAMP_EN, and Error_Handler/stop_timers lower it. Actual Core/Src/stm32g4xx_it.c HardFault/MemManage/BusFault/UsageFault and non-ECC NMI paths explicitly lower LAMP_EN and loop. No IWDG/WWDG initialization/service found in reviewed application main/interrupt paths. This is not proof of option-byte settings or hardware reset behavior. Foreground hang with interrupts still active or total CPU lockup requires separate fail-safe strategy. Hardware LAMP_EN pull-down remains an earlier owner-approved PCB requirement, installation not verified. Neither the software ADC watchdog nor communications heartbeat is independent hardware safety certification.
- R03: HMI Core/Inc/hmi_parameters.h intentionally allows 29999 cHz/999999 us. Main Core/Inc/e03_sync.h sync_plan and both strobe_wire.h codec validators enforce 20000 cHz/800000 us. Native test confirmed sync_plan(20000,10) accepted, sync_plan(29999,10) and sync_plan(5,999999) rejected. All profiles in current automation use existing Main bounds. An expanded range needs a distinct review and workload validation, not just changing constants.
- R04: HMI Core/Src/hmi_screen.c row_for(HMI_LIMITS) uses only e25_fresh to determine NO UART LINK; this depends on separate limit status report age (2.5 s in main.c). Extended existing test_keypad_render.c in temporary host harness, rendered HMI_LIMITS row 1 with online telemetry and limit_online=false; actual string NO UART LINK. HOME already distinguishes fresh telemetry/status separately.
- R05: Main Core/Inc/e17_measure.h e17_prepare returns immediately unless mask==7. In a native test E13Config mask=4 with valid collector fit (e13_fit passed) resulted in voltage[1].n=0 and iv_scale.valid=0. Main col_ready requires voltage[1].n; pulse_finish also uses this conversion. This preserves conservative refusal to arm with selected unsupported protection but unnecessarily suppresses independent collector measurement; do not broaden arm eligibility just to make a display work.
- R06: Both scripts/check_firmware_build.py DEFINES includes -DDEBUG; independent CI builds are Debug. HMI Core/Src/main.c #ifdef DEBUG controls e22/e24 lease and auto-arm. Remote USB_Device/App/usbd_cdc_if.c e10_feed has DEBUG-only injection/lease parser, legacy names outside DEBUG. main.c ignores tokenless ARM/cal commands but processes SAVE CAP, BENCH PAUSE/RESUME and DISARM. Review production behavior explicitly. Current Debug is logic-only validation firmware.
- R08: Main e17_packet requires !outen, !pulse_active, edge_tail==edge_head and history_ready; due runs every SYNC_CLOCK/5. limit_next_energy is separately evaluated in work_block; display and live protection use different conversion paths. e17_predict rejects post>bus, proven with residual 1 dV / bus 0 dV; residual history reset on E32 uncertain measurement. No unwarranted assumption that C2 caused by one exact condition. Keep first-pulse policy and measured invalid-data DISARM decision unchanged.

### Re-run in this review (native, no hardware)

PASS Main test_e32_measure.c (strict validity, rollover/expiry and timing), test_e30_irq.py (actual IRQ WARN/LIMIT/DISARM and DMA candidate), test_e26.c (journal interruption/rollover and queues); HMI actual renderer regression, e24_overnight.py --self-test, test_e26_supervisor.py. Additional native probes above intentionally demonstrated existing behavior, not corrected behavior. Full earlier E32 CI target build passed; no local ARM toolchain available for new binary benchmark in this review.

## Size and scheduling review

| Board | Flash used / reserved region | Flash headroom | Link report RAM (includes reserved heap/stack) | RAM headroom |
|---|---|---|---|---|
| HMI | 61568 / 63488 B | 1920 B | 27948 / 32768 B | 4820 B |
| Main | 50268 / 53248 B | 2980 B | 30968 / 32768 B | 1800 B |

Flash excludes persistent pages. Main linker already reserves 512 B heap and 1024 B stack; 1800 B margin beyond reserved areas is not a measured stack figure. E32 Main maximum processing block 66788 cycles of 76800; approximately 66.75 us margin at configured 150 MHz. This was with limits OFF, not a worst-case proof; nonzero sample conversion, enabled protections, capture/USB traffic, extreme timing and IRQ phasing merit coverage. Main captures at 500 kscan/s (three rank samples) and sends a 10 kscan/s waveform. Preserve acquisition/edge semantics, flash partitions, and current protocol while optimizing.

Recommended measured sequence (not yet implemented):
1. Add CI summaries for largest linked symbols, RAM allocations, .su stack frames and call/IRQ nesting risks (scripts already compile -fstack-usage); no large retained artifacts. Measure runtime high-water in appropriate logic-only candidate.
2. Compare Main Debug current mixed O0/Os/O2 with -Os for remaining cold paths while retaining explicit hot-path optimizations. Compare map, target tests, disassembly and measured hardware deadlines before adopting. Avoid global compiler/LTO changes on validated candidate; size benefit not yet measured.
3. HMI already -Os; examine linked fonts/formatting, duplicated active/legacy routines and Debug-only code before optimizing. Do not assume deleting unreferenced code saves flash (linker GC active). Non-debug release build expected to eliminate debug functionality but size gain not yet measured.
4. Review queue and LUT RAM using actual peak measurements; don't reduce buffer sizes or acquisition rate simply to reduce static footprint. Add memory/link checks and regression thresholds once evidence supports them.

## Pre-release checklist

### Confirmed for E32 logic-only development
- [x] Paired firmware and caps match; all native CI regressions and target Debug links pass.
- [x] UI keypad, SET navigation, display and link loss wording; calibration/cap/limit persistence accepted.
- [x] Main automatic journal rollover previously tested offline and hardware page transition observed in E28; E32 settings retained.
- [x] Short 1 Hz/400 ms, 200 Hz/2 ms and 200 Hz/10 us worker regression with thresholds OFF; no new link errors, output inhibited after test.
- [x] C1/C2 measured energy/power stability and C3 width/frequency retention.
- [x] Prior low-voltage collector reaction functional checks E30/E31; intended blanking no-window allowed; previous link loss, deliberate rearm, USB lease expiry and recovery tests, not every fault repeated on current pair.

### Required before energized validation / release decision
- [ ] R01 distinguish unintended missing collector gate; offline test actual gating and policy paths, low-voltage regression for all three reactions and intended no-window.
- [ ] R02 confirm independent output inhibit/reset behavior, documented pull-down, watchdog design/fault response and reset defaults. Review separately with hardware owner; no energized fault injection.
- [ ] Verify requested timing range matches documented first release (R03); do not expand Main bounds based on HMI acceptance alone.
- [ ] R04 missing-limit status distinct from link failure, without permissive UI arming.
- [ ] R05 independent calibration visibility; approved arming prerequisites and explicit no-data policies.
- [ ] Prepare production non-DEBUG target profile, verify Debug-only USB control/injection excluded and approve production USB command whitelist; record separate build, memory/stack, versions and test evidence.
- [ ] Worst-case processing budget, runtime stack, counter wrap and high traffic with protections enabled, low-voltage/isolated stimuli or offline replay as appropriate.
- [ ] Separate owner-approved HV validation plan: independent measurement reference/uncertainty, BUS residual and peak current, capacitor energy vs lamp integral, rolling power and NEXT E, sampled VCOL ON/OFF vs suitable scope evidence. Test protection acceptance only under separately agreed conditions. First pulse without prediction permitted by design; measured invalid data under enabled DISARM trips once observation required; power only measured rolling, no predictive power. No guarantee of true turn-off peak or first-pulse protection.
- [ ] Record any intentional release limitations and provide reminders outside production UI; no temporary warning text solely for development.
- [ ] Decide final endurance acceptance before release; overnight not requested now. Logic-only supervisor with Main ST-LINK and no automatic restart without fresh verification; HMI hard hang cannot be reset automatically with current single-link setup. Ensure diagnostic/retry paths and counter wrap across long run; retain results even on failure. Avoid HMI-only power cycle tests unless specifically needed.
- [ ] GUI protocol compatibility and production packaging as separate work; distinguish measured/simulated/unsupported fields. User wants GUI layout updates in backlog.

### Functions outside current firmware development / ownership decisions
- Physical adjustable HV supply UART/control and supply-side telemetry not implemented; Main leaves supply PA2/PA3 analog and carries supply request as metadata. Earlier handover states future adjustable supply is outside this development phase; user must choose release scope. Never treat configured value as actual supply voltage or automatically apply HV for calibration.
- Persistent lifetime pulse/energy totals deferred; existing pulse count is session/boot scoped. If desired specify checkpointing and endurance separately from settings journal.
- External trigger, optical/misfire sensing, temperature, exact true collector stress peak, GUI updates and explicit production USB authority remain deferred or not validated. Do not silently implement or label as complete.

## Suggested E33 scope (requires owner authorization)

First address R01 and R04, investigate R05 display/validity without changing protection policy; add offline tests and build/stack summaries, document production Debug separation. Plan R02 independently with hardware owner rather than claiming a firmware-only fix. Do not extend operating range, alter collector no-window policy, alter first-pulse or invalid-data protection behavior, run HV or schedule overnight until agreed. E32 remains the validated logic-only baseline.
