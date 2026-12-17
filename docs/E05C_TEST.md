# E05C — single-ST-LINK diagnostic collection (2026-12-17)

## Hardware findings from E05B

- HMI first trial waited indefinitely/no DMA bytes because Main had already sent its first BEGIN. Reboot Main alone while HMI waited: profile 0 PASS; profile 1 completed acquisition but failed acceptance. HMI received 44 legacy, 134 pulse, 1255 wave and 72 capture packets / 180550 bytes, 400 pulses, 20067 delivered waveform samples and 8 x 128 capture scans, 202 reverse probes; zero CRC/parser, sequence, DMA, UART, overrun or capture errors. Decoded final END independently (CRC 0x41e0) confirmed Main generated 20163 waveform samples and discarded 96 (0.476%); identical 2060585554 hashes, counts and bytes. HMI max backlog 2 B, max service 10993 and poll gap 11121 cycles. HMI report mismatch=1, error bits=4 (zero-drop requirement).
- Main-only independent rerun after HMI cold boot: profile 0 PASS, profile 1 status/fatal 18 (remote report rejected), 400 pulses, 1008384 scans @499999/s, 8/8 edge windows, no ADC DMA lag beyond 1, no overrun. Wave queue peak 8/8, offered 1261, queued/sent 1256, dropped 5 full packets / 80 scans of 20163 (0.397%), all 72 capture chunks / 1024 samples delivered, 202 reverse probes, no TX, RX, DMA, edge or capture errors, HMI report error 4. Max block 27812 cycles (185.4 us); max comm 19442 cycles (129.6 us); no schedule misses. Measured pulse width 1493..1525 clocks (9.953..10.167 us) for a 10 us command. The physical link passed integrity checks for the observed profiles; source-side queue overflow failed lossless waveform acceptance. Profiles 2–4 not yet hardware-tested in E05B.
- Owner's HMI receives power from debugger, Main independently powered. Resetting only HMI is impractical without disconnecting debugger; Main attach-without-reset worked but is cumbersome. Owner requires all relevant results via one HMI debug session.

## Changes

Matched `link` branches: Main 7e02ff0949e5e9fe67bbc3a5eef630a737f5fd0a, HMI d5cfaa525d2ae3479f5fa3a9521dd2c0784edaef; CI revisions Main dfa3967b246be0db8a488d6b197d46413f3e4a40, HMI 1f82ba0b49a8a73049aa2380fa1cfd8a2325b79f.

- Main version 5, HMI version 2; new test-only 0x3c fixed 104-byte payload on existing framed UART. Separate forward/reverse boot IDs 0xe05c0000/0xe05c0100. No production wire/header or settings dispatch changes. SYNC/SYNC_ACK at 115200 before acquisition, retries up to 15 s, idempotent HMI response before first BEGIN. The HMI still waits indefinitely before first BEGIN. The HMI must be started prior to Main for recommended bench procedure (15 s tolerance for delayed start; no automatic repeat/overwrite of completed results).
- Wave queue 8→16 entries only (high/capture stay 8); capture paced 15 ms vs 10 ms per chunk, spreading bursts; removed redundant local per-frame decode, retaining payload validation at enqueue, encoding/CRC, receiver checks and ordered digest. Same five profiles/500 kSPS, unchanged timer ISR, edge recording, ADC configuration and peak method. Zero-wave-drop requirement unchanged in profiles 1,2,4; intentional source drop required in profile 3. Changes are provisional until hardware-test results show adequate bandwidth and latency.
- All acquisition/timers stopped and Main run results finalized before post-test transfer. Both reopen the UART at 115200. Main retries START up to 20 s to accommodate HMI independently timing out a failed profile (10 s). If Main aborted before/during first profile, valid START makes HMI save H_ABORT (8) and switch to diagnostic receiver. HMI separately reports test outcome and dump outcome, so failed tests can still deliver data; a physically broken link/MCU reset can prevent collection.
- `MainDump` shared 7408-byte layout contains Main version, done, fatal, index, startup counters, all five Result and WorkStats arrays, all 40 raw edge windows, both example anchors and 2 x 128 x 3 sample values. Both target ABIs assert exact sizes. No duplicate Main result allocation: read finalized existing variables into 84-byte chunks. Stop-and-wait with CRC, offset, count, exact total and end-to-end FNV hash, retries and duplicate recognition. HMI only marks dump status 2 after all bytes and hash verified. HMI dump is not valid when status 0/1/3/4; 3 timeout, 4 transfer/metadata failure. Never treat partial data as validated. Standalone diagnostic receivers, not production memory figures or production safety validation.

## Bench procedure — one ST-LINK

**HV isolated and discharged, independent hardware inhibition retained. LAMP_EN (PA11) remains commanded low; PA8 dummy pulse output only. No HV/current input required. No normal HMI UI/touch/USB. Programming/reset pin levels not guaranteed. Keep normal isolated UART connection, no added grounds across isolation.**

1. Pull `link` on both repos and build each in the usual Debug configuration. First flash Main, finish the debug session and switch its independent supply OFF. It must be off during the actual HMI launch. (A standalone Main run before HMI is ready may time out; discard its results.)
2. Move ST-LINK to HMI and power HMI as normal. Program using **normal HMI debug configuration**, resume F8, wait 2–3 s. Leave debugger connected to HMI, disable breakpoints/live watches, do not halt during the test.
3. Switch on Main using its independent supply. Wait 45–60 s (allows slow failure timeout plus post-test transfer). Then suspend only HMI. No reattachment, no swapping probe or special reset configuration needed. Repeat by switching Main OFF first, then restarting HMI through its normal debug configuration, resume, and switch Main ON.
4. Collect both boards from HMI GDB:

```gdb
p hmi_link_version
p hmi_link_done
p hmi_link_fatal
p hmi_link_index
p hmi_link_waiting
p hmi_link_pre_errors
p hmi_sync_requests
p hmi_main_dump_status
p hmi_main_dump_bytes
p hmi_main_dump_hash
p hmi_main_dump_errors
set print elements 0
p hmi_link_results
p hmi_main_results.version
p hmi_main_results.done
p hmi_main_results.fatal
p hmi_main_results.index
p hmi_main_results.sync_attempts
p hmi_main_results.sync_ok
p hmi_main_results.results
p hmi_main_results.work
p hmi_main_results.anchor
p hmi_example_anchor
```

Optional `p hmi_main_results.example`, `p hmi_main_results.windows`, `p hmi_example` for detailed data; arrays are already stored/available without a Main debug connection. Expected transfer: HMI v2, `hmi_main_dump_status=2`, bytes=7408, errors=0, Main v5 done=1 sync_ok=1. Expected test pass: both fatal=0, index=5, all rows status 2, HMI LED high; same-run counts/hashes compare directly, and Main/HMI capture anchors/examples match. Separate profile or dump failures must be reported as-is, including any partial diagnostics. Zero-drop profiles remain strict.

## Offline verification

Both target builds and native regressions **PASS**, zero compiler/linker warnings, Arm GCC 14.3.1. Main CI [50003078689](https://github.com/FLRHW/Strobe_main_source/actions/runs/50003078689), job 154133858846, -O0/no LTO, FLASH 28792/65536 B, SRAM data+BSS 25300/32768 B. HMI CI [50003084525](https://github.com/FLRHW/Strobe_HMI_source/actions/runs/50003084525), job 154133877990, -Og/no LTO, FLASH 11456/63488 B, SRAM data+BSS 14588/32768 B. Native E05C verifies framing/CRC, startup synchronization frame, ordered dump, duplicate START/DATA/END and rejection of wrong offset/hash; E05B and existing regressions also pass. Host native test locally passed under ASan/UBSan with leak checking disabled due ptrace sandbox limitation; full CI native suite passed. Hardware not yet tested for E05C; static SRAM excludes peak stack and HMI production UI/USB.

## E05C hardware acceptance — 2026-12-17

**PASS, paired hardware and single-HMI-debug extraction.** Owner supplied HMI GDB dump of matched E05C (HMI v2, Main v5). Both done=1, fatal=0, index=5, all five statuses=2. Startup sync succeeded first request/attempt; HMI one pre-start error, none during profiles. Post-test Main dump status=2, bytes=7408, hash=392340855, dump_errors=0. Main/HMI example anchors both {10301,10306}. All 5 Main sent frame/byte counts and ordered hashes match HMI, 1,140,798 data bytes, 2,003 pulse records, 19 capture pairs/38 windows/4,864 captured scans; all 1,322 reverse probes matched, no active UART/DMA/parser/sequence/payload/edge/capture/overrun errors. No high-priority drops, schedule misses or empty pulse measurements.

Profiles 0–4 respectively: wave generated 0/20163/30188/60376/48216, discarded 0/0/0/28184/0, HMI gaps exactly identical. Profile 3 deliberate 20 kSPS overload (46.68% source-side drop, no extra physical loss); 10 kSPS profiles lossless. Wave queue peaks 0/3/3/16/2 of 16; cap peak 8 of 8 when active, no cap drops. Profile 1 previous E05B 80 scans/5 packets discarded, wave peak 8/8; E05C zero drops, peak 3/16, max comm 11776 vs 19442 cycles, 39.4% reduction. ADC measured 499999/499999/499999/500000/500000 SPS; max block 27754 cycles (185.0 us vs 512 us block interval), max trigger lead 287, DMA lag <=1. Exact commanded pulse counts, local edge windows complete 8/8/8/8/6, none lost. At nominal 150 MHz measured 10 us command 1485..1515 clocks (9.90..10.10 us); 2475 us command 371248..371264 (2474.987..2475.093 us); 800 ms command 120000003..120000008; period jitter <=16 clocks. Conservative interior peak sample counts 1..3 at 10 us, 1234..1235 at 2475 us, 399997..399998 at 800 ms. No analog stimulus: these are timing/data-path tests, not measurement accuracy or production protection validation. HMI standalone build (not full UI/USB) peak poll gap 12053 cycles (80.35 us), RX ring backlog peak 3 B of 2048, cannot infer production headroom.

Acceptance boundary: E05C physical link/overload accounting/diagnostic collection accepted on this bench run; no merge to production yet. Proposed next test integrate real HMI UI/touch and USB/PC forwarding concurrently, retain known-good timer/ADC logic, check queue/latency/load and no loss at 10 kSPS, then integrate Main normal controls and calibration/protection separately. HMI-powered-by-ST-LINK reset/start procedure preserved in E05C_TEST.md. No new firmware changes in this acceptance update.

