# Stage 3 user interface — approved layout and first implementation

Owner accepted the interactive mock-up on 2026-12-12, with colors provisional until viewed on the real TFT. Remove the HOME instruction "Tap a setting to edit". Add a physical-button fallback for page navigation; touchscreen must not be required for navigation or calibration entry.

## Initial implementation (increment 1; superseded details below)

The 240 x 320 screen uses the existing 11 x 23 font and black background. The mock-up's larger card typography is approximated by fixed-size text rows, not a pixel-identical copy. Central RGB565 palette in hmi_screen.c, cyan requests, green recent measurements, yellow warning, muted gray unavailable values. Colors subject to owner hardware feedback.

- HOME: supply, frequency and WIDTH requested settings; EST WIDTH and WIDTH LIMITED (EST) if the current main firmware calculation predicts clipping; BUS/IPEAK summary. Fixed width display in ms during rotary digit editing. No duty-cycle percentage and no "Tap a setting to edit" instruction.
- MEAS: six existing measurement fields; recent confirmed telemetry gate hides stale/unavailable values with dashes. No raw/overrange reinterpretation; comprehensive diagnostics remain Stage 4.
- SET: touch calibration entry; status and RAM-only indication.
- DIAG: recent telemetry/frame format, USB read-only status, calibration status and uptime.
- CAL: dedicated three-target screen, no dashboard overlay. Three targets (20,41), (218,41), (218,257); calibration held in RAM, prior valid transform retained on failed recalibration. Tap and release each target after stable readings. After result, short taps display coordinates. Return via BACK or supply button. Uncalibrated touchscreen: hold a valid touch about 1 s to enter calibration; once calibrated use SET. No touch based parameter editing in this increment.

## Controls

Calibrated touchscreen: tap and release footer HOME/MEAS/SET/DIAG; in SET tap CALIBRATE TOUCH. Movement >20 pixels invalidates a gesture. Long calibrated touches are ignored. Footer hitboxes 60 px wide, y >= 294. Navigation actions only on release.

Physical fallback: supply encoder button short press on HOME selects/advances digit as previously (now on release); hold ~1 s then release cycles HOME → MEAS → SET → DIAG → HOME. 30 ms debounce, one mutually exclusive short/long event, no auto-repeat of this button. On SET a short supply press starts CAL; in CAL either short or long press returns to SET, canceling active calibration. Other encoder buttons/rotation remain unchanged on HOME; no parameter edits on other pages, during page transition, or until encoders have returned to idle following page change. Clear selected digits and reset decoder histories on page changes. Physical navigation works without a calibrated touch controller.

Renderer caches fixed-width rows and submits at most one changed row per foreground call (footer consists of four small DMA transfers), rather than blocking full-screen redraw for every page. Input gated until all rows of a new page/target are rendered. UART RX/TX and USB servicing continue between rows; actual timing requires bench testing.

## Width estimate

Both reviewed main-board main/dev branches calculate limit in us as 50 * floor(1000000 / frequency_centihertz). Display min(requested_width_us, limit), label EST WIDTH; warning only if requested exceeds estimate. This predicts the documented main calculation, not actual applied/acknowledged/measured width. Main timer behavior can differ (known open main faults). Requested value and original TX order/units/defaults/limits/CRC/nominal cadence unchanged. No new main commands.

## Next increments

H06 numeric keypad with draft, explicit APPLY/CANCEL and shared range validation; H08 parameter lock including encoder/keypad gating and deliberate unlock, never an output interlock; H11 automatic units (stable units during digit editing). H09/H10 initial implementation included, confirm wording and actual rendering. H28 persistence later. H07 acceleration deferred. H56 deferred. Stage 3 not complete.

## Bench checklist for increment 1

HV isolated and independent safeguards; unresolved S26 main-board disconnect fault means never disconnect/reconnect energized. Verify:
- HOME startup, correct requested values, all three encoders and digit underlines, short supply release.
- Long supply press/release cycles pages once per gesture, no extra digit select; navigation works before calibration, rotations/buttons off HOME cannot change requests. Compare USB STATUS before and after browsing.
- SET short supply press opens dedicated calibration, cancel/back via supply button, successful three target calibration and coordinate diagnostic; confirm interior/corner accuracy, RAM reset behavior.
- Calibrated footer taps navigate accurately; no navigation on drag or prolonged touch; return HOME and edit normally.
- Verify predicted width display for low-voltage test settings (e.g. 100 Hz, 8 ms -> est 5 ms), no duty-cycle text, no change to requested width reported over USB. Restore normal test settings. No claim of actual main applied width.
- Read-only USB STATUS, LED behavior and dashboard measurements remain operational; verify legacy absent fields if available, stale dashes with safe low-voltage simulation. No freeze/corruption, acceptable redraw responsiveness. Colors/layout feedback welcome. Do not energize HV for these UI tests.

## Owner feedback and revision 2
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

## Revision 3 — page layouts and immediate hold navigation
## Current status — Stage 3 page layout and immediate hold navigation (2026-12-12)

Working branch dev2. Owner confirms revised 60x44 touch navigation is much more reliable with finger (functional improvement, not a quantified reliability test). Other revision-2 retest results (RX flicker/counters, residual graphics, numerical alignment, width estimate, full stability) not separately reported.

Owner requested immediate page advance after 1 s supply-button hold, without waiting for release; requested frequency and pulse width on MEAS; no RX on SET; reorder calibration status/physical instructions; compact DIAG with one blank row after title.

Implemented exact candidate c0182d994e883ef88d004a8c09affa33100546d1 on dev2-check/ui-layout, based on 068aa3d54ee58f4e14b2cd1b9b19d5274513f04d. hmi_ui.h: 30 ms debounced button, start time from qualified raw press edge; emit long event once when held for 1000 ms, latch until debounced release, no short event on long release. Short events still on release. If foreground polling missed threshold before release, classify by observed release edge. No repeat, rollover safe. Page change/encoder gating unchanged. hmi_screen.c: MEAS row 1 blank, row 2 requested FREQUENCY, row 3 requested WIDTH (cyan, fixed alignment and units), rows 4–9 six measurements (green/muted), RX row 10. No actual applied/acknowledged frequency/width claim; read-only page. SET row 1 Touch: calibrated/not calibrated, row 2 blank, row 3 Tap SUP to calibrate (also touch hitbox y78..101), row 4 Hold SUP: next page (shortened to fit 21-character row), no RX. DIAG row 1 blank, rows 2–7 frame, USB, touch, uptime, RX errors, RX timeout; RX bottom unchanged. HOME/CAL and footer unchanged. No UART, USB, LED, clock, main-board or requested-value/range changes.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49007091910 SUCCESS for exact candidate: native ASan/UBSan tests include 1 s threshold, no repeat, bounce, no release action, subthreshold and missed-poll release classification, rollover, moved calibration hitbox. Full ARM GCC14.3.1 -Og/no LTO compile/link: FLASH 43,572/65,536 B (66.49%, 21,964 free; +124 B), SRAM 19,240/32,768 B (58.72%, 13,528 free; unchanged), zero compiler/linker warnings/artifacts, tracked-file check. Actual revised navigation/layout pending bench test.

Next: pull/build/flash, verify immediate single long hold navigation, short press/digit and SET calibration behaviour, MEAS requested rows and off-page edit prevention, compact SET/DIAG and earlier revision-2 RX/graphics/number checks. H09/H10 targeted warning check pending. H06/H08/H11 next, Stage 3 open. HV isolated; S26 unresolved, do not disconnect inter-board wiring energized. No main changes.



## Revision 4 — semantic colours and spacing
## Current status — Stage 3 semantic colours and spacing (2026-12-12)

Working branch dev2. Owner requested one blank row between SETTINGS and calibration instruction, both physical instructions grey and consistent colon wording, grey DIAG body text (not title/buttons), no RX on CAL, and semantic colour naming for future UI customisation. Implemented candidate c7ac9f77ee7e4a7a5bb22d732e3e8c03a56e35fb on dev2-check/ui-colours based on 425b1152cec4ed3cd635bee40e653abeead2d8f2. SET title row 0, blank row 1, grey Tap SUP: calibrate row 2, grey Hold SUP: next page row 3, blank row 4, white calibration status row 5. Status moved below instructions to satisfy requested title spacing. Touch calibration hitbox moved to y54..77 to match instruction. DIAG body grey, title/buttons unchanged, RX remains green/yellow according to reception state. RX hidden on CAL both during calibration and result view, as on SET; underlying reception tracking and status LED unchanged. Other layouts, encoder gestures, settings, protocols, main firmware unchanged.

Renderer compile-time semantic roles UI_SETPOINT (cyan), UI_MEASUREMENT (green), UI_INSTRUCTION and UI_DIAGNOSTIC (independent grey RGB565 0x9cf3), UI_MUTED, UI_WARN, UI_TITLE, UI_BG, UI_TAB, UI_ACTIVE_TAB and independent UI_RX_RECENT/UI_RX_STALE. H14 backlog expanded for future runtime semantic palette customisation, validated contrast, meaningful status distinguishability, default reset and persistence when available. No runtime theme editor or persistent settings implemented.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49008304366 SUCCESS for exact candidate: native ASan/UBSan tests including updated calibration hitbox boundaries; ARM GCC14.3.1 -Og/no LTO FLASH 43,588/65,536 B (66.51%, 21,948 free, +16 B), SRAM 19,240/32,768 B (58.72%, 13,528 free, unchanged), zero compiler/linker warnings, zero uploaded artifacts, tracked-file check. Hardware appearance and hitbox not yet tested. Earlier revision-3 immediate hold and layout results not explicitly confirmed by owner; larger finger navigation targets confirmed improved on revision 2.

Next: pull/build/flash and check latest layouts, immediate long hold, RX flicker and counters, graphics, number formatting, calibration and width warning as previously documented. H06/H08/H11 next; H14 remains deferred. HV isolated, S26 unresolved. No main changes.


## Revision 5 — alignment and optical glyph correction
## Current status — Stage 3 alignment; persistent calibration prioritised next (2026-12-12)

Working branch dev2. Owner requested right-align DIAG text values with numeric values, add colons to RX error/timeout labels, move HOME measurement rows immediately after EST WIDTH, correct capital I optical alignment and prioritise persistent touchscreen calibration in the next update.

Exact candidate 71d74d8f07036ebfba0c54eb0c5af8e08944c659 on dev2-check/ui-align based on 9d72b820dad5a37c2a1ba3c473a1a975709565c6. HOME BUS/IPEAK rows 6/7, immediately following EST WIDTH; conditional WIDTH LIMITED (EST) warning moved to row 8 so measurement positions remain fixed. RX remains row 10. MEAS layout otherwise unchanged. Font11x23 uppercase I top and bottom rows widened from 5 to 9 visible columns (0x1F00 -> 0x7FC0); same cell metrics and storage, globally affects capital I. DIAG right-aligns Frame, USB CDC and Touch values to same column 17 as numeric values, with minimum one blank after label. Uncalibrated DIAG abbreviated "not cal." to fit; full wording on SET retained. RX errors:/RX timeout: use common alignment helper, oversized counters display explicit >999999/>99999 lower bounds rather than overlapping label or truncating. Pure helper tests verify alignment, overflow and rejection of overlong strings. No protocol, clock, parameter, or calibration behavior change.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49009323558 SUCCESS for exact candidate: native ASan/UBSan regression, full ARM GCC14.3.1 -Og/no LTO compile/link FLASH 43,868/65,536 B (66.94%, 21,668 free, +280 B), SRAM 19,240/32,768 B (58.72%, 13,528 free, unchanged), zero warnings, zero artifacts, tracked-file check. Revised appearance not yet hardware tested; revision 4 feedback is requested refinement, not comprehensive acceptance.

Next priority H28 touchscreen persistence, before H06/H08/H11, per owner. Current firmware still RAM-only; no flash writes or linker reservation in this UI-only increment. Reviewed same MCU Desk_controller_source main Core/Src/touch_calibration.c and STM32G431K8TX_FLASH.ld as precedent: linker-excluded last 2 KiB erase page, versioned affine calibration record with CRC and final commit marker. For Strobe plan evaluate two reserved 2 KiB pages for preserving previous committed record across page erase/power loss, with explicit linker bounds, verified device geometry, version/dimensions/orientation, CRC and matrix validation, commit last/readback, append only on successful manual calibration, retain previous record on failure, load on startup, physical fallback if absent/corrupt. No automatic restoration of strobe requested parameters or output state. Budget 4 KiB if two-page design selected; confirm programming erase mode does not erase storage on normal firmware download; mass erase/older firmware may destroy calibration. Single-bank erase/program can stall execution and disrupt communications, so explicitly assess timing and bench test with HV isolated, no live inter-board disconnect (S26). H25/H27 and non-touch calibration remain later. H14 runtime palette deferred. No main changes. UI retest pending.


## Revision 6 — encoder button reliability
## Current status — Stage 3 encoder-button reliability fix (2026-12-12)

Working branch dev2. Owner reports UI layout fine for now (acceptance of current layout, not comprehensive regression); WIDTH and SUPPLY push buttons sometimes need several attempts to respond. Hardware cause not established. Inspection found the inherited 500 ms digit-selection lockout measured from last accepted action, including rotation, and sample-count-based WIDTH/FREQUENCY button matching that can repeat while held. This combination can ignore legitimate quick presses or unexpectedly advance digits during a long hold.

Candidate a6a08a77fa06542d7cc7c1ef3a4206a8ab132235 on dev2-check/encoder-buttons based on 46e026ea63f6393162869075de99c146bf49a974: common elapsed-time 30 ms press/release debounce for all three ADC-encoded buttons, WIDTH/FREQUENCY emit once on qualified press, SUP short on release/long once at 1 s as previously. Remove redundant 500 ms action lockout; 5 ms rotary gate, digit wrap, 60 s selection timeout, parameter bounds/defaults/units and off-page edit gating remain unchanged. Rotary decoder handles only direction patterns; partial gesture histories discarded while buttons busy, no rotation generated by button bin. ADC thresholds/configuration unchanged. Refresh time before input processing. No claim that hardware symptoms are resolved until bench retest.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49014622880 SUCCESS for exact candidate: native ASan/UBSan regression covers button bounce, held button without repeats, rapid successive presses, simultaneous independent buttons, rollover, immediate press after rotation, partial rotation reset and existing navigation; ARM GCC14.3.1 -Og/no LTO full compile/link FLASH 44,068/65,536 B (67.24%, 21,468 free, +200 B), SRAM 19,264/32,768 B (58.79%, 13,504 free, +24 B), zero compiler/linker warnings/artifacts, tracked-file check. No binaries committed. Hardware validation pending.

Owner queried 2 KiB reservation size. STM32G431K8 internal flash minimum independent erase unit is 2 KiB (ST RM0440 category 2, 32 pages in 64 KiB). Reassess earlier two-page proposal: prefer one reserved final page (0x0800F800..0x0800FFFF), 62 KiB application region, append-only versioned CRC/commit records, roughly 64 B per record (32 slots before headers/other settings). Preserve prior valid record during append failure; if power lost during full-page erase/rewrite, prior calibration can be lost; physical calibration fallback makes this acceptable for infrequent calibration, pending owner agreement/implementation. Share page with future preferences through a versioned compatible format, not independent writers. No persistence or flash reservation implemented yet; H28 touch remains next priority after button fix. No restoration of strobe setpoints. Ordinary programmer erase settings must preserve reserved page; mass erase will not. Assess single-bank flash stall/communication effects with HV isolated. S26 remains unresolved, no energized inter-board disconnects.

Next: owner pull/build/flash, test short WIDTH/FREQUENCY/SUP button repeated deliberate presses at intervals below 500 ms, immediate after rotation, hold WIDTH/FREQUENCY without extra digit changes, SUP long page change and silent release, normal rotation and off-page edit prevention. Check requested values unchanged by buttons; HV isolated. If still missed presses, inspect actual ADC bin levels and sample timing rather than relax thresholds blindly. Then H28 persistent calibration, before H06/H08/H11. UI layout accepted for now, previous targeted RX/graphics/width-warning checks not individually reported. No main changes.


## Revision 7 — persistent touchscreen calibration
## Current status — Stage 3 persistent touchscreen calibration (2026-12-12)

Working branch dev2. Owner confirmed encoder buttons respond more consistently after revision 6 and approved single-page persistent calibration; layout previously accepted for now. This is a reported improvement, not all individual button/timing checks re-run.

Implemented candidate 270a5306cf39963e3c3386c1aa05af9a429b5775 on dev2-check/touch-persist based on b163883f003ab5c7a42806f8a9e3490e63ddbad3. Initial candidate d786e6cb1e0457bb2e9bfad0154e300a9efde014 passed native tests but target compile failed on ECC interrupt-enable macro name. Corrected to G431 device-header FLASH_ECCR_ECCIE, also abort save if unrelated ECC flags present. Final exact candidate CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49015501840 SUCCESS: native ASan/UBSan tests, full ARM GCC14.3.1 -Og/no LTO compile/link, zero compiler/linker warnings, zero uploaded artifacts, tracked-file check. FLASH image 46,600 B (+2,532 B vs 44,068), application capacity 63,488 B (62 KiB), 16,888 B free, 73.40% application usage. Physical flash 65,536 B including 2,048 B reserved NVM. SRAM 19,304/32,768 B (58.91%, 13,464 free, +40 B); not measured stack peak. Linker reports HMI_NV zero loadable bytes; independent checker verifies file-backed ELF PT_LOAD physical ranges do not intersect reserved page. No generated binary committed.

H28 touch: linker excludes last 2 KiB erase page 31, 0x0800F800..0x0800FFFF, from both Debug/Release application link (same linker script), symbols/asserts and runtime check for exact 64 KiB device/geometry. No option byte changes, no mass erase. 32 x 64 B append-only records with magic/version, width 240, height 320, MADCTL orientation 0x88, six Q16 coefficients, reserved word, CRC32 and complement, final 8 B commit marker. hmi_cal_record.c pure record validation and latest valid scan; invalid/unreadable/torn slots consumed and never filled before later occupied records. hmi_cal_store.c target HAL flash unlock/lock, doubleword programming, readback validation, skip identical stored coefficients, avoid programming all-ones doublewords, append after last occupied/attempted slot. Erase only page 31 when all slots consumed during successful explicit calibration. Reserved storage is one journal; future preferences must share compatible format, not independently erase it. H28 encoder portion deferred. No strobe setpoints or output state persisted/restored.

Boot load valid record in hmi_touch_init; invalid/absent => physical fallback unchanged. Only final qualified third target release with valid matrix invokes save. CAL result "Saved to flash" or "NOT SAVED (RAM)"; SET shows saved state; failed write leaves new usable RAM calibration, prior committed record remains if append failed (unless page erase occurred). Calibration failure/cancel preserves existing transform and does not save. Added "Isolate HV for cal" guidance on SET/CAL. Actual flash and readback/boot behavior not bench-tested. Single-bank flash programming and especially erase can stall execution and cause UART/USB interruptions or RX loss; do calibration with HV isolated/discharged and verified safe. S26 main fault remains unresolved; no energized inter-board cable disconnect. No new output interlock. A power failure during full-page erase can lose calibration; CRC protects logically torn records, not guaranteed recovery from every physical flash fault. Guarded reserved-page ECCD NMI handling (only explicit read, matching page, no CSS/system-flash flag) and corrected-ECC rejection added to prevent damaged record acceptance; actual ECC fault-injection behavior unverified, unrelated NMI retains original handler. Native simulated unreadable slot is not actual silicon ECC test. New RAM calibration may be usable but not stored when save fails.

Native tests include blank journal, valid encode/decode, each partial doubleword boundary, corrupt each word, unreadable slot, append ordering/gap, full page, erased page, invalid matrix; no on-target HAL erase/write test. Normal selective sector erase/download should preserve page 31; actual CubeIDE programmer settings need bench verification. Full chip erase or old firmware linking across reserved space can destroy calibration. Keep linker reservation if CubeMX regenerates files; build checker rejects overlap.

Next: owner pull, clean/build/flash, isolate HV, calibrate once, confirm "Saved to flash", return HOME and navigate; reset and power cycle HMI with HV isolated, verify calibrated status/navigation without recalibration, check short/long buttons, USB/LED and RX counters. Optional ordinary selective firmware reflash retention test; do not intentionally power cut during programming or force 32 recalibrations just for test. No bench claim for real erase rollover, physical power loss or ECC injection. H06/H08/H11 next after H28 touch acceptance; H25/H27/H14 and encoder calibration later. Stage 3 open. No main-board changes.


## Revision 7 — owner hardware acceptance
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


## Revision 8 — numerical keypad and parameter lock
## Current status — Stage 3 H06 keypad and H08 parameter lock (2026-12-12)

Working branch dev2. Owner additionally reported "reflashing tested and calibration persists" after the six H28 touch tests passed. Firmware-download retention accepted for the owner's current programming procedure; exact erased-sector log, local firmware SHA/build size and programmer settings not supplied. No hardware rollover/erase interruption or physical ECC fault injection claimed. Touch portion H28 accepted; encoder portion later. Preserve the reserved final page and existing record format.

Exact candidate 4166b54c896690e238e3f43d698ee0438191c5c0 on dev2-check/keypad-lock based on 9de6fc5e275fc7426cd77fcaba9f1c0c0bc0cab0. H06: tapping one of three HOME requested rows (y54..125, whole row, supply/frequency/width) opens dedicated modal keypad if unlocked. Existing requested value prefilled; first valid numeric key or decimal replaces it, initial DEL clears, subsequent DEL removes last character. WIDTH in ms (0.010..800.000, 3 decimal places), FREQUENCY in Hz (0.05..200.00, 2 decimal places), SUPPLY in V (400..1000, integer, decimal key disabled). Exact integer conversion to existing wire units, common bounds, no rounding/clipping, reject empty/trailing decimal/excess precision/out-of-range/oversized values. Draft length <=9 chars. Invalid APPLY displays INVALID / RANGE, stays modal; requested value unchanged. Only valid explicit APPLY commits one selected parameter; CANCEL or SUP short/long exits to HOME without changing requested value. Existing UART continues using committed requested parameters; no new commands, no automatic apply or nonvolatile setpoint storage. Off-page encoder editing remains disabled. No automatic unit scaling yet.

Keypad uses 12 cells 80x48 at y78..269 and 120x44 footer at y276..319, central 8 px inactive boundary for CANCEL/APPLY. Header uses existing 11x23 font and current semantic palette, three rows (title, NEW draft, range/error). Incremental DMA-buffer-sized clear on entering/leaving keypad to avoid old row/cell remnants; draw one strip/cell per foreground iteration, subsequent typing redraws changed header only. Touch input gated during redraw, discard contacts during not-ready period until release. Actual appearance, latency, finger reliability and regression pending bench.

H08: SET rows 7/8 (y174..221) show lock state and Tap WIDTH: lock/unlock instruction; touch either row or short WIDTH encoder press on SET. Lock immediately clears selections and resets input histories, gates both shared parameter setter and encoder event logic. Unlock requires separate modal confirmation, touch UNLOCK or new WIDTH short press; CANCEL or SUP short/long retains lock. HOME displays yellow PARAMETERS LOCKED; no setpoint row opens keypad while locked; all encoder edits blocked in model as well as coordinator. Navigation, calibration, measurements, USB STATUS and LED unchanged. Session-only lock defaults OFF on reset; not output inhibit, interlock, security authentication or persistence. No flash writes for lock/keypad and no change to calibration journal or main-board firmware. Shared minimum/maximum helpers used for rotary and direct entry; same defaults/ranges, wire order/CRC/units and nominal TX cadence. Page changes discard drafts and reset digit selections; idle encoder rearm retained.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49016750411 SUCCESS for exact candidate: native ASan/UBSan tests for valid/invalid decimal conversion, prefill, DEL, excess precision/ranges, draft isolation, locked direct and rotary edits, unlock clear selections, keypad/home/lock hitbox edges and modal navigation, all existing tests; full ARM GCC14.3.1 -Og/no LTO compile/link. FLASH 49,848/63,488 B application (78.52%, 13,640 free, +3,248 B); reserved 2,048 B page unchanged and no file-backed ELF load overlap; SRAM 19,328/32,768 B (58.98%, 13,440 free, +24 B); zero compiler/linker warnings/artifacts, tracked-file check. Native tests cover pure logic, not physical input/rendering or full peripheral integration. No generated binary committed.

Next: owner pull/build/flash; with HV isolated/discharged and verified safe, test all three keypad parameters at nominal/range boundaries, draft cancellation, invalid entries, DEL and decimal precision, compare USB STATUS before/during/cancel/after APPLY, physical cancel, no stray edits on returning HOME. Lock via touch and physical WIDTH, check every encoder and keypad blocked, navigation/measurements remain, cancel unlock then confirm via touch/physical WIDTH, normal edits restored, reset defaults lock OFF and retains calibration. Check screen clearing, responsiveness, RX/USB/LED. No live HV tests, S26 unresolved; never disconnect inter-board wiring energized. H11 next after H06/H08 hardware validation. Stage 3 open. No main changes.


## Revision 8 — owner hardware acceptance and startup issue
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


## Revision 9 — startup encoder rearm
## Current status — H53 startup encoder rearm and ADC diagnostics (2026-12-12)

Working branch dev2. H06/H08 owner 16/16 functional checks recorded in parent documentation commit 32f2de59dd23ba53577537d74c3af037b1a56c75, with post-reset encoder issue open. Owner subsequently reproduced nonresponsive encoder push buttons after another reset while touchscreen responded immediately. Exact affected channels, ADC values, duration and reset method not specified; not a global UI freeze by reported observation. Setpoint retention is not implemented by design; default requests and lock OFF after reset unchanged. H28 touchscreen calibration retention across reset/power-cycle/reflash hardware accepted.

Exact source candidate 9ddd15c242de99161c029f6b787a1d437c44b15e on dev2-check/encoder-rearm. Existing global home_armed depended on simultaneous bin 7 and released buttons across all three channels, an unnecessary coupling. Replace with independent per-channel bitmask; qualified released bins 4..7 accepted for rearm, only after processing scan events, so pending release cannot edit on same rearm scan. No threshold or direction pattern changes; clear partial decoder histories when edits disallowed/while pressed. Reset mask on page changes and lock transitions, keep lock/off-page and screen-ready gating; supply long navigation unaffected. This removes a plausible startup inhibit, not a proven explanation of observed hardware issue.

Also address ADC/DMA sampling ordering: explicitly allow 1 ms regulator settle before calibration (generated empty loop may be optimized away); clear ADC EOS/OVR at startup; disable channel 1 DMA interrupts (foreground polling), clear flags before enable. Foreground consumes complete three-channel scan only if ADC EOS and DMA TC1 and no TE1, memory barrier before copy, clear flags then launch next scan. ADC EOS alone did not guarantee final DMA write. No clock/sampling-time/threshold changes, no automatic peripheral recovery if scan stalls. ADC diagnostic in DIAG rows 8/9: ADC W/F/S: OK or STALE (no complete scan within 100 ms); raw ADC/bin fields WIDTH/FREQ/SUPPLY refreshed every 200 ms; stale retains last completed snapshot. Example 4095/7 4095/7 4095/7, released normally bins 4..7, pressed <=3. ADC OK means recent completed scans, not calibrated analogue input health. If symptom recurs, use touch to navigate DIAG without resetting, report status and all three ADC/bin fields at rest and while holding affected buttons ~1 s; test whether SUP long press navigates if practical. If stale, investigate ADC/DMA state rather than changing thresholds. If values respond but no edits, investigate gate/event path. Hardware behavior pending validation.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49018336993 SUCCESS exact candidate: native ASan/UBSan includes independent rearm with held/mid-detent channels, lock/page/readiness gating, qualified release after transition, existing tests. ARM GCC14.3.1 -Og/no LTO FLASH 50,312/63,488 B (79.25%, 13,176 free, +464 B), SRAM 19,344/32,768 B (59.03%, 13,424 free, +16 B), reserved 2,048 B page unchanged, no ELF overlap, zero compiler/linker warnings/artifacts, tracked-file check. Native tests validate pure logic, not physical ADC/DMA behavior. No binaries committed.

Next: owner pull/build/flash, with HV isolated/discharged and verified safe, repeat several resets, test all three buttons and rotations soon after HOME fully drawn, try independent channels while one held, check DIAG ADC and lock/keypad/navigation/calibration/USB regression. If problem repeats, collect DIAG details before resetting. H11 planned after startup issue resolved. Stage 3 open; S26 unresolved, no energized inter-board disconnect. No main-board changes.


## Revision 9 — owner startup retest
## Current status — H53 startup encoder follow-up accepted provisionally (2026-12-12)

Working branch dev2. Owner reports "I could not reproduce the issue with the latest firmware" following the independent encoder rearm and ADC/DMA completion correction. Treat the previously intermittent post-reset button nonresponse as provisionally resolved, not a proven root cause or exhaustive reliability validation. Exact flashed SHA, reset count/type, test duration, per-channel observations and HV conditions were not supplied. No new firmware changes. Retain DIAG ADC freshness/raw/bin diagnostics; if issue recurs, capture those readings before resetting, including released and held affected buttons. H53 startup follow-up no longer blocks Stage 3; other decoder improvements deferred. H06/H08 prior 16/16 functional checks accepted, H28 touch persistence including reflash accepted, UI layout accepted for now.

Source baseline remains 9ddd15c242de99161c029f6b787a1d437c44b15e, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49018336993, FLASH 50,312/63,488 B application (13,176 free), reserved 2,048 B calibration page, SRAM 19,344/32,768 B (13,424 free), zero compiler/linker warnings/artifacts. Documentation-only update; no rebuild or reflash needed. Setpoints still reset to original defaults and lock OFF by design; touch calibration persists.

Next planned Stage 3 implementation: H11 automatic unit scaling (width us/ms, power W/kW), preserve exact requested integer values, digit-selection alignment and editing behavior, keypad validation, wire units and protocol. H09/H10 targeted width-limit check not separately reported; retain in remaining validation. No automatic setpoint restoration. Stage 3 remains open. S26 unresolved; test with HV isolated/discharged and verified safe; no energized inter-board disconnect. No main-board changes.


## Revision 10 — automatic unit scaling
## Current status — H11 automatic unit scaling implemented (2026-12-12)

Working branch dev2. Owner approved proceeding with H11 after provisional acceptance of startup encoder fix. Exact source candidate 10c2811f43f3cb0314af714a509610450a731869 on dev2-check/auto-units based on a52aae5758a7fe910ffd4815be257573d414f460. Automatic WIDTH on HOME/MEAS and EST WIDTH on HOME: integer us below 1000 us; ms with three decimal places at or above 1000 us. Valid POWER on MEAS: integer W below 1000 W; kW with three decimal places at or above 1000 W. Invalid/stale power shows ---- W rather than scaled stale value. Existing power clipping at 9999 W remains (H21 later); no new raw telemetry behavior. Frequency Hz and voltage V unchanged. All values remain integer wire units, no floating point or rounding. Right edge, two-character units field and suppressed leading zeros retained.

HOME WIDTH unit latched on first active digit selection and retained while selection active, including threshold crossings in either direction. Six digit indexes still correspond to powers of ten in us; underline accounts for decimal point only in ms. On timeout (existing 60 s), clear/page change/lock or successful direct set, unit auto-selects again. EST WIDTH scales independently (and remains an estimate, not applied acknowledgement); MEAS width auto-selects independently. Keypad captures HOME width unit at opening (including active encoder selection); fixed until exit. us mode integer 10..800000, disabled decimal key; ms mode 0.010..800.000, up to three fractional digits; both access full range and preserve original validation/explicit APPLY/CANCEL. Frequency and supply keypad unchanged. Byte-indexed font slot 0xB5 repurposed for micro glyph (previous bitmap was not µ); no font storage increase, no UTF-8 in TFT strings. Actual glyph legibility pending hardware. No changes to UART/USB/status/LED, lock, calibration record/reserved page, ADC acquisition, main-board or startup defaults. No additional flash writes.

CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49019450054 SUCCESS exact candidate: native ASan/UBSan covers width/power 999/1000 boundary, exact formatting, max power, stale display format, latched unit across both directions and timeout/clear, underline positions, keypad opening with latched unit, full range in either mode, invalid entry and lock regression. Full ARM GCC14.3.1 -Og/no LTO FLASH 50,752/63,488 B (79.94%, 12,736 free, +440 B), SRAM 19,352/32,768 B (59.06%, 13,416 free, +8 B), 2,048 B reserved calibration unchanged, no ELF overlap, zero compiler/linker warnings/artifacts, tracked-file check. No generated binaries. Actual rendering and input behavior pending bench.

Next: owner pull/build/flash, with HV isolated/discharged and verified safe, confirm default 20 us, glyph, width 999/1000 and exact integer keypad entries in both units, encoder crossing both ways with fixed unit/underline and reformat after clear/page change, cancellation and lock, calibration retained, MEAS power scaling if safe simulated telemetry available. Targeted H09/H10 estimate warning test still pending: requested 8 ms, 100 Hz -> EST WIDTH 5.000 ms, warning, requested USB value unchanged; use isolated low-voltage setup, restore normal test settings. Do not energize HV solely to exercise power display. H53 provisional startup resolution retained; if recurs collect DIAG before reset. H11 is final planned Stage 3 implementation, stage open until bench acceptance and outstanding targeted checks reviewed. S26 unresolved, no energized inter-board disconnect. No main changes.


## Revision 10 — owner hardware acceptance and Stage 3 completion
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

