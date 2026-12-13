# HMI USB legacy status interface

Stage 4B v2.1.3 preserves the HMI1 record. For new commands and streaming see [USB_PROTOCOL.md](USB_PROTOCOL.md). Historical Stage 2 documentation follows.

# HMI USB read-only status interface (Stage 2)

USB CDC virtual serial port, independent of the inter-board UART (115200 baud in paired draft A; formerly 9600). Host line coding is accepted as USB metadata only and never changes the main-board UART. No commands are forwarded to the main board.

Send exactly `STATUS\n` (LF or CRLF; uppercase). Response is one ASCII CSV line ending CRLF, without an echo:

```
HMI1,12345,1,126,20,100,600,599,12,45,12,550,8
```

Fields in order: schema HMI1, uptime_ms (32-bit wrapping), recent_confirmed_telemetry (0/1), telemetry_frame_bytes (0/126 in paired draft A; historical 0/10/19), requested_width_us, requested_frequency_centihertz, requested_supply_V, bus_V, power_W, ipeak_A, energy_J, bres_V, vcol_V.

Requested values are HMI setpoints, not main-board acknowledgements. Measurements are the existing display-limited values, not raw or calibrated telemetry. Invalid, unavailable or stale (1000 ms without confirmed data) fields are NA; legacy power/energy/vcol unavailable. This freshness gate is for USB/LED only; dashboard staleness indication remains H22. Link status does not establish output state, voltage safety, command application, or actual link integrity.

Only STATUS is recognised; all other input ignored, no write/arm/start/stop/control commands. Parser is bounded, packet fragmentation supported, malformed lines discarded until LF. One pending request coalesces multiple queries; disconnected/busy USB may drop a response; send one request at a time and retry after a timeout. No streaming yet (H31). No new dependencies.

For Linux bench testing with HV isolated and independent safe conditions, use a data USB cable on the HMI port (not ST-LINK); confirm CDC enumerates /dev/ttyACM* and the HMI has its normal low-voltage power supply. Open a serial terminal at 115200 8N1, send STATUS followed by newline. Reopen and retry on disconnect. Check that arbitrary commands do not change requested values. USB and status LED require hardware validation.

Status LED (active-low PA0): short 100 ms heartbeat each second when confirmed telemetry received within last 1000 ms; 250 ms on/250 ms off when waiting, stale or explicit receive loss. Off during early startup is not a safety signal. It indicates HMI telemetry reception only; never use to infer HV/output state.

### No-install Linux test (owner verified)
```bash
stty -F /dev/ttyACM0 115200 raw -echo -hupcl
exec 3<>/dev/ttyACM0
printf 'STATUS\n' >&3
read -r -t 3 response <&3
echo "$response"
exec 3>&-
```
Owner result on 2026-12-12: HMI1,419011,1,19,20,100,600,0,0,0,0,0,0. A replacement data cable resolved missing enumeration. Exact flashed SHA and HV conditions not reported. Do not use measurements to infer electrical safety.

Owner test 2026-12-12: /dev/ttyACM0 present after requested USB reconnect procedure; INVALID, STATUSX and HELLO each ignored (1 s read timeout); following STATUS returned HMI1,238410,1,19,20,100,600,0,0,0,0,0,0. PASS for invalid-command rejection and subsequent valid communication. Reconnection procedure inferred from submitted results, physical unplug/replug not separately stated; requested values unchanged relative to prior reported STATUS. Exact local SHA and HV conditions not supplied. No unsafe output inference.

## Paired draft A
HMI1 field order, units and read-only command preserved, frame count 126 or 0 stale. Host parsers restricting old lengths need update. Genuine display-limited readings only; synthetic/raw values retained internally, not yet exported. Draft native tested, historical hardware results above do not validate the new transport.
