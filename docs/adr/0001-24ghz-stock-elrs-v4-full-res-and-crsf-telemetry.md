# ADR 0001: 2.4 GHz Stock ExpressLRS v4 (`Full Res 12ch Mixed`) and CRSF `0x80` Passthrough Telemetry

- **Status**: Accepted
- **Date**: 2026-12-27
- **Deciders**: Romain Prevot
- **Context Ticket**: [Select RF link architecture, frequency band, module family, and over-the-air protocol](https://github.com/GhostAutomation/R2Mote/issues/5)
- **Research Basis**: [Research: ExpressLRS/CRSF vs custom LoRa (868 MHz / 2.4 GHz) and module pricing](https://github.com/GhostAutomation/R2Mote/issues/2)

## Context

**R2Mote Lite** (and future **R2Mote Pro**) must transmit 4 analog sticks, 2 analog triggers, a lossless 16-button simultaneous bitmask (with zero inter-channel tearing so C2B5's `ControllerInput::wasPressedWith` trigger+button modifier logic never misfires), and gamepad battery percentage continuously for 8+ hours in Wi-Fi/BLE-saturated European convention halls with 5–15 active droids, while receiving bidirectional **Droid Telemetry** (battery states, CAN board presence, active sound playback ID, active choreography/FX ID, and **Controller Rumble** triggers) from **R2Mote RX**.

Three architectural tensions had to be resolved:
1. **868 MHz vs 2.4 GHz in the EU**: Sub-GHz 868 MHz penetrates obstacles well on short FPV flights, but continuous 50–100 Hz LoRa consumes 33%–98% duty cycle (`1,204–3,524 s/hr`), violating **ETSI EN 300 220** `1%` (`36 s/hr`) and `10%` (`360 s/hr` on a single 250 kHz channel) caps by `3.3x–98x` and causing severe multi-droid collisions. Conversely, **2.4 GHz (`SX1280` / `LR1121`)** under **ETSI EN 300 328** allows continuous 8-hour operation across 80 FHSS channels up to `100 mW` (`+20 dBm` EIRP) with LBT (`EU_CE_2400`), delivering a `124–132 dB` link budget (`+25 to +37 dB` over BLE) and `-7.5 dB` negative-SNR LoRa decoding.
2. **Stock ExpressLRS vs Custom `RadioLib` `SX1280` Protocol**: A custom SPI `SX1280` protocol permits a single-MCU board and arbitrary binary packets, but requires building and maintaining custom real-time 80-channel FHSS synchronization, LBT, UID binding, and diversity switching. Stock ExpressLRS provides battle-tested FHSS/LBT, Wi-Fi/OTA tooling, `RX_AS_TX` firmware for tiny nano-receivers, and off-the-shelf antenna-diversity hardware, provided its AUX channel decimation and telemetry whitelist constraints are respected.
3. **Channel Tearing & Telemetry Slot Filtering in Stock ExpressLRS**: Standard ELRS `Hybrid` and `Wide` switch modes quantize AUX channels to 3–6 bits in round-robin across 7–8 packets (tearing button chords), and ELRS decimates all 11-bit CRSF channels to 10 bits over the air (`ch11 >> 1`) while discarding unknown CRSF telemetry frame IDs.

## Decision

1. **Frequency Band & Power**: Standardize exclusively on **2.4 GHz ISM** (`EU_CE_2400` LBT compliant) with **Dynamic Power up to `100 mW` (`+20 dBm`)** on **R2Mote Lite** (automatically scaling down to `10 mW` at close range to save battery).
2. **Radio Stack**: Use **unmodified Stock ExpressLRS v4.x** over a 420,000 baud full-duplex 3.3 V UART (`CRSF`), flashing a 2.4 GHz ELRS nano-receiver as **`Internal RX_AS_TX`** inside **R2Mote Lite** and pairing it with a standard ELRS receiver on **R2Mote RX**.
3. **Over-the-Air Rate & Uplink Channel Encoding (`333Hz Full` + `Full Res 12ch Mixed`)**:
   - Operate at **`333Hz Full`** in **`Full Res 12ch Mixed`** mode with ELRS v4 status-byte arming (`CRSF_CHANNELS_STATUS_ARMED = 1` in byte 23 of CRSF `0x16` so `CH5` remains 10-bit proportional).
   - `CH1–CH4` (`333 Hz`, 10-bit): 4 analog stick axes.
   - `CH5–CH8` (`166.5 Hz`, atomic in the same `OTA_Packet8_s` `chHigh` group): `CH5–CH6` = 2 analog triggers (10-bit); `CH7` = buttons `[7:0]` shifted left (`maskLo << 1`); `CH8` = buttons `[15:8]` shifted left (`maskHi << 1`), guaranteeing lossless simultaneous 16-button + trigger combos with zero inter-packet skew.
   - `CH9–CH12` (`166.5 Hz`, 10-bit): `CH9` = gamepad `batteryPct` (`0..100` shifted left); `CH10–CH12` = 3 reserved proportional/switch channels for future **R2Mote Pro** hardware controls.
4. **Downlink Droid Telemetry Framing (Zero GPS Overhead)**:
   - Use CRSF **`0x80` (`ARDUPILOT_RESP` sub-type `0xF2` multi-value passthrough, up to 54 bytes / 9 `appid`+`uint32` slots per frame)** for compact structured **Droid Telemetry** (left/right/dome batteries, CAN node presence bitmask, active sound playing flag + bank/track ID, active FX `EffectId`, and **Controller Rumble** pattern ID), resolved to human-readable names via a lookup table on **R2Mote Lite** / **R2Mote Pro**.
   - Emit lightweight standard CRSF **`0x08` (`BATTERY_SENSOR`)** and **`0x21` (`FLIGHT_MODE` short status string, e.g. `"FX:CANTINA"`)** alongside `0x80` so any standard EdgeTX/ELRS handset used as a backup displays droid battery and active mode out of the box.
5. **Modular Receiver Diversity & Stage 1 -> Stage 2 Hardware Path**:
   - Expose the standard **4-pin CRSF receiver header (`GND, +5V, TX, RX`)** with a `22 x 14 mm` mechanical keepout on **R2Mote RX** (and Stage 1 **R2Mote Lite**) so builders can freely choose between single-antenna `10 mW` (`RadioMaster RP1/RP2`) and dual-antenna `100 mW` switched/true **Diversity** (`RadioMaster RP3 V2`, `BetaFPV SuperD`, `RadioMaster RP4TD`; `RP3 V2` / `XR1` recommended for aluminum droids).
   - Preserve the exact 2-wire UART `CRSF` boundary into **Stage 2 (JLCPCB PCBA)**, allowing either flat castellated mounting of a pre-certified ELRS nano-module (`XR1`/`RP1`) or an on-board `ESP32-C3 + Ebyte E28-2G4` (`C411310`/`C411312`) flashed with an official ELRS target—with zero host firmware changes and zero custom 50-ohm bare-IC RF matching.

## Consequences

- **Positive**: Zero custom RF/FHSS/LBT state machine to maintain; legal 8-hour EU convention operation; atomic 6 ms trigger+button chord delivery; native backup compatibility with off-the-shelf EdgeTX ELRS radios; builder-selectable single-antenna vs dual-antenna Diversity on **R2Mote RX** without PCB or code variants.
- **Negative / Trade-offs**: Requires a dedicated ELRS MCU (`ESP8285`/`ESP32-C3`/`ESP32`) alongside the host MCU on **R2Mote Lite** and **R2Mote RX** (accepted because the 4-pin UART sub-module simplifies Stage 1 soldering and isolates hard real-time FHSS timers from Bluetooth/USB gamepad and CAN stacks). Sound and FX names must use numeric IDs over `0x80` (with local lookup tables or short `0x21` ASCII summaries) rather than arbitrary long filenames.
