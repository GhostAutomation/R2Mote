# Wayfinder Research Report (Issue #2): ExpressLRS/CRSF vs. Custom LoRa (868 MHz / 2.4 GHz) & Hardware Module Pricing for R2Mote

**Investigation Scope:** `wayfinder:research` — Objective technical, regulatory, protocol, and BOM/PCBA evaluation for **R2Mote Lite** (pocket/gamepad-clipped TX bridge) and **R2Mote RX** (droid CAN/UART/SBUS receiver) operating 5–15 life-size convention droids continuously for 8+ hours in European (France/EU) indoor pop-culture conventions.

---

## Executive Trade-Off Matrix (Objective Comparison — No Final Product Decision)

| Architecture Option | 4 Sticks + 2 Triggers + 16 Simultaneous Buttons @ 50–100 Hz | Bidirectional Droid Telemetry (Battery, CAN, Mode, Rumble) | EU Legal 8-Hour Continuous Operation (5–15 Droids) | TX Hardware Complexity (BLE Gamepad + RF) | Stage 1 -> Stage 2 JLCPCB PCBA Path |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **A1. Stock ELRS 2.4 GHz (CRSF `Full Res 8ch`, v4.0+)** | **Yes (10-bit OTA)** — CH1–4 sticks (10-bit), CH5–6 triggers (10-bit), CH7–8 = 2 × 8-bit (or 9-bit) button bitmasks atomically in every 13-byte OTA frame at `100Hz Full` or `333Hz Full`. (`Hybrid`/`Wide` **fail** due to 3–6 bit AUX quantization & 7–8 packet round-robin skew.) | **Constrained** — Stock ELRS uses single-slot per-type buffers (not a FIFO stream). Must pack custom state into whitelisted CRSF frames (`0x08` Battery, `0x0E` Cells, `0x21` Flight Mode string, `0x80` ArduPilot passthrough, or `0x7A/0x7B` MSP). | **Yes (`EU_CE_2400`)** — Up to 100 mW (20 dBm) EIRP with LBT across 80 FHSS channels (2400.4–2479.4 MHz), or ≤10 mW non-adaptive with 0 duty-cycle limit. | **Dual-MCU on TX** — ESP32-S3 (Bluepad32 BLE gamepad + OLED + rumble) wired via 420k UART to an ELRS RX flashed with `RX_AS_TX` (Internal full-duplex). | Stage 1: COTS ELRS Nano RX (`$12–$20`) as TX & RX. Stage 2: Embed ESP8285/ESP32-C3 + `E28-2G4M12S`/`M27S` or discrete `SX1280` running stock ELRS target. |
| **A2. Stock ELRS 2.4 GHz (`MAVLink` Mode, v3.5+/v4.x)** | **Yes** — `460,800 baud` UART, locked `1:2` ratio, carries MAVLink `MANUAL_CONTROL` (4 × `int16` axes + `uint16` `buttons` + `uint16` `buttons2` + extensions) alongside RC link. | **High Fidelity** — Full bidirectional MAVLink v2 with ELRS "stubborn sender" automatic retransmission + synthesized CRSF telemetry. | **Yes (`EU_CE_2400`)** — Same 80-channel FHSS + LBT engine; best at `333Hz Full` or `F1000`. | **Dual-MCU on TX** — Host ESP32-S3 speaks MAVLink v2 over UART to ELRS TX/RX-as-TX module. | Same hardware path as A1; higher protocol framing overhead (12B MAVLink2 header + `0xAA` chunking) than raw CRSF. |
| **A3. Stock ELRS 2.4 GHz (`AirPort` Transparent Serial)** | **Marginal / Unbuffered** — Replaces RC link completely. At `333Hz Full` max OTA rate is `1,665 B/s` (`9600–14400 baud`), allowing ~80–100 Hz of 12–14B custom packets, but `100Hz Full` (`500 B/s`, `4800 baud`) is too slow for 50–100 Hz. | **Custom Binary** — Arbitrary bidirectional bytes, **but 64-byte FIFO drops all 64 bytes on overflow**, has **no ACK/retransmission**, and loses native ELRS RC failsafe/LinkStats frames. | **Yes (`EU_CE_2400`)** — Uses standard ELRS FHSS + LBT physical layer. | **Dual-MCU on TX** — Host MCU implements custom framing, CRC, sequence numbers, and failsafe timeout over slow UART. | Same hardware path as A1, but sacrifices ELRS's best RC link-management features while still requiring a second MCU. |
| **B. Custom 2.4 GHz SX1280 (RadioLib LoRa or FLRC + Custom FHSS)** | **Exact / Native (100% Lossless)** — Custom 12–16B binary struct (e.g., 4 × 12-bit/16-bit sticks, 2 × 8/10-bit triggers, `uint16` 16-bit button bitmask, seq, CRC16) every single frame at 50–200 Hz (`0.39 ms` ToA in FLRC, `2.2 ms` in SF6/BW812 LoRa). | **Exact / Native** — Custom TDD ACK/telemetry payload piggybacked every `N` frames (e.g., 10–25 Hz deterministic CAN status, battery mV, mode ID, immediate rumble trigger bits). | **Yes (EN 300 328)** — ≤10 mW (+10 dBm) requires **no LBT and no duty-cycle limit**; FLRC @ 50–100 Hz (`2–4%` DC) meets `MU ≤ 10%` non-adaptive up to 100 mW; LBT enables 100 mW LoRa. | **Single-MCU Possible** — One ESP32-S3 runs BLE gamepad host on Core 0 and drives SPI `SX1280` (`E28-2G4M12S`/`M27S`) directly on Core 1 via hardware `DIO1` ISR. | **Cleanest Stage 1 -> Stage 2** — Stage 1: ESP32-S3 + E28/NiceRF breakout (or LilyGO T3-S3 SX1280). Stage 2: ESP32-S3 + JLCPCB-stocked `E28-2G4M12S` (`C411310`, `$7.01`) or `E28-2G4M27S` (`C411312`, `$6.15`). |
| **C. Custom or ELRS 868 MHz Sub-GHz LoRa (`SX1262` / `ES900`)** | Physically capable at `SF5/SF6 BW250–500kHz` (`3.3–12 ms` ToA), **but legally blocked** at continuous 50–100 Hz in EU. | Physically capable, **but RX telemetry also consumes regulated EU sub-band duty cycle**. | **ILLEGAL / FAILS COEXISTENCE** — Continuous 50–100 Hz LoRa = **33%–98% duty cycle** (`1,200–3,524 s/hr`), violating EN 300 220 **1% (`36 s/hr`)** and **10% (`360 s/hr`)** limits by **3.3×–67×**, and exceeding LBT+AFA's **100 s/hr per 200 kHz** cap. `869.4–869.65 MHz` is only 250 kHz wide (10 droids jam each other). | Single-MCU (RadioLib SPI `SX1262`) or Dual-MCU (`ES900`). | `E22-900M22S` (`C411293`, `$6.96`) and `Ra-01SH` (`C2764087`, `$4.55`) are in stock at JLCPCB, **but unsuitable as primary 50–100 Hz EU link**. |

---

## 1. ExpressLRS / CRSF Channel, Bitmask & Telemetry Fidelity

### 1.1 Wire-Level CRSF Protocol & `RC_CHANNELS_PACKED` (`0x16`) Structure
CRSF (Crossfire) is a binary, little-overhead, frame-based serial protocol originally designed by Team BlackSheep (TBS) and adopted by ExpressLRS and EdgeTX as the standard wire interface between handsets, RF TX modules, RF receivers, and flight/robot controllers ([TBS CRSF Specification](https://github.com/tbs-fpv/tbs-crsf-spec/blob/main/crsf.md); [ExpressLRS `crsf_protocol.h`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/include/crsf_protocol.h); [AlfredoCRSF Protocol Spec](https://github.com/AlfredoSystems/AlfredoCRSF/blob/main/CRSF_PROTOCOL.md)).

* **Electrical & UART Layer:**
  * **Controller/Handset -> TX Module (External JR/Nano Bay):** Single-wire half-duplex 8N1 UART at **400,000 baud** default (negotiable up to 921.6k–2M baud for F1000), 3.3 V logic, hardware-inverted on traditional EdgeTX radios (`UART_INVERTED`) or non-inverted full-duplex when flashing an ELRS receiver as an **Internal TX** ([TBS CRSF Spec - Hardware](https://github.com/tbs-fpv/tbs-crsf-spec/blob/main/crsf.md); [ELRS Issue #627](https://github.com/ExpressLRS/ExpressLRS-Configurator/issues/627)).
  * **RX Module -> Droid MCU / Flight Controller:** Dual-wire full-duplex non-inverted 3.3 V 8N1 UART. The official TBS spec nominal rate is **416,666 baud**, while ExpressLRS defaults to **420,000 baud** (configurable via `RCVR_UART_BAUD` or WebUI in ELRS v3/v4) ([ExpressLRS User Defines](https://www.expresslrs.org/software/user-defines/)).
* **Standard Broadcast Frame Layout (`type < 0x28`):**
  `[Sync (1B)] [Length (1B)] [Type (1B)] [Payload (N bytes)] [CRC8 (1B)]`
  * **Maximum total frame length:** `64 bytes` (`Length` byte valid range: `2..62`, counting `Type + Payload + CRC8`; total wire size = `Length + 2`).
  * **Sync byte:** `0xC8` on standard serial links (`CRSF_SYNC_BYTE`, colliding by history with `CRSF_ADDRESS_FLIGHT_CONTROLLER`); `0xEE` (`CRSF_TRANSMITTER`) or `0xEA` (`RADIO_TRANSMITTER`) may appear on handset links.
  * **Extended Header Frames (`0x28 <= Type <= 0x96`, except broadcast `0x80`):** Insert `[Dest_Addr (1B)] [Origin_Addr (1B)]` immediately after `Type`, reducing maximum payload from `60 bytes` to `58 bytes`.
  * **CRC8:** Polynomial **`0xD5`** ($x^8 + x^7 + x^6 + x^4 + x^2 + 1$), initial value `0x00`, computed over `Type` through the end of `Payload` (excluding `Sync` and `Length`).
* **`RC_CHANNELS_PACKED` (`0x16`) Bit-Level Layout:**
  * Packs **16 channels × 11 bits = 176 bits = 22 bytes** tightly in little-endian bit order (`ch0` occupies byte 0 bits `[7:0]` and byte 1 bits `[2:0]`, etc.):
    ```c
    typedef struct __attribute__((packed)) {
        unsigned ch0  : 11; // Stick 1
        unsigned ch1  : 11; // Stick 2
        unsigned ch2  : 11; // Stick 3
        unsigned ch3  : 11; // Stick 4
        unsigned ch4  : 11; // AUX1 (CH5)
        // ... ch5 through ch15 (11 bits each, 22 bytes total)
    } crsf_channels_t; // Total wire frame = 26 bytes (Sync + Len=24 + Type=0x16 + 22B + CRC8)
    ```
  * **ELRS 4.0+ Extended `0x16` Frame (23-byte payload):** Handsets/MCUs targeting ELRS 4.0+ may append a **23rd payload byte** (`Length = 25`, total frame `27 bytes`) carrying arming flags so Channel 5 is freed from mandatory 1-bit arming ([ExpressLRS `crsf_protocol.h`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/include/crsf_protocol.h); [AlfredoCRSF Spec](https://github.com/AlfredoSystems/AlfredoCRSF/blob/main/CRSF_PROTOCOL.md)):
    * Bit 0 (`CRSF_CHANNELS_STATUS_ARMED`): Commanded armed state (`1 = armed`, `0 = disarmed`) when configured for "Arm using Switch".
    * Bit 1 (`CRSF_CHANNELS_STATUS_ARMING_MODE_CH5`): Tells TX module to derive arming from CH5 instead of Bit 0.
  * **Tick Value Scaling (`crsf_protocol.h` & TBS Spec):**
    $$\text{PWM (µs)} = \frac{(\text{ticks} - 992) \times 5}{8} + 1500 \quad \Longleftrightarrow \quad \text{ticks} = \frac{(\text{PWM} - 1500) \times 8}{5} + 992$$
    * **Standard Range (`-100%` to `+100%`):** `172` (`988 µs`) to `1811` (`2012 µs`), center = `992` (`1500 µs`), `1000 µs` = `191`, `2000 µs` = `1792` (span = `1,639` ticks).
    * **Extended Limits (`-121.1%` to `+121.1%`):** `0` (`880 µs`) to `1984` (`2120 µs`); raw 11-bit container ceiling is `2047`.
  * **Note on `0x17 SUBSET_RC_CHANNELS_PACKED` (10–13 bit):** Explicitly marked *"WARNING: This frame is discouraged for implementation"* in the official TBS CRSF specification and is **not used** by ExpressLRS (`ExpressLRS` Discussion [#2086](https://github.com/ExpressLRS/ExpressLRS/discussions/2086)).
  * **Wire Serialization Latency:** A 26-byte `0x16` frame at `420,000 baud` (10 bits/byte) takes **`619 µs`** on UART.

---

### 1.2 ExpressLRS Over-The-Air (OTA) Packet Formats & Switch Encoding Modes
A major architectural distinction in ExpressLRS is that **the 22-byte (176-bit) CRSF `0x16` frame is NEVER transmitted verbatim over the air**. To achieve ultra-short LoRa/FLRC air times and high sensitivity, ExpressLRS compresses RC data into one of two fixed-length OTA structures defined in [`src/lib/OTA/OTA.h`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/OTA/OTA.h) and [`src/lib/OTA/OTA.cpp`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/OTA/OTA.cpp):

1. **`OTA_Packet4_s` (`8 bytes` = 64 bits total):** Used by all standard non-`Full` packet rates (`25Hz`, `50Hz`, `100Hz`, `150Hz`, `200Hz`, `250Hz`, `500Hz`, `D250`, `D500`, `F500`, `F1000`). Contains:
   * `2-bit` packet type (`0b00` = RC Data, `0b01` = Data/MSP/Airport, `0b10` = Sync)
   * `40 bits` (`5 bytes`, `OTA_Channels_4x10`) = **CH1–CH4 decimated from 11 bits to 10 bits** (`988–2012 µs` clamped via `Decimate11to10_Limit`, resolution `1 µs`).
   * `1 bit` = `isArmed` (CH5 / AUX1 in v3, or dedicated arm flag in v4).
   * `7 bits` = `switches` byte (`1 bit` `stubbornAck` + `6 bits` of switch index/value).
   * `14-bit` CRC (`ELRS_CRC14_POLY = 0x2E57`, seeded with `UID` XOR `OtaNonce`).
2. **`OTA_Packet8_s` (`13 bytes` = 104 bits total):** Used **exclusively** by `Full` resolution packet rates (`100Hz Full` and `333Hz Full` on 2.4 GHz SX1280; `100Hz Full` on 868/900 MHz SX127x; plus `200Hz Full`, `K1000 Full`, `X100 Full` on LR1121). Contains:
   * `1-byte` header: `2-bit` packetType + `1-bit` `stubbornAck` + `3-bit` `uplinkPower` + `1-bit` `isHighAux` + `1-bit` `isArmed`.
   * `40 bits` (`5 bytes`, `chLow`): **4 × 10-bit channels** (`Decimate11to10_Div2`: `ch11bit >> 1`, covering CRSF Extended Limits `885–2115 µs`, `1.23 µs`/step).
   * `40 bits` (`5 bytes`, `chHigh`): **4 × 10-bit channels** (`Decimate11to10_Div2`: `ch11bit >> 1`).
   * `16-bit` CRC (`ELRS_CRC16_POLY = 0x3D65`).

#### Complete ExpressLRS Switch & Channel Mode Table (v3.x vs. v4.x)
Source: [ExpressLRS Switch Configs Documentation](https://www.expresslrs.org/software/switch-config/) and [`OTA.cpp`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/OTA/OTA.cpp).

| Mode Name | Supported Packet Rates | Sticks (CH1–CH4) | CH5 (AUX1) | AUX Channels Resolution | AUX Update Rate & Scheduling | Channels 14–16 Output on RX |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Hybrid** | `50Hz` thru `F1000` (non-`Full`, 8B OTA4) | **10-bit** (`988–2012 µs`), **Every pkt (`1:1`)** | **1-bit** (`2-pos` Arm), **Every pkt (`1:1`)** | CH6–11: **3-bit** (`6-pos` / 3-pos / 2-pos)<br>CH12: **4-bit** (`16-pos`)<br>CH13: Unused | **Round-Robin (`Rate / 7`)**: 1 AUX sent per packet; full scan takes **7 packets** (e.g. `14.3 Hz` @ 100 Hz, `35.7 Hz` @ 250 Hz) | CH14: `2-pos` Arm mirror<br>CH15: `LQ%`<br>CH16: `RSSI%` |
| **Wide** | `50Hz` thru `F1000` (non-`Full`, 8B OTA4) | **10-bit** (`988–2012 µs`), **Every pkt (`1:1`)** | **1-bit** (`2-pos` Arm), **Every pkt (`1:1`)** | CH6–12: **6-bit** (`64-pos`; 7-bit `128-pos` in v3 at TLM ≤1:8)<br>CH13: Unused | **Round-Robin (`Rate / 8`)**: 7 AUX + 1 TX-power slot; full scan takes **8 packets** (`12.5 Hz` @ 100 Hz, `31.25 Hz` @ 250 Hz) | CH14: `2-pos` Arm mirror<br>CH15: `LQ%`<br>CH16: `RSSI%` |
| **Full Res 8ch** | **`Full` rates only** (`100Hz Full`, `333Hz Full`, 13B OTA8) | **10-bit** (`885–2115 µs`), **Every pkt (`1:1`)** | **v4.x:** **10-bit** proportional (`1:1`) + Arm in status bit<br>**v3.x:** 1-bit Arm (`CH6–9` = 10-bit) | **CH5–8 (v4.x)** or **CH6–9 (v3.x)**: **10-bit** (`1024-pos`), CH9–13 unused | **Every single packet (`1:1`)** — zero decimation in time (`100 Hz` @ `100Hz Full`, `333 Hz` @ `333Hz Full`) | CH14: `2-pos` Arm<br>CH15: `LQ%`<br>CH16: `RSSI%` |
| **Full Res 12ch Mixed** | **`Full` rates only** (13B OTA8) | **10-bit** (`885–2115 µs`), **Every pkt (`1:1`)** | **v4.x:** **10-bit** (`Rate/2`)<br>**v3.x:** 1-bit Arm (`1:1`) | **CH5–12 (v4.x)** or **CH6–13 (v3.x)**: **10-bit** (`1024-pos`) | **Half-Rate (`Rate / 2`)**: alternates `[CH5–8]` and `[CH9–12]` every other packet (`50 Hz` @ `100Hz Full`, `166.5 Hz` @ `333Hz Full`) | CH14: `2-pos` Arm<br>CH15: `LQ%`<br>CH16: `RSSI%` |
| **Full Res 16ch Rate/2** | **`Full` rates only** (13B OTA8) | **10-bit** (`885–2115 µs`), **Half-Rate (`Rate/2`)** | **10-bit** (`Rate/2`, Arm\\*) | **All CH1–CH16**: **10-bit** (`1024-pos`) | **Half-Rate (`Rate / 2`)**: alternates `[CH1–8]` and `[CH9–16]` on odd/even packets (`50 Hz` @ `100Hz Full`, `166.5 Hz` @ `333Hz Full`) | Overwritten by user CH14–CH16 (`LQ`/`RSSI` still in `0x14` CRSF frame) |

---

### 1.3 Critical Blind Spot #1: Passing 4 Full-Res Sticks + 2 Analog Triggers + 16 Simultaneous Button Bitmask Over Stock ELRS
Let us test R2Mote's exact control payload (**4 analog sticks + 2 analog triggers + 16 digital buttons with simultaneous multi-button chords at 50–100 Hz**) against stock ExpressLRS:

1. **Why Stock `Hybrid` and `Wide` Modes Fail Completely:**
   * Only **4 channels (CH1–4)** are transmitted every packet at 10-bit resolution. The **2 analog triggers** are forced into CH6/CH7, where `Hybrid` quantizes them to **3-bit (6 steps)** and `Wide` quantizes them to **6-bit (64 steps)** AND transmits them in **round-robin** (`1/7th` or `1/8th` of the packet rate — e.g., at `150Hz`, each trigger updates at only `18.75 Hz` with 53 ms worst-case latency, and even worse if a single packet drops, doubling latency to `106 ms`).
   * Worse, **16 simultaneous buttons cannot be sent atomically**: splitting 16 buttons across three 6-bit `Wide` AUX channels (`CH8`, `CH9`, `CH10`) means `CH8` arrives in packet $N$, `CH9` in packet $N+1$, and `CH10` in packet $N+2$ (or $N+8$ if a telemetry/power slot intervenes). Pressing `L1 + Cross` simultaneously for a droid sound combo will frequently arrive on different frames ("chord tearing"), triggering unintended single-button actions before the second half of the combo arrives.
2. **Why a Single CRSF Channel Cannot Carry a 16-Bit Bitmask (Even in Full Res):**
   * On the local CRSF wire, each channel is **11 bits** (`0..1984` valid ticks).
   * Over the air (`OTA.cpp`), **every channel in ExpressLRS is decimated to 10 bits** (`PackUInt11ToChannels4x10` with `Decimate11to10_Div2`: `ota10 = crsf11 >> 1`, unpacked on RX via `crsf11 = ota10 << 1`). Thus, the LSB (bit 0) of every 11-bit CRSF channel is **destroyed** over the air! If firmware naively writes a bitmask to bits `[9:0]` of a CRSF channel, bit 0 is stripped.
   * Furthermore, constrained to CRSF Extended Limits (`0..1984`), `1984 >> 1 = 992` distinct integer values survive end-to-end (`0..992`), which safely carries **9 bits (`0..511`)** or **8 bits (`0..255`)** losslessly per channel (by encoding `crsf_val = (byte_mask << 1)`, producing even ticks `0, 2, 4, ..., 510` — or centered around `172..1811` via `172 + (byte_mask << 2)` so standard CRSF monitors see normal range!).
3. **How Stock ELRS v4.0+ `Full Res 8ch` Mode *Does* Solve Uplink Losslessly Without Forking:**
   * Select **`100Hz Full`** (`-112 dBm` sensitivity, 100 Hz update rate) or **`333Hz Full`** (`-105 dBm` sensitivity, 333 Hz update rate) and **`Full Res 8ch`** switch mode on ELRS v4.0+.
   * Set the 23rd byte of `0x16` to `CRSF_CHANNELS_STATUS_ARMED = 1` (keeping ELRS permanently "Armed" while connected so Dynamic Power works and Lua/VTX background tasks don't interrupt RF, while keeping CH5 as a 10-bit proportional channel!).
   * **Exact Channel Allocation (8 × 10-bit channels = 80 bits sent in EVERY single 13-byte OTA8 packet):**
     * `CH1–CH4`: 4 Analog Sticks (**10-bit = 1024 steps each**, every frame).
     * `CH5–CH6`: 2 Analog Triggers (**10-bit = 1024 steps each**, every frame).
     * `CH7`: Buttons `[7:0]` encoded as `uint11 = (buttons_low8 << 1)` (8 bits lossless; bit-exact after `(x >> 1) << 1`).
     * `CH8`: Buttons `[15:8]` encoded as `uint11 = (buttons_high8 << 1)` (8 bits lossless; up to 18 buttons total if 9 bits/ch are used: `0..511 -> ticks 0..1022`).
   * **Caveat on Bit Error Behavior:** Because `OTA_Packet8_s` is protected by a **16-bit CRC** (`0x3D65`), corrupted packets are discarded whole by the SX1280/ELRS RX; CH7 and CH8 are unpacked from the **exact same `chHigh` 40-bit struct** in the same RF packet, guaranteeing **zero inter-button skew** for combos/chords! (Note: On **ELRS v3.x**, `Full Res 8ch` puts CH5 in 1-bit arming and sends `CH1–4` + `CH6–9` as 8 × 10-bit channels — check exact minor version, as `OTA.cpp` master indexes `channelData[0..3]` and `channelData[4..7]`, requiring ELRS v4's non-CH5 arming to use all 8 channels proportionally; alternatively, `Full Res 12ch Mixed` updates `CH1–4` at `333 Hz` and `CH5–12` at `166.5 Hz` on `333Hz Full`, which still exceeds R2Mote's 50–100 Hz target!).

---

### 1.4 ExpressLRS `AirPort` and `MAVLink` Modes Explained
* **ExpressLRS `AirPort` Mode ([Official AirPort Docs](https://www.expresslrs.org/software/airport/); [`OTA.cpp`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/OTA/OTA.cpp)):**
  * Repurposes an ELRS TX + RX pair (available since ELRS `v3.3.0`) into a **transparent bidirectional raw UART serial bridge** over ELRS FHSS.
  * **Crucial Limitation #1:** AirPort **completely disables normal CRSF RC channel processing and LinkStats output**. If used for R2Mote, R2Mote's own custom binary protocol (framing, sync bytes, CRC16, sequence numbers, and failsafe timeout) runs directly over the transparent UART stream.
  * **Crucial Limitation #2:** AirPort queues incoming UART bytes in a **64-byte FIFO (`AP_MAX_BUF_LEN = 64`)**, popping up to `5 bytes` per standard packet (`ELRS4_DATA_DL_BYTES_PER_CALL`) or `10 bytes` per `Full Res` packet (`ELRS8_DATA_DL_BYTES_PER_CALL`). **There is NO ACK or retransmission**, and **if the 64-byte buffer overflows, all 64 bytes are silently discarded**.
  * **Official AirPort Throughput & Baud Rate Caps:**
    | ELRS Packet Rate | Max OTA Data Rate (bytes/s) | Required UART Baud Rate | Viable for 50–100 Hz R2Mote (14B frame = 700–1,400 B/s)? |
    | :--- | :---: | :---: | :--- |
    | `50Hz` / `100Hz` | 125 B/s / 250 B/s | 1200 / 2400 baud | **No** (max ~8–17 Hz of 14B frames) |
    | `100Hz Full Res` (868 / 2.4G) | 500 B/s | 4800 baud | **No / Marginal** (~35 Hz max, zero margin before 64B FIFO drop) |
    | `250Hz` / `200Hz Full Res` | 625 B/s / 1,000 B/s | 4800 / 9600 baud | **50 Hz only** (`200Hz Full` = LR1121 only) |
    | **`333Hz Full Res` (2.4G)** | **1,665 B/s** | **9600 or 14400 baud** | **Yes (~65–95 Hz)** at 14400 baud (`1,440 B/s` wire ceiling), tight FIFO margin |
    | `500Hz` / `1000Hz` (F1000) | 1,250 B/s / 2,500 B/s | 9600 / 19200 baud | **Yes** (`F1000` supports full 100 Hz easily at 19200 baud) |
    | `1000Hz Full Res` (K1000 LR1121) | 5,000 B/s | 38400 baud | **Yes** (LR1121 FSK mode only) |

* **ExpressLRS `MAVLink` Link Mode ([Official MAVLink Docs](https://www.expresslrs.org/software/mavlink/)):**
  * Introduced in ELRS `v3.5` (with automatic RX protocol switching in `v4.x`), MAVLink mode runs the UART at **460,800 baud**, locks the telemetry ratio to **`1:2`**, and uses ELRS's **stubborn sender** (sequenced chunks with automatic retransmission on packet loss!) alongside RC control over a **single radio link and single UART**.
  * MAVLink 2 (`12-byte` header+CRC overhead) natively defines `MANUAL_CONTROL` (`msg #69`: 4 × `int16` stick/trigger axes + `uint16` `buttons` 16-bit bitmask + extensions `buttons2`, `s`, `t`) and arbitrary custom/standard telemetry messages, while the ELRS TX module also synthesizes standard CRSF telemetry frames (`0x14 LinkStats`, `0x08 Battery`, etc.). Best paired with `333Hz Full` or `F1000` on 2.4 GHz.

---

### 1.5 Bidirectional Droid Telemetry in Stock ExpressLRS (Blind Spot #2)
In stock CRSF mode, downlink bandwidth is governed by the **Telemetry Ratio** (`1:128` to `1:2`), carrying **`5 bytes`** (`OTA4`) or **`10 bytes`** (`OTA8` Full Res) per downlink slot, with one `LINK` statistics slot reserved every `512 ms` and remaining slots used for `DATA` bursts ([ExpressLRS Telemetry Bandwidth Docs](https://www.expresslrs.org/info/telem-bandwidth/); [`telemetry_protocol.h`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/include/telemetry_protocol.h)):
* At **`100Hz` (`OTA4`)** with `1:4` / `1:2` ratio: `500–1,920 bps` (`~62–240 B/s`; double on `100Hz Full` `OTA8`: `~125–480 B/s`).
* At **`333Hz Full` (`OTA8`)** with `1:4` / `1:2` ratio: ~`83–166 downlink slots/s` × up to `10 bytes` = **`~800–1,600 B/s`**.

**Critical Blind Spot #2 — ELRS Slot Buffering vs. Streaming:**
As documented by ExpressLRS lead developer Bryan Mayland (`@CapnBry`) in GitHub Issues [#650](https://github.com/ExpressLRS/ExpressLRS/issues/650) and [#1697](https://github.com/ExpressLRS/ExpressLRS/issues/1697) and CRSF-WG Discussion [#14](https://github.com/crsf-wg/crsf/discussions/14):
1. **Whitelist Filtering:** Stock ExpressLRS RX **discards unrecognized CRSF frame types**! You cannot invent a custom frame ID like `0x45` on the droid MCU and expect stock ELRS to forward it over the air.
2. **Per-Type Overwrite Slots (No FIFO Order Guarantee):** Stock ELRS stores **one slot per recognized `crsf_frame_type_e`** (`payloadTypes[]`) and round-robins across updated slots. Sending two `0x80` frames back-to-back faster than the OTA scheduler drains them overwrites the slot or delivers frames out of order relative to other sensor types.

**Four Stock-ELRS Droid Telemetry Options (No Firmware Fork Required):**
1. **Standard Whitelisted CRSF Sensor Frames (`crsf_protocol.h`):**
   * `0x08 BATTERY_SENSOR` (`8B` payload): Main droid battery `voltage` (0.1 V), `current` (0.1 A), `capacity` (24-bit mAh), `remaining` (%).
   * `0x0E CELLS` (variable `uint8 source_id + N × uint16 mV`): Up to 29 millivolt values — easily carries dome battery, body battery, logic rail voltages, or packed 16-bit CAN node bitmasks!
   * `0x21 FLIGHT_MODE` (null-terminated ASCII string): Ideal for sending active droid mode/effect text (e.g. `"AUTO:CANTINA"`, `"ERR:DOME_CAN"`, `"RUMBLE:2"`) directly to R2Mote Lite's OLED and haptic parser!
   * `0x0D TEMP` (`source_id + int16[]` deci-Celsius): Motor/driver temperatures.
   * `0x14 LINK_STATISTICS` (`10B`): Generated automatically by ELRS TX/RX (RSSI1/2, LQ%, SNR, TX power, RFMD) for link-health haptics/OLED bars.
2. **`0x80 ARDUPILOT_RESP` Passthrough Frame ([TBS Spec §0x80](https://github.com/tbs-fpv/tbs-crsf-spec/blob/main/crsf.md); [ELRS Issue #650](https://github.com/ExpressLRS/ExpressLRS/issues/650)):**
   * Supported natively in stock ELRS since v2.2+/v3.x! Carries `sub_type = 0xF0` (single `uint16 appid + uint32 data`), **`0xF2` (multi-packet: up to 9 × `[uint16 appid + uint32 data]` = 54 bytes of structured key-value telemetry in a single CRSF frame!)**, or `0xF1` (severity + 50-char status text). Because `0xF2` packs all droid telemetry (voltages, CAN health bitmask, active effect ID, rumble command intensity/duration) into **one single `0x80` slot**, it completely avoids ELRS multi-packet slot overwriting!
3. **`0x7A / 0x7B / 0x7C` MSP Tunneling:** Bidirectional (`58-byte` chunked response RX->TX, `8-byte` write TX->RX), useful for occasional configuration queries/writes from R2Mote Lite to the droid.
4. **ELRS `MAVLink` Mode:** Full reliable bidirectional message stream at `1:2` telemetry ratio.

---

## 2. EU / France RF Regulations & Multi-Droid Convention Coexistence

### 2.1 ETSI EN 300 220 (863–870 MHz EU/France) & The 8-Hour Duty-Cycle Blind Spot
In France (ANFR) and across the European Union (EC Decision `2006/771/EC` as amended, CEPT/ERC Recommendation `70-03` Annex 1, harmonized under **ETSI EN 300 220-1 V3.1.1** and **ETSI EN 300 220-2 V3.2.1 / V3.3.1**), license-exempt Short Range Devices (SRDs) in the `863–870 MHz` band must obey strict sub-band power and **per-hour duty-cycle** (or Polite Spectrum Access **LBT + AFA**) limits ([ETSI EN 300 220-1 V3.1.1 PDF](https://www.etsi.org/deliver/etsi_en/300200_300299/30022001/03.01.01_60/en_30022001v030101p.pdf); [ETSI EN 300 220-2 V3.3.1 Draft PDF](https://www.etsi.org/deliver/etsi_en/300200_300299/30022002/03.03.01_30/en_30022002v030301va.pdf); [CEPT ERC/REC 70-03](https://docdb.cept.org/download/3393); [Scope-Right SRD EN 300 220 Guide](https://scope-right.com/knowledge-database/short-range-devices-srd-technology-applications-and-regulatory-requirements/)).

| ERC 70-03 Band | Frequency Range (MHz) | Usable Width | Max ERP Power | Max Duty Cycle (over any 1 hour) | Legal TX Air-Time / Hour | Legal TX Air-Time / 8h Convention | Alternative: LBT + AFA Allowed? |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :--- |
| **g (`h1.3`)** | `863.0 – 868.0 MHz` | 5.0 MHz | 25 mW (+14 dBm) | **≤ 0.1% / ≤ 1%** (note: FHSS across 47×100kHz ch = 0.1%) | **3.6 s – 36 s / hr** | **28.8 s – 4.8 min** | Yes (`≤ 100 s/hr` per 200 kHz) |
| **g1 (`h1.4`)** | `868.0 – 868.6 MHz` | 600 kHz | 25 mW (+14 dBm) | **≤ 1%** | **36 s / hr** | **288 s (4.8 min)** | Yes (`≤ 100 s/hr` per 200 kHz) |
| **g2 (`h1.5`)** | `868.7 – 869.2 MHz` | 500 kHz | 25 mW (+14 dBm) | **≤ 0.1%** | **3.6 s / hr** | **28.8 s (0.48 min)** | Yes (`≤ 100 s/hr` per 200 kHz) |
| **g3 (`h1.6`)** | `869.4 – 869.65 MHz` | **250 kHz** | **500 mW (+27 dBm)** | **≤ 10%** | **360 s (6.0 min) / hr** | **2,880 s (48 min)** | Yes (`≤ 100 s/hr` per 200 kHz — *stricter* than 10%!) |
| **g4 (`h1.7`)** | `869.7 – 870.0 MHz` | **300 kHz** | 25 mW (+14 dBm)<br>*or* **5 mW (+7 dBm)** | **≤ 1%** (@ 25 mW)<br>**No limit / 100%** (@ ≤5 mW) | **36 s / hr** (@ 25 mW)<br>3,600 s/hr (@ ≤5 mW) | **4.8 min** (@ 25 mW)<br>8 hrs (@ ≤5 mW, 1 ch!) | Yes (@ 25 mW) |

*(Note: Under EN 300 220-2 Clauses 4.4.3 & 5.4.3, ordinary percentage duty cycle applies to the **cumulative transmission time of the device across the entire Permitted Frequency Band**, NOT per hopping channel!)*

#### Critical Blind Spot #3: Exact 50–100 Hz Air-Time Budget vs. EU 868 MHz Law
Using Semtech's SX1262/SX1276 LoRa Time-on-Air formula for a compact **14-byte custom R2Mote control packet** (`CR 4/5`, 8-symbol preamble, CRC16 on, Implicit Header) alongside official ExpressLRS `900/868` TX durations from [ExpressLRS Signal Health Docs](https://www.expresslrs.org/info/signal-health/):

| Mode / Modulation (868 MHz) | Single Packet ToA | Duty Cycle @ 50 Hz (`s/hr`) | Duty Cycle @ 100 Hz (`s/hr`) | Violation vs. `g1` 1% (`36 s/hr`) | Violation vs. `g3` 10% (`360 s/hr`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Stock ELRS `50Hz` LoRa** | `19.58 ms` | **97.9%** (`3,524 s/hr`)* | N/A | **97.9× OVER LIMIT** | **9.8× OVER LIMIT** |
| **Stock ELRS `100Hz` LoRa** | `9.28 ms` | N/A | **92.8%** (`3,341 s/hr`)* | **92.8× OVER LIMIT** | **9.3× OVER LIMIT** |
| **Stock ELRS `100Hz Full` LoRa** | `6.69 ms` | N/A | **66.9%** (`2,408 s/hr`)* | **66.9× OVER LIMIT** | **6.7× OVER LIMIT** |
| **Custom LoRa `SF7 / BW 250 kHz`** (14B imp.) | `20.61 ms` | **103.0%** (impossible @ 50Hz!) | **206.1%** (impossible) | Impossible | Impossible |
| **Custom LoRa `SF6 / BW 250 kHz`** (14B imp.) | `12.10 ms` | **60.5%** (`2,177 s/hr`) | **121.0%** (impossible) | **60.5× OVER LIMIT** | **6.0× OVER LIMIT** |
| **Custom LoRa `SF5 / BW 250 kHz`** (14B imp.) | `6.69 ms` | **33.4%** (`1,204 s/hr`) | **66.9%** (`2,408 s/hr`) | **33.4× – 66.9× OVER** | **3.3× – 6.7× OVER** |
| **Custom LoRa `SF5 / BW 500 kHz`** (14B imp.) | `3.34 ms` | **16.7%** (`602 s/hr`) | **33.4%** (`1,204 s/hr`) | **16.7× – 33.4× OVER** | Doesn't even fit in 250 kHz `g3`! |

*\*Even at `1:2` telemetry ratio (where TX skips every 2nd slot to listen), TX duty cycle is still `33.4%–48.9%` (`1,204–1,762 s/hr`), while the droid RX adds an equal duty cycle on the same band!*

**Why LBT + AFA and `g4` (5 mW) Do NOT Save Continuous 50–100 Hz 868 MHz LoRa:**
1. **Stock ExpressLRS `EU_868` has NO LBT:** ExpressLRS's official [Firmware Options](https://www.expresslrs.org/quick-start/firmware-options/), [User Defines](https://www.expresslrs.org/software/user-defines/), and [`LBT.cpp`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/LBT/LBT.cpp) explicitly state: *"`EU_868` uses the EU frequencies but is not LBT compliant."* Running stock `ES900TX` at 50–100 Hz continuously for 8 hours violates EU duty cycle by **33× to 98×** (burning through an entire hour's 36-second `1%` allowance in **37 to 54 seconds** of driving!).
2. **LBT + AFA Still Caps Cumulative On-Time at `100 s/hr` per 200 kHz (`~2.78%` DC/ch):** Under **ETSI EN 300 220-1 Clause 5.21 / EN 300 220-2**, Polite Spectrum Access (LBT + AFA) limits each transmitter to **`T_cum_on <= 100 s` per hour per 200 kHz spectrum** and requires a minimum off-time **`T_off_min >= 100 ms`** before reusing the same frequency. Across ELRS `EU868`'s 13 channels (`863.275–869.575 MHz` in [`FHSS.cpp`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/FHSS/FHSS.cpp)), `13 × 100 s = 1,300 s/hr` (`36.1%` max aggregate duty cycle), which still forbids 100 Hz LoRa (`66.9%` DC = `185 s/hr/ch`). Even across ~25 custom 250 kHz channels in `863–869.2 MHz`, **10 simultaneous droids** each running 33%–67% duty cycle with LBT enabled would saturate the sub-GHz band (`13%–27%` channel occupancy per droid × 10 = **constant LBT channel-busy deferrals and control stutter**!).
3. **The `869.4–869.65 MHz` (`g3`, 500 mW, 10%) and `869.7–870.0 MHz` (`g4`, 5 mW, 100%) Trap:** Sub-band `g3` is only **250 kHz wide** and `g4` is only **300 kHz wide** — each fits **only ONE 250 kHz LoRa channel**! Putting 5 to 15 droids at 50–100 Hz onto a single 250 kHz channel causes catastrophic mutual packet collisions (even if switching to non-LoRa 250 kbps GFSK to get `<10%` duty cycle).

---

### 2.2 ETSI EN 300 328 (2.4 GHz EU/France) & Convention Coexistence Physics
In the `2400–2483.5 MHz` ISM band (**83.5 MHz** of contiguous spectrum!), European operation is governed by **ETSI EN 300 328 V2.2.2** ([ST Application Note AN4387 on EN 300 328](https://www.st.com/resource/en/application_note/an4387-using-the-bluenrg-family-transceivers-under-etsi-en-300-328-in-2400-24835-mhz-band-stmicroelectronics.pdf?download=true); [ETSI TR 103 665](https://www.etsi.org/deliver/etsi_tr/103600_103699/103665/01.01.01_60/tr_103665v010101p.pdf); [ExpressLRS `LBT.cpp`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/LBT/LBT.cpp)):

1. **Regulatory Compliance Paths on 2.4 GHz (Zero 8-Hour Airtime Bottleneck!):**
   * **Path 1 — Up to `10 mW (+10 dBm EIRP)` with FHSS (Non-Adaptive):** Under EN 300 328 Clause 4.3.1, equipment operating at **`<= 10 dBm (10 mW) EIRP`** is **completely exempt from both Adaptivity (LBT) and Medium Utilization (MU) limits** — **100% continuous duty cycle for 8+ hours is 100% legal!**
   * **Blind Spot Check — Why Custom SX1280 MUST Still Hop (FHSS Clause 4.3.1 vs. Wideband Clause 4.3.2):** Non-hopping wideband modulation (Clause 4.3.2) has a **`10 dBm/MHz` Power Spectral Density (PSD)** limit (capping a fixed-channel 812 kHz LoRa link to ~`+9.1 dBm` = 8 mW and exposing it to persistent Wi-Fi channel overlap). By hopping across **≥15 channels covering ≥70% of `2400–2483.5 MHz`** (e.g., ExpressLRS hops across **80 channels** from `2400.4 MHz` to `2479.4 MHz` at ~1 MHz spacing in [`FHSS.cpp`](https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/FHSS/FHSS.cpp)), the system qualifies as **FHSS (Clause 4.3.1)** with **NO PSD limit** up to `20 dBm (100 mW) EIRP`!
   * **Path 2 — Up to `100 mW (+20 dBm EIRP)` with LBT (Adaptive FHSS, Stock ELRS `EU_CE_2400`):** Stock ELRS implements EN 300 328 Clear Channel Assessment (CCA) in `LBT.cpp` using the standard threshold formula $T_L = -70\text{ dBm/MHz} + 10\log_{10}(0.8\text{ MHz}) + 10\log_{10}(100\text{ mW} / P_{\text{out}})$, checking instantaneous RSSI (`100–480 µs` after hop depending on SF; cutoff `-71 dBm` at 100 mW LoRa, `-73 dBm` at 100 mW FLRC) before transmitting at **100 mW continuously**.
   * **Path 3 — Up to `100 mW (+20 dBm EIRP)` Non-Adaptive via Medium Utilization (`MU <= 10%`):** Under EN 300 328, non-adaptive equipment above 10 mW is permitted if $\text{MU} = (P_{\text{EIRP}} / 100\text{ mW}) \times \text{DutyCycle} \le 10\%$. For **SX1280 FLRC** (`ToA = 0.389 ms`), a `50–100 Hz` control link has a total TX duty cycle of only **`1.94%–3.89%`**, yielding **`MU = 1.94%–3.89% <= 10%` even at full 100 mW without LBT**! And for **SX1280 LoRa SF6/BW812** at `100 Hz` (`ToA ≈ 2.37 ms`, `DC = 23.7%`), `25 mW` (`+14 dBm`) yields `MU = 0.25 × 23.7% = 5.9% <= 10%` without LBT!

2. **Why SX1280 LoRa/FLRC + FHSS Survives Convention 2.4 GHz Noise Where Standard BLE Gamepads Fail:**
   Sources: [Semtech SX1280/SX1281 Datasheet Rev 3.2](https://www.mouser.com/datasheet/2/761/Semtech_04152020_DS_SX1280-1_V3.2-1832709.pdf), [Semtech SX1280 Product Page](https://www.semtech.com/products/wireless-rf/lora-connect/sx1280), [ExpressLRS Signal Health](https://www.expresslrs.org/info/signal-health/), [Dellogator ELRS/Semtech Analysis](https://www.dellogator.com/learn/advanced/control-links).

   | RF Metric | Standard Xbox / PS5 BLE Gamepad (BLE 1M / 2M GFSK) | SX1280 2.4 GHz LoRa (`SF7 / BW 812 kHz`, ELRS `100Hz Full` / `150Hz`) | SX1280 2.4 GHz LoRa (`SF5–6 / BW 812 kHz`, ELRS `250Hz` / `333Hz Full`) | SX1280 2.4 GHz FLRC (`D250` / `F500` / Custom 650 kbps CR 1/2) |
   | :--- | :--- | :--- | :--- | :--- |
   | **Modulation & FEC** | Uncoded GFSK (or BLE Coded rarely used on gamepads) | Chirp Spread Spectrum (CSS) + Hamming FEC (`CR 4/5–4/8`) + Interleaving | CSS + Hamming FEC + Diagonal Interleaving | Coherent GMSK + Convolutional FEC + Bit Interleaving |
   | **Processing Gain ($10\log_{10} 2^{\text{SF}}$)** | `0 dB` (no spreading) | **`+21.1 dB`** ($2^7 = 128$ chips/sym) | **`+15.1 to +18.1 dB`** ($32–64$ chips/sym) | ~`+4 to +6 dB` FEC coding gain over GFSK |
   | **Demodulator SNR Threshold** | **`+8 to +12 dB`** (must sit well *above* noise floor) | **`-7.5 dB`** (decodes **below** thermal/Wi-Fi noise floor!) | **`-2.5 dB` (SF5) to `-5.0 dB` (SF6)** | ~`+2 to +4 dB` (with burst-error interleaving) |
   | **Co-Channel Rejection (`CCR`)** | `-6 to -10 dB` (interferer 6–10 dB weaker still kills packet!) | **`+7.5 dB`** (up to `+19.5 dB` at SF12; survives stronger interferer!) | ~`+3 to +5 dB` | Superior impulse/Wi-Fi beacon rejection via FEC |
   | **Blocking Immunity (`±1 / ±10 MHz`)** | ~`30–45 dB` typical consumer SoC | **`60 dB` (`±1 MHz`) / `81 dB` (`±10 MHz`)** | **`60–81 dB`** | **`60–81 dB`** |
   | **RX Sensitivity** | `-95 to -97 dBm` | **`-112 dBm`** | **`-105 to -108 dBm`** | **`-104 dBm`** (`388.8 µs` ToA!) |
   | **Max Legal EU TX Power** | `0 to +10 dBm` (`1–10 mW`, inside plastic shell + hands) | **`+20 dBm` (`100 mW`)** w/ LBT (`+10 dBm` no-LBT) | **`+20 dBm` (`100 mW`)** w/ LBT (`+14 dBm` MU≤10%) | **`+20 dBm` (`100 mW`)** (even non-adaptive @ ≤100 Hz!) |
   | **Total Link Budget** | **`~95 – 105 dB`** | **`132 dB`** (@ 100 mW) / `122 dB` (@ 10 mW) | **`125 – 128 dB`** (@ 100 mW) | **`124 dB`** (@ 100 mW; + DVDA 2×/4× freq diversity) |

   * **Why BLE Fails in Crowded Halls while R2Mote Bridge Succeeds:** On R2Mote Lite, the BLE link from the Xbox/PS5 controller to the pocket/clipped bridge shrinks from `5–15 meters through crowds and an aluminum/fiberglass droid` down to **`10–50 cm` in free air** (raising received BLE RSSI from `-75 dBm` to **`-30 to -45 dBm`**, `30+ dB` above even the worst convention Wi-Fi noise floor!). Meanwhile, the long-haul link into the metal droid body runs over **SX1280 LoRa/FLRC**, gaining **+25 to +37 dB of extra link budget** and **15–20 dB better co-channel SNR/interference immunity**, plus optional dual-antenna receiver diversity (`RP3`, `SuperD`, `RP4TD`).
   * **10–15 Simultaneous Droids Coexistence Math:** Across **80 non-overlapping 1 MHz FHSS channels** (`2400.4–2479.4 MHz`), each pair hops pseudorandomly using its unique `UID` seed.
     * At **`333Hz Full` LoRa** (`2.37 ms` ToA) or **`100Hz Full` LoRa** (`7.61 ms` ToA), one droid occupies any single 1 MHz channel for only **`0.95%–0.99%`** of the time (`0.24%` in FLRC `500Hz`, or **`0.049%` per channel** in custom `100 Hz` FLRC!).
     * With **10 unsynchronized droids** operating simultaneously around the same booth, `>83%–88%` of LoRa hops (and **`>99%` of 100 Hz FLRC hops!**) encounter zero co-droid overlap, and LoRa's capture effect (`CCR`) recovers most partial overlaps where the local TX is closer or on a cleaner polarization. Any rare single-packet collision is resolved **3 to 10 ms later** on the next frequency hop, with **stateless recovery** (unlike BLE's stateful connection supervision drop and multi-second re-pairing).

---

## 3. Hardware Module Pricing, Footprint & Stage 1 -> Stage 2 JLCPCB PCBA Path

### 3.1 Critical Blind Spot #4: Reflashing ELRS RX as TX (`RX_AS_TX`), RP2040 Support & Dual-MCU vs. Single-MCU Topology
1. **Can an Off-the-Shelf ELRS Receiver Be Reflashed as a Transmitter (`RX_AS_TX`) or `AirPort` Node?**
   * **Yes (ELRS v3.5+ / v4.x)!** Via ExpressLRS PR `#2826` and Configurator `#627` ([GitHub Issue #627](https://github.com/ExpressLRS/ExpressLRS-Configurator/issues/627); [GEPRC RX-as-TX Manual](https://www.rotorama.com/assets/docs/7660935b393fd1791eb18274fd957e87/50569-1/geprc-rx-as-tx-jr-bay-manual-en.pdf)):
     * **ESP32 & ESP32-C3 Receivers** (e.g., *BetaFPV SuperD*, *HappyModel EP1 Dual*, *RadioMaster RP4TD*, *RadioMaster XR1 / XR2 / XR4*): Can be flashed as **either `Internal TX` (2-wire full-duplex non-inverted 3.3 V UART)** or **`External TX` (1-wire half-duplex JR bay)**, as well as **AirPort** or **MAVLink** nodes! Because they include a PA (`100 mW / 20 dBm` telemetry PA on SuperD, RP4TD, XR1), flashing one as an `Internal TX` creates a tiny **`$15–$25`, 20×13 mm, 100 mW CE-LBT ELRS Transmitter** wired directly to R2Mote Lite's host MCU TX/RX pins!
     * **ESP8285 Receivers** (e.g., *RadioMaster RP1 / RP2 / RP3*, *HappyModel EP1 / EP2*, *BetaFPV Nano RX*): Support **`RX_AS_TX` in `Internal (Full-Duplex)` mode ONLY** (ideal for PCB-to-PCB UART wiring on R2Mote Lite!) and **AirPort** mode. Note RF output power: bare SX1280/1281 receivers (`RP1`, `RP2`, `EP1`, `EP2`) max out at **`10–17 mW (+10 to +12.5 dBm)`**, whereas PA-equipped ESP8285 receivers (**`RadioMaster RP3`** with Skyworks SE2431L, **`BetaFPV Nano RX`**) output a full **`100 mW (+20 dBm)`**!
     * **RP2040 & STM32 Limitation:** ExpressLRS **does NOT support RP2040** as an ELRS radio MCU (only `ESP8285`, `ESP32`, `ESP32-C3`, `ESP32-S3`, and legacy `STM32`, where `STM32` is explicitly **not supported** for `RX_AS_TX`). An RP2040 can only be used as an external host MCU talking CRSF/SPI.
2. **BLE Gamepad + RF Coexistence Blind Spot (Dual-MCU vs. Single-MCU on R2Mote Lite):**
   * Xbox Series/One (BLE HID) and PS4/PS5 DualShock/DualSense (Classic BT BR/EDR + BLE; note `ESP32-S3` supports **BLE 5.0 only**, whereas original `ESP32-PICO-D4` / `ESP32-WROOM-32E` supports **both Classic BT for PS4/PS5 and BLE for Xbox** in Bluepad32!) require heavy Bluetooth controller stack interrupts.
   * **Stock ExpressLRS cannot run Bluepad32 simultaneously on the same ESP32** without a deep firmware fork because ELRS owns hard real-time hardware timers for FHSS hopping (`1–10 ms` jitter-free ISR). Thus, an **ELRS-based R2Mote Lite requires 2 MCUs** (Host ESP32 for Gamepad+OLED+Rumble + ELRS MCU), whereas **Custom LoRa/FLRC via RadioLib (`jgromes/RadioLib`)** can run on a **single dual-core ESP32 / ESP32-S3** (Core 0 = BT/BLE Gamepad + UI, Core 1 = SPI `SX1280` DMA + `DIO1` ISR)!

---

### 3.2 Hardware Module Comparison Tables (Current 2026 Pricing, Dimensions & LCSC/JLCPCB Availability)

#### Table A: Off-the-Shelf ExpressLRS TX & RX Modules (Stage 1 Carrier / Plug-In Candidates)
Sources: [RadioMaster RP1](https://radiomasterrc.com/products/rp1-expresslrs-2-4ghz-nano-receiver), [RP3](https://radiomasterrc.com/products/rp3-expresslrs-2-4ghz-nano-receiver), [XR1](https://www.rotorama.com/product/radiomaster-xr1-nano-elrs-dual), [XR2](https://radiomasterrc.com/products/xr2-nano-2-4ghz-expresslrs-receiver), [Ranger Micro](https://radiomasterrc.com/products/ranger-micro-2-4ghz-elrs-module), [BetaFPV Nano RX](https://betafpv.com/products/elrs-nano-receiver), [SuperD](https://tujorc.com/product/betafpv-superd-elrs-diversity-receiver/), [HappyModel EP1/EP2](https://38-3d.co.uk/products/happymodel-ep1-tcxo-2-4ghz-expresslrs-receiver-elrs), [ES900 Combo](https://www.racedayquads.com/products/happymodel-es900tx-es900rx-combo-for-expresslrs).

| Module Model | Band & RF IC | MCU + TCXO | Max RF Power | Dimensions & Weight | Host Bus | Antenna | Unit Price (USD / EUR) | `RX_AS_TX` / Stage 1 Notes |
| :--- | :--- | :--- | :---: | :---: | :--- | :--- | :---: | :--- |
| **HappyModel EP1 / EP2 TCXO RX** | 2.4 GHz (`SX1280/1281`) | `ESP8285` + TCXO | `10–17 mW` (+12.5 dBm) | `10 × 10 × 3/6 mm` (`0.41–0.44 g`) | UART (CRSF / AirPort) | `U.FL` (EP1) / `SMD Ceramic` (EP2) | **`$13–$21`** / **`€14–€20`** | Ultra-tiny; supports `Internal RX_AS_TX` (10 mW legal EU no-LBT!) & AirPort. |
| **RadioMaster RP1 V2 / RP2 V2 RX** | 2.4 GHz (`SX1281`) | `ESP8285` + TCXO | `10 mW` (+10 dBm) | `13 × 11 × 3/7 mm` (`0.53–0.55 g`) | UART (CRSF / AirPort) | `U.FL` (RP1) / `SMD Ceramic` (RP2) | **`$18.99`** / **`€18–€21`** | Castellated-friendly pads; `Internal RX_AS_TX` (10 mW) & AirPort. |
| **RadioMaster RP3 V2 Diversity RX** | 2.4 GHz (`SX1281` + SE2431L FEM) | `ESP8285` + TCXO | **`100 mW`** (+20 dBm) | `22 × 13 × 4 mm` (`1.2 g` bare) | UART (CRSF / AirPort) | `2× U.FL` (Ant. Diversity) | **`$19.99–$23`** / **`€21–€25`** | **Best budget 100 mW RX-as-TX** (`Internal` full-duplex) + LNA + PA + switched diversity! |
| **BetaFPV ELRS Nano RX (2.4G)** | 2.4 GHz (`SX1280` + PA/LNA) | `ESP8285` | **`100 mW`** (+20 dBm) | `19 × 12 mm` (`0.7 g` bare) | UART (CRSF / AirPort) | `U.FL` | **`$12–$17`** / **`€14–€19`** | 100 mW telemetry PA; older non-TCXO rev — prefer TCXO variants for 8h thermal stability. |
| **BetaFPV SuperD True Diversity RX** | 2.4 GHz (`2× SX1280`) *or* 868 MHz (`2× SX1276`) | **`ESP32-PICO-D4`** + TCXO | **`100 mW`** (2.4G) / `50 mW` (868) | `22 × 14 mm` (`1.1 g` bare) | UART (`Serial1` + `Serial2`) | `2× U.FL` (True Dual RX) | **`$23.99–$26`** / **`€25–€30`** | True dual RF chains! Supports **both `Internal` & `External` `RX_AS_TX`**, MAVLink, AirPort, Gemini RX. |
| **RadioMaster XR1 / XR2 Nano RX** | **Dual-Band** 2.4G *or* 868M (`Semtech LR1121`) | **`ESP32-C3`** + TCXO | **`100 mW`** (XR1) / `10 mW` (XR2) | `20 × 13 × 3 mm` (XR1) / `16 × 12 × 6 mm` (XR2) | **2× UART** (CRSF + Serial2) | `U.FL` (XR1) / `Tower` (XR2) | **`$14.99–$18`** / **`€14.90–€18`** | **Castellated pads!** Gen-3 `LR1121` + `ESP32-C3`, `RX_AS_TX` (ELRS v3.6+/v4), 100 mW on XR1. |
| **RadioMaster RP4TD-M Mini True Div.** | 2.4 GHz (`2× SX1281` + PA/LNA) | **`ESP32`** + TCXO | **`100 mW`** (+20 dBm) | `22 × 13 mm` (`1.4 g` bare) | **2× UART** | `2× U.FL` (True Dual RX) | **`$24.99–$26`** / **`€22.90–€27`** | True dual SX1281 + ESP32; ideal high-immunity Droid RX or `RX_AS_TX` Gemini TX. |
| **RadioMaster Ranger Micro / BetaFPV Micro TX** | 2.4 GHz (`SX1281` / `SX1280` + 1W PA + Fan) | `ESP32` + `ESP8285` Backpack | **`100 mW CE`** (`1 W` FCC) | `74 × 49 × 33 mm` (`40.5–50 g`) | JR Bay 1-wire Half-Duplex + USB-C | `RP-SMA` | **`$39.99–$52`** / **`€42–€55`** | Bulky JR bay enclosure (`6–16.8 V` XT30/bay power); overkill for pocket bridge vs `RX_AS_TX`. |
| **HappyModel ES900TX + ES900RX** | 868 MHz EU (`SX1276`) | `ESP32` (TX) / `ESP8285` (RX) | `1 W` max TX / `50 mW` RX | TX: `55×39×13 mm` / RX: `12×12×3 mm` | JR Half-Duplex / UART | `SMA` (TX) / `U.FL` (RX) | **`$32–$42` combo** (`$16` RX) | **Avoid for continuous 50–100 Hz EU** (`EU_868` lacks LBT and violates EN 300 220 duty cycle). |

---

#### Table B: Raw SPI LoRa Modules, Dev Boards & Discrete ICs (Stage 1 Custom LoRa -> Stage 2 JLCPCB PCBA)
Sources: [JLCPCB C411312 (`E28-2G4M27S`)](https://jlcpcb.com/partdetail/Chengdu_Ebyte_ElecTech-E282G4M27S/C411312), [EasyGerber/JLCPCB C411310 (`E28-2G4M12S`)](https://www.easygerber.com/e28-2g4m12s-module/p/X8VL9XHCRJ), [JLCPCB C411293 (`E22-900M22S`)](https://jlcpcb.com/partdetail/Chengdu_Ebyte_ElecTech-E22900M22S/C411293), [JLCPCB C2764087 (`Ra-01SH`)](https://jlcpcb.com/partdetail/AiThinker-Ra01SH/C2764087), [LCSC C125969 (`SX1280IMLTRT`)](https://www.lcsc.com/product-detail/C125969.html), [LCSC C191341 (`SX1262IMLTRT`)](https://www.lcsc.com/product-detail/C191341.html), [NiceRF SX1280 Catalog](https://www.nicerf.com/sx1280/), [Seeed XIAO Wio-SX1262 Wiki](https://wiki.seeedstudio.com/wio_sx1262_with_xiao_esp32s3_kit/), [LILYGO T3-S3 Official](https://lilygo.cc/en-us/products/t3s3-v1-0).

| Part / Board Name | Band & RF Silicon | Max Power | Dimensions & Package | Interface | Antenna | Price (1+ / 100+ USD & EUR) | JLCPCB / LCSC Part # & Stock | Stage 1 / Stage 2 Engineering Notes |
| :--- | :--- | :---: | :---: | :--- | :--- | :---: | :--- | :--- |
| **Ebyte `E28-2G4M12S`** | **2.4 GHz** (`SX1280/1281` + 52MHz XO) | `+12.5 dBm` (`18 mW`) | `25.0 × 14.0 × 2.8 mm` (14-pin 1.27mm SMD) | **SPI** + `BUSY`, `DIO1–3`, `NRST` | **Both** PCB Ant + `IPEX/U.FL` | **`$7.01`** (1+) / **`$4.92`** (100+) (~`€6.50 / €4.55`) | **`C411310`** (**In Stock: ~204 pcs**) | **Top Stage 2 PCBA 2.4G module** (no external PA `TX_EN`/`RX_EN` needed; dial to +10 dBm for zero-LBT EU compliance!). |
| **Ebyte `E28-2G4M27S`** (and `M20S` 20 dBm) | **2.4 GHz** (`SX1280/1281` + Skyworks PA/LNA) | **`+27 dBm` (`500 mW`)** (settable to 20 dBm) | `26.5 × 15.0 mm` (16-pin 1.27mm SMD) | **SPI** + **`RX_EN`, `TX_EN`**, `BUSY`, `DIO1–3` | PCB Ant + `IPEX/U.FL` | **`$6.15`** (1+) / **`$5.98`** (10+) (~`€5.70`) | **`C411312`** (**In Stock: ~386 pcs**) | **Cheaper & higher stock at JLCPCB than M12S!** Includes RX LNA; *Warning:* never drive `TX_EN` and `RX_EN` high simultaneously; supply needs 580 mA peak decoupling. |
| **NiceRF `LoRa1280-TCXO`** / `LoRa1280F27` | **2.4 GHz** (`SX1280` + **0.5ppm TCXO**) | `+12.5 dBm` (`20 mW`) / `+27 dBm` (`F27`) | **`16.0 × 16.0 mm`** (`31.5 × 15.8 mm` F27) | **SPI** + `TCXOEN`, `BUSY`, `DIO1–3` | Stamp pad / `IPEX` | **`$7.00–$12.30`** (~`€6.50–€11.50`) | Consign / External (Not stocked in JLC base) | **CE-RED & FCC ID certified** + 0.5 ppm TCXO in tiny 16×16 mm footprint; great for hand-solder Stage 1, requires consignment for JLC PCBA. |
| **LILYGO `T3-S3` 2.4G (`H594` / `H658` w/ PA)** | **2.4 GHz** (`ESP32-S3` + `SX1280` ± FEM PA) | `+12.5 dBm` (`H594`) / **`+20 dBm` (`H658`)** | `66 × 36 × 14 mm` (or `79 × 22 mm` V1.2) | Integrated Dev Board + `0.96" OLED` + LiPo + SD | `IPEX/U.FL` + SMA pigtail | **`$16.45–$23.65`** (`€22–€39.90` EU retail) | Off-the-shelf Dev Board (Stage 1) | **Fastest Stage 1 Custom 2.4G prototype** (OLED + ESP32-S3 + SX1280 built in!). *Critical H658 Warning:* Keep SX1280 drive `<= +2..+5 dBm` or FEM blows! |
| **Seeed `XIAO ESP32S3` + `Wio-SX1262` Kit** | **868/915 MHz** (`ESP32-S3R8` + `SX1262`) | `+22 dBm` (`158 mW`) | **`21.0 × 17.8 mm`** stack | Integrated B2B SPI + USB-C + LiPo | `U.FL / IPEX` | **`$10.99–$15.97`** (`€13.90` Botland EU) | Off-the-shelf Sandwich (Stage 1) | Tiny & cheap, **but 868 MHz only** — subject to EU EN 300 220 duty-cycle blocker at 50–100 Hz. (Watch for Seeed `Wio-LR1121` / `LR2021` 2.4G variants.) |
| **Heltec `WiFi LoRa 32 V3.2`** | **868/915 MHz** (`ESP32-S3FN8` + `SX1262`) | `+21 dBm` (`126 mW`) | `50.2 × 25.5 × 10.2 mm` | Integrated + `0.96" OLED` + LiPo | `IPEX / U.FL` | **`$17.90–$20`** (`€19–€24`) | Off-the-shelf Dev Board (Stage 1) | **868 MHz only** — same EU EN 300 220 50–100 Hz duty-cycle blocker; high idle current & fragile SH1.25 battery jack. |
| **Ebyte `E22-900M22S`** (and `Ra-01SH`) | **868/915 MHz** (`SX1262` + TCXO on E22) | `+22 dBm` (`160 mW`) | `20 × 14 mm` (E22) / `17 × 16 mm` (Ra-01) | **SPI** | Stamp + `IPEX` | **`$6.96`** (`E22`) / **`$4.55`** (`Ra-01SH`) | **`C411293`** (1,009 stk) / **`C2764087`** (403 stk) | Readily stocked at JLCPCB, **but sub-GHz only** (cannot run 2.4 GHz). |
| **Discrete `SX1280IMLTRT`** / `SX1262IMLTRT` | **2.4 GHz** (`SX1280`) / **Sub-GHz** (`SX1262`) | `+12.5 dBm` / `+22 dBm` | `4.0 × 4.0 mm` `QFN-24-EP` (0.5mm pitch) | Bare IC **SPI** | Needs 50Ω match + filter + U.FL | **`$2.92–$4.64`** (`SX1280`) / **`$3.22`** (`SX1262`) | **`C125969`** (~2,969 stk) / **`C191341`** (~20k stk) | Saves ~$2–$3/board at 100+ qty vs E28 stamp, **but adds high RF layout, VNA tuning & EU RED certification risk** (see §3.3). |

---

### 3.3 Stage 1 (2-Layer Carrier) -> Stage 2 (JLCPCB PCBA) Engineering Trade-Offs

1. **Stage 1 (Hand-Solderable 2-Layer Carrier Board):**
   * **If choosing ExpressLRS:** Mount an **ESP32-WROOM-32E** (supports *both* PS4/PS5 Classic BT and Xbox BLE in Bluepad32!) or **ESP32-S3** alongside a 4-pin header/castellated footprint for a **RadioMaster RP3 V2** (`$19.99`, 100 mW diversity) or **RadioMaster XR1** (`$15`, castellated LR1121 100 mW) flashed as `Internal RX_AS_TX` on R2Mote Lite, and a matching **RP3 V2 / SuperD / RP4TD-M** on R2Mote RX wired to a `SN65HVD230` / `TCAN332` 3.3 V CAN transceiver (`ESP32` TWAI peripheral runs native 500 kbps CAN!).
   * **If choosing Custom 2.4 GHz SX1280 (RadioLib LoRa/FLRC + FHSS):** Prototype immediately on two **LILYGO T3-S3 SX1280 2.4G** boards (`~$17–$24`, built-in OLED + ESP32-S3 + SX1280), or mount an **ESP32-WROOM-32E / ESP32-S3** + **Ebyte `E28-2G4M12S` / `E28-2G4M27S`** (1.27 mm castellated half-holes are easily hand-solderable onto a 2-layer carrier board because the `IPEX/U.FL` connector sits directly on the shielded Ebyte module — **zero 2.4 GHz RF trace routing on the 2-layer carrier PCB!**).

2. **Stage 2 (Compact Custom JLCPCB PCBA): Pre-Shielded SMD Stamp (`E28`) vs. Discrete `SX1280IMLTRT`:**
   * **Pre-Shielded SMD Stamp (`E28-2G4M12S` `C411310` @ `$7.01` / `$4.92@100` or `E28-2G4M27S` `C411312` @ `$6.15`):**
     * **Pros:** Both are **Extended Parts in active stock inside JLCPCB's SMT library**; include metal RF shield, factory-matched 4-layer internal RF network, 52 MHz crystal, and integrated `U.FL/IPEX` receptacle. Your Stage 2 R2Mote PCB can remain a cheap **2-layer or standard 4-layer board with zero controlled-impedance 2.4 GHz microstrip matching**.
     * **Gotchas to Engineer Around:** (1) On `E28-2G4M27S`, route MCU GPIOs to `RX_EN` and `TX_EN` with hardware/firmware interlocks, add a 5-capacitor low-ESR decoupling ladder (`100 pF` to `47 µF`) for `580 mA` PA bursts (or cap power in software to `20 dBm` where current is ~150 mA), and keep a solid ground pour underneath for thermal dissipation ([OpenFLRC HardwareX 2026](https://pubmed.ncbi.nlm.nih.gov/42921357/)). (2) Standard `E28` uses a 10 ppm crystal rather than a 0.5 ppm TCXO — at `BW = 812 kHz` (`SF5–SF7`), Semtech SX1280 tolerates `±80 ppm` frequency offset (`±195 kHz` at 2.44 GHz) with **zero sensitivity degradation** ([SX1280 Datasheet Table 3-5](https://www.mouser.com/datasheet/2/761/Semtech_04152020_DS_SX1280-1_V3.2-1832709.pdf)), so a 10 ppm crystal (`±24 kHz`) has **8× safety margin**!
   * **Discrete `SX1280IMLTRT` (`C125969` @ `$2.92–$4.64`) + Discrete 52 MHz TCXO + RF Passives:**
     * **Pros:** Shrinks RF area from `25×14 mm` down to `~10×10 mm` and saves `~$1.50–$2.50` at 100+ unit volume (unless adding an external Skyworks `SE2431L` FEM, which brings BOM right back to `$5.50+`).
     * **Cons:** Requires a **4-layer controlled-impedance (`50 Ω` JLC04161H-7628/3313) stackup**, 6–8 `0402/0201` RF inductors/capacitors with tight parasitic tolerances for the SX1280 impedance transformation & 2nd/3rd harmonic low-pass filter (`< -30 dBm` spurious above 1 GHz under EN 300 328), VNA verification, RF shield can, and full **EU RED (`2014/53/EU`) intentional-radiator testing** if ever sold commercially as an assembled product (whereas using a CE-RED pre-tested RF module simplifies technical-file integration for open-hardware kits).

---

## 4. Summary of Uncovered Blind Spots & Open Design Questions

1. **Blind Spot #1 (868 MHz EU Legal & Multi-Droid Blocker):** Continuous 50–100 Hz LoRa on 868 MHz consumes `33%–98%` duty cycle (`1,204–3,524 s/hr`), breaking EU `1%` (`36 s/hr`) and `10%` (`360 s/hr`) limits by `3.3×–98×` and exceeding LBT+AFA's `100 s/hr/200 kHz` cap, while `869.4–869.65 MHz` (`250 kHz` total width) cannot host 5–15 droids simultaneously. **2.4 GHz (`SX1280` / `LR1121`) is the only spectrum legally and physically capable of 8-hour 50–100 Hz multi-droid operation in Europe.**
2. **Blind Spot #2 (ELRS Stock `Hybrid`/`Wide` AUX Tearing vs. v4 `Full Res 8ch`):** Stock ELRS `Hybrid`/`Wide` modes quantize AUX channels to 3–6 bits and round-robin them across 7–8 packets, breaking analog triggers and multi-button chords. Stock ELRS **only** passes 4 sticks + 2 triggers + 16 simultaneous buttons every packet if locked to **ELRS v4 `Full Res 8ch`** (`100Hz Full` or `333Hz Full`, packing 2 × 8-bit button masks shifted left by 1 bit to survive `Decimate11to10_Div2` 10-bit OTA decimation) or **`MAVLink` mode**.
3. **Blind Spot #3 (ELRS Telemetry Slot Filtering):** Stock ELRS drops unknown CRSF frame IDs and overwrites single-slot buffers per frame type; custom Droid Telemetry on stock ELRS must pack into **`0x80` (`0xF2` multi-passthrough, up to 54B)**, **`0x08` + `0x0E` + `0x21`**, or **`MAVLink` mode**.
4. **Blind Spot #4 (ESP32 Classic BT for PS4/PS5 vs. ESP32-S3 BLE-Only + Single-MCU vs. Dual-MCU):** `ESP32-S3` only supports **BLE** (works with Xbox Series/One BLE firmware, **does NOT support PS4 DualShock 4 or PS5 DualSense Classic BT BR/EDR** unless paired with original `ESP32-PICO-D4` / `ESP32-WROOM-32E`!). Furthermore, stock ELRS requires **two MCUs** on R2Mote Lite (Gamepad MCU + ELRS `RX_AS_TX` MCU), whereas Custom `RadioLib` `SX1280` LoRa/FLRC + FHSS runs on **one dual-core ESP32** with native deterministic TDD telemetry.

---

## 5. Primary Technical Sources Cited
1. **TBS Official CRSF Protocol Specification:** https://github.com/tbs-fpv/tbs-crsf-spec/blob/main/crsf.md
2. **ExpressLRS `crsf_protocol.h` (Frame IDs, Tick Limits, v4 Arming Status Byte):** https://github.com/ExpressLRS/ExpressLRS/blob/master/src/include/crsf_protocol.h
3. **ExpressLRS `OTA.h` & `OTA.cpp` (10-bit Decimation, `OTA_Packet4_s` / `OTA_Packet8_s`, AirPort FIFO):** https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/OTA/OTA.h and https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/OTA/OTA.cpp
4. **ExpressLRS `telemetry_protocol.h`:** https://github.com/ExpressLRS/ExpressLRS/blob/master/src/include/telemetry_protocol.h
5. **ExpressLRS Official Switch Configs (`Hybrid`, `Wide`, `Full Res 8ch/12ch/16ch`):** https://www.expresslrs.org/software/switch-config/
6. **ExpressLRS Official `AirPort` Documentation:** https://www.expresslrs.org/software/airport/
7. **ExpressLRS Official `MAVLink` Documentation:** https://www.expresslrs.org/software/mavlink/
8. **ExpressLRS Telemetry Bandwidth & Signal Health (RFMD, TX Durations, Sensitivity):** https://www.expresslrs.org/info/telem-bandwidth/ and https://www.expresslrs.org/info/signal-health/
9. **ExpressLRS Receiver Serial Protocols (`CRSF`, `SBUS`, `Serial2`):** https://www.expresslrs.org/software/serial-protocols/
10. **ExpressLRS Firmware Options & `LBT.cpp` / `FHSS.cpp` (`EU_CE_2400` 80-ch LBT vs `EU_868`):** https://www.expresslrs.org/quick-start/firmware-options/ , https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/LBT/LBT.cpp , and https://github.com/ExpressLRS/ExpressLRS/blob/master/src/lib/FHSS/FHSS.cpp
11. **ExpressLRS Telemetry Slot Architecture & `0x80` ArduPilot Passthrough:** https://github.com/ExpressLRS/ExpressLRS/issues/650 , https://github.com/ExpressLRS/ExpressLRS/issues/1697 , and https://github.com/crsf-wg/crsf/discussions/14
12. **ExpressLRS `RX_AS_TX` Feature (ESP32 Full/Half-Duplex vs ESP8285 Internal):** https://github.com/ExpressLRS/ExpressLRS-Configurator/issues/627 and https://www.rotorama.com/assets/docs/7660935b393fd1791eb18274fd957e87/50569-1/geprc-rx-as-tx-jr-bay-manual-en.pdf
13. **AlfredoCRSF Cross-Checked CRSF Specification:** https://github.com/AlfredoSystems/AlfredoCRSF/blob/main/CRSF_PROTOCOL.md
14. **ETSI EN 300 220-1 V3.1.1 & EN 300 220-2 V3.3.1 (863–870 MHz SRD Duty Cycle & LBT+AFA `100 s/hr`):** https://www.etsi.org/deliver/etsi_en/300200_300299/30022001/03.01.01_60/en_30022001v030101p.pdf , https://www.etsi.org/deliver/etsi_en/300200_300299/30022002/03.03.01_30/en_30022002v030301va.pdf , and https://docdb.cept.org/download/3393
15. **ETSI EN 300 328 (2.4 GHz FHSS, PSD, Medium Utilization `MU <= 10%`, LBT):** https://www.etsi.org/deliver/etsi_tr/103600_103699/103665/01.01.01_60/tr_103665v010101p.pdf and https://www.st.com/resource/en/application_note/an4387-using-the-bluenrg-family-transceivers-under-etsi-en-300-328-in-2400-24835-mhz-band-stmicroelectronics.pdf?download=true
16. **Semtech SX1280 / SX1281 Datasheet Rev 3.2 & Product Page:** https://www.mouser.com/datasheet/2/761/Semtech_04152020_DS_SX1280-1_V3.2-1832709.pdf and https://www.semtech.com/products/wireless-rf/lora-connect/sx1280
17. **Semtech LR1121 Datasheet Rev 1.1 & Product Page:** https://www.mouser.com/pdfDocs/LR1121_data_sheet_V1_1.pdf and https://www.semtech.com/products/wireless-rf/lora-connect/lr1121
18. **RadioLib SX1280 / SX128x API Reference & Repository:** https://jgromes.github.io/RadioLib/class_s_x1280.html and https://github.com/jgromes/RadioLib
19. **OpenFLRC HardwareX 2026 (`E28-2G4M27S` Continuous Duty Carrier Design):** https://pubmed.ncbi.nlm.nih.gov/42921357/
20. **JLCPCB / LCSC & Manufacturer Product Pages:**
    * Ebyte `E28-2G4M12S` (`C411310`): https://www.cdebyte.com/products/E28-2G4M12S and https://www.easygerber.com/e28-2g4m12s-module/p/X8VL9XHCRJ
    * Ebyte `E28-2G4M27S` (`C411312`): https://jlcpcb.com/partdetail/Chengdu_Ebyte_ElecTech-E282G4M27S/C411312
    * Ebyte `E22-900M22S` (`C411293`): https://jlcpcb.com/partdetail/Chengdu_Ebyte_ElecTech-E22900M22S/C411293
    * Ai-Thinker `Ra-01SH` (`C2764087`): https://jlcpcb.com/partdetail/AiThinker-Ra01SH/C2764087
    * Semtech `SX1280IMLTRT` (`C125969`) & `SX1262IMLTRT` (`C191341`): https://www.lcsc.com/product-detail/C125969.html and https://www.lcsc.com/product-detail/C191341.html
    * NiceRF `LoRa1280` / `LoRa1262`: https://www.nicerf.com/sx1280/ and https://www.nicerf.com/lora-module/915mhz-lora-module-lora1262.html
    * RadioMaster `RP1` / `RP3` / `XR2` / `Ranger Micro`: https://radiomasterrc.com/products/rp1-expresslrs-2-4ghz-nano-receiver , https://radiomasterrc.com/products/rp3-expresslrs-2-4ghz-nano-receiver , https://radiomasterrc.com/products/xr2-nano-2-4ghz-expresslrs-receiver , https://radiomasterrc.com/products/ranger-micro-2-4ghz-elrs-module
    * BetaFPV `Nano RX` & `SuperD`: https://betafpv.com/products/elrs-nano-receiver and https://tujorc.com/product/betafpv-superd-elrs-diversity-receiver/
    * Seeed `XIAO ESP32S3 & Wio-SX1262` & LILYGO `T3-S3`: https://wiki.seeedstudio.com/wio_sx1262_with_xiao_esp32s3_kit/ and https://lilygo.cc/en-us/products/t3s3-v1-0
