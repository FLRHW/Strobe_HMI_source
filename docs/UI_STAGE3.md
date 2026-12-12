# Stage 3 user interface — approved layout and first implementation

Owner accepted the interactive mock-up on 2026-12-12, with colors provisional until viewed on the real TFT. Remove the HOME instruction "Tap a setting to edit". Add a physical-button fallback for page navigation; touchscreen must not be required for navigation or calibration entry.

## Current implementation (increment 1)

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
