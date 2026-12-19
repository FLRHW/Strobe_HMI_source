# E23 independent limits policy foundation

Scope: non-integrated, native-testable integer evaluation logic. Main control and acquisition firmware are unchanged. This is not protective firmware and must not be flashed for intended HV operation. Pending confirmation of measurement source, missing prediction/startup behaviour, and actual collector cutoff implementation. Use E21/E22 for ongoing accepted logic-only runs.

- Generic selectable capacitor/lamp/both source evaluation (either valid exceedance triggers, unknown source cannot report clear).
- Units mJ and dW; strict greater-than threshold; off/warn/disarm reaction.
- Separate measured and predicted active, unknown, latched, disarm masks. Unknown data cannot clear a known exceedance or allow acknowledgement. Acknowledgement only clears inactive, known conditions. Engine returns requested reaction, does not arm, disarm or change pulse settings.
- Stored capacitor energy bound computed with upward rounding from validated capacitance upper bound and bus voltage upper bound, not a bound on lamp energy when external supply may contribute. Measured rolling average separate from projected E*f; no first-pulse safety assertion.
- Physical disarm integration, invalid-data/startup policy, collector fast path (ADC watchdog, blanking and real edge truncation accounting), storage/protocol UI and nonzero calibration/protection validation remain separate gates. No automatic frequency reduction, voltage adjustment or auto-arm.
- Native tests exercise bounds, source choice, threshold equality/above, invalid and stale state, latch acknowledgement, reaction transitions, arithmetic extremes and prediction.

Owner confirmed 2026-12-19: BOTH cap and lamp measured energy/power estimates are compared to common configured thresholds (either valid exceedance triggers). Permit first pulse when prediction unavailable due to reset/rearm/setpoint change; measured limits afterwards. This is not first-pulse protection. Forecast source and collector fast-path details still require integration and validation. No operation or release approval implied.
