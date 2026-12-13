# Inter-board interface freeze — Draft B

## 2026-12-13 — FROZEN: Draft B inter-board interface; owner hardware acceptance 13/13 PASS

**Decision:** Freeze the active Draft B wire contract for HMI development, effective 2026-12-13. This is scoped interface acceptance, not production/system safety certification. This record supersedes all earlier pending-freeze, pending reset, startup overflow, pull-up modification and transient recovery acceptance notes. Owner reported all 13 checklist results PASS:
1. Additional 10 kΩ fitted from U81 INB to SL3.
2. R98 unpopulated.
3. Main-board ST-LINK programming including Connect under reset.
4. Width, frequency and supply requests behave as expected.
5. Capacitance changes acknowledged correctly.
6. Communication functional across representative operating settings.
7. HMI-only restart: main uptime continues increasing, non-default capacitance retained.
8. Main-only restart: HMI uptime continues increasing, retained HMI capacitance accepted by main.
9. Both boards restart: nominal 400 µF restored (current behavior; future persistence requirement unchanged).
10. No startup RX ring overflow.
11. Invalid B/I counter stable after startup.
12. Automatic recovery from occasional UART noise.
13. BUS and IPEAK remain visible during naturally observed brief UART noise.

Owner previously confirmed R62 unpopulated. R701 10k retained per intended modification; exact fitted values/measurement trace not independently inspected. Physical cause of UART NE and previous unexpected reset/disconnect behavior not established by these tests. Exact flashed commit IDs not explicitly supplied by owner; accepted firmware baselines inferred from agreed build/reflash sequence and repo history, not read back from targets. Hardware results are owner-reported; not lab instrumentation or exhaustive qualification.

**Baseline:** main firmware source 4d0e7f79ff52d06ceb260c3d72bb75c60951b55e, CI https://github.com/FLRHW/Strobe_main_source/actions/runs/49094929916 (FLASH 20952/65536 B, static SRAM 3600/32768 B); HMI firmware source 55622babb7562e9f6c13123f2639d7b267054f4b, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49102703300 (FLASH 54912/63488 B, static SRAM 20504/32768 B, calibration page protected). HMI host-test gate 7e77ab8e330e1599e036067725ac348aa4ad5a5e, CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49104242888 PASS all five groups and full ARM build, zero warnings. Shared wire header blob ec9f8e6e09822db8bf38ccfa4ef6d2dbcbfe982e verified identical. Subsequent changes only docs/host test infrastructure, no embedded source changes. No generated binaries. No new reflash required for freeze.

**Frozen scope:** canonical main docs/PROTOCOL_DRAFT.md (historical filename retained), numbered sections 1–8 and this freeze record: 115200 8N1; COBS zero delimiter; CRC16/CCITT-FALSE; 12-byte header; maximum 128 wire bytes; SETTINGS 0x35 (18 payload, 34 wire, nominal 10 Hz); TELEMETRY 0x36 (110 payload, 126 wire, nominal 20 Hz); DIAG 0x33 (40 payload, 56 wire, nominal 1 Hz both ways). Field offsets, widths, units, bounds, masks/provenance, two acquisition groups, session/request correlation, capacitance fields, freshness/recovery semantics frozen. Actual rates may jitter, no per-pulse completeness guarantee. Reserved CONTROL 0x34 remains inactive, no arm/clear/reset action or production authority approved. Do not reinterpret fields, silently change layout or add fallback legacy parsing. Incompatible extensions use new explicitly coordinated format ID after review, update docs/golden vectors/host integration and repeat relevant paired tests. Compatible internal improvements permitted with regression tests. Freeze does not preclude future reviewed extensions.

**Next:** HMI Stage 4A (H21/H22/H23/H24 plus H39 requested/configured acknowledgement and H56 cap UI as appropriate): raw telemetry-derived display with true valid/SIM/EST/overrange/sample age distinctions, strict session/request/result/tuple correlation, separate configured versus actual output, no false safety indication. Existing CAP ACK only matching accepted cap; current HMI1 format preserved. Then 4B USB streaming/diagnostics, 4C font/resource optimization as measured, 4D history/graphs/statistics, 4E persistence/presets. Capacitance persistent across full power cycles remains explicit future requirement independent of ordinary setpoints; current fallback 400 µF. Main storage/reconciliation and safe restored-config policy later. Main safe startup, deliberate arm/disarm, link-loss pulse inhibit with monitoring retained, independent hardware inhibit, protections, physical timer/acquisition validation, S26 disconnect behavior and U81 push-pull NRST contention review remain outstanding. No automatic re-enable on reconnect planned. Do not mistake link or ACK for safety. Do not intentionally reproduce noise on energized equipment; any further physical reset/disconnect work only with HV isolated/discharged verified safe and independent inhibit.

M02 interface freeze complete; M03 scoped functional link accepted; M04 minimum host integration complete (interactive simulator/real UART hardware not included); M05 intermediate functional acceptance as reported, not full physical timing/protection regression. No firmware changes or additional tests run in this documentation-only freeze.

Canonical specification: https://github.com/FLRHW/Strobe_main_source/blob/dev2/docs/PROTOCOL_DRAFT.md
