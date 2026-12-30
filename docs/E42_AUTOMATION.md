# E42 verified capture and one-way operator-assisted control

E41 Main firmware 2.0.21 remains unchanged. HMI 2.1.27 adds a production USB-only reduction and DISARM route, not a new Main protocol or debug lease. Keypad range display manually accepted by owner after E41 numerical and logic-only tests.

## Command rules and limits

- No new ARM/enable, increase, restore, reset, calibration or protection override command.
- R42 accepts absolute centihertz / microseconds and a nonzero 16-bit tag. Firmware refuses if either target exceeds the current confirmed tuple, out of Main range, or HMI is not on HOME/unlocked. Requires RUNNING, fresh compatible peer, no pending command/config, no fault, no calibration or debug lease, and matching UI and last acknowledged Main request.
- D42 uses existing Main DISARM, revokes pending local arm, takes precedence over a queued reduction. HMI receives command in bounded mailbox. USB report op45 provides tag/operation/result/requested values. Acknowledgement means HMI accepted the command, not physical confirmation.
- Script verifies accepted settings, exact FW pair, capacitance, saved calibration, inhibited startup and session identity; operator enables on HOME. One optional strictly non-increasing profile follows the first capture. Both phases are recorded with snapshots. No retry of output commands, no automatic rearm, no setting restoration.
- Running reductions are confirmed within max(8 s, old pulse period + 4 s), rather than a fixed 8 s. A 0.05 Hz profile may need up to one 20 s period before the new timing is committed. The host aborts on an unexpected stopped state or profile; existing session/fault/stream checks remain. The timeout is recorded in JSON. ACK alone is not confirmation.
- Final DISARM is attempted once after verified starting context, including interruption/error, and must be followed by fresh inhibited/pin-low status and unchanged pulse count. Disconnection or failed acknowledgement is explicitly reported as unverified, not inferred safe. Pre-disable diagnostics are retained. Not an independent over-duration limiter or emergency stop; software/communications can fail.

## First hardware qualification (HV isolated)

Manually set frequency and width and keep output disabled, HOME, parameters unlocked. Ensure configured capacitance matches the argument. Example isolated logic profile with 1 Hz / 1000 us reduced to 0.5 Hz / 100 us, 2 uF setting:

```sh
python3 scripts/e42_observe.py --port "$PORT" --expect 100,1000 --cap-uf 2 --reduce-to 50,100 --seconds 10
```

Only manually enable after READY. The script will verify reduction and disarm; no other manual action should be necessary. Upload JSON. No HV qualification from this test. A mismatch on initial profile must fail before READY with actual telemetry printed. The ordinary passive E40 script remains intact.

## Offline raw comparison

```sh
python3 scripts/e42_replay.py e40-observe-20261229-191214-009821.json
```

The E42 recorder includes raw comparison automatically. This is a floating-point diagnostic approximation (2 us sample period, E41 guarded interval and qualified current tail, median residual, stored voltage knots and current fit/nominal conversion), not bit-exact firmware arithmetic. Only matching peer, pulse ID, generation and complete unambiguous capture pairs with full short-pulse sample window and valid summaries are compared. Long pulse interiors cannot be reconstructed by edge captures; missing/invalid coverage is explicitly counted. If calibration changes, comparisons are skipped. Compare raw replay against firmware, not substitute for electrical calibration or protection validation.

CI: native parser/monotonic and host profile/replay checks plus existing ARM build and regressions. Local tests and replay of 16 E41 pairs passed; exact ARM build and hardware validation pending until results recorded.
