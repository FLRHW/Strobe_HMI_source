# E06 — HMI application workload and USB forwarding

## Scope and safety
Main remains the hardware-accepted E05C v5 `link` firmware; no change to Main source, pulse generation, ADC timing, profiles or wire protocol. This is a low-energy logic-only test: independently isolate HV, discharge bus and verify safe condition before the test or attaching/debugging. Main diagnostic uses dummy PA8 edges and commands LAMP_EN low. This is not an operational safety guarantee. Do not enable lamp output, change pulse settings on Main, or use an energized HV bench for E06.

HMI `dev2-check/e06` source/build revision f09b9e8f81122d61503041a64ed8cf4e9f374f15, version 3. Accepted `link` branch remains unchanged. The real LCD/SPI DMA, touch, ADC/encoder, TIM2 and USB CDC paths are active. Normal pages cycle every 750 ms during active profiles when ready and not in modal pages; manual navigation postpones auto cycling. Local settings are not applied to Main. No production ASCII USB commands, calibration flash writes or production Main control protocol in this diagnostic. USB forwards incoming accepted-protocol frames as original COBS bytes, not a new production PC protocol. No fabricated measurements.

A bounded 2048-byte FIFO is nonblocking and tracks offered/accepted/dropped bytes and frames, peak occupancy and USB busy/fail. CDC copies to its persistent buffer before starting USB transmission; acceptance into CDC is not proof of PC delivery. HMI keeps typed Main result/work arrays plus anchors in RAM, hashes the full 7408-byte Main dump (including windows and raw examples), compares example hashes and anchors with its independently received examples, and forwards the complete raw dump to the host. All detailed raw windows/examples are on the host rather than separately retained in MCU RAM.

## Offline acceptance
Target and native regressions PASS, zero compiler/linker warnings, [CI run 50006231740](https://github.com/FLRHW/Strobe_HMI_source/actions/runs/50006231740), job 154144298810. Arm GCC 14.3.1; FLASH 57616/63488 bytes, SRAM data+BSS 27956/32768 bytes (4812 bytes remaining before peak stack/runtime use; target linker reports 27960). Native FIFO wrap/drop/accounting, compact/full-digest receiver, and host fragmented stream/duplicate dump chunk/CRC/digest/rejection tests PASS. Hardware E06 USB throughput, redraw load, stack usage and end-to-end acceptance remain untested.

## Single ST-LINK bench procedure
1. Keep the accepted E05C Main programmed (Main v5). Switch its supply OFF. Keep HV isolated/discharged throughout.
2. In the HMI source tree: `git fetch origin`, `git switch dev2-check/e06` (or `git switch --track origin/dev2-check/e06` if not already local), `git pull --ff-only`. Build and flash HMI with normal debug launch, then Resume (F8) past main. Leave ST-LINK connected to HMI; it supplies HMI power. Do not reset/attach to Main.
3. Wait for HMI to initialize/show E06. Connect the normal HMI USB data connection and identify the CDC port (`ls /dev/ttyACM*`). Close other serial clients. Use ordinary Linux serial access permissions.
4. In HMI checkout run `python3 scripts/e06_usb_capture.py --port /dev/ttyACM0 --out e06-run` (select device as needed; use a new output prefix each run).
5. Only after the collector prints **Ready. Power Main ON now; leave HMI running.**, power Main ON. Let both run undisturbed. Optionally navigate ordinary HMI pages using touch/encoder; automatic sweep already exercises redraws. Do not enter calibration or leave a modal page open.
6. Wait until collector exits (120 s default timeout); if it exits early with error, keep the HMI running until at least 60 s after Main power ON. Suspend only HMI. Copy its GDB output and host JSON (`e06-run.json`), keep wire and main binary files if generated. HMI remains powered; do not disconnect probe. For repeat: switch Main OFF first, terminate/relaunch HMI debug normally and resume, start new collector with a fresh prefix, then power Main ON. No independent HMI reboot while connected is needed.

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
p e06_ui
set print elements 0
p e06_profile_results
p hmi_link_results
p hmi_main_results
p hmi_main_example_hash
p hmi_example_hash
p hmi_example_anchor
```

## Hardware acceptance
- HMI version=3, app_ready=1, done=1, fatal=0, index=5, all profile statuses=2.
- Main dump status=2, bytes=7408, errors=0, embedded Main version=5, done=1, fatal=0, index=5; example match=1.
- No extra UART/DMA/CRC/payload/sequence loss; strict 10 kSPS profiles no wave loss. Profile 3 deliberately allows source-side waveform loss only, exactly accounted for at receiver/PC; no capture, pulse or high-priority drops.
- USB status=2, offered=accepted bytes; dropped_frames=0, dropped_bytes=0, remaining=0 and host JSON pass_all=true. A BUSY return is normal flow control; examine fail and peak/backlog counters and host integrity. The full raw stream and verified Main dump are retained in .wire.bin/.main.bin.
- Compare Main/HMI profiles, example hashes and anchors; inspect max loop/poll gap, FIFO peak, DMA backlog, UI calls/ADC scans/auto pages/screen calls per profile. Automatic page changes should occur during active streaming; manual activity can suppress them. Record screen corruption, responsiveness, visible touch/encoder behavior and other anomalies. A successful compile does not validate hardware runtime memory headroom.
