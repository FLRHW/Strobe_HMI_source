# Session state — Strobe HMI

## Current status — approved compact protocol direction and hardware UART review (2026-12-12)

Owner accepts the compact protocol proposals: four fixed message families (settings request, telemetry, diagnostics, reserved future control), no automatic version negotiation or multi-version compatibility stack; use format/type identifier changed for incompatible layouts, explicit coordinated firmware pairing. Firmware version and limited (proposed 16-bit) optional control capability bits in slow diagnostics, no complex discovery. Retain packet sequence, timestamps, measurement generation/event counter, validity and per-field provenance, requested/accepted/configured settings and request ID, output status, fault flags and pulse counter. Unknown actual controls/status unavailable; synthetic fields never feed real control/protection. Include existing six measurements plus provision for off-pulse collector peak, actual supply input/output voltage/current and actual measured width/frequency; derive BUS-BRES, statistics and power from appropriate genuine inputs where semantics permit, defer optical/temperature/waveform data and reserve IDs rather than implementing speculative parsers. No dummy overwrite of genuine values. Exact field widths/units, format IDs, framing/CRC parameters, reset/session semantics, transaction state and full packet sizes still to be specified; earlier 65-byte telemetry budget illustrative, not a frozen layout. Proposed CRC16, 115200 baud 8N1, 20 Hz telemetry, 10 Hz request/heartbeat, 1 Hz diagnostics; consider higher rates only with demonstrated need, measured CPU/RAM and link reliability. Separate sample generation from packet cadence; display up to 10 Hz, history/graph 2–5 Hz as initial proposals, USB up to telemetry rate. No live protocol change yet.

Owner notes 20 cm flat cable and isolation. Read-only schematic/BOM review: Strobe_main hardware main 6e4a8249ee9d539d80dabb26309ed2f584312691, dev2 1eb8e7560326436cefbc5d237468b9c14c9573ed, Optical_isolation.kicad_sch; main BOM identifies U81 TI ISO6741DWR (capacitive 3/1 digital isolator, not phototransistor optocoupler); UART LV_TX->HV_RX via R91/R90 0R, HV_TX->LV_RX via R96/R97 0R, separate SH3/SH0 and SL3/GND domains, C82/C83 100n local decoupling; U80 ISO1541 is SWD, not UART. HMI hardware main 3300193d58462528d8591c5fdaa23342084b84a2 HMI.kicad_sch J701, main Block Diagram.kicad_sch J2. HMI cable UART TX pin7 and RX pin9, GND pin5; main corresponding J2 pins7/9 connect LV side. Verify fitted parts/revisions and actual cable orientation/continuity if different. TI product https://www.ti.com/product/ISO6741/part-details/ISO6741DWR specifies 50 Mbps max, typical 11 ns propagation delay, default high variant (not F). 115200 bit 8.68 us, 434x below isolator rated signaling rate; 115200 reasonable initial design target, not whole-link qualification. Fast edges, cable return/EMI, supply/reset behaviour, receive DMA/overrun and CRC/sequence error counts still require bench validation. Do not bridge isolation with grounded scope probes or energized cable disconnection; test with HV isolated/discharged verified safe, independent inhibit. No hardware changes.

Intermediate main retains existing physical output and genuine measurement functionality as explicitly required; production features later. Exact target build/size and native tests both boards before runtime integration, no generated binaries/artifacts. HMI baseline 50,752/63,488 B app flash, 19,352/32,768 B SRAM; font reduction potential ~7,360 B before mapping overhead, not measured. Main build baseline still pending. This is a documentation-only decision record; next draft exact field table/frame contract and offline conformance/host test design, then build infrastructure. No reflash needed.

---

## Previous status — coordinated interface-first programme (2026-12-12)

Stage 3 remains accepted at 4837c39148b53845b84743ee34a839e03cbfef81. Owner authorises inter-board protocol redesign to facilitate future HMI features and minimise main-board reflashes. Main source repo FLRHW/Strobe_main_source/dev2 created from existing dev 7e4186e162bf811e9f2bf33d26a0fe06d4d7cd5f; initial documentation head e777fd5ed876a42b68978c768fe34d7b38be5bfc. Canonical draft [INTERFACE_PLAN.md](https://github.com/FLRHW/Strobe_main_source/blob/dev2/docs/INTERFACE_PLAN.md), plus main PROJECT_HANDOVER, SESSION_STATE and FEATURE_BACKLOG (M01–M21).

Owner clarified that the intermediate main build MUST retain existing physical output control and genuine measurement functionality, even when additional telemetry fields are synthetic. This supersedes any earlier proposal to replace the operational main with an output-disabled simulator. Use per-field provenance and capability flags to distinguish genuine, estimated, simulated, unavailable/stale data. Synthetic data must never overwrite genuine measurements, feed physical control/protection, falsely acknowledge physical actions or masquerade as real fault/output state. Mark simulated fields in UI and USB/history; exclude them from real statistics/lifetime counts and safety decisions. Separate host simulator for deterministic edge/fault/control-state scenarios; optional output-disabled bench simulator only as a separate tool. Production removes dummy sources.

Next: agree complete versioned wire contract (including future features, validity, units, transaction/ack/capabilities, state, framing/CRC, sessions and link semantics), establish main target build gate and source hygiene, implement/test both codecs with host conformance, migrate intermediate operational main and HMI together and verify retained behavior in isolated low-voltage bench tests, then freeze interface. HMI Stage 4A–4E continues after interface freeze; finalise main real features/protection after HMI complete. Target two planned main flashes (intermediate and final), not guarantee. No arbitrary new frames to legacy main, no silent safety-relevant changes; S26, legacy automatic start/link-loss and ADC1 mismatch remain open. HV isolated/discharged and verified safe for development tests; no energized cable disconnect. Main owns actual control/protection. No automatic setpoint restore or new remote arm/configuration without reviewed policy.

No source, protocol, hardware or build configuration changed in this planning update. HMI source baseline 10c2811f43f3cb0314af714a509610450a731869, CI 49019450054, application FLASH 50,752/63,488 B (12,736 free), SRAM 19,352/32,768 B, 2 KiB calibration page retained. Main memory baseline not newly measured. Both original main/dev branches unchanged. Exact native tests and ARM compile/link/size on both candidates before integration; no generated binaries uploaded or committed. No rebuild/reflash needed. Intermittent ST-LINK programming issue remains separate.

---

## Previous status — Stage 3 hardware acceptance (2026-12-12)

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

---

## Previous status — H11 automatic unit scaling implemented (2026-12-12)

Working branch dev2. Owner approved proceeding with H11 after provisional acceptance of startup encoder fix. Exact source candidate 10c2811f43f3cb0314af714a509610450a731869 on dev2-check/auto-units based on a52aae5758a7fe910ffd4815be257573d414f460. Automatic WIDTH on HOME/MEAS and EST WIDTH on HOME: integer us below 1000 us; ms with three decimal places at or above 1000 us. Valid POWER on MEAS: integer W below 1000 W; kW with three decimal places at or above 1000 W. Invalid/stale power shows ---- W rather than scaled stale value. Existing power clipping at 9999 W remains (H21 later); no new raw telemetry behavior. Frequency Hz and voltage V unchanged. All values remain integer wire units, no floating point or rounding. Right edge, two-character units field and suppressed leading zeros retained.

HOME WIDTH unit latched on first active digit selection and retained while selection active, including threshold crossings in either direction. Six digit indexes still correspond to powers of ten in us; underline accounts for decimal point only in ms. On timeout (existing 60 s), clear/page change/lock or successful direct set, unit auto-selects again. EST WIDTH scales independently (and remains an estimate, not applied acknowledgement); MEAS width auto-selects independently. Keypad captures HOME width unit at opening (including active encoder selection); fixed until exit. us mode integer 10..800000, disabled decimal key; ms mode 0.010..800.000, up to three fractional digits; both access full range and preserve original validation/explicit APPLY/CANCEL. Frequency and supply keypad unchanged. Byte-indexed font slot 0xB5 repurposed for micro glyph (previous bitmap was not µ); no font storage increase, no UTF-8 in TFT strings. Actual glyph legibility pending hardware. No changes to UART/USB/status/LED, lock, calibration record/reserved page, ADC acquisition, main-board or startup defaults. No additional flash writes.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49019450054 SUCCESS exact candidate: native ASan/UBSan covers width/power 999/1000 boundary, exact formatting, max power, stale display format, latched unit across both directions and timeout/clear, underline positions, keypad opening with latched unit, full range in either mode, invalid entry and lock regression. Full ARM GCC14.3.1 -Og/no LTO FLASH 50,752/63,488 B (79.94%, 12,736 free, +440 B), SRAM 19,352/32,768 B (59.06%, 13,416 free, +8 B), 2,048 B reserved calibration unchanged, no ELF overlap, zero compiler/linker warnings/artifacts, tracked-file check. No generated binaries. Actual rendering and input behavior pending bench.

Next: owner pull/build/flash, with HV isolated/discharged and verified safe, confirm default 20 us, glyph, width 999/1000 and exact integer keypad entries in both units, encoder crossing both ways with fixed unit/underline and reformat after clear/page change, cancellation and lock, calibration retained, MEAS power scaling if safe simulated telemetry available. Targeted H09/H10 estimate warning test still pending: requested 8 ms, 100 Hz -> EST WIDTH 5.000 ms, warning, requested USB value unchanged; use isolated low-voltage setup, restore normal test settings. Do not energize HV solely to exercise power display. H53 provisional startup resolution retained; if recurs collect DIAG before reset. H11 is final planned Stage 3 implementation, stage open until bench acceptance and outstanding targeted checks reviewed. S26 unresolved, no energized inter-board disconnect. No main changes.

---

## Previous status — H53 startup encoder follow-up accepted provisionally (2026-12-12)

Working branch dev2. Owner reports "I could not reproduce the issue with the latest firmware" following the independent encoder rearm and ADC/DMA completion correction. Treat the previously intermittent post-reset button nonresponse as provisionally resolved, not a proven root cause or exhaustive reliability validation. Exact flashed SHA, reset count/type, test duration, per-channel observations and HV conditions were not supplied. No new firmware changes. Retain DIAG ADC freshness/raw/bin diagnostics; if issue recurs, capture those readings before resetting, including released and held affected buttons. H53 startup follow-up no longer blocks Stage 3; other decoder improvements deferred. H06/H08 prior 16/16 functional checks accepted, H28 touch persistence including reflash accepted, UI layout accepted for now.

Source baseline remains 9ddd15c242de99161c029f6b787a1d437c44b15e, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49018336993, FLASH 50,312/63,488 B application (13,176 free), reserved 2,048 B calibration page, SRAM 19,344/32,768 B (13,424 free), zero compiler/linker warnings/artifacts. Documentation-only update; no rebuild or reflash needed. Setpoints still reset to original defaults and lock OFF by design; touch calibration persists.

Next planned Stage 3 implementation: H11 automatic unit scaling (width us/ms, power W/kW), preserve exact requested integer values, digit-selection alignment and editing behavior, keypad validation, wire units and protocol. H09/H10 targeted width-limit check not separately reported; retain in remaining validation. No automatic setpoint restoration. Stage 3 remains open. S26 unresolved; test with HV isolated/discharged and verified safe; no energized inter-board disconnect. No main-board changes.

---

## Previous status — H53 startup encoder rearm and ADC diagnostics (2026-12-12)

Working branch dev2. H06/H08 owner 16/16 functional checks recorded in parent documentation commit 32f2de59dd23ba53577537d74c3af037b1a56c75, with post-reset encoder issue open. Owner subsequently reproduced nonresponsive encoder push buttons after another reset while touchscreen responded immediately. Exact affected channels, ADC values, duration and reset method not specified; not a global UI freeze by reported observation. Setpoint retention is not implemented by design; default requests and lock OFF after reset unchanged. H28 touchscreen calibration retention across reset/power-cycle/reflash hardware accepted.

Exact source candidate 9ddd15c242de99161c029f6b787a1d437c44b15e on dev2-check/encoder-rearm. Existing global home_armed depended on simultaneous bin 7 and released buttons across all three channels, an unnecessary coupling. Replace with independent per-channel bitmask; qualified released bins 4..7 accepted for rearm, only after processing scan events, so pending release cannot edit on same rearm scan. No threshold or direction pattern changes; clear partial decoder histories when edits disallowed/while pressed. Reset mask on page changes and lock transitions, keep lock/off-page and screen-ready gating; supply long navigation unaffected. This removes a plausible startup inhibit, not a proven explanation of observed hardware issue.

Also address ADC/DMA sampling ordering: explicitly allow 1 ms regulator settle before calibration (generated empty loop may be optimized away); clear ADC EOS/OVR at startup; disable channel 1 DMA interrupts (foreground polling), clear flags before enable. Foreground consumes complete three-channel scan only if ADC EOS and DMA TC1 and no TE1, memory barrier before copy, clear flags then launch next scan. ADC EOS alone did not guarantee final DMA write. No clock/sampling-time/threshold changes, no automatic peripheral recovery if scan stalls. ADC diagnostic in DIAG rows 8/9: ADC W/F/S: OK or STALE (no complete scan within 100 ms); raw ADC/bin fields WIDTH/FREQ/SUPPLY refreshed every 200 ms; stale retains last completed snapshot. Example 4095/7 4095/7 4095/7, released normally bins 4..7, pressed <=3. ADC OK means recent completed scans, not calibrated analogue input health. If symptom recurs, use touch to navigate DIAG without resetting, report status and all three ADC/bin fields at rest and while holding affected buttons ~1 s; test whether SUP long press navigates if practical. If stale, investigate ADC/DMA state rather than changing thresholds. If values respond but no edits, investigate gate/event path. Hardware behavior pending validation.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49018336993 SUCCESS exact candidate: native ASan/UBSan includes independent rearm with held/mid-detent channels, lock/page/readiness gating, qualified release after transition, existing tests. ARM GCC14.3.1 -Og/no LTO FLASH 50,312/63,488 B (79.25%, 13,176 free, +464 B), SRAM 19,344/32,768 B (59.03%, 13,424 free, +16 B), reserved 2,048 B page unchanged, no ELF overlap, zero compiler/linker warnings/artifacts, tracked-file check. Native tests validate pure logic, not physical ADC/DMA behavior. No binaries committed.

Next: owner pull/build/flash, with HV isolated/discharged and verified safe, repeat several resets, test all three buttons and rotations soon after HOME fully drawn, try independent channels while one held, check DIAG ADC and lock/keypad/navigation/calibration/USB regression. If problem repeats, collect DIAG details before resetting. H11 planned after startup issue resolved. Stage 3 open; S26 unresolved, no energized inter-board disconnect. No main-board changes.

---

## Previous status — H06/H08 hardware results and intermittent startup encoder issue (2026-12-12)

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

---

## Previous status — Stage 3 H06 keypad and H08 parameter lock (2026-12-12)

Working branch dev2. Owner additionally reported "reflashing tested and calibration persists" after the six H28 touch tests passed. Firmware-download retention accepted for the owner's current programming procedure; exact erased-sector log, local firmware SHA/build size and programmer settings not supplied. No hardware rollover/erase interruption or physical ECC fault injection claimed. Touch portion H28 accepted; encoder portion later. Preserve the reserved final page and existing record format.

Exact candidate 4166b54c896690e238e3f43d698ee0438191c5c0 on dev2-check/keypad-lock based on 9de6fc5e275fc7426cd77fcaba9f1c0c0bc0cab0. H06: tapping one of three HOME requested rows (y54..125, whole row, supply/frequency/width) opens dedicated modal keypad if unlocked. Existing requested value prefilled; first valid numeric key or decimal replaces it, initial DEL clears, subsequent DEL removes last character. WIDTH in ms (0.010..800.000, 3 decimal places), FREQUENCY in Hz (0.05..200.00, 2 decimal places), SUPPLY in V (400..1000, integer, decimal key disabled). Exact integer conversion to existing wire units, common bounds, no rounding/clipping, reject empty/trailing decimal/excess precision/out-of-range/oversized values. Draft length <=9 chars. Invalid APPLY displays INVALID / RANGE, stays modal; requested value unchanged. Only valid explicit APPLY commits one selected parameter; CANCEL or SUP short/long exits to HOME without changing requested value. Existing UART continues using committed requested parameters; no new commands, no automatic apply or nonvolatile setpoint storage. Off-page encoder editing remains disabled. No automatic unit scaling yet.

Keypad uses 12 cells 80x48 at y78..269 and 120x44 footer at y276..319, central 8 px inactive boundary for CANCEL/APPLY. Header uses existing 11x23 font and current semantic palette, three rows (title, NEW draft, range/error). Incremental DMA-buffer-sized clear on entering/leaving keypad to avoid old row/cell remnants; draw one strip/cell per foreground iteration, subsequent typing redraws changed header only. Touch input gated during redraw, discard contacts during not-ready period until release. Actual appearance, latency, finger reliability and regression pending bench.

H08: SET rows 7/8 (y174..221) show lock state and Tap WIDTH: lock/unlock instruction; touch either row or short WIDTH encoder press on SET. Lock immediately clears selections and resets input histories, gates both shared parameter setter and encoder event logic. Unlock requires separate modal confirmation, touch UNLOCK or new WIDTH short press; CANCEL or SUP short/long retains lock. HOME displays yellow PARAMETERS LOCKED; no setpoint row opens keypad while locked; all encoder edits blocked in model as well as coordinator. Navigation, calibration, measurements, USB STATUS and LED unchanged. Session-only lock defaults OFF on reset; not output inhibit, interlock, security authentication or persistence. No flash writes for lock/keypad and no change to calibration journal or main-board firmware. Shared minimum/maximum helpers used for rotary and direct entry; same defaults/ranges, wire order/CRC/units and nominal TX cadence. Page changes discard drafts and reset digit selections; idle encoder rearm retained.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49016750411 SUCCESS for exact candidate: native ASan/UBSan tests for valid/invalid decimal conversion, prefill, DEL, excess precision/ranges, draft isolation, locked direct and rotary edits, unlock clear selections, keypad/home/lock hitbox edges and modal navigation, all existing tests; full ARM GCC14.3.1 -Og/no LTO compile/link. FLASH 49,848/63,488 B application (78.52%, 13,640 free, +3,248 B); reserved 2,048 B page unchanged and no file-backed ELF load overlap; SRAM 19,328/32,768 B (58.98%, 13,440 free, +24 B); zero compiler/linker warnings/artifacts, tracked-file check. Native tests cover pure logic, not physical input/rendering or full peripheral integration. No generated binary committed.

Next: owner pull/build/flash; with HV isolated/discharged and verified safe, test all three keypad parameters at nominal/range boundaries, draft cancellation, invalid entries, DEL and decimal precision, compare USB STATUS before/during/cancel/after APPLY, physical cancel, no stray edits on returning HOME. Lock via touch and physical WIDTH, check every encoder and keypad blocked, navigation/measurements remain, cancel unlock then confirm via touch/physical WIDTH, normal edits restored, reset defaults lock OFF and retains calibration. Check screen clearing, responsiveness, RX/USB/LED. No live HV tests, S26 unresolved; never disconnect inter-board wiring energized. H11 next after H06/H08 hardware validation. Stage 3 open. No main changes.

---

## Previous status — H28 touchscreen persistence hardware acceptance (2026-12-12)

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

---

## Previous status — Stage 3 persistent touchscreen calibration (pre-bench record) (2026-12-12)

Working branch dev2. Owner confirmed encoder buttons respond more consistently after revision 6 and approved single-page persistent calibration; layout previously accepted for now. This is a reported improvement, not all individual button/timing checks re-run.

Implemented candidate 270a5306cf39963e3c3386c1aa05af9a429b5775 on dev2-check/touch-persist based on b163883f003ab5c7a42806f8a9e3490e63ddbad3. Initial candidate d786e6cb1e0457bb2e9bfad0154e300a9efde014 passed native tests but target compile failed on ECC interrupt-enable macro name. Corrected to G431 device-header FLASH_ECCR_ECCIE, also abort save if unrelated ECC flags present. Final exact candidate CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49015501840 SUCCESS: native ASan/UBSan tests, full ARM GCC14.3.1 -Og/no LTO compile/link, zero compiler/linker warnings, zero uploaded artifacts, tracked-file check. FLASH image 46,600 B (+2,532 B vs 44,068), application capacity 63,488 B (62 KiB), 16,888 B free, 73.40% application usage. Physical flash 65,536 B including 2,048 B reserved NVM. SRAM 19,304/32,768 B (58.91%, 13,464 free, +40 B); not measured stack peak. Linker reports HMI_NV zero loadable bytes; independent checker verifies file-backed ELF PT_LOAD physical ranges do not intersect reserved page. No generated binary committed.

H28 touch: linker excludes last 2 KiB erase page 31, 0x0800F800..0x0800FFFF, from both Debug/Release application link (same linker script), symbols/asserts and runtime check for exact 64 KiB device/geometry. No option byte changes, no mass erase. 32 x 64 B append-only records with magic/version, width 240, height 320, MADCTL orientation 0x88, six Q16 coefficients, reserved word, CRC32 and complement, final 8 B commit marker. hmi_cal_record.c pure record validation and latest valid scan; invalid/unreadable/torn slots consumed and never filled before later occupied records. hmi_cal_store.c target HAL flash unlock/lock, doubleword programming, readback validation, skip identical stored coefficients, avoid programming all-ones doublewords, append after last occupied/attempted slot. Erase only page 31 when all slots consumed during successful explicit calibration. Reserved storage is one journal; future preferences must share compatible format, not independently erase it. H28 encoder portion deferred. No strobe setpoints or output state persisted/restored.

Boot load valid record in hmi_touch_init; invalid/absent => physical fallback unchanged. Only final qualified third target release with valid matrix invokes save. CAL result "Saved to flash" or "NOT SAVED (RAM)"; SET shows saved state; failed write leaves new usable RAM calibration, prior committed record remains if append failed (unless page erase occurred). Calibration failure/cancel preserves existing transform and does not save. Added "Isolate HV for cal" guidance on SET/CAL. Actual flash and readback/boot behavior not bench-tested. Single-bank flash programming and especially erase can stall execution and cause UART/USB interruptions or RX loss; do calibration with HV isolated/discharged and verified safe. S26 main fault remains unresolved; no energized inter-board cable disconnect. No new output interlock. A power failure during full-page erase can lose calibration; CRC protects logically torn records, not guaranteed recovery from every physical flash fault. Guarded reserved-page ECCD NMI handling (only explicit read, matching page, no CSS/system-flash flag) and corrected-ECC rejection added to prevent damaged record acceptance; actual ECC fault-injection behavior unverified, unrelated NMI retains original handler. Native simulated unreadable slot is not actual silicon ECC test. New RAM calibration may be usable but not stored when save fails.

Native tests include blank journal, valid encode/decode, each partial doubleword boundary, corrupt each word, unreadable slot, append ordering/gap, full page, erased page, invalid matrix; no on-target HAL erase/write test. Normal selective sector erase/download should preserve page 31; actual CubeIDE programmer settings need bench verification. Full chip erase or old firmware linking across reserved space can destroy calibration. Keep linker reservation if CubeMX regenerates files; build checker rejects overlap.

Next: owner pull, clean/build/flash, isolate HV, calibrate once, confirm "Saved to flash", return HOME and navigate; reset and power cycle HMI with HV isolated, verify calibrated status/navigation without recalibration, check short/long buttons, USB/LED and RX counters. Optional ordinary selective firmware reflash retention test; do not intentionally power cut during programming or force 32 recalibrations just for test. No bench claim for real erase rollover, physical power loss or ECC injection. H06/H08/H11 next after H28 touch acceptance; H25/H27/H14 and encoder calibration later. Stage 3 open. No main-board changes.

---


## Previous status — Stage 3 encoder-button reliability fix (2026-12-12)

Working branch dev2. Owner reports UI layout fine for now (acceptance of current layout, not comprehensive regression); WIDTH and SUPPLY push buttons sometimes need several attempts to respond. Hardware cause not established. Inspection found the inherited 500 ms digit-selection lockout measured from last accepted action, including rotation, and sample-count-based WIDTH/FREQUENCY button matching that can repeat while held. This combination can ignore legitimate quick presses or unexpectedly advance digits during a long hold.

Candidate a6a08a77fa06542d7cc7c1ef3a4206a8ab132235 on dev2-check/encoder-buttons based on 46e026ea63f6393162869075de99c146bf49a974: common elapsed-time 30 ms press/release debounce for all three ADC-encoded buttons, WIDTH/FREQUENCY emit once on qualified press, SUP short on release/long once at 1 s as previously. Remove redundant 500 ms action lockout; 5 ms rotary gate, digit wrap, 60 s selection timeout, parameter bounds/defaults/units and off-page edit gating remain unchanged. Rotary decoder handles only direction patterns; partial gesture histories discarded while buttons busy, no rotation generated by button bin. ADC thresholds/configuration unchanged. Refresh time before input processing. No claim that hardware symptoms are resolved until bench retest.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49014622880 SUCCESS for exact candidate: native ASan/UBSan regression covers button bounce, held button without repeats, rapid successive presses, simultaneous independent buttons, rollover, immediate press after rotation, partial rotation reset and existing navigation; ARM GCC14.3.1 -Og/no LTO full compile/link FLASH 44,068/65,536 B (67.24%, 21,468 free, +200 B), SRAM 19,264/32,768 B (58.79%, 13,504 free, +24 B), zero compiler/linker warnings/artifacts, tracked-file check. No binaries committed. Hardware validation pending.

Owner queried 2 KiB reservation size. STM32G431K8 internal flash minimum independent erase unit is 2 KiB (ST RM0440 category 2, 32 pages in 64 KiB). Reassess earlier two-page proposal: prefer one reserved final page (0x0800F800..0x0800FFFF), 62 KiB application region, append-only versioned CRC/commit records, roughly 64 B per record (32 slots before headers/other settings). Preserve prior valid record during append failure; if power lost during full-page erase/rewrite, prior calibration can be lost; physical calibration fallback makes this acceptable for infrequent calibration, pending owner agreement/implementation. Share page with future preferences through a versioned compatible format, not independent writers. No persistence or flash reservation implemented yet; H28 touch remains next priority after button fix. No restoration of strobe setpoints. Ordinary programmer erase settings must preserve reserved page; mass erase will not. Assess single-bank flash stall/communication effects with HV isolated. S26 remains unresolved, no energized inter-board disconnects.

Next: owner pull/build/flash, test short WIDTH/FREQUENCY/SUP button repeated deliberate presses at intervals below 500 ms, immediate after rotation, hold WIDTH/FREQUENCY without extra digit changes, SUP long page change and silent release, normal rotation and off-page edit prevention. Check requested values unchanged by buttons; HV isolated. If still missed presses, inspect actual ADC bin levels and sample timing rather than relax thresholds blindly. Then H28 persistent calibration, before H06/H08/H11. UI layout accepted for now, previous targeted RX/graphics/width-warning checks not individually reported. No main changes.

---


## Previous status — Stage 3 alignment; persistent calibration prioritised next (2026-12-12)

Working branch dev2. Owner requested right-align DIAG text values with numeric values, add colons to RX error/timeout labels, move HOME measurement rows immediately after EST WIDTH, correct capital I optical alignment and prioritise persistent touchscreen calibration in the next update.

Exact candidate 71d74d8f07036ebfba0c54eb0c5af8e08944c659 on dev2-check/ui-align based on 9d72b820dad5a37c2a1ba3c473a1a975709565c6. HOME BUS/IPEAK rows 6/7, immediately following EST WIDTH; conditional WIDTH LIMITED (EST) warning moved to row 8 so measurement positions remain fixed. RX remains row 10. MEAS layout otherwise unchanged. Font11x23 uppercase I top and bottom rows widened from 5 to 9 visible columns (0x1F00 -> 0x7FC0); same cell metrics and storage, globally affects capital I. DIAG right-aligns Frame, USB CDC and Touch values to same column 17 as numeric values, with minimum one blank after label. Uncalibrated DIAG abbreviated "not cal." to fit; full wording on SET retained. RX errors:/RX timeout: use common alignment helper, oversized counters display explicit >999999/>99999 lower bounds rather than overlapping label or truncating. Pure helper tests verify alignment, overflow and rejection of overlong strings. No protocol, clock, parameter, or calibration behavior change.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49009323558 SUCCESS for exact candidate: native ASan/UBSan regression, full ARM GCC14.3.1 -Og/no LTO compile/link FLASH 43,868/65,536 B (66.94%, 21,668 free, +280 B), SRAM 19,240/32,768 B (58.72%, 13,528 free, unchanged), zero warnings, zero artifacts, tracked-file check. Revised appearance not yet hardware tested; revision 4 feedback is requested refinement, not comprehensive acceptance.

Next priority H28 touchscreen persistence, before H06/H08/H11, per owner. Current firmware still RAM-only; no flash writes or linker reservation in this UI-only increment. Reviewed same MCU Desk_controller_source main Core/Src/touch_calibration.c and STM32G431K8TX_FLASH.ld as precedent: linker-excluded last 2 KiB erase page, versioned affine calibration record with CRC and final commit marker. For Strobe plan evaluate two reserved 2 KiB pages for preserving previous committed record across page erase/power loss, with explicit linker bounds, verified device geometry, version/dimensions/orientation, CRC and matrix validation, commit last/readback, append only on successful manual calibration, retain previous record on failure, load on startup, physical fallback if absent/corrupt. No automatic restoration of strobe requested parameters or output state. Budget 4 KiB if two-page design selected; confirm programming erase mode does not erase storage on normal firmware download; mass erase/older firmware may destroy calibration. Single-bank erase/program can stall execution and disrupt communications, so explicitly assess timing and bench test with HV isolated, no live inter-board disconnect (S26). H25/H27 and non-touch calibration remain later. H14 runtime palette deferred. No main changes. UI retest pending.

---


## Previous status — Stage 3 semantic colours and spacing (2026-12-12)

Working branch dev2. Owner requested one blank row between SETTINGS and calibration instruction, both physical instructions grey and consistent colon wording, grey DIAG body text (not title/buttons), no RX on CAL, and semantic colour naming for future UI customisation. Implemented candidate c7ac9f77ee7e4a7a5bb22d732e3e8c03a56e35fb on dev2-check/ui-colours based on 425b1152cec4ed3cd635bee40e653abeead2d8f2. SET title row 0, blank row 1, grey Tap SUP: calibrate row 2, grey Hold SUP: next page row 3, blank row 4, white calibration status row 5. Status moved below instructions to satisfy requested title spacing. Touch calibration hitbox moved to y54..77 to match instruction. DIAG body grey, title/buttons unchanged, RX remains green/yellow according to reception state. RX hidden on CAL both during calibration and result view, as on SET; underlying reception tracking and status LED unchanged. Other layouts, encoder gestures, settings, protocols, main firmware unchanged.

Renderer compile-time semantic roles UI_SETPOINT (cyan), UI_MEASUREMENT (green), UI_INSTRUCTION and UI_DIAGNOSTIC (independent grey RGB565 0x9cf3), UI_MUTED, UI_WARN, UI_TITLE, UI_BG, UI_TAB, UI_ACTIVE_TAB and independent UI_RX_RECENT/UI_RX_STALE. H14 backlog expanded for future runtime semantic palette customisation, validated contrast, meaningful status distinguishability, default reset and persistence when available. No runtime theme editor or persistent settings implemented.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49008304366 SUCCESS for exact candidate: native ASan/UBSan tests including updated calibration hitbox boundaries; ARM GCC14.3.1 -Og/no LTO FLASH 43,588/65,536 B (66.51%, 21,948 free, +16 B), SRAM 19,240/32,768 B (58.72%, 13,528 free, unchanged), zero compiler/linker warnings, zero uploaded artifacts, tracked-file check. Hardware appearance and hitbox not yet tested. Earlier revision-3 immediate hold and layout results not explicitly confirmed by owner; larger finger navigation targets confirmed improved on revision 2.

Next: pull/build/flash and check latest layouts, immediate long hold, RX flicker and counters, graphics, number formatting, calibration and width warning as previously documented. H06/H08/H11 next; H14 remains deferred. HV isolated, S26 unresolved. No main changes.

---


## Previous status — Stage 3 page layout and immediate hold navigation (2026-12-12)

Working branch dev2. Owner confirms revised 60x44 touch navigation is much more reliable with finger (functional improvement, not a quantified reliability test). Other revision-2 retest results (RX flicker/counters, residual graphics, numerical alignment, width estimate, full stability) not separately reported.

Owner requested immediate page advance after 1 s supply-button hold, without waiting for release; requested frequency and pulse width on MEAS; no RX on SET; reorder calibration status/physical instructions; compact DIAG with one blank row after title.

Implemented exact candidate c0182d994e883ef88d004a8c09affa33100546d1 on dev2-check/ui-layout, based on 068aa3d54ee58f4e14b2cd1b9b19d5274513f04d. hmi_ui.h: 30 ms debounced button, start time from qualified raw press edge; emit long event once when held for 1000 ms, latch until debounced release, no short event on long release. Short events still on release. If foreground polling missed threshold before release, classify by observed release edge. No repeat, rollover safe. Page change/encoder gating unchanged. hmi_screen.c: MEAS row 1 blank, row 2 requested FREQUENCY, row 3 requested WIDTH (cyan, fixed alignment and units), rows 4–9 six measurements (green/muted), RX row 10. No actual applied/acknowledged frequency/width claim; read-only page. SET row 1 Touch: calibrated/not calibrated, row 2 blank, row 3 Tap SUP to calibrate (also touch hitbox y78..101), row 4 Hold SUP: next page (shortened to fit 21-character row), no RX. DIAG row 1 blank, rows 2–7 frame, USB, touch, uptime, RX errors, RX timeout; RX bottom unchanged. HOME/CAL and footer unchanged. No UART, USB, LED, clock, main-board or requested-value/range changes.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49007091910 SUCCESS for exact candidate: native ASan/UBSan tests include 1 s threshold, no repeat, bounce, no release action, subthreshold and missed-poll release classification, rollover, moved calibration hitbox. Full ARM GCC14.3.1 -Og/no LTO compile/link: FLASH 43,572/65,536 B (66.49%, 21,964 free; +124 B), SRAM 19,240/32,768 B (58.72%, 13,528 free; unchanged), zero compiler/linker warnings/artifacts, tracked-file check. Actual revised navigation/layout pending bench test.

Next: pull/build/flash, verify immediate single long hold navigation, short press/digit and SET calibration behaviour, MEAS requested rows and off-page edit prevention, compact SET/DIAG and earlier revision-2 RX/graphics/number checks. H09/H10 targeted warning check pending. H06/H08/H11 next, Stage 3 open. HV isolated; S26 unresolved, do not disconnect inter-board wiring energized. No main changes.

---


## Previous status — Stage 3 UI refinements (2026-12-12)

Working branch dev2; use git rev-parse HEAD for actual HEAD. Stage 3 ongoing; first increment partly hardware-validated, revised candidate compiled/offline-tested. Owner feedback and exact results below.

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

### Revised UI and RX freshness fix
Final candidate 9f73fc3ad7811f7cf591b8cdd82213abb27f2378, parent refinement 18d528ec17f24b2c42f5376128defb796f20b5a1, based on 4ff42b57f74e36da058daa8803e3478b706e999c. Remove MEAS warning text and SET RAM calibration wording; CAL result says Lost on power off (also lost on reset; H28 persistence later). Replace DIAG No output status with RX errors (explicit transport loss callbacks, not all CRC errors) and RX timeout (fresh-to-stale timeout events). Both counters are volatile, saturate only at display field capacity. No USB format changes.
All pages show only RX in green (recent) or yellow (waiting/stale), row 10 at y246, just below HOME IPEAK and above footer. Fix proven software timestamp ordering defect: foreground captured now before hmi_uart_poll, but accept_telemetry used current miliseconds, so hmi_link_poll could subtract a newer last_ms from an older now and treat unsigned wrap as an expired link. Refresh now after poll and reject half-range backwards snapshots in hmi_link_poll. Keep real timeout 1000 ms and explicit loss policy. Root cause of observed bench flicker is plausible, not established until retest. No changes to main board, wire protocol, RX DMA config or actual timeout.
Leading integer zeros replaced by spaces; retain units digit, fraction/trailing zeros and fixed alignment; selected leading digit remains visible. Applies to requested/measurement/estimate and diagnostic numeric values, coordinates. Footer now y276..319, four 60x44 hitboxes (previous 60x26), full background rectangles with text centered; 4-character labels have 8 px left/right margin, SET 13/14 px (previous left padding ~13). Erase entire footer including gaps on CAL. Draw one footer segment per foreground pass, reuse existing DMA buffer with dimension guard. Third calibration target moved to (218,233) to avoid RX row. First two unchanged (20,41),(218,41). No new framebuffer. Colors still provisional. Full-width footer may remove gaps between adjacent inactive tabs; actual appearance pending.
CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49005875879 SUCCESS exact candidate: native ASan/UBSan tests include formatting, selected hidden digit, backwards timestamp/wrap and timeout count, expanded hitbox boundaries; ARM GCC14.3.1 -Og/no LTO full compile/link FLASH 43,448/65,536 B (66.30%, 22,088 free, +592 B vs first Stage 3), SRAM 19,240/32,768 B (58.72%, 13,528 free, -24 B), zero warnings, zero uploaded artifacts, tracked-file check. Actual rendering and communications under touch pending owner bench validation.

Next: pull, clean, build and flash revised UI; check finger navigation, footer/calibration remnants, digit alignment/selected leading digit, RX color stability at idle/during repeated touch and DIAG counters. Compare counters before/after touch, with HV isolated. Confirm genuine communication-loss indication safely without disconnecting energized inter-board wiring; S26 still open. Verify encoder, USB/LED and no corruption/freeze/excessive delay. H09/H10 width warning still needs targeted bench test. H06 keypad, H08 lock, H11 auto units not yet implemented; no main-board changes.

---


## Previous status — Stage 3 page navigation increment (2026-12-12)

Working branch dev2. Stage 2 accepted at functional scope. Owner approved UI mock-up, requested provisional colors for real-screen review, physical encoder/button navigation fallback and removal of HOME "Tap a setting to edit". Exact source candidate 20905175b0af03287a6219b72f6686d565c37078, based on c5103b2a6519ecc49ce6bf78017688a4029633a9, tested on dev2-check/ui-nav before integration. Use git rev-parse HEAD for actual HEAD.

H05 initial implementation: HOME, MEAS, SET, DIAG and dedicated CAL page. hmi_ui.h pure navigation/press classification and width-estimate helper; hmi_screen.c cached row renderer with central palette, existing font; hmi_touch.c provides qualified release events and calibration view; hmi.c coordinates pages and gates editing. Supply button short on HOME retains digit selection on release; hold ~1 s then release advances page, no duplicate short action. SET short opens calibration, CAL short/long returns to SET. Touch navigation independent of physical fallback; uncalibrated long touch shortcut retained; calibrated users use SET. On page change clear selections and decoder histories, block edits off HOME and during redraw, require idle encoders before rearming. Dedicated CAL targets (20,41),(218,41),(218,257), RAM only, no overlay. HOME requested parameters in fixed units, EST WIDTH and WIDTH LIMITED (EST) from verified main main/dev integer formula; no duty-cycle percent or actual acknowledgement claim. H09/H10 initial implementation. Recent telemetry gate on UI (stale dashes); no raw measurement changes. No touch-based parameter edit, lock or auto units yet (H06/H08/H11 next). No change to UART encoding, requested defaults/ranges, nominal TX cadence, USB STATUS, LED policy, SPI/system clocks or main firmware. S26 remains unresolved.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49003655136 SUCCESS for exact candidate 20905175b0af03287a6219b72f6686d565c37078: optimized host ASan/UBSan regression including long vs short, debounce/rollover, page cycle/hitboxes, selection clear, edit gating and width limit calculation; full Arm GNU GCC 14.3.1 -Og/no LTO build, FLASH 42,856/65,536 B (65.39%, 22,680 free; +2,212 B vs Stage 2), SRAM 19,264/32,768 B (58.79%, 13,504 free; +368 B), zero compiler/linker warnings, zero uploaded artifacts, tracked-file check. SRAM includes reserved heap/stack, not measured runtime peak. Actual SPI/display redraw timing and new UI/physical navigation not bench-tested. Native tests cover pure model, not peripheral interactions. No generated binaries.

Next: owner low-voltage bench test new pages, short/long supply gestures and off-page edit prevention, dedicated calibration/coordinate accuracy, touch footer, existing USB/LED/encoder/display and width warning. See docs/UI_STAGE3.md. Review actual colors/legibility and layout before further UI work. H06 keypad, H08 lock and H11 automatic units remain planned, H07 deferred, H28/H56 later. Do not reproduce S26 with HV energized. No main-board updates.

---


## Previous status — Stage 2 functionally accepted; Stage 3 ready (2026-12-12)

Working branch dev2; runtime source remains 463c2acc06b14203e7bbac7be9c8b948915e5f35. Build-only candidate 72047c65b053f35c3d8f55c0e7f8f409e8c2c7ca validated on dev2-check/opt before integration. Obtain actual HEAD with git rev-parse HEAD.

Optimization comparison: same manifest, Arm GNU 14.3.Rel1 GCC14.3.1, no LTO, same other options, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48999542957, candidate 3b5d5347e257cab369c6c1a881e62af6fa9e5ccb. All five builds succeeded, zero warnings.

| Level | Flash B | Free flash B | SRAM B |
|---|---:|---:|---:|
| -O0 | 65172 | 364 | 18888 |
| -Og | 40644 | 24892 | 18896 |
| -O1 | 40344 | 25192 | 18896 |
| -O2 | 38860 | 26676 | 18896 |
| -Os | 35576 | 29960 | 18888 |

Selected -Og for CubeIDE Debug C/C++ and default independent build; retain existing -Os Release, no LTO. Final exact candidate CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48999689754 SUCCESS: host regression compiled -Og with ASan/UBSan, full ARM build 40,644 B flash (62.02%, 24,892 B free; 24,528 B reduction), SRAM 18,896 B (57.67%, 13,872 B free; +8 B), zero compiler/linker warnings, zero artifacts and unchanged tracked files. SRAM includes reserved heap/stack. No runtime code, system clock, SPI divider or main-board changes. Local CubeIDE optimized firmware build/programming now user-reported successful; functional runtime regression subsequently passed as reported below. Optimization can affect software timing, especially encoder sample counts, SPI wait loops and interrupt/DMA interaction; verify bench regression with HV isolated before Stage 3.

Owner test 2026-12-12: /dev/ttyACM0 present after requested USB reconnect procedure; INVALID, STATUSX and HELLO each ignored (1 s read timeout); following STATUS returned HMI1,238410,1,19,20,100,600,0,0,0,0,0,0. PASS for invalid-command rejection and subsequent valid communication. Reconnection procedure inferred from submitted results, physical unplug/replug not separately stated; requested values unchanged relative to prior reported STATUS. Exact local SHA and HV conditions not supplied. No unsafe output inference.

Owner is happy to use a simpler font if needed, but agrees no immediate change is necessary with recovered flash. Retain existing font/layout for now; optional future memory optimization: font11x23 contains 256 glyphs x 23 rows x 2 bytes = 11,776 B. Restrict character repertoire (e.g. printable ASCII 95 glyphs = 4,370 B, theoretical table saving 7,406 B before lookup/fallback overhead), or use compact bitmap packing. Preserve readable digits, required symbols and fallback glyph; verify actual linked size and screen rendering before adopting. Not a new active feature or stage priority.

Stage 2 functional acceptance recorded below; H07 deferred, H28 persistence later. Next: Stage 3 on owner request. Residual full-screen coordinate accuracy and explicit optimized LED check can be included in next bench regression. S26 unresolved, do not disconnect inter-board cable with HV energized.

Owner local optimized-build programming result (2026-12-12): initial CubeIDE GDB load failed with 'Error finishing flash operation'; resolved after initial troubleshooting (terminate session, reconnect ST-LINK, power cycle, clean/rebuild/retry suggested; exact effective action and cause unconfirmed). Subsequent STM32CubeProgrammer v2.23.0 / ST-LINK GDB server 7.14.0 log: 3.27 V, 950 kHz SWD, under reset/hardware reset, device ID 0x468 STM32G43x/G44x Rev X, 64 KBytes NVM, SREC size 39.59 KB at 0x08000000, sectors 0–19 erased, download complete (1.474 s), verification successful (0.615 s). PASS local build/programming/flash verification; approximately 40,540 B if KB means 1024 B, close to independent -Og ELF flash usage 40,644 B. Programming size is rounded and not necessarily identical to ELF section totals; exact local compiler flags, ELF size, SHA and functional runtime regression not yet supplied. No option byte/mass erase changes reported. Optimized functional results subsequently reported below.

## Stage 2 functional acceptance — 2026-12-12
Owner reports on optimized (-Og) firmware: encoders work normally, touchscreen calibration works, USB works as before, and no corruption or freeze observed. Approximate re-taps of the three calibration crosses returned (12,33), (227,31), (226,280), against nominal targets (15,31), (224,31), (224,280) in Core/Src/hmi_touch.c. Differences (-3,+2), (+3,0), (+2,0) pixels; maximum radial discrepancy approximately 3.6 pixels, consistent with successful preliminary coordinate check. This measures repeatability near calibration targets, not independently measured full-screen accuracy; interior/other-edge accuracy not yet quantified. H01 functional calibration and preliminary coordinate check PASS; H02 USB enumeration/STATUS/invalid commands passed previously, optimized USB operation PASS; H04 normal and UART loss response passed before optimization, not separately re-confirmed on optimized build. Physical USB reconnect inferred from earlier submitted procedure, not separately stated. H07 deferred as agreed. Exact flashed SHA, supply conditions and test duration not explicitly reported. Stage 2 accepted at agreed functional scope, with these residual targeted checks retained; no system safety certification. S26 main-board fault remains open, do not disconnect inter-board wiring with HV energized. Stage 3 ready on owner request (H05 pages, H06 touch keypad, H08 parameter lock, H09/H10 pulse duration indication and limit warning, H11 automatic units). No code or configuration changes. Current CI baseline unchanged: -Og, no LTO, flash 40,644 B, SRAM 18,896 B, zero compiler/linker warnings; local CubeProgrammer 39.59 KB. Font optimization optional later.


---


## Previous status — Stage 2 calibration pass and build cleanup (2026-12-12)

Working branch dev2; latest runtime source remains 463c2acc06b14203e7bbac7be9c8b948915e5f35, with build-only candidate 83d974a2722eead6d98535f11a85ec680e32e900 validated on dev2-check/build-cleanup before integration. Use git rev-parse HEAD for actual HEAD.

Owner initially attempted to test touch on c246987 because git pull was blocked by locally regenerated Debug/Core/Src/subdir.mk and Debug/objects.list. After updating to the touch revision, owner reported: holding screen for 1 s shows a cross and TAP + THEN RELEASE over existing UI; after tapping three crosses, TOUCH CAL OK appears. PASS: physical touch detection, long press, three calibration target acquisitions and calibration acceptance. Exact flashed SHA/conditions not explicitly reported. Actual coordinate accuracy, reset behavior, full display/encoder/UART regression, exact LED timing and remaining USB tests not yet reported. Overlay is temporary diagnostic UI; dedicated calibration page for future UI work. RAM-only calibration remains intentional; persistence H28 later.

Repository cleanup owner approved: removed all 189 tracked Debug files (42,459,764 bytes; approximately 40.5 MiB) from current tree; added /Debug/ and /Release/ ignores, retained project configuration, source, linker and vendor libraries. No history rewritten. Independent checker now reads scripts/firmware_sources.txt (48 source files in exact previously validated link order) rather than generated makefiles/objects.list. Manifest must be maintained for new/removed sources and selected vendor drivers; checker rejects missing application sources, duplicate object/source paths and absent files. CI filters no longer depend on Debug. See docs/BUILD_GUIDE.md for one-time migration and local rebuild; do not discard source edits or stage generated files.

Exact candidate 83d974a2722eead6d98535f11a85ec680e32e900 CI run https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48998800020 SUCCESS: native tests and full ARM build from checkout without Debug, GCC14.3.1 -O0/no LTO, FLASH 65,172 B (364 free), SRAM 18,888 B (13,880 free), zero warnings, zero uploaded artifacts, no changed tracked files. Same memory usage as previous touch build; no runtime source or optimization changes. Owner reports after the generated-build cleanup: “pulled, built, flashed, all ok so far”. User-reported PASS for Git pull/migration, CubeIDE local build, programming and initial operation. Exact local SHA, build size, git status after build and individual functional checks not supplied. This is a smoke test, not full Stage 2 regression.

Next: local migration and build/program smoke test passed; finish touch coordinate accuracy and existing UI regression, remaining USB checks with HV isolated; LED functional response passed. Evaluate controlled optimization before Stage 3 due to low flash margin. H07 deferred; H28 persistence later, S26 main-side fault remains unresolved. No main-board changes.

Owner subsequently reports status LED working fine and responding to removal of UART communications (2026-12-12). H04 functional hardware check PASS: normal operation and response to communication loss. Exact blink periods, timeout, reconnection response and test supply conditions not separately measured/reported. This is a telemetry indicator, not a safety indicator; S26 unexpected main-board output on inter-board disconnection remains unresolved. Do not disconnect/reconnect inter-board wiring with HV energized.

---


## Previous status — Stage 2 touch/USB/LED implementation; bench validation in progress (2026-12-12)

Working branch dev2; touch source candidate 463c2acc06b14203e7bbac7be9c8b948915e5f35, based on c246987cf11d91df364d4ac4ecfad68c7936fd0e, validated on dev2-check/stage2-touch before integration with this documentation-only commit. Obtain current HEAD with git rev-parse HEAD. Stage 1 accepted; H07 encoder acceleration deferred.

### USB hardware results
Owner initially reported no /dev/ttyACM* and picocom not installed. Replacing the USB cable resolved enumeration; /dev/ttyACM0 appeared. Owner prefers no package installs; Bash/stty testing succeeded:
```bash
stty -F /dev/ttyACM0 115200 raw -echo -hupcl
exec 3<>/dev/ttyACM0
printf 'STATUS\n' >&3
read -r -t 3 response <&3
echo "$response"
exec 3>&-
```
Actual response: HMI1,419011,1,19,20,100,600,0,0,0,0,0,0
PASS: CDC enumeration, STATUS request/reply and installed-board extended 19-byte telemetry detection. Requested width 20 us, frequency 1 Hz, supply 600 V; six reported measurements zero; recent telemetry flag 1. Exact flashed SHA and HV conditions not supplied. Do not infer safe output from telemetry. Invalid-input rejection, USB reconnect, stale telemetry query and LED timing not yet reported; no hardware test of new touch revision yet. No firmware enumeration fix needed based on observation.

### H01 touch implementation
Owner directed reuse of Desk Controller's similar module. Reference FLRHW/Desk_controller_source main Core/Src/touch.c and touch_calibration.c: XPT2046-compatible resistive controller, 12-bit samples, five-sample average after discarding first conversion, IRQ/pressure qualification and Q16 three-point affine transform. Assumed compatible fitted module; actual controller marking and jumper population unconfirmed. PA15 CS/PB4 IRQ, PB4 input pull-up configured in application, absent/open IRQ inactive. Shared SPI1 LCD prescaler changed DIV2 to DIV16 (75 to 9.375 MHz) matching Desk Controller; touch DIV128 (1.172 MHz), 8-bit RX FIFO threshold, previous LCD prescaler restored after touch. FIFO/BSY/OVR completion handling for CS/DC edges and shared-bus entry; bounded idle/byte-transfer waits. Init deferred until DMA idle; poll every 25 ms, skip busy LCD, diagnostic redraw limited to 100 ms. LCD and touch physical timing/regression pending.
Hold touch for one second to enter calibration, release, then tap each of three + targets in sequence (top left, top right, bottom right), releasing after each. Require three nearby valid readings per target; 20-second timeout. Success displays TOUCH CAL OK, short taps display calibrated coordinates. Failure leaves previous valid transform unchanged. RAM only, lost on reset; persistence deferred to H28. Touch does not change requested settings. No new wire commands or encoder changes. Do not treat LED/touch as safety indicators.

### Independent CI
Run https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48997521367 exact candidate 463c2acc06b14203e7bbac7be9c8b948915e5f35 SUCCESS. Native tests including affine transform normal/swapped axes and invalid inputs passed; full Arm GNU 14.3.Rel1 GCC 14.3.1 compile/link -O0/no LTO, zero compiler/linker warnings, zero artifacts, tracked-file check passed. FLASH 65,172/65,536 B (99.44%, 364 B free, +7,012 B vs USB/LED increment). SRAM 18,888/32,768 B (57.64%, 13,880 B free, +80 B). SRAM includes linker-reserved heap/stack. ST CubeIDE build may differ; verify clean build before flashing. Very limited flash margin: evaluate controlled optimization before further feature growth. No new compiled binaries.

### Next actions
1. Complete USB invalid-input/reconnect and LED tests. Confirm touch connections and validate calibration, coordinates and existing dashboard/encoder/communication regression. HV isolated, independent safeguards; S26 main-board fault unresolved, do not reproduce with HV enabled.
2. Evaluate optimization before Stage 3; document settings, size and functional regression. Stage 2 remains open until agreed bench tests. H07 deferred; H09/H10 width-only and H56 unchanged. No main-board firmware changes.

---


## Previous status — Stage 2 USB/LED increment validated offline (2026-12-12)

Working branch dev2; source candidate 160fcba1c2f5e74fc7db13342afdb7e29ca7d660 based on 24ce63857794ed90c2fbe56faec572e304b97fbd, validated on dev2-check/stage2-usb-led before integration with this documentation-only commit. Obtain exact HEAD with git rev-parse HEAD. Stage 1 accepted 10/10 owner functional checks. H07 encoder acceleration deferred because existing digit selection meets coarse/fine editing needs. H01 remains blocked by actual touch IC/module identification and fitted jumper confirmation.

### Implemented in this increment
- H02: USB CDC read-only STATUS line request (LF/CRLF), HMI1 CSV reply with uptime, recent confirmed telemetry status, frame length, requested parameters and existing display-limited measurement values or NA. No write commands, no UART forwarding, no streaming, no automatic parameter changes. Line coding is USB metadata only. Exact-command bounded parser, one pending query, IRQ-safe CDC buffer/class lifetime checks; busy/disconnected responses can be dropped, host retry. USB protocol documented in docs/USB_STATUS.md. Actual USB enumeration and physical operation not yet bench-tested.
- H04: active-low PA0 LED confirmed from hardware main netlist (D701/D702 cathodes through R726 to ST_LED). Short 100 ms heartbeat each second with confirmed recent telemetry; 250 ms on/off while waiting, stale or explicit RX loss. Freshness expires 1000 ms after last processed confirmed frame; USB suppresses stale readings, dashboard remains unchanged (H22 later). LED is not output, link integrity or safety indicator; no safety control or main-side behavioral change. Removed old display-driver debug LED write. HMI encoder model and wire TX unchanged.
- H01: reviewed HMI hardware main schematic/netlist; generic TFT701 2.8-inch 320x240 module without controller part number, PA15 touch CS and PB4 IRQ routed through jumpers, shared SPI1. Cannot identify installed touch IC or fitted jumpers from repository. Leave touch CS inactive; no unverified SPI transactions, no calibration driver enabled. Obtain rear module marking/photo or touch controller part number and actual jumper population. H01 remains active but blocked; no speculative driver implemented.
- S26: owner reports occasional main-board frequency shifts and multiple flashes when inter-board connection removed. Separate safety-relevant system fault, cause unknown; do not disconnect/reconnect energized. Isolate/discharge/verify safe before work, use independent output inhibit and low-voltage tests. Deferred investigation to main-board phase; no changes to main firmware.

### Verified CI
Run https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48996224550, exact source 160fcba1c2f5e74fc7db13342afdb7e29ca7d660, SUCCESS. Native ASan/UBSan tests passed (all earlier tests plus exact USB line recognition, fragmented/oversize/malformed commands, no unintended request recognition, CSV field mapping/length, freshness expiry including rollover, LED states). Complete Arm GNU 14.3.Rel1 GCC 14.3.1 target compile/link, -O0/no LTO, zero compiler/linker warnings, zero uploaded artifacts and tracked-file check passed. FLASH 58,160/65,536 B (88.75%, 7,376 B free; +1,652 B vs Stage 1). SRAM 18,808/32,768 B (57.40%, 13,960 B free; +16 B). SRAM includes linker reserved heap/stack, not runtime peak. No generated binaries committed. Physical USB, LED and encoder/display/communication regression of this revision pending.

### Next actions
1. Obtain touch module model/controller marking and jumper confirmation; then implement SPI ownership, controller-specific sample/calibration and touch events without affecting existing controls. Keep touch disabled until confirmed. H07 deferred; no acceleration. 
2. Owner clean build and low-voltage bench verification H02/H04: USB enumeration, STATUS with LF/CRLF, invalid commands ignored, unplug/replug USB, query with both recent and missing telemetry; LED fresh vs absent/stale; existing encoder/dashboard/UART functionality. Test without HV, use independent safeguards; never use LED as proof of safe output. Do not reproduce S26 with HV enabled. Record results and exact conditions.
3. Finish H01 and Stage 2 functional validation before Stage 3; H09/H10 width-only wording and H56 deferred remain as agreed. Use candidate-branch CI gate for every firmware increment. Main repos untouched.

---


## Previous status — Stage 1 HMI accepted; Stage 2 started (2026-12-12)

Working branch dev2. Firmware source candidate e65d2bf9b2831de0bc01e94cae282d4da6bfb56d, based on d8a201e12900f6c9548ef000b6a555655d53ee54, validated on dev2-check/stage1-modules before fast-forward integration at 8c3b4076b566d506bf07232536591b187fe77194. Obtain current HEAD with git rev-parse HEAD. Older records below are historical, not current next actions.

### Implemented
- H54: hmi.c now coordinates ADC, timer, scheduling and application state; UART/DMA transport is hmi_uart.c, encoder ADC binning/debounce/pattern recognition hmi_encoder.c, measurement decoding/validity hmi_measurements.h, requested settings/selection hmi_parameters.h, dashboard rendering hmi_screen.c. Existing LL/HAL dependencies and main-board command wire order, units, bounds, defaults and nominal 200 ms transmission cadence retained. No H09/H10 UI change or other Stage 2–4 features started.
- Transport retains 128-entry timestamped RX ring and bounded nonblocking parsing; foreground callbacks separate transport from measurements. Final idle-frame check snapshots ring/clock with interrupts masked and defers closure for pending DMA completion/error. Loss invalidates telemetry and clears format confirmation, requiring two valid matching frames again. Main-side loss-of-link/output behavior unchanged.
- Encoder thresholds, sample settling, direction patterns and repeated-button behavior retained; parameter selection, 5 ms adjustment gate, 500 ms button gate, 60 s selection expiry and existing digit limits moved into tested model. Owner reports functional encoder interaction passed; detailed ADC timing not measured.
- Display driver: resolved four original warnings; unsigned glyph indices for the existing 256 glyph table; wait before reusing shared SPI DMA buffer; underline erase fills from buffer offset zero, uses correct exclusive end and clips to screen; bound string/drawing dimensions. No intentional dashboard layout change. Physical SPI timing/CS behavior not validated or redesigned. H21/H22 overrange and stale-age behavior still future Stage 4.
- CubeIDE generated Debug source/object lists updated for new C files. No tracked firmware binaries modified or regenerated, no main-board repo changes.

### Independent tests and build (verified)
- Intermediate candidate 85cb226ecd187479b0f695b9912f0e90efced852: CI run https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48994414959 SUCCESS; native tests, complete ARM link, FLASH 56,320 B, SRAM 18,808 B, zero compiler/linker warnings.
- Final candidate e65d2bf9b2831de0bc01e94cae282d4da6bfb56d: CI run https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48994602858 SUCCESS, native ASan/UBSan regression tests, verified Arm GNU Toolchain 14.3.Rel1 GCC 14.3.1, complete ARM compile/link, zero compiler/linker warnings, tracked-file check, zero uploaded artifacts. FLASH 56,508/65,536 B (86.22%, 9,028 B free, +764 B versus original CI baseline); SRAM 18,792/32,768 B (57.35%, 13,976 B free, -32 B versus baseline). Debug -O0/no LTO; no optimization flags changed. SRAM includes linker-reserved heap/stack, not measured peak stack usage.
- Native command: gcc -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer -I Core/Inc tests/test_hmi_logic.c Core/Src/hmi_encoder.c -o /tmp/test-hmi && /tmp/test-hmi
- H55 regression tests cover legacy command bytes/CRC, both telemetry layouts, invalid/partial/oversize/prefix frames, recovery, rollover, encoder threshold boundaries and direction sequences, bounce/button, parameter defaults/gates/digit wrapping/saturation/selection expiry and legacy-vs-extended mapping/validity. No hardware simulation of DMA, ADC or LCD; full target build is not hardware validation.
- Prior owner-reported powered smoke test was on earlier Stage 1 firmware, not this refactor. The subsequent owner-reported regression of the latest Stage 1 revision passed all ten checks; see below. Existing tracked Debug ELF/objects are historical; build fresh from source.

### Hardware regression — owner reported (2026-12-12)

| Check | Result |
|---|---|
| Display starts correctly, with no missing labels or corruption | PASS |
| All three requested parameters display correctly | PASS |
| All three encoders increase and decrease their respective parameters | PASS |
| Encoder buttons select and change the highlighted digit | PASS |
| Digit-selection underline is drawn and erased correctly | PASS |
| Parameter limits remain unchanged | PASS |
| Digit highlighting expires after 60 seconds | PASS |
| Main-board measurements are received and displayed correctly | PASS |
| UART communication recovers after interruption | PASS |
| No unexpected resets, freezes or significant loss of responsiveness | PASS |

**10/10 PASS.** Owner-reported functional regression, not independently witnessed. Report submitted in response to the checklist for dev2 HEAD 8c3b4076b566d506bf07232536591b187fe77194 (firmware source e65d2bf9b2831de0bc01e94cae282d4da6bfb56d); exact flashed SHA, installed main firmware variant, supply/HV conditions, test duration and instrumentation not explicitly supplied. Earlier powered smoke test was on a previous revision; do not assume the same conditions for this test. Both packet formats, CRC fault injection and exact on-wire command timing/bytes were not separately bench-verified; protocol logic has offline coverage. Physical SPI/ADC/DMA timing, long-term reliability and main-board safety behavior are not certified by these results.

The agreed functional Stage 1 acceptance checklist is complete. All ten Stage 1 items are implemented, independent native tests and full ARM build passed, and owner functional hardware regression passed. Stage 1 closed at this scope; residual limitations above remain recorded, not additional acceptance blockers.

### New field finding — main-board link-disconnect fault (2026-12-12)
Owner reports that removing the inter-board connection sometimes causes main-board misbehaviour: flash frequency shifts and multiple flashes in sequence. HMI UART reconnection test still passed; this is a separate observed main-board/system fault, not a demonstrated root cause. Exact firmware variant, cable/pin sequence, supply state and reproduction conditions not supplied. Treat as safety-relevant unexpected output. Do not disconnect/reconnect inter-board cable with HV energized; isolate/discharge and verify safe state before work, use low-voltage simulation or independent output inhibit for investigation. Future main firmware phase: investigate UART error/noise/floating RX, frame validation and atomic application, timer update behavior, link-loss handling and safe output state. No main firmware changes authorised now; HMI cannot guarantee safe output.

### Next actions
1. Owner requests Stage 2: H01 touchscreen driver/calibration, H02 USB CDC application interface, H04 status LED. H07 encoder acceleration deferred: button-based digit selection already provides coarse/fine adjustment; retain current behavior unless later requested. Verify touch-controller identity, fitted hardware and jumper configuration before enabling touch; preserve shared SPI ownership, current wire compatibility and safe testing constraints. USB read-only by default; status LED is not a safety indicator. Stage 3/4 scope unchanged; H56 deferred as agreed.
2. Continue exact-candidate CI or local pinned ARM compiler gate, memory baseline and zero compiler warning goal. Update handover, backlog and session state after significant changes or hardware tests. No new compiled binaries, CI artifacts, scheduled CI, or main-board updates. Record future targeted hardware evidence separately.


---

## Historical session records

Date: 2026-12-12

## Branch and baseline
Repository FLRHW/Strobe_HMI_source. Owner requested all new development on dev2, branched from documentation commit 46b7847af346e4138a888bb434e6f2463e5581db on dev (original firmware c74395bad7188d6ca4ce79360540d4d885cdeb34). First Stage 1 implementation commit: 5a638730445a44a01884e229231277140705b2d4. The following housekeeping commit preserves original CRLF line endings in the existing CubeIDE files and records this exact implementation SHA; no semantic changes. Use git rev-parse HEAD for current HEAD. Neither dev nor main nor either main-board repo changed. H09/H10 approved for Stage 3: use pulse duration/WIDTH wording; no displayed duty-cycle percentage, no change to TX.

## Stage 1 increment
Implemented in source: H46 initialised inserted; H47 removed debug pin toggles, PA8/PA9 inputs and PA15 CS high (IOC and GPIO init); H48/H49 one-byte DMA receive with 128-entry timestamped ring, nonblocking gap/CRC parsing; H50 wrap-safe intervals and digit highlight expiry; H52 initial invalid measurements and missing legacy fields shown as dashes; H37/H38 pure legacy TX encoder and 10/19-byte receive format detection. Legacy power field is residual voltage, mapped to BRES; legacy POWER, ENERGY, VCOL unavailable. Existing command encoding, defaults, min/max and nominal 200 ms cadence preserved. TX buffer no longer rewritten while in flight. H54 partially completed by extracting pure protocol/timing/parameter helpers into headers, H55 partially completed by adding host regression tests. No Stage 2–4 work started.

## Testing
- Host GCC: `gcc -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined,address -I Core/Inc tests/test_hmi_logic.c -o /tmp/test-hmi && /tmp/test-hmi` passed for pure header logic and tests. Verified fixture CRC independently, standard check vector, default request bytes, both layouts, CRC-valid prefix, invalid/partial/oversize frames, loss recovery, rollover, parameter saturation and format change. Does not test actual MCU DMA/IRQ, SPI, GPIO, application integration or timing.
- Target build: owner reports code compiles and runs on HMI (2026-12-12, after dev2 checkout instructions). Exact locally built SHA, build log, compiler version, clean-build status and FLASH/RAM report not supplied; expected baseline e17220fd6f3f70e6c4e1f7ef6630b695ad384b7c. Assistant has not independently performed target build: ARM GCC unavailable and download hosts do not resolve in current environment. Existing generated Debug makefile has absolute linker path; existing tracked ELF/objects remain baseline artifacts, not proof of dev2 build.
- Hardware smoke test: owner reports firmware running with supply on, simple functionality tests ongoing, nothing extraordinary identified as of 2026-12-12. This is preliminary user-reported powered-system smoke testing only; exact supply conditions and individual encoder/display/UART recovery and format compatibility results not supplied. ST-LINK initially reported 'Target no device found'; owner resolved bad USB connection, no firmware defect identified. Actual installed main-board firmware, touch module and jumper population not confirmed. Use supervised low-voltage verification with HV disabled. Main board startup/loss-of-link hazard unchanged.

## Next
1. Obtain owner build size/clean-build evidence and establish reproducible independent cross-build and size check before future firmware integration on dev2 (reuse Desk Controller Arm GNU Toolchain 14.3.Rel1 and adapted isolated build script; acquisition blocked locally, CI fallback configured). Verify GPIO init and IOC regeneration; review ring/DMA timing and error recovery. Offline tests for application integration/encoder and receive loss cases; further separate transport, input and UI responsibilities (H54). Stage 1 not complete.
2. Bench test HMI with main board output disabled/independent safeguards, both legacy 10-byte and extended 19-byte telemetry (simulated UART first), unplug/reconnect, corruption, rollover logic, parameter edits and TX compatibility. Confirm no main firmware update needed.
3. Record build/test outcomes and update handover/backlog before moving to Stage 2; later complete stages 2–4 and reassess backlog with owner. Do not implement deferred features without agreement.

## Follow-up: build tooling and backlog (2026-12-12)
Owner approved reusing Desk Controller approach. Desk_controller_source main scripts/check_firmware_build.py and docs/ARM_BUILD_REPORT.json establish actual prior ARM GCC 14.3.Rel1 (build arm-14.174, GCC 14.3.1 20250623) compilation; historical GCC 13.2.Rel1 also used. The Strobe HMI adaptation is scripts/check_firmware_build.py; preserves existing Debug -O0/no LTO, linker script 64 KiB flash/32 KiB RAM, object order, includes, CPU flags. Run python3 scripts/check_firmware_build.py with --toolchain-dir /path/to/bin if needed. Script creates isolated build log/map/ELF/BUILD_REPORT.json, checks stale source lists and hashes inputs. Python syntax, CLI and simulated compiler orchestration/JSON tested; missing compiler and stale application source rejected. No actual ARM build: arm-none-eabi-gcc absent from PATH and searched locations, DNS for developer.arm.com and github.com unavailable in current container. Retry local acquisition when available or use approved CI fallback below; do not integrate further firmware before verified ARM link/size per owner's requirement. No firmware changes this session. H56 added: user-configurable effective discharge-bank capacitance, deferred for backlog review; current main dev hardcodes 400 uF. No wire change or control effect authorised.

## GitHub Actions fallback (2026-12-12)
Owner approved GitHub Actions as a fallback while retaining scripts/check_firmware_build.py. Workflow .github/workflows/hmi-build.yml runs only on firmware/build/test-related pushes to dev2 and temporary dev2-check/** candidate branches; no schedule, artifacts, caches, committed binaries or docs-only runs. Ubuntu 24.04 runner, official Arm GNU 14.3.rel1 archive with publisher SHA256 check, GCC 14.3.1 version check, native ASan/UBSan tests and isolated existing Debug -O0 target build. Logs and job summary show compiler, warnings, FLASH/SRAM usage and remaining capacity; linker memory-region output authoritative. Workflow read-only permissions, checkout pinned by commit. First real CI run must be inspected before declaring the fallback operational. No firmware changes in this configuration commit. Use candidate branch based on current dev2, verify exact candidate SHA succeeds, then fast-forward dev2 only if base unchanged. Do not count a queued or skipped run as a successful build. Stage 1 remains open.

CI run 48993273827 (ca52d408) failed at the build check after successful native tests and verified GCC 14.3.1 installation. Cause: obsolete, inactive Debug/Modules/subdir.mk references removed Modules/HMI_main.c. The checker previously scanned all fragments; updated to follow only subdir.mk entries included by Debug/makefile, keeping exact object-list and application-source validation. Added active makefile/fragments to fingerprints. No firmware change. Repeat CI to establish baseline; no memory result yet.

The first checker correction (98290cc) was malformed by a replacement-string escaping error; corrected immediately in the next build-tooling-only commit. CI must pass on the corrected revision before reporting a baseline.

Corrected checker CI run: https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48993451571 (exact candidate 4e99670b84e685459bd13412a25b7b57fb44d461). Started successfully; first full link/size baseline pending at documentation time. Check that run's final conclusion and logs before using this as a verified gate. Documentation-only updates must not trigger another build.

CI run 48993451571 passed native tests, toolchain verification and active source-list validation but stopped at the first compile because upstream Arm GNU GCC 14.3.1 does not support ST's -fcyclomatic-complexity flag. Removed only that diagnostic reporting flag from the independent checker; CubeIDE project flags remain untouched. This is not an optimization change. Run again for first full target baseline. Checkout v4 also emits a Node runtime deprecation warning; no checkout failure observed.

Latest corrected build attempt: https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48993575820 (3ae1de7d497d56b8e19a50cce82ddaab1881f6f7), started; full target link and memory baseline not yet confirmed. Documentation-only push a8d5a8732b91decb6fdf669c39dea2133f816370 had zero workflow runs when checked. First run had zero uploaded artifacts. Future source integration remains gated on a successful exact-candidate ARM build, plus native tests. No new firmware or compiled binaries committed.

## Verified CI baseline — 2026-12-12
GitHub Actions run 48993575820 (https://github.com/FLRHW/Strobe_HMI_source/actions/runs/48993575820) completed SUCCESS for exact commit 3ae1de7d497d56b8e19a50cce82ddaab1881f6f7. Native regression tests, vendor checksum, Arm GNU Toolchain 14.3.Rel1 GCC 14.3.1 (build arm-14.174), full target compilation and linking, memory report and tracked-file check all passed. Debug -O0, no LTO; upstream compiler omits ST-only complexity diagnostic. FLASH 55,744/65,536 B (85.06%, 9,792 B free); SRAM 18,824/32,768 B (57.45%, 13,944 B free), including reserved heap/stack; text 55,328, data 416, bss 18,408. Four firmware compiler warnings: ILI9341_driver.c lines 142 and 154 misleading indentation, 212 and 249 char array subscripts. Checkout also reports Node runtime deprecation (infrastructure warning, not a firmware warning). Zero uploaded artifacts verified. Latest code differs from compiled commit only by documentation. CI fallback is operational; future firmware candidates must pass before integration into dev2. Stage 1 remains open; H54/H55 further work and functional hardware checks pending. Investigate the four warnings during Stage 1; no firmware change in this documentation update.
