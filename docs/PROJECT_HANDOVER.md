# Project handover — Strobe HMI firmware

Last reviewed: 2026-12-12. This is the durable engineering handover, not a claim of hardware validation. See [SESSION_STATE.md](SESSION_STATE.md) for current work and [FEATURE_BACKLOG.md](FEATURE_BACKLOG.md) for the complete feature inventory and agreed stages.

## Project and repositories

The HMI controls a xenon strobe project with a separate main board and an interim high-voltage supply. HMI PCB and source are separate repositories. The future adjustable supply is not part of this development phase.

| Repository | Reviewed ref |
|---|---|
| [HMI firmware](https://github.com/FLRHW/Strobe_HMI_source) | dev c74395bad7188d6ca4ce79360540d4d885cdeb34; main 317a250c84dca9284f7325a55e818114c90e7cbe |
| [HMI hardware](https://github.com/FLRHW/Strobe_HMI) | main 3300193d58462528d8591c5fdaa23342084b84a2 |
| [Main firmware](https://github.com/FLRHW/Strobe_main_source) | dev 7e4186e162bf811e9f2bf33d26a0fe06d4d7cd5f; main ebcbdb50625514458a668631c64c6ba914800e96 |
| [Main hardware](https://github.com/FLRHW/Strobe_main) | main 6e4a8249ee9d539d80dabb26309ed2f584312691 (2.0.1 changelog) |

Both source dev branches were one commit ahead of their default branches at review. Actual installed firmware/board revisions are not confirmed. Main hardware dev2 has additional changes; HMI hardware dev has output changes. Scope is HMI source only; do not modify the main board, its firmware or hardware repos in stages 1–4.

## Architecture and interfaces

- STM32G431K8Tx, 64 KiB flash, 32 KiB SRAM, STM32CubeIDE project; 150 MHz system clock in reviewed config. Application uses STM32 LL, with generated HAL USB support. Preserve the existing build/toolchain and generated peripheral configuration unless a justified change is needed.
- Core/Src/hmi.c contains application loop, ADC encoder decoding, display, timekeeping, UART DMA and CRC. Core/Src/ILI9341_driver.c and fonts.c implement TFT rendering; Core/Src/main.c and StrobeHMI.ioc configure peripherals. USB_Device/App/usbd_cdc_if.c provides generated CDC callbacks.
- HMI ADC1 samples resistor-coded rotary encoders/buttons on PA1/PA2/PA3 for pulse width, frequency and requested supply; DMA1 ch1. Eight ADC bins, sequence recognition, digit selection, and debounce logic. Preserve existing interaction until an intentional, tested improvement.
- TFT: ILI9341, 240x320 portrait, SPI1 PA5 SCK, PA6 MISO, PA7 MOSI; PA4 CS, PB0 DC, PA10 reset; DMA1 ch2 for SPI TX. Touch CS PA15 (jumpers JP710/JP715), IRQ PB4 via JP708. Controller/module and installed jumpers need bench confirmation. PA15 previously conflicted with encoder debug output; stage 1 removes toggling and sets inactive CS high; shared SPI ownership still required before touch transactions.
- OLED provision: J703 PA9 SCL, PA8 SDA with 4.7k pullups; previously debug outputs; stage 1 configures both as inputs. Optional OLED not confirmed fitted. Status LED PA0 active low, blink currently commented out. USB micro-B PA11/PA12 via jumpers, CDC stack initialised but no app RX/TX handling. PB5 testpoint TP706 is not a general connector.
- TIM2 tick ~5 kHz, software milliseconds. UART1 PB6 TX/PB7 RX, 9600 baud, DMA1 ch3 TX/ch4 RX, nominal 200 ms transmission interval. Main hardware handles lamp timing and measurements; HMI is not a safety controller.

## Legacy protocol and compatibility requirements

Existing HMI -> main message: 10 bytes, three little-endian 24-bit unsigned values (pulse width in microseconds, frequency in hundredths of Hz, requested supply in V), followed by CRC-8 polynomial 0x07, initial 0, no final XOR. Keep encoding/order/CRC and normal transmit cadence. Existing defaults 20 us, 1 Hz, 600 V; encoded allowed ranges 10–800000 us, 0.05–200 Hz, 400–1000 V. These are software request ranges, NOT verified safe physical operating ranges. Do not expand or silently change them.

Main -> HMI: legacy main 10 bytes (BUS, POWER, IPEAK, CRC); dev 19 bytes (BUS, POWER, IPEAK, ENERGY, BRES, VCOL, CRC), same encoding. Legacy POWER is actually a residual voltage, not watts; flag semantic difference. Dev energy is integer J estimated from capacitor-bank discharge; POWER is derived from that and requested frequency, not input or optical power. Dev tracks off-state collector peak internally but does not transmit it. Telemetry is periodic, not one sample per flash. No acknowledgement, applied settings, arm/disarm, sequence number, fault or capability field in legacy packets. Do not claim actual applied settings or per-flash statistics from this stream.

Support both receive layouts without changing TX or sending probes/new messages to legacy main firmware. Use conservative detection, bounded buffering, CRC and repeated consistency; if ambiguous use explicit legacy selection or show unknown, not invented capabilities. Offline test both formats, partial/corrupt/misaligned frames and re-sync. Preserve current dev functionality. No protocol extension sent until separately agreed and supported.

Main board clamps pulse width to a nominal 50% of repetition period in calc_freq_dur(), with integer truncation; HMI currently displays requested width, not applied width. H09/H10 approved 2026-12-12 for stage 3: use existing pulse WIDTH/duration wording to show requested width and predicted main-side limited width (explicitly not measured/acknowledged); do not display duty-cycle percentage to user. No changes to outgoing values or control behaviour. The nominal cap is NOT a safety rating. README targets differ (HMI 0.1–100 Hz; main 0.1–200 Hz; both 20 us–10 ms); do not imply all limits physically attainable.

## Safety and design decisions

- User approved initial stages 1–4 including H09/H10, with the pulse-duration-only presentation requirement. Review remaining backlog after completion; do not assume approval of deferred items.
- Do not change main firmware or hardware simultaneously. HMI-only features must preserve legacy functionality, including when optional peripherals are absent; future-dependent UI must remain disabled or explicitly unavailable, never simulate acknowledgement or a working stop/arm control.
- High voltage and stored energy are hazardous. Existing main board can start output using defaults and continues using last request if the HMI disconnects. HMI reset may resend default requests. No HMI-only change can guarantee safe shutdown. Do not advertise software-only safety protections as independent safety interlocks. Use offline tests first; any bench test with HV disabled initially and appropriate independent safeguards. Do not introduce automatic preset recall or remote auto-start. USB parameter editing is supervised, explicitly opt-in and must use existing validation; telemetry/diagnostics read-only by default. Avoid uncontrolled remote operation.
- Planned persistence must be bounded, account for flash capacity/endurance and interruption, not auto-apply saved operating presets at startup. Measure memory usage before reserving flash pages. Screen sleep is not a shutdown command.
- Keep HMI project modular, minimal dependencies, use LL for application peripherals where practical and existing HAL USB stack; no unnecessary migration.
- HMI watchdog deferred pending safe reset behaviour. Main board safety issues recorded for future separate work, not solved by HMI changes.

## Historical findings (static review, not tested)

HMI: uninitialised inserted in process_adc(); PA15/PA8/PA9 debug pin conflicts; DMA receive buffer can be overwritten while parsed; blocking CRC recovery; rollover-unsafe time comparisons; arbitrary initial measurement values and silent clipping; status LED disabled; USB CDC RX discards application data; no touchscreen or OLED driver. No persistent settings, protocol versioning or diagnostic pages. Current width label fixed on dev (main labels it PERIOD).

Main: dev removes MX_ADC1_Init() but strobe_config still configures/calibrates ADC1 (potential startup stall); main has ADC1 init. Supply request is received but calc_pwm_voltage call commented, USART2 initialised but no application supply exchange; future supply telemetry incomplete. Collector-voltage cutoff placeholder; hardware PWM intended but currently TIM2 ISR toggles GPIO; external trigger circuitry may function independently, no HMI mode; light sensor interface unused. Main startup and communication-loss behaviour require separate attention. Energy estimate integer resolution; nominal duty cap not independent safety protection. See source references in repo table and backlog. No builds or hardware tests were performed by the initial review. See session state for subsequent tests.

## Development workflow and documentation contract

Before work: inspect branch HEAD and these docs, confirm actual installed versions if relevant, check changes since recorded firmware baseline. Work on dev2; preserve dev and main unless owner requests otherwise; keep main untouched. Use small coherent commits, document tests and actual results. Prefer host tests for pure C modules plus target compile; no claim of hardware validation without recorded bench results.

Update PROJECT_HANDOVER.md when architecture, requirements, engineering decisions, safety constraints or historical findings change; update SESSION_STATE.md and FEATURE_BACKLOG.md when implementation, testing, priorities or next steps change. Before ending each development session verify documentation against committed source, record branch, firmware commit (documentation-only commit can be identified as such), build/test commands and outcomes, hardware version/test conditions when known, and exact outstanding work. Distinguish implemented, offline-tested, hardware-validated, planned, blocked and deferred. Never rely on chat history as the sole project record. No fabricated test results; note failures and limitations.

## Stage 1 implementation notes (dev2)
- Pure C header modules hmi_logic.h and hmi_protocol.h isolate bounded digit adjustment, wrap-safe elapsed time, CRC, request encoding, gap-delimited telemetry parsing and format selection. Header-only intentionally avoids requiring regenerated CubeIDE build source lists for this increment. Input/display and DMA transport remain in hmi.c; full modularisation H54 remains in progress.
- HMI RX uses the existing DMA channel in normal mode with one-byte completion interrupts, a 128-entry timestamped SPSC ring and bounded foreground parsing. An 8 ms inter-byte gap separates 10/19-byte packets at 9600 baud and nominal 200 ms period. Two matching CRC-valid complete frames confirm format; no probes. Ring/USART errors discard pending data and invalidate display. No assumption that this is bench-validated; verify IRQ timing, resync and both board firmware variants.
- Default measurements display dashes until valid frames; legacy field 1 mapped to BRES, power/energy/VCOL unavailable. Timeout/stale and overrange indicators are still stage 4. Existing TX format, defaults, bounds and nominal cadence retained; TX buffer written only when idle. No safety controls added.
- PA8/PA9 input, PA15 touch CS high, changed IOC and generated GPIO init; check regenerated configuration and actual hardware. Do not flash without target clean build and supervised low-voltage testing.

## Build verification requirement (2026-12-12)
Owner requests independent target compilation and code-size verification before future firmware changes are committed to dev2. Use matching STM32 GNU compiler/options and linker script where possible; record exact compiler, build command, FLASH/RAM usage and warnings; host tests are supplementary, not a substitute. If exact ST toolchain is unavailable, distinguish upstream Arm GNU results from CubeIDE results. Current assistant environment has host GCC/Clang but no ARM GCC or working download-host DNS. A reproducible command-line build/CI is a proposed alternative, not yet installed or authorised to use a separate candidate branch. Do not claim a successful independent target build until actually executed. Record user-reported builds separately. Avoid committing generated binaries or uploading CI artifacts unnecessarily.

## Approved build approach and configurable capacitance (2026-12-12)
Reuse Desk Controller isolated Arm GNU build approach (see https://github.com/FLRHW/Desk_controller_source/blob/main/scripts/check_firmware_build.py and docs/ARM_BUILD_REPORT.json). Prefer Arm GNU Toolchain 14.3.Rel1 (GCC 14.3.1), compatible with current CubeIDE generation; do not import desk -Os/LTO flags or 62 KiB application region. Strobe script scripts/check_firmware_build.py uses existing -O0/no LTO and 64 KiB FLASH/32 KiB RAM linker regions. Output is isolated, no tracked binaries overwritten; build report fingerprints input files and records warnings and linker memory usage. Script mock-tested only; compiler unavailable currently, retry acquisition. No CI needed if local toolchain is accessible. Do not claim real ARM results from mock tests.
Main dev strobe.c defines CAPAC=400 uF at line 51 and computes ENERGY from initial/residual bus voltage (lines 442–447), then POWER from integer energy and requested frequency. Owner requests H56 configurable effective discharge-bank capacitance. Prefer HMI-only measurement estimates using BUS/BRES from extended telemetry, preserve raw main-reported values, label estimated values separately, leave legacy unavailable fields unavailable. Validate units/range and precision; persist setting with H25/H28 when appropriate. Do not transmit new commands or modify physical operation, protection limits or hardware; no new main-board firmware authorised. If main must calculate with same value in future, requires separate protocol/main development. H56 deferred until agreed backlog review; no change to stages 1–4.
