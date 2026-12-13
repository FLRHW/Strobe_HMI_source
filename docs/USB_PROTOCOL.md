# USB application interface — Stage 4B (HMI v2.1.3)

Read-only with respect to strobe operation. USB CDC, ASCII, LF or CRLF command termination; output CRLF. Independent of frozen inter-board UART, no commands forwarded to main. Not an output inhibit or a safety indicator. Keep HV independently inhibited, isolated/discharged and verified safe for development tests. No remote configuration, arm/disarm or fault reset in this revision.

| Command | Response |
|---|---|
| STATUS | Unchanged HMI1 format (see USB_STATUS.md) |
| INFO | INFO2 firmware/reset/capabilities |
| MEAS | HMI2 full snapshot |
| CONFIG | Same HMI2 snapshot, including requested/reported configuration |
| DIAG | DIAG2 counters and ADC readings |
| HELP | HELP2 comma-separated command list |
| STREAM START | Enable/renew stream, no separate acknowledgement |
| STREAM STOP | Disable stream, no separate acknowledgement |

All commands exact uppercase; malformed, overlong, unknown lines ignored until LF. Queries coalesce by type, prioritized over stream; responses may be delayed while CDC busy. One foreground attempt per 10 ms at most; no waiting for USB or unbounded queue. Stream nominal maximum 20 snapshots/sec, no backlog/replay, 5-second renewable lease (host should renew START every 2 s); reinitializing USB cancels stream. Last START/STOP within a receive batch wins. On PC disconnect, close may not cause device deinit immediately; lease expires. USB TX copies complete response to persistent existing buffer before submission. Not every acquired pulse is transmitted. Legacy STATUS remains compatible. Host serial line coding 115200 8N1 metadata only. Do not infer acquisition rate from USB record rate.

Each record starts with schema tag then fixed-position unsigned decimal fields (uint32 max); unavailable = NA. Integers are raw, not display rounded. No extra separators, trailing CRLF. Max HMI2 line within 512 bytes. All masks decimal on wire; display hex if wanted. Unknown schema/wrong field count must be rejected, never silently reinterpreted. USB records do not change the inter-board CRC/layout.

## HMI2 (44 numeric/NA fields after tag)
In order, exactly:
```
uptime_ms,record_seq,usb_dropped,recent,recovering,rx_age_ms,
hmi_boot,main_boot,main_uptime_ms,valid_mask,sim_mask,est_mask,
pulse_gen,pulse_ms,supply_gen,supply_ms,sim_gen,
bus_mv,power_mw,ipeak_ma,energy_mj,bres_mv,vcol_mv,vcoff_mv,
vin_mv,iin_ma,vout_mv,iout_ma,width_us,freq_chz,
req_width_us,req_freq_chz,req_supply_v,req_cap_uf,request_id,ack,
cfg_width_us,cfg_freq_chz,cfg_supply_v,cfg_cap_uf,
output_state,fault_mask,drive_count,locked
```
All time in ms, wrapping uint32. recent = current 126-byte telemetry confirmed, original 1s freshness deadline; recovering marks retained snapshot during transport recovery. When not recent, raw readings/config/state/timestamps/session tokens are NA, masks zero; request fields remain available. Record sequence increments on each attempted HMI2 snapshot (including queries, even failed sends); usb_dropped counts scheduled stream slots skipped by query priority or failed stream sends, cumulative since HMI boot; not a count of all acquired pulses lost. Counters wrap. Source acquisition generation/stamp (main uptime) separate from USB receipt time. Each valid raw value corresponds to bit 0..12 in order of the 13 measurements; sim and est are subsets of valid. Seven currently synthetic values must not be treated as genuine, even when valid. Genuine pulse group bits 0..6,11,12; supply 7..10; simulated data uses sim_gen, not a genuine acquisition time. Source age = (main_uptime_ms - group timestamp modulo uint32) + rx_age_ms when delta < 2^31 and valid genuine group. Deduplicate plotted points by boot/session + relevant generation; raw CSV can retain repeated snapshots. No guaranteed per-pulse completeness or waveform data. Power and energy estimates keep EST bit. Config values are main software-reported, not measured. ACK 0 UNKNOWN,1 WAITING,2 PENDING,3 ACK,4 ACK LIMITED,5 REJECTED,6 MISMATCH; request_id nonzero only when current tuple successfully queued to current peer. Output 0 unknown,1 disabled,2 enabled,3 inhibited; unsupported = NA. Fault/count unsupported = NA; count is completed drive pulses, not confirmed flashes. Lock is edit lock only.

## INFO2 (10 fields)
```
hmi_major,hmi_minor,hmi_patch,main_major,main_minor,main_patch,
hmi_reset,main_reset,main_caps,main_valid
```
Main version/capability unavailable if diagnostic snapshot not fresh. Main reset requires reset-valid flag. Reset/capability masks per frozen protocol; main_valid is 0/1.

## DIAG2 (35 fields)
```
uptime_ms,usb_dropped,telemetry_rate,rx_age_ms,rx_losses,rx_timeouts,
peer_changes,invalid_bi,uart_ore,uart_fe,uart_ne,uart_pe,rx_dma_te,
tx_dma_te,ring_full,
hmi_valid_rx,hmi_crc_errors,hmi_frame_errors,hmi_type_len_errors,
hmi_loss_events,hmi_seq_gaps,hmi_duplicate_order,hmi_timeouts,
main_valid_rx,main_crc_errors,main_frame_errors,main_type_len_errors,
main_loss_events,main_seq_gaps,main_duplicate_order,main_timeouts,
adc_fresh,adc_width,adc_freq,adc_supply
```
Rate Hz, counters cumulative since respective boot, main counters NA if not fresh, encoder ADC counts NA if stale. No device state changes.

## Linux bench checks
Use data cable on HMI USB, normal LV supply; /dev/ttyACM0 (check port). Avoid simultaneous serial terminal/GUI access.
```bash
stty -F /dev/ttyACM0 115200 raw -echo -hupcl
exec 3<>/dev/ttyACM0
printf 'INFO\n' >&3; read -r -t 3 line <&3; echo "$line"
printf 'MEAS\n' >&3; read -r -t 3 line <&3; echo "$line"
printf 'DIAG\n' >&3; read -r -t 3 line <&3; echo "$line"
printf 'STREAM START\n' >&3
for i in {1..10}; do read -r -t 2 line <&3 && echo "$line"; done
printf 'STREAM STOP\n' >&3
exec 3>&-
```
Start/stop affect only USB transport. Query STATUS regression, monitor GUI 20Hz nominal with simultaneous screen navigation and encoders, CSV raw values/flags, versions and counters, detach/reconnect USB while independently inhibited, lease expiry, no changes to setpoints from invalid commands. Do not intentionally induce inter-board noise or energized disconnect. Actual USB bench throughput and GUI rendering not yet owner-tested.
