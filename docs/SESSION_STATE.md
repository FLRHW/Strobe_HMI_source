# Session state — Strobe HMI

Date: 2026-12-12

## Branch and baseline
Repository FLRHW/Strobe_HMI_source. Owner requested all new development on dev2, branched from documentation commit 46b7847af346e4138a888bb434e6f2463e5581db on dev (original firmware c74395bad7188d6ca4ce79360540d4d885cdeb34). First Stage 1 implementation commit: 5a638730445a44a01884e229231277140705b2d4. The following housekeeping commit preserves original CRLF line endings in the existing CubeIDE files and records this exact implementation SHA; no semantic changes. Use git rev-parse HEAD for current HEAD. Neither dev nor main nor either main-board repo changed. H09/H10 approved for Stage 3: use pulse duration/WIDTH wording; no displayed duty-cycle percentage, no change to TX.

## Stage 1 increment
Implemented in source: H46 initialised inserted; H47 removed debug pin toggles, PA8/PA9 inputs and PA15 CS high (IOC and GPIO init); H48/H49 one-byte DMA receive with 128-entry timestamped ring, nonblocking gap/CRC parsing; H50 wrap-safe intervals and digit highlight expiry; H52 initial invalid measurements and missing legacy fields shown as dashes; H37/H38 pure legacy TX encoder and 10/19-byte receive format detection. Legacy power field is residual voltage, mapped to BRES; legacy POWER, ENERGY, VCOL unavailable. Existing command encoding, defaults, min/max and nominal 200 ms cadence preserved. TX buffer no longer rewritten while in flight. H54 partially completed by extracting pure protocol/timing/parameter helpers into headers, H55 partially completed by adding host regression tests. No Stage 2–4 work started.

## Testing
- Host GCC: `gcc -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined,address -I Core/Inc tests/test_hmi_logic.c -o /tmp/test-hmi && /tmp/test-hmi` passed for pure header logic and tests. Verified fixture CRC independently, standard check vector, default request bytes, both layouts, CRC-valid prefix, invalid/partial/oversize frames, loss recovery, rollover, parameter saturation and format change. Does not test actual MCU DMA/IRQ, SPI, GPIO, application integration or timing.
- Target build NOT performed: environment lacks arm-none-eabi-gcc and direct GitHub DNS access. Existing generated Debug makefile has an absolute linker path; regenerate via STM32CubeIDE and perform clean build. Existing tracked Debug ELF/objects are unchanged baseline artifacts, NOT built from dev2 source.
- Hardware validation NONE in this session. Actual installed main-board/HMI firmware, touch module and jumper population not confirmed. Do not flash before clean target build and supervised low-voltage verification. Main board startup/loss-of-link hazard unchanged.

## Next
1. Verify source and target clean build (CubeIDE), memory report, GPIO init and IOC regeneration; review ring/DMA timing and error recovery. Offline tests for application integration/encoder and receive loss cases; further separate transport, input and UI responsibilities (H54). Stage 1 not complete.
2. Bench test HMI with main board output disabled/independent safeguards, both legacy 10-byte and extended 19-byte telemetry (simulated UART first), unplug/reconnect, corruption, rollover logic, parameter edits and TX compatibility. Confirm no main firmware update needed.
3. Record build/test outcomes and update handover/backlog before moving to Stage 2; later complete stages 2–4 and reassess backlog with owner. Do not implement deferred features without agreement.
