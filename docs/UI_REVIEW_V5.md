# HMI UI review revision 5 — 2026-12-18

[Open standalone interactive mock-up](ui/strobe-hmi-review-v5.html). Supersedes [revision 4](UI_REVIEW_V4.md); all previously agreed pages and behaviour retained. Design-only; no firmware source changed.

## Encoder navigation proposed for review

- HOME: existing rotary setpoint edits and short press digit selection; hold WIDTH for 1 s to disable output immediately or open explicit enable confirmation; hold FREQ for 1 s to open limit status. SUP navigates top-level pages (tap) and subpages (hold).
- SET and calibration menus: WIDTH rotation moves the highlighted button, short press activates; SUP short press returns from submenu. Top-level navigation unchanged. White focus outline preserves semantic text colours.
- Keypad: WIDTH rotates across keys, FREQ up/down; WIDTH press enters highlighted key, WIDTH hold applies, SUP press cancels.
- Confirmation: WIDTH confirms, SUP cancels. Hold consumes the short action. Parameter lock does not prevent disabling output or inspecting limits. Warning does not replace the current screen or change edit/focus.
- These mappings are prototype proposals, not yet approved firmware behaviour.

## Calibration and alignment

- Mock capture uses entered reference as simulated measurement; no artificial mismatch against an unrelated simulated source. Zero-first, duplicate and maximum point checks retained. Real ADC/reference validation is unchanged.
- REVIEW / SAVE FIT remains active where a valid stored calibration exists even without draft points. Review valid new draft before explicit save/reset; stored-only review is read-only, no write or reset. Incomplete draft does not overwrite stored fit. Mixed BUS/COL selections may review stored data; saving both requires valid drafts for both. Selection of individual channel permits independent calibration.
- Voltage and current review: align point counts with numerical max values using a reserved unit column. Remove “Output stays disabled.” from review only; actual interlock remains unchanged.
- DIAG numerical columns aligned, including firmware/link screen; FAULT CODE: and PULSE COUNT: labels now include colons. Footer buttons use consistent height.
- Current mock calibration follows existing zero/optional gain model; voltage supports 2–10 points. Actual calibration validity and hardware checking remain firmware responsibilities.

## Verification

JS syntax and scripted DOM/state regression passed (stored and draft calibration, 0/600 V and 0/10 A captures, review/save, simulated enable/disable, encoder menu/keypad navigation, DIAG labels). Not hardware-validated; final LCD fit, font metrics and physical encoder timing require later firmware testing. No change to E17 hardware or pulse generation.
