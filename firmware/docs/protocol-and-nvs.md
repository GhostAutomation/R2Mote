# R2Mote Firmware Contract: Partition Layout, `r2mote` NVS Schema, Binary Sentinel, CRSF Link, WebSerial, & Maintenance HTTP API

Authoritative contract between `firmware/` (**Issues #13, #14, & #15**), **R2Mote RX** CAN/OSD (**Issue #16**), and **R2Mote Web Flasher** (`web-flasher/`, **Issue #17**), grounded in [ADR 0001](../../docs/adr/0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](../../docs/adr/0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](../../docs/adr/0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0005](../../docs/adr/0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md), and [ADR 0007](../../docs/adr/0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md).

---

## 1. Flash Partition Tables & `esptool-js` Offsets

Both `4 MB` (**Stage 1 DevKit primary**) and `8 MB` (**Stage 2 SMD PCBA**) dual-OTA partition tables place `nvs`, `otadata`, and `app0` at identical flash addresses so **R2Mote Web Flasher** uses a single unified offset layout:

| Partition | Type / SubType | Flash Offset | `4 MB` (`min_spiffs_4mb.csv`) Size | `8 MB` (`default_8mb.csv`) Size | Clean Install (`esptool-js`) | Firmware-Only Update (`esptool-js`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| Bootloader | `bootloader.bin` | `0x001000` | `< 32 KB` | `< 32 KB` | Flash (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`) | Flash |
| Partition Table | `partitions.bin` | `0x008000` | `3 KB` | `3 KB` | Flash | Flash |
| `nvs` | `data, nvs` | **`0x009000`** | **`0x005000` (`20 KB`)** | **`0x005000` (`20 KB`)** | **Synthesize & flash `20 KB` `nvs.bin`** | **Skip (`eraseAll: false`) — preserves settings & MAC lock!** |
| `otadata` | `data, ota` | **`0x00E000`** | `0x002000` (`8 KB`) | `0x002000` (`8 KB`) | Flash blank/initial `otadata` (`0xFF` or `boot_app0`) | Reset to `app0` |
| `app0` | `app, ota_0` | **`0x010000`** | `0x1E0000` (`1,920 KB`) | `0x330000` (`3,264 KB`) | Flash `firmware.bin` | Flash `firmware.bin` |
| `app1` | `app, ota_1` | `0x1F0000` (`4M`) / `0x340000` (`8M`) | `0x1E0000` (`1,920 KB`) | `0x330000` (`3,264 KB`) | Unused on USB install (used by Wi-Fi OTA) | Unused on USB install |
| `spiffs` (`LittleFS`) | `data, spiffs` | `0x3D0000` (`4M`) / `0x670000` (`8M`) | `0x020000` (`128 KB`) | `0x180000` (`1,536 KB`) | Auto-formatted at `/lfs` on first boot | Preserved |
| `coredump` | `data, coredump` | — (`4M`) / `0x7F0000` (`8M`) | Omitted on `4 MB` | `0x010000` (`64 KB`) | — | — |

---

## 2. Canonical `"r2mote"` NVS Schema (`0x9000`, `20,480` Bytes)

- **Partition Format**: Standard ESP-IDF NVS v2 (`5 × 4,096 B` pages = `20,480` bytes; pages `0..3` active/writeable, page `4` spare swap page `0xFF` for wear-leveling/atomic updates).
- **Namespace Entry**: `"r2mote"` (type `0x01` `U8` namespace index `1`). Bluepad32 (`"bp32"`) and BTstack (`"btstack"`) store internal keys in separate namespaces with zero collision.
- **Key Length Guarantee**: Every key is `<= 13` ASCII characters (strictly within ESP-IDF's `15`-character `NVS_KEY_NAME_MAX_SIZE - 1` limit).
- **Idle RAM Guarantee**: Disabled optional peripherals (`disp_type = 0`, `serial_mode = 0`, `pwm_en_mask = 0`) instantiate zero driver objects and consume **`0 B` of runtime RAM**.

| Key (`<= 15` chars) | NVS Type | Type Code | Valid Range / Values | Default (**Lite**) | Default (**RX**) | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `schema_ver` | `u16` | `0x02` | `1` | `1` | `1` | Schema version (`1` for Tier 1 MVP) |
| `disp_type` | `u8` | `0x01` | `0..4` (`0`=None, `1`=I2C 128×32, `2`=I2C 128×64, `3`=SPI 160×80, `4`=SPI 240×240) | `0` | `0` | Optional display hardware driver |
| `disp_rot` | `u8` | `0x01` | `0..3` (`0°`, `90°`, `180°`, `270°`) | `0` | `0` | Display rotation |
| `disp_bright` | `u8` | `0x01` | `0..255` | `200` | `200` | OLED contrast / TFT `GPIO15` backlight duty |
| `disp_sleep_s` | `u16` | `0x02` | `0..3600` (`0` = never sleep) | `120` | `120` | OLED burn-in dim/sleep timeout in seconds |
| `osd_cycle_s` | `u8` | `0x01` | `0..255` | **`30`** | **`0`** | Lite: auto-return to Page 0 (s); RX: auto-cycle period (`0`=fixed) |
| `telem_ratio` | `u8` | `0x01` | `4` (`1:4`) or `8` (`1:8`) | `8` | `8` | Stock ELRS v4 telemetry ratio (`RXOTAConnector` FIFO safety) |
| `tx_pwr_mw` | `u16` | `0x02` | `10`, `25`, `50`, `100` | `100` | `100` | Stock ELRS v4 max TX power (`mW`, Dynamic Power) |
| `deadzone_pct` | `u8` | `0x01` | `0..30` | `5` | `5` | Smooth rescaled stick center deadzone percentage |
| `axis_inv_mask` | `u8` | `0x01` | `0..15` (`bit0`=LX, `bit1`=LY, `bit2`=RX, `bit3`=RY) | `0` | `0` | Gamepad stick inversion bitmask |
| `lock_enabled` | `u8` | `0x01` | `0..1` | `1` | `1` | **Convention Lock** (`uni_bt_allowlist`) enable |
| `paired_mac` | `blob` (`6 B`) | `0x42` | `6` raw bytes (`"AA:BB:CC:DD:EE:FF"` in JSON) | `00:00:00:00:00:00` | `00:00:00:00:00:00` | Allowlisted Bluetooth controller `bd_addr_t` |
| `rumble_en` | `u8` | `0x01` | `0..1` | `1` | `1` | Master **Controller Rumble** switch |
| `rmb_ready` | `u8` | `0x01` | `0..1` | `1` | `1` | Rumble toggle: Link Ready (`1 × 150 ms` Weak) |
| `rmb_failsafe` | `u8` | `0x01` | `0..1` | `1` | `1` | Rumble toggle: RF Failsafe (`3 × 120 ms` Weak) |
| `rmb_droid_alm` | `u8` | `0x01` | `0..1` | `1` | `1` | Rumble toggle: Droid Battery / CAN Bus Alarm |
| `rmb_op_bat` | `u8` | `0x01` | `0..1` | `1` | `1` | Rumble toggle: Operator Low Battery (`< 25%` / `< 20%`) |
| `rmb_notify` | `u8` | `0x01` | `0..1` | `1` | `1` | Rumble toggle: Explicit droid `rx.notify()` commands |
| `can_kbps` | `u16` | `0x02` | `125`, `250`, `500`, `1000` | `125` | `125` | Onboard `TWAI` CAN bus speed (`kbps`) |
| `can_rate_hz` | `u8` | `0x01` | `50` or `100` | `50` | `50` | Continuous periodic CAN controller broadcast rate (`Hz`) |
| `fs_timeout_ms` | `u16` | `0x02` | `150..1000` | `250` | `250` | Hop-2 **End-to-End Failsafe** cutoff timeout (`ms`) |
| `serial_mode` | `u8` | `0x01` | `0..4` (`0`=Off, `1`=R2Mote UART, `2`=SBUS, `3`=IBUS, `4`=CRSF) | `0` | `0` | Tier 2 `UART2` Droid Serial protocol |
| `pwm_en_mask` | `u8` | `0x01` | `0..15` (`bit0..3` = `CH1..CH4`) | `0` | `0` | Tier 2 `50 Hz` `PWM` channel enable mask |
| `wifi_mode` | `u8` | `0x01` | `0` (`SoftAP`) or `1` (`STA_Fallback`) | `0` | `0` | **Maintenance Mode** Wi-Fi startup mode |
| `wifi_ssid` | `str` | `0x21` | `0..32` ASCII chars (NUL-terminated in NVS) | `""` | `""` | Optional station Wi-Fi SSID (falls back to SoftAP after `8 s`) |
| `wifi_pass` | `str` | `0x21` | `8..63` ASCII chars (WPA2 passphrase) | `"r2builders"` | `"r2builders"` | WPA2 passphrase for SoftAP (`R2Mote-Lite-XXXX` / `R2Mote-RX-XXXX`) & STA |

---

## 3. Binary Target Sentinel (`0xBEEFCAFE` @ Offset `0x120`)

Every compiled `firmware.bin` embeds a packed 64-byte `R2MoteImageSentinel` in `.rodata_custom_desc` immediately following `esp_image_header_t` (`24 B`) + `esp_image_segment_header_t` (`8 B`) + `esp_app_desc_t` (`256 B`):

| File Offset | Size | Field | Value / Encoding |
| :--- | :--- | :--- | :--- |
| `0x000` | `1 B` | `esp_image_header_t.magic` | `0xE9` |
| `0x020` | `4 B` | `esp_app_desc_t.magic_word` | `0xABCD5432` (little-endian: `32 54 CD AB`) |
| **`0x120`** | **`4 B`** | `sentinel.magic` | **`0xBEEFCAFE`** (little-endian: `FE CA EF BE`) |
| `0x124` | `2 B` | `sentinel.struct_version` | `1` (`uint16_le`) |
| `0x126` | `2 B` | `sentinel.header_size` | `64` (`uint16_le`) |
| **`0x128`** | **`16 B`** | `sentinel.role` | `"R2MOTE_LITE\0..."` or `"R2MOTE_RX\0..."` |
| `0x138` | `16 B` | `sentinel.fw_version` | `"0.1.0\0..."` |
| `0x148` | `1 B` | `sentinel.flash_mb` | `4` or `8` |
| `0x149` | `1 B` | `sentinel.feature_flags` | `bit0 = R2MOTE_ENABLE_RUMBLE` |
| `0x14A` | `22 B` | `sentinel.reserved` | All `0x00` |

Streaming `POST /update` validates bytes `0x000..0x15F` (`352` bytes) on the fly before calling `esp_ota_begin()` / `esp_ota_end()`, rejecting cross-board uploads (`R2MOTE_LITE` -> `R2MOTE_RX` or vice versa) with zero flash writes.

---

## 4. Framed WebSerial Protocol (`UART0`, `115,200` 8N1)

- **Line Framing** (`kWebSerialMaxLineLen = 2048` bytes):
  - **Host -> Device**: `R2MOTE:<json_object>\n` or `R2MOTE:<json_object>@<XX>\n`
  - **Device -> Host**: `R2MOTE:<json_object>@<XX>\r\n`
  - `<XX>` is 2 uppercase hex digits of **CRC-8/DVB-S2** (`poly = 0xD5`, `init = 0x00`, identical to CRSF CRC8) computed over the exact `<json_object>` UTF-8 bytes.
  - Non-`R2MOTE:` lines (ESP-IDF `I (...)` logs or ROM boot banners) are ignored by both sides.
- **Supported Commands (`"cmd"`, optional integer `"id"` echoed in response, `< 100 ms` latency)**:
  - `{"cmd":"GET_INFO","id":1}` -> role, flash MB, `fw_version`, active/next OTA partition, MAC, mDNS hostname, sentinel magic, operating mode, uptime.
  - `{"cmd":"GET_CONFIG","id":2}` -> `{"ok":true,"cmd":"GET_CONFIG","id":2,"config":{...all 26 keys...}}`.
  - `{"cmd":"SET_CONFIG","id":3,"config":{...partial or full patch...}}` -> validates all fields, commits to NVS (`0x9000`), and applies `deadzone_pct`, `axis_inv_mask`, `lock_enabled`, `paired_mac`, per-category **Controller Rumble** toggles, `can_rate_hz` (plus disarmed `can_kbps`), `fs_timeout_ms`, `disp_type`, `disp_rot`, `disp_bright`, `disp_sleep_s`, and ELRS `telem_ratio` / `tx_pwr_mw` live without rebooting.
  - `{"cmd":"GET_STATUS","id":4}` -> live `adc_pwr_mv` (`vbat_mv` + `vbat_pct` on Lite, `rx_vin_mv` on RX or from droid telemetry), `rf_linked`, `rf_lq_pct`, `rf_rssi_dbm`, button states, heap free/min, LittleFS usage, OTA rollback status, link/failsafe/pairing flags, plus live `"gamepad"` and `"telemetry"` objects:
    ```json
    "gamepad": {
      "connected": true,
      "armed": true,
      "transport": "ble",
      "lx": 0,
      "ly": 0,
      "rx": 0,
      "ry": 0,
      "lt": 0,
      "rt": 0,
      "buttons": 0,
      "battery_pct": 85,
      "age_ms": 8
    },
    "telemetry": {
      "online_boards_mask": 27,
      "status_flags": 1,
      "proto_ver": 1,
      "frame_seq": 3,
      "rx_vin_mv": 25200,
      "battery_left": { "present": true, "level": 2, "pct": 85, "mv": 25100 },
      "battery_right": { "present": true, "level": 2, "pct": 84, "mv": 25050 },
      "battery_dome": { "present": false, "level": 3, "pct": 127, "mv": 0 },
      "active_effect_id": 8,
      "fx_seq": 4,
      "rumble_cmd": 0,
      "rumble_seq": 2,
      "sound_playing": true,
      "sound_seq": 12,
      "sound_bank": 2,
      "sound_track": 42,
      "custom_0": 0,
      "custom_1": 0,
      "flight_mode_label": "ARMED FX#8",
      "age_ms": 45
    }
    ```
    where `gamepad.transport` is `"none"` (e.g. CRSF-reconstructed on RX or disconnected), `"ble"`, `"bt_classic"`, or `"usb"`, sticks are normalized to `-32767..+32767`, triggers to `0..1023`, `buttons` to the 16-bit `R2Btn` bitmask, and `battery_pct` to `0..100` (`255` = unknown). Inside `"telemetry"`, battery `level` is `0` (`Low`), `1` (`Med`), `2` (`High`), or `3` (`Unknown`), `pct` is `0..100` (`127` = unknown), `mv` is `0` when unmeasured, and `rumble_cmd` is `0` (`None`), `1` (`ShortTick`), `2` (`DoubleTap`), `3` (`Warning`), or `4` (`Critical`).
  - `{"cmd":"TEST_RUMBLE","weak":180,"strong":180,"duration_ms":200}` -> *(disarmed **R2Mote Lite** only; defaults: `weak=180`, `strong=180`, `duration_ms=200`, valid `duration_ms` `1..2000`)* posts a one-shot haptic vibration test onto `CPU0`'s Bluepad32 run loop so **R2Mote Web Flasher** (`#17`) can test controller rumble live over USB.
  - `{"cmd":"ENTER_MAINTENANCE","id":5}` -> *(disarmed only)* writes `RTC_NOINIT_ATTR` Maintenance Mode token and triggers `< 300 ms` `esp_restart()`.
  - `{"cmd":"ENTER_ELRS_PASSTHROUGH","id":6}` -> *(disarmed only)* pauses the `333 Hz` CRSF task, locks RX outputs in Failsafe, switches `UART0` to `420,000` baud, sends CRSF `'b','l'` bootloader command on `UART1`, and bridges `UART0 <-> UART1`.
  - `{"cmd":"TRIGGER_ELRS_WIFI","id":7}` -> *(disarmed only)* sends CRSF `0x2D` `PARAMETER_WRITE` to `0xEE` using the dynamically discovered `Enable WiFi` command field index (falling back to `0x0E`) to start the ELRS `Internal RX_AS_TX` Wi-Fi update portal.
  - `{"cmd":"REBOOT","id":8}` -> *(disarmed only unless `"force":true`)* clears RTC token and calls `esp_restart()`.

---

## 5. Maintenance Mode Wi-Fi & HTTP API

- **Entry**: Hold `BIND / WIFI` (`GPIO35`) for `5,000 ms` while disarmed, or send WebSerial `ENTER_MAINTENANCE`.
- **DRAM Isolation**: Warm-reboots via `RTC_NOINIT_ATTR` token (`ESP_RST_SW`), clears the token immediately in RTC RAM, skips all Bluetooth/Bluepad32 initialization, releases static `BTDM` controller DRAM on Lite, and locks **R2Mote RX** outputs in Failsafe (`CAN_TX` recessive HIGH, `PWM1..4` LOW).
- **Network**: WPA2 SoftAP `R2Mote-Lite-XXXX` / `R2Mote-RX-XXXX` at **`http://10.0.0.1`** (default password `"r2builders"`) or configured STA with `8 s` automatic SoftAP fallback, plus mDNS **`http://r2mote-lite.local`** / **`http://r2mote-rx.local`**.
- **HTTP Endpoints** (all include CORS + `Access-Control-Allow-Private-Network: true`):
  - `GET /api/info` — Same JSON payload as `GET_INFO`
  - `GET /api/config` — Same JSON payload as `GET_CONFIG`
  - `POST /api/config` — Accepts JSON patch (`{...}` or `{"config":{...}}`), validates, commits to NVS in `< 100 ms`
  - `GET /api/status` — Same JSON payload as `GET_STATUS` (including `maintenance_idle_remaining_ms`, `"gamepad"`, and `"telemetry"`)
  - `POST /api/rumble/test` — Accepts optional JSON `{"weak":180,"strong":180,"duration_ms":200}` (or empty body) on **R2Mote Lite** and reports `{"ok":true,"weak":...,"strong":...,"duration_ms":...,"triggered":false,"gamepad_connected":false,"mode":"maintenance"}` (live wireless rumble testing runs over WebSerial in Normal Mode where `BTDM` is active)
  - `POST /api/elrs/wifi` — Triggers CRSF `0x2D` `PARAMETER_WRITE` ELRS TX Wi-Fi mode using discovered `Enable WiFi` parameter ID (or `0x0E` fallback)
  - `POST /api/reboot` — Clean exit back to Normal Mode
  - `POST /update` — Raw binary streaming OTA upload (`application/octet-stream`), verifying `0xBEEFCAFE` + board role at `0x120` before writing to the inactive OTA slot
- **Auto-Exit**: Reboots cleanly into Normal Mode after `300,000 ms` (`5 minutes`) with zero HTTP activity, on `POST /api/reboot`, or on a short press of `BIND / WIFI` (`GPIO35`).
