# E05B — physical Main/HMI UART link and capture reassembly

## Scope and baseline

Both repositories have a separate `link` branch. Main from E05A accepted `tele` f23c0b62c5dcbcd00dbbcace323c57aa60fc45b8; HMI from existing `dev2`. No changes to accepted branches or GUI. Owner clarifies that short-pulse peak-current accuracy is not a major requirement: larger bulbs ramp slower and unlikely below 50 us, smaller lamps can operate below 10 us but draw less current, current indication nice to have. Preserve current acquisition configuration and conservative peak algorithm; actual calibration and protection remain separate.

**PA11/LAMP_EN commanded low and checked; PA8 status LED on Main is dummy pulse output.** Isolate/discharge/verify HV and retain independent hardware inhibition. No HV/current excitation, no normal strobe/HMI application and no supply commands. Reset/programming pin state not guaranteed. Existing physical PB6/PB7 USART1 AF7 paired board interface is activated at both ends, using existing connection/isolator, with the supply PA2/PA3 UART kept analog on Main. HMI uses only link test firmware; display/touch/USB application deliberately inactive and screen may be blank or stale. Both boards must have matched test firmware; do not run this test with either board's production firmware or with HV enabled.

## Protocol and transport

E05A typed packets (0x37 pulse, 0x38 continuous waveform, 0x39 triggered capture) and existing zero-validity 0x36 status/0x33 diagnostics retained. Full-rate 500 kSPS, original timer ISR/ADC setup, E05A five profiles, 2 capture edge slots and bounded pace remain. Important E05B change: priority queues contain raw payload, sequence assigned at actual dequeue/encoding/launch time, envelope uptime reflects send time, not offer time. This ensures global sequence continuity even when capture/high-priority overtakes wave, and dropped waveform frames never consume a sequence number. Sample indices permit detection of intended waveform holes separately from physical loss. Encode/decode byte check moved to TX service; payload validation at offer; timing must be remeasured.

Test-only 0x3a marker has fixed 80 B payload (96 B wire), 0x3b reverse probe 16 B (32 B wire); these are not production control/settings messages. Production strobe_wire.h is unchanged on HMI; isolated codec header e05b_wire.h and helpers e05b_link.h/e05_wire.h/e05b_dma.h matched on both boards. Marker fields little-endian: magic 0x35424c4b [u32] at 0, op u8 at 4 (1 BEGIN / 2 END / 3 READY / 4 REPORT), profile u8 at 5, status u8 at 6, reserved zero at 7; u32 baud, pulse target, stride, capture pair target, intentional-drop flag, probe Hz at 8/12/16/20/24/28. END contains u32 sent data frames[legacy,pulse,wave,capture] at 32..47, data bytes at 48, pulse records 52, wave generated 56, source wave drops 60, capture samples 64, digest 68; REPORT echoes those validated totals, reverse transmitted probe count at 72, error bits at 76. BEGIN/READY zero unused fields. Test profile-specific boot/session tokens 0xe05b0000+id (forward), 0xe05b0100+id (reverse), sequences start zero for each profile (markers included). Data bytes/counts exclude markers; Main TX data DMA/TC counters exclude marker transmissions (polled only before and after acquisition). Receiver independently checks frame CRC/length/order and reassembles actual capture bytes; rolling 32-bit FNV-1a over frame type and payload in actual send order is a noncryptographic cross-check of delivered data. HMI counts waveform sample gaps from scan index (leading, interior and trailing) and compares exactly with source drop count; no sequence gaps accepted. Pulse IDs monotonic; capture ID, pulse ID, anchor, edge, offsets/counts verified across all nine chunks, actual triplets reconstructed, snapshot first selected rise/fall pair in profile 1. Main compares echo and reverse probe count, HMI only sends test-specific probes/ACKs (no settings dispatch).

Bidirectional USART1 8N1, Main data TX DMA1 ch3 with completion and UART TC, Main reverse circular RX DMA1 ch4 (512 B), HMI forward circular DMA1 ch4 (2048 B) and reverse probe TX DMA1 ch3. HT/TC interrupts advance half-ring epochs; snapshot cross-checked against NDTR and pending flags; detect missed epoch, overwrite, DMA transfer and UART FE/NE/ORE/PE, queue/sequence gaps; no per-byte re-arm. Main RX service bounded 64 bytes/call, HMI 256 bytes/call; high-water mark and HMI active service/poll gap captured. HMI reverse probes 10 Hz in profile 0, 100 Hz thereafter, include serial and complement. No physical SETTINGS/DIAG command semantics tested. HMI waits initially indefinitely at 115200; valid BEGIN => READY then probes; Main stops timers/drains and sends END => HMI stops probes, finishes pending TX, independently validates totals and replies REPORT; on successful profile both boards transition (1M from profile 1 onward), Main waits 150 ms between profiles. Any error/timeout aborts rather than automatically continuing. Startup noise before valid HMI BEGIN counted separately, not silently asserted as active link quality. No retransmission, baud negotiation or automatic application restoration.

## Five profiles (same as E05A)

| ID | Frequency | Pulse width | Pulses | Baud | Wave scans/s | Expected capture pairs |
|---:|---:|---:|---:|---:|---:|---:|
| 0 | 200 Hz | 10 us | 400 | 115200 | 0 | 0 |
| 1 | 200 Hz | 10 us | 400 | 1000000 | 10000 | 4 |
| 2 | 200 Hz | 2475 us | 600 | 1000000 | 10000 | 6 |
| 3 | 200 Hz | 2475 us | 600 | 1000000 | 20000 | 6 |
| 4 | 0.5 Hz | 800000 us | 3 | 1000000 | 10000 | 3 |

Only profile 3 expects intentional *source* waveform drops (capture/pulse/status no drops). Physical transfer must introduce zero additional packet or sample loss. No current/voltage stimulus; raw sample values near zero expected. 19 pairs, 38 edge windows (128 samples each; some overlap), 342 capture chunks, 2003 pulse records overall. Actual IDs/data counts depend on runtime duration and phase; compare receiver data counts with Main sent counts and source drop accounting, not canned frame totals. Main hashes actual sent packet type and raw payload; HMI hashes decoded received in order. User's actual analogue peak accuracy is still not measured.

## Offline verification

Exact Main source 09e7a966a06661f41443c40dde7f88553f961845, target/workflow de462cbefd75e1a659ff26a9c940a9fb9b0de6c8; CI https://github.com/FLRHW/Strobe_main_source/actions/runs/49917358788 job 153846536935 PASS. HMI source aa1a7f0c470f370a9875c77a39f5e5987f1ccfc4, target/workflow f550427c82c6d06c86db31777869e3612fed12d3; CI https://github.com/FLRHW/Strobe_HMI_source/actions/runs/49917368095 job 153846568751 PASS. Both native existing regressions + shared marker/probe, digest, waveform gap and actual capture reassembly tests passed. ARM GNU 14.3.1 Main -O0/no LTO, HMI -Og/no LTO local optimized routines; zero compiler/link warnings. Main 27140/65536 B FLASH, 24356/32768 B static SRAM; HMI standalone 9572/63488 B FLASH, 7156/32768 B static SRAM (not measured peak stack; not production UI/USB resource headroom). No actual link verified yet.

## Bench procedure

1. Independently verify HV isolated/discharged, retain inhibition. Connect normal Main↔HMI low-voltage/isolated UART path as normal; do not add new common grounds across isolation. Switch both repos to `link`, pull, build normally in CubeIDE Debug.
2. **Flash and start HMI first.** HMI application not running, don't expect display/USB. Initial symbols hmi_link_version=1, hmi_link_waiting=1, hmi_link_index=0, hmi_link_done=0 if inspected before Main start. Resume HMI before starting Main. First BEGIN wait is indefinite.
3. Flash and run Main while HMI runs uninterrupted. No breakpoints, single stepping or live memory/watch in active profiles. Run ~30 seconds from Main start; HMI LED goes high on all-profile pass. Automatic 115200→1M switch. If using one debugger, attach to already-running HMI after test **without reset/reflash**, so counters retained. Main independently verifies HMI REPORT before passing each profile; if HMI waiting on initial BEGIN, Main may time out (fatal 18), reset both and start HMI first.
4. Halt after completion, retrieve exact arrays below from **both** MCUs if possible. If Main stops early or HMI waits for BEGIN, send partial data; do not conceal failed profile.

Main:
```gdb
p load_test_version
p load_test_done
p load_test_fatal
p load_test_index
set print elements 0
p load_test_results
p load_work_results
p tele_example_anchor
```

HMI:
```gdb
p hmi_link_version
p hmi_link_done
p hmi_link_fatal
p hmi_link_index
p hmi_link_waiting
p hmi_link_pre_errors
set print elements 0
p hmi_link_results
p hmi_example_anchor
```

Expected Main version=4, done=1, fatal=0, index=5 and status=2 each profile, link_ready=link_report=1, rx_frames=link_probes positive, all link error counters zero. HMI version=1, done=1, fatal=0, index=5, waiting=0, status=2 all rows, errors/seq/CRC/payload/overrun/capture/probe misses zero. HMI frame counts and bytes match Main sent and tx_bytes, pulse records match, waves received=Main wave_samples−wave_samples_drop, gap=Main wave_samples_drop, hashes equal, 0/4/6/6/3 completed capture pairs. Anchors equal from both boards (optional compare tele_example, hmi_example arrays exactly). HMI pre-start noise separately reported. Main status 18 marker/remote report failure, prior statuses retained; HMI fatal 3 INIT, 4 timeout, 5 RX DMA/overwrite/snapshot, 6 receiver report mismatch, 7 TX. HMI report error bits: 1 parse, 2 sequence/session, 4 payload/reassembly/totals, 8 DMA epoch/transfer, 16 overwrite, 32 UART hardware, 64 snapshot, 128 reverse probe/transfer. No production acceptance or merge. Later tests normal HMI/UI/USB under real load, actual analog/calibration/live settings/protection.
