# Session state — Strobe HMI

Date: 2026-12-12

## Branch and baseline

Repository: FLRHW/Strobe_HMI_source; working branch: dev. Firmware baseline commit: c74395bad7188d6ca4ce79360540d4d885cdeb34 ("Updated to exchange more data w main board"). The commit introducing this document is documentation-only, so the firmware baseline remains the same; obtain current full HEAD via git rev-parse HEAD. No source/build changes in this session. Default branch main remains untouched. Main firmware reviewed at dev 7e4186e162bf811e9f2bf33d26a0fe06d4d7cd5f and main ebcbdb50625514458a668631c64c6ba914800e96.

## Completed this session

- Static review of HMI/main hardware and firmware repositories, their relevant branches, schematics/netlists, README/changelog and available issue history.
- Documented architecture, legacy UART protocol, safety limits, compatibility rules, historical findings and durable workflow in PROJECT_HANDOVER.md.
- Added complete H01–H55 backlog and wider system feature inventory in FEATURE_BACKLOG.md.
- Owner accepted initial stages 1–4 except H09/H10 pending explanation. After stages 1–4, review updated backlog together before starting deferred work.

## Implementation and test status

| Category | Status |
|---|---|
| Existing implemented in reviewed source | Encoder digit edits, TFT text dashboard, ADC DMA, UART TX/RX CRC, uptime; dev six-field telemetry decode; CDC stack initialisation only |
| Newly implemented | None (documentation only) |
| Offline-tested | None in this session; no compiler or unit-test execution |
| Hardware-validated | None in this session; working prototypes reported in hardware README but exact revision/firmware and results unverified |
| Planned | Approved stages 1–4 (see backlog); H09/H10 pending |
| Deferred / blocked | Other H-items and system items; do not modify main firmware; actual installed touch controller/jumpers and firmware refs not confirmed |

## Known problems / risks

See PROJECT_HANDOVER.md for details. Stage 1 fixes: uninitialised local, debug pin conflicts, UART race and blocking resync, rollover, initial invalid measurement display. Main dev ADC1 initialisation regression, startup output, and loss-of-link behaviour are main-side problems; no HMI workaround can guarantee safe shutdown. Existing packet formats differ between main/dev; validate both without modifying outgoing wire format. No applied-parameter or protection acknowledgement from legacy main board.

## Next actions

1. Explain H09/H10 and record user's decision; these remain excluded until explicitly accepted.
2. Begin stage 1 with source/build baseline inspection, a small modular design, test fixtures for legacy UART/parameter behaviours, target build/memory baseline if tools available, and small reviewed commits. Preserve functionality and unchanged TX bytes/limits/cadence.
3. Verify stage 1 offline and record build and test evidence; obtain bench validation where appropriate before proceeding with hardware-dependent features. Then progress through stages 2–4 in order.
4. Revisit backlog with owner after stage 4. Update handover, session state and backlog after significant changes and before ending each development session. Record actual committed source, test commands/results, unresolved items and next steps.
