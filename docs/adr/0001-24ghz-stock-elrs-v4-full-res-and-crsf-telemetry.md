# ADR 0001: 2.4 GHz Stock ExpressLRS v4 (`Full Res 12ch Mixed`) and CRSF `0x80` Passthrough Telemetry

- **Status**: Accepted (Amended 2026-12-28 following primary-source ExpressLRS v4 & RF BOM audit)
- **Date**: 2026-12-27
- **Deciders**: Romain Prevot
- **Context Ticket**: [Select RF link architecture, frequency band, module family, and over-the-air protocol](https://github.com/GhostAutomation/R2Mote/issues/5)
- **Research Basis**: [Research: ExpressLRS/CRSF vs custom LoRa (868 MHz / 2.4 GHz) and module pricing](https://github.com/GhostAutomation/R2Mote/issues/2)

## Context

**R2Mote Lite** (and future **R2Mote Pro**) must transmit 4 analog sticks, 2 analog triggers, a lossless 16-button simultaneous bitmask (with zero inter-channel tearing so C2B5's `ControllerInput` trigger+button chord logic never misfires), and gamepad battery percentage continuously for 8+ hours in Wi-Fi/BLE-saturated European convention halls with 5–15 active droids, while receiving bidirectional **Droid Telemetry** (battery states, CAN board presence, active sound playback ID, active choreography/FX ID, and explicit **Controller Rumble** commands) from **R2Mote RX**.

Three architectural tensions had to be resolved:
1. **868 MHz vs 2.4 GHz in the EU**: Sub-GHz 868 MHz penetrates obstacles well on short FPV flights, but continuous 50–100 Hz LoRa consumes 33%–98% duty cycle (`1,204–3,524 s/hr`), violating **ETSI EN 300 220** `1%` (`36 s/hr`) and `10%` (`360 s/hr` on a single 250 kHz channel) caps by `3.3x–98x` and causing severe multi-droid collisions. Conversely, **2.4 GHz (`SX1280` / `LR1121`)** under **ETSI EN 300 328** allows continuous 8-hour operation across 80 FHSS channels up to `100 mW` (`+20 dBm` EIRP) with LBT (`EU_CE_2400`), delivering a `124–132 dB` link budget (`+25 to +37 dB` over BLE) and `-7.5 dB` negative-SNR LoRa decoding.
2. **Stock ExpressLRS vs Custom `RadioLib` `SX1280` Protocol**: A custom SPI `SX1280` protocol permits a single-MCU board and arbitrary binary packets, but requires building and maintaining custom real-time 80-channel FHSS synchronization, LBT, UID binding, and diversity switching. Stock ExpressLRS provides battle-tested FHSS/LBT, Wi-Fi/OTA tooling, `RX_AS_TX` firmware for tiny nano-receivers, and off-the-shelf antenna-diversity hardware, provided its AUX channel decimation, module PA ratings, and telemetry FIFO constraints are respected.
3. **Channel Tearing, `0x80` FIFO Queueing, & PA Hardware Ratings in Stock ExpressLRS**:
   - Standard ELRS `Hybrid` and `Wide` switch modes quantize AUX channels to 3–6 bits in round-robin across 7–8 packets (tearing button chords), while `Full Res 12ch Mixed` (`OTA.cpp` `OTA_Packet8_s`, `13 B`) genuinely uses `Decimate11to10_Div2` (`ch11 >> 1`) and `UnpackChannels4x10ToUInt11` (`<< 1`).
   - Primary-source inspection of `CRSFRouter.cpp` and `RXOTAConnector.cpp` shows that CRSF frame types `>= 0x28` (`0x80` `ARDUPILOT_RESP`) are parsed as extended headers (`payload[0] = 0xF2` read as `dest_addr`, `payload[1] = count` read as `orig_addr`) and enqueued with **`ACTION_APPEND` in a FIFO queue** rather than overwriting stale slots in place like `0x08`/`0x21`.
   - Not all 2.4 GHz ELRS nano-receivers include an external RF Power Amplifier (`PA`): `RadioMaster RP1` and `RP2` lack a PA and top out at `10 mW` (`+10 dBm`), whereas `RadioMaster XR1` (`ESP32-C3 + LR1121`) and `RadioMaster RP3 V2` (`ESP8285 + SX1280 + SKY65383` PA) deliver true `100 mW` (`+20 dBm`) RF output.

## Decision

1. **Frequency Band & Hardware-Verified `100 mW` TX BOM**:
   - Standardize exclusively on **2.4 GHz ISM** (`EU_CE_2400` LBT compliant) with **Dynamic Power up to `100 mW` (`+20 dBm`)** on **R2Mote Lite** (automatically scaling down to `10 mW` at close range to save battery).
   - Restrict the **R2Mote Lite** TX radio BOM to **true `100 mW` PA-equipped nano-modules**—specifically **`RadioMaster XR1`** (`Unified_ESP32C3_LR1121_TX`) or **`RadioMaster RP3 V2`** (`ESP8285 + SX1280 + PA`). PA-less `10 mW` modules (`RadioMaster RP1` / `RP2`) are excluded from **R2Mote Lite** and reserved strictly as economy **R2Mote RX** options for non-metallic droids.

2. **Radio Stack**:
   - Use **unmodified Stock ExpressLRS v4.x** over a `420,000` baud full-duplex `3.3 V` UART (`CRSF`), flashing the **R2Mote Lite** module as **`Internal RX_AS_TX`** and pairing it with a standard ELRS v4 receiver on **R2Mote RX** (see [ADR 0003](./0003-static-web-flasher-nvs-split-and-button-ota-workflow.md) for initial `'b','l'` USB provisioning vs subsequent CRSF Wi-Fi / `BOOT`-pad TX updates).

3. **Over-the-Air Rate & Uplink Channel Encoding (`333Hz Full` + `Full Res 12ch Mixed`)**:
   - Operate at **`333Hz Full`** in **`Full Res 12ch Mixed`** mode with ELRS v4 23-byte `0x16` status-byte arming (`CRSF_CHANNELS_STATUS_ARMED = bit(0)` in `TXModuleEndpoint.cpp` so `CH5` remains 10-bit proportional).
   - `CH1–CH4` (`333 Hz`, 10-bit): 4 analog stick axes.
   - `CH5–CH8` (`166.5 Hz`, atomic in the same `OTA_Packet8_s` `isHighAux = false` packet): `CH5–CH6` = 2 analog triggers (10-bit); `CH7` = buttons `[7:0]` shifted left (`maskLo << 1`); `CH8` = buttons `[15:8]` shifted left (`maskHi << 1`), guaranteeing lossless simultaneous 16-button + trigger chords with zero inter-packet skew.
   - `CH9–CH12` (`166.5 Hz`, 10-bit, `isHighAux = true` packet): `CH9` = gamepad `batteryPct` (`0..100` shifted left); `CH10–CH12` = 3 reserved proportional/switch channels for future **R2Mote Pro** hardware controls.

4. **Downlink Droid Telemetry Framing & `RXOTAConnector` FIFO Hygiene (Zero GPS Overhead)**:
   - Use CRSF **`0x80` (`ARDUPILOT_RESP` sub-type `0xF2` multi-value passthrough, `count <= 9` `appid:uint16` + `value:uint32` slots / max 54 payload bytes)** for compact structured **Droid Telemetry** ([ADR 0005](./0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md)).
   - Because ExpressLRS `CRSFRouter` treats `payload[1]` (`count`) as an extended `orig_addr` and `RXOTAConnector` enqueues `0x80` (`0xF2`) frames with `ACTION_APPEND` (FIFO, no in-place overwrite):
     1. Configure ExpressLRS **`Telem Ratio` = `1:4` or `1:8`** on boot (never `Std` `1:64` or `1:128`) so telemetry downlink bandwidth drains `0xF2` frames in `< 30–50 ms`;
     2. Enforce **`count` in `1..9` (`0x01..0x09`)**, which never collides with reserved CRSF endpoint addresses (`0xC8`, `0xEA`, `0xEC`, `0xEE`);
     3. Emit **only dirty/changed `appid` slots** on state-change events (rate-limited to `<= 4–5 Hz`) plus a compact **`1 Hz` periodic refresh**, preventing FIFO backlog.
   - Emit lightweight standard CRSF **`0x08` (`BATTERY_SENSOR`)** and **`0x21` (`FLIGHT_MODE` short status string, <= 16 chars)** at `1 Hz` / on change alongside `0x80` so any standard EdgeTX/ELRS handset used as a backup displays droid battery and active mode out of the box.

5. **Modular Receiver Diversity & Stage 1 -> Stage 2 Hardware Path**:
   - Expose the standard **4-pin CRSF receiver header (`GND, +5V, TX, RX`)** with a `22 × 14 mm` mechanical keepout on **R2Mote RX** and Stage 1 **R2Mote Lite** (plus an unpopulated `JP_ELRS_BOOT` recovery pad on **R2Mote Lite** per [ADR 0007](./0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md)) so **R2Mote RX** builders can freely choose between economy single-antenna `10 mW` (`RadioMaster RP1/RP2`) and dual-antenna `100 mW` switched/true **Diversity** (`RadioMaster RP3 V2`, `RadioMaster XR1`, `BetaFPV SuperD`, `RadioMaster RP4TD`; `RP3 V2` / `XR1` recommended for aluminum droids).
   - Preserve the exact 2-wire UART `CRSF` boundary into **Stage 2 (JLCPCB PCBA)** by **flat-mounting a pre-certified castellated `RadioMaster XR1` or `RP3 V2` stamp module** directly onto the Stage 2 PCB—avoiding the RF power-rail noise sensitivity, crystal matching, and regulatory re-certification overhead of spinning a discrete on-board `ESP32-C3 + E28-2G4` radio while keeping identical BOM cost and zero host firmware changes.

## Consequences

- **Positive**: Zero custom RF/FHSS/LBT state machine to maintain; legal 8-hour EU convention operation at verified `100 mW` TX power (`XR1`/`RP3 V2`); atomic `6 ms` trigger+button chord delivery; lag-free `0x80` (`0xF2`) telemetry FIFO operation; native backup compatibility with off-the-shelf EdgeTX ELRS radios; risk-free Stage 2 PCBA radio assembly via castellated pre-certified modules.
- **Negative / Trade-offs**: Requires a dedicated ELRS sub-module alongside the host MCU on **R2Mote Lite** and **R2Mote RX** (accepted because the 4-pad UART boundary isolates hard real-time FHSS timers from Bluetooth/USB/CAN stacks and eliminates custom RF layout risk). Sound and FX names travel as numeric IDs over `0x80` (with local lookup tables in Tier 2 or short `0x21` ASCII summaries).
