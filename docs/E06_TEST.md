# E06 — HMI application workload and USB forwarding

## Scope and safety
Main remains the hardware-accepted E05C v5 `link` firmware; no change to Main source, pulse generation, ADC timing, profiles or wire protocol. This is a low-energy logic-only test: independently isolate HV, discharge bus and verify safe condition before the test or attaching/debugging. Main diagnostic uses dummy PA8 edges and commands LAMP_EN low. This is not an operational safety guarantee. Do not enable lamp output, change pulse settings on Main, or use an energized HV bench for E06.

HMI `dev2-check/e06` source/build revision f09b9e8f81122d61503041a64ed8cf4e9f374f15, version 3. Accepted `link` branch remains unchanged. The real LCD/SPI DMA, touch, ADC/encoder, TIM2 and USB CDC paths are active. Normal pages cycle every 750 ms during active profiles when ready and not in modal pages; manual navigation postpones auto cycling. Local settings are not applied to Main. No production ASCII USB commands, calibration flash writes or production Main control protocol in this diagnostic. USB forwards incoming accepted-protocol frames as original COBS bytes, not a new production PC protocol. No fabricated measurements.

A bounded 2048-byte FIFO is nonblocking and tracks offered/accepted/dropped bytes and frames, peak occupancy and USB busy/fail. CDC copies to its persistent buffer before starting USB transmission; acceptance into CDC is not proof of PC delivery. HMI keeps typed Main result/work arrays plus anchors in RAM, hashes the full 7408-byte Main dump (including windows and raw examples), compares example hashes and anchors with its independently received examples, and forwards the complete raw dump to the host. All detailed raw windows/examples are on the host rather than separately retained in MCU RAM.

## Offline acceptance
Target and native regressions PASS, zero compiler/linker warnings, [CI run 50006231740](https://github.com/FLRHW/Strobe_HMI_source/actions/runs/50006231740), job 154144298810. Arm GCC 14.3.1; FLASH 57616/63488 bytes, SRAM data+BSS 27956/32768 bytes (4812 bytes remaining before peak stack/runtime use; target linker reports 27960). Native FIFO wrap/drop/accounting, compact/full-digest receiver, and host fragmented stream/duplicate dump chunk/CRC/digest/rejection tests PASS. Hardware E06 USB throughput, redraw load, stack usage and end-to-end acceptance remain untested.

## Single ST-LINK bench procedure (complete, including USB troubleshooting)
1. Keep the accepted E05C Main programmed (`link`, Main v5). Switch Main supply OFF. Independently isolate HV, discharge bus and verify safe condition. Leave ST-LINK connected to HMI, which supplies HMI power.
2. In the HMI source tree (`10_Code/StrobeHMI`, not GUI): `git fetch origin`, `git switch dev2-check/e06`, `git pull --ff-only`. HMI version 3. Host-only script fixes after the E06 build do not require a new target build; otherwise clean/build HMI. With Main OFF, terminate prior HMI debug if active and start normal debug launch with firmware download/reset; F8 Resume past main. Do not move ST-LINK or launch a Main debug session. Let HMI initialize.
3. For USB retest, disconnect and reconnect ONLY the HMI USB data cable after HMI is running (not ST-LINK); use a direct PC USB port instead of the D6000/hub if possible, retaining safe HV isolation. In a second PC terminal start `sudo journalctl -kf -n 0` to observe enumeration/reset/disconnect/errors; leave running until after the collector exits. In HMI repo terminal verify `ls -l /dev/ttyACM*` and `fuser -v /dev/ttyACM0` (adjust actual port; close any competing serial application). Confirm STM32 Virtual ComPort 0483:5740 matches.
4. Create unique run prefix and start collector:
   ```bash
   RUN=e06-run-$(date +%Y%m%d-%H%M%S)
   python3 scripts/e06_usb_capture.py --port /dev/ttyACM0 --out "$RUN" --timeout 120
   ```
5. Only after **Ready. Power Main ON now; leave HMI running.**, power Main ON. Keep the USB data cable and ST-LINK connected; do not pause, reset or power cycle either board while collector is running. Automatic page cycling exercises LCD; optional touch/encoder navigation on normal pages is allowed. Avoid calibration/modals.
6. Wait for collector to exit naturally (120 s timeout is expected for a failed/no-data run). If it exits unexpectedly early, keep HMI running until at least 60 s after Main ON. Record whether disconnect occurred before any manual action or after suspend/unplug. Before suspending, note kernel messages. View `ls -lh "$RUN".*` and `cat "$RUN.json"`. Keep raw and Main binary files if generated.
7. Suspend only HMI in debugger after collector exits. Run GDB commands below, including USB state snapshots. Send JSON, GDB output and relevant kernel messages. Then switch Main OFF. For repeat, start again at step 1; no independent HMI power cycle or probe swap needed.

## GDB commands — HMI only
```gdb
p hmi_link_version
p e06_app_ready
p hmi_link_done
p hmi_link_fatal
p hmi_link_index
p hmi_main_dump_status
p hmi_main_dump_bytes
p hmi_main_dump_errors
p e06_capture_match
p e06_usb_status
p e06_usb_stats
p hUsbDeviceFS.dev_state
p hUsbDeviceFS.dev_old_state
p/x hUsbDeviceFS.pClassData
p hpcd_USB_FS.IN_ep[1]
p/x hpcd_USB_FS.Instance->ISTR
p/x hpcd_USB_FS.Instance->CNTR
p e06_ui
set print elements 0
p e06_profile_results
p hmi_link_results
p hmi_main_results
p hmi_main_example_hash
p hmi_example_hash
p hmi_example_anchor
```

If pClassData is non-null, also run `p ((USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData)->TxState`. If a symbol is unavailable, continue with the other commands. These register/state snapshots are taken after halt and can reflect USB bus events near halt; correlate with live kernel timestamps.

## Hardware acceptance
- HMI version=3, app_ready=1, done=1, fatal=0, index=5, all profile statuses=2.
- Main dump status=2, bytes=7408, errors=0, embedded Main version=5, done=1, fatal=0, index=5; example match=1.
- No extra UART/DMA/CRC/payload/sequence loss; strict 10 kSPS profiles no wave loss. Profile 3 deliberately allows source-side waveform loss only, exactly accounted for at receiver/PC; no capture, pulse or high-priority drops.
- USB status=2, offered=accepted bytes; dropped_frames=0, dropped_bytes=0, remaining=0 and host JSON pass_all=true. A BUSY return is normal flow control; examine fail and peak/backlog counters and host integrity. The full raw stream and verified Main dump are retained in .wire.bin/.main.bin.
- Compare Main/HMI profiles, example hashes and anchors; inspect max loop/poll gap, FIFO peak, DMA backlog, UI calls/ADC scans/auto pages/screen calls per profile. Automatic page changes should occur during active streaming; manual activity can suppress them. Record screen corruption, responsiveness, visible touch/encoder behavior and other anomalies. A successful compile does not validate hardware runtime memory headroom.

## Accepted run — 2026-12-17
Owner-provided `e06-run-20261217-151426.json` and matching GDB results: all five profiles PASS, Main/HMI/PC all ordered hashes agree, zero unexpected losses, 1,152,798 bytes delivered to PC (exactly offered), FIFO peak 640/2048, 3126 successful USB submissions, no USB busy/fail/drop, complete 7408-byte verified Main dump, TxState=0 at completion. 10 kSPS continuous transport lossless under actual UI/ADC/display/USB load; profile 3 deliberate source-side overload accounted exactly. 21 automatic UI page changes; no touch taps. Previous USB stall not reproduced; physical root cause remains unknown, production reconnect/host backpressure validation outstanding. See [SESSION_STATE.md](SESSION_STATE.md) for detailed acceptance and performance data. No firmware change for accepted run.
