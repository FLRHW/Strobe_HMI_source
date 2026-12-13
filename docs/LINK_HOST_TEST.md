# Draft B host-only link simulator

Run from HMI repository root on Linux:

```sh
python3 scripts/check_link_integration.py
python3 scripts/check_link_integration.py --main ../Strobe_main_source
python3 scripts/check_link_integration.py --scenario recovery
```

Requires Python 3 and GCC with ASan/UBSan. No hardware, serial ports, USB, external services or build artifacts needed. Default runs five deterministic scenarios. With --main, use an actual checkout matching the pinned main headers; otherwise exact snapshot copies with hash checks are used. See tests/peer_main/README.md. Native firmware CI runs this gate automatically.

- transactions: four settings, pending and configured/limited result, duplicate heartbeat, conflicting/stale/out-of-range IDs/tuples, wrong target.
- recovery: corrupted or lost frames, delimiter resync, preserved sequence gaps, TX pause, original freshness timeout, DIAG not freshness, explicit invalid measurements and bad masks.
- sessions: one-sided reset, cap adoption/resend, both reset default, token change and unknown token.
- provenance: genuine and simulated separation, estimates and overflow, sample generation dedup, disabled CONTROL.
- wrap: sequence, uptime, request IDs and freshness.

Host simulator exchanges actual encoded bytes with shared codec; uses actual main request/estimate headers and HMI snapshot/status/parameter helpers. It models endpoint scheduling, request construction, timer application, boot tokens, fixture telemetry generation and reference ACK/history consumers; does not compile the STM32 IRQ/DMA/ADC/timer runtime. No electrical, physical-output, real sample-rate or safety validation. Strict reference ACK is not implemented in installed HMI yet. No serial-connected simulator or interactive fault UI in this minimum increment. Data are synthetic host fixtures only. More scenarios may be added for Stage 4.
