# R2Mote Firmware Monorepo (`firmware/`)

Unified PlatformIO + ESP-IDF (`espressif32@6.9.0`, `framework = espidf`) firmware monorepo for **R2Mote Lite** (portable gamepad-to-ELRS bridge TX) and **R2Mote RX** (universal droid-side ELRS receiver), implementing [ADR 0001](../docs/adr/0001-24ghz-stock-elrs-v4-full-res-and-crsf-telemetry.md), [ADR 0002](../docs/adr/0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](../docs/adr/0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0004](../docs/adr/0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md), [ADR 0005](../docs/adr/0005-crsf-0x80-droid-telemetry-schema-lookup-and-osd-editor.md), [ADR 0006](../docs/adr/0006-r2mote-droid-client-library-and-c2b5-can-integration.md), and [ADR 0007](../docs/adr/0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md).

---

## 1. Build Matrix & Environments

All four ESP32 firmware targets compile custom bootloaders from source with **`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`** and **`CONFIG_UART_ISR_IN_IRAM=y`**, targeting Classic `ESP32-WROOM-32E` / `WROOM-32` (`No PSRAM` — `WROVER` modules are strictly forbidden so `GPIO16`/`GPIO17` remain free for `420,000` baud ExpressLRS CRSF):

| Environment | Board Role | Flash Layout | Dual-OTA App Slot | Bluetooth Stack | Compile Flags |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `lite-4mb` | **R2Mote Lite** | `partitions/min_spiffs_4mb.csv` (Stage 1 DevKit) | `1,920 KB` (`0x1E0000`) | Patched **Bluepad32 + BTstack** on `CPU0` (`BR/EDR + BLE`, `MAX_DEVICES=1`, `MODEM_SLEEP=n`, `0..+3 dBm` TX, `0x180F` BLE BAS + `200 ms` BLE supervision timeout) | `-DR2MOTE_ROLE_LITE=1 -DR2MOTE_ENABLE_RUMBLE=1 -DR2MOTE_FLASH_MB=4` |
| `lite-8mb` | **R2Mote Lite** | `partitions/default_8mb.csv` (Stage 2 SMD PCBA) | `3,264 KB` (`0x330000`) | Patched **Bluepad32 + BTstack** on `CPU0` (`BR/EDR + BLE`, `MAX_DEVICES=1`, `MODEM_SLEEP=n`) | `-DR2MOTE_ROLE_LITE=1 -DR2MOTE_ENABLE_RUMBLE=1 -DR2MOTE_FLASH_MB=8` |
| `rx-4mb` | **R2Mote RX** | `partitions/min_spiffs_4mb.csv` (Stage 1 DevKit) | `1,920 KB` (`0x1E0000`) | **Omitted at compile time (`CONFIG_BT_ENABLED=n`, `0` BT/Bluepad32 symbols)** | `-DR2MOTE_ROLE_RX=1 -DR2MOTE_FLASH_MB=4` |
| `rx-8mb` | **R2Mote RX** | `partitions/default_8mb.csv` (Stage 2 SMD PCBA) | `3,264 KB` (`0x330000`) | **Omitted at compile time (`CONFIG_BT_ENABLED=n`, `0` BT/Bluepad32 symbols)** | `-DR2MOTE_ROLE_RX=1 -DR2MOTE_FLASH_MB=8` |
| `native` | Host Unit Tests | Host `g++` (`C++17`) | — | — | `-DR2MOTE_NATIVE_TEST=1` |

### Local Commands

```bash
cd firmware

# 1. Provision & patch pinned Bluepad32 + BTstack into components/vendor/ (required before building lite-*)
python3 scripts/setup_bluepad32.py --self-test
python3 scripts/setup_bluepad32.py

# 2. Run host unit tests (GPIO traps, NVS, sentinel, gamepad, CRSF 0x16/0x80/0x14/param, rumble, WebSerial)
pio test -e native -v

# 3. Build all 4 ESP32 firmware targets
pio run -e lite-4mb -e lite-8mb -e rx-4mb -e rx-8mb

# 4. Verify slot bounds, 0xBEEFCAFE @ 0x120 sentinels, sdkconfig flags, and 0 RX Bluetooth/Bluepad32 symbols
python3 scripts/verify_ci_artifacts.py
```

---

## 2. Bluepad32 + BTstack Source Patches (`scripts/setup_bluepad32.py` & `patches/`)

`scripts/setup_bluepad32.py` deterministically fetches pinned revisions of `ricardoquesada/bluepad32` and `bluekitchen/btstack` into `firmware/components/vendor/` (wired via `CMakeLists.txt` **only** on `lite-4mb` and `lite-8mb`) and applies two mandatory source patches:

1. [`patches/0001-bluepad32-ble-bas-and-supervision-timeout.patch`](./patches/0001-bluepad32-ble-bas-and-supervision-timeout.patch) (`uni_bt_le.c` & `btstack_config.h`):
   - Enables BTstack's BLE GATT Battery Service (`0x180F` / `0x2A19`) client (`battery_service_client_init()` + `battery_service_client_connect()` + immediate `0x2A19` read + notifications) so **Xbox Series X|S (`1914`)** and **Xbox One S (`1708` BLE)** report `0–100%` battery accurately.
   - Negotiates tight low-latency BLE connection parameters (`conn_interval_min = 6` [`7.5 ms`], `conn_interval_max = 9` [`11.25 ms`], `latency = 0`, `supervision_timeout = 20` [`200 ms`]) so BLE RF drops disconnect in `<= 200 ms`.
2. [`patches/0002-bluepad32-xboxone-battery-retention.patch`](./patches/0002-bluepad32-xboxone-battery-retention.patch) (`uni_hid_parser_xboxone.c`):
   - Preserves asynchronous `BR/EDR` (`0x03`/`0x04`) and `BLE` (`0x180F`) battery readings across `uni_hid_parser_xboxone_init_report()` instead of wiping `ctl->battery` to `0` on every input frame.

---

## 3. Enabling GitHub Actions CI

A complete ready-to-run GitHub Actions workflow is staged at [`ci/firmware-ci.yml`](./ci/firmware-ci.yml) (placed under `firmware/ci/` when pushed from an integration token without `workflows: write` scope). To activate it on GitHub Actions, a maintainer with `workflows` permission can move it into `.github/workflows/`:

```bash
mkdir -p .github/workflows
git mv firmware/ci/firmware-ci.yml .github/workflows/firmware-ci.yml
git commit -m "ci: activate firmware-ci.yml workflow"
```

---

## 4. Directory Structure & Architecture

- `include/pins_common.h` — Unified Stage 1 & Stage 2 GPIO map with compile-time `static_assert` guards forbidding ESP32 silicon-trap pins (`0, 6..11, 12`), unbonded pins, and duplicate role assignments.
- `include/r2mote_types.h` — Shared domain structs (`GamepadState`, `RumbleCategory`, `RumbleNotifyPattern`, `DroidTelemetryState`, `SystemHealthState`, C2B5 CAN IDs, and CRSF `0x80` `0x5200–0x520F` `appid` constants) across `#14`, `#15`, `#16`, and `#17`.
- `include/r2mote_gamepad.h` & `src/core/r2mote_gamepad.cpp` — Portable, 100% host-unit-tested wireless gamepad engine: `-512..+511` -> `-32767..+32767` smooth rescaled deadzone (`0..30%`), `axis_inv_mask`, lossless 10-bit `0..1023` triggers, 16-button `R2Btn` mapping + atomic rising-edge `clicked_buttons`, `0..100%` (`255` unknown) battery normalization, native `uni_bt_allowlist` **Convention Lock** state machine, `3 s` `PAIR` -> `30 s` exclusive pairing window, `200 ms` neutral anti-lurch check, `< 250 ms` (`240 ms`) Hop-1 packet-freshness failsafe, and Tier 2 `setUsbGamepadOverride(...)` hook.
- `src/hal/hal_gamepad_lite.h` & `src/hal/hal_gamepad_lite.cpp` — **R2Mote Lite**-only (`#ifdef R2MOTE_ROLE_LITE`) `CPU0` Bluepad32 + BTstack `uni_platform` driver (`0..+3 dBm` BT TX power, skipped completely in Maintenance Mode) exposing thread-safe `getLatestGamepadState(now_ms)` and static-callback `triggerGamepadRumble(...)` to `CPU1`.
- `include/r2mote_crsf_link.h` & `src/core/r2mote_crsf_link.cpp` — Zero-heap Stock ExpressLRS v4 CRSF link engine (`420,000` baud): `333 Hz` (`3 ms`) 23-byte `0x16` (`Full Res 12ch Mixed` + `CRSF_CHANNELS_STATUS_ARMED`) uplink encoder & 22B/23B RX decoder, sliding-window `CrsfStreamParser` with idle stalled-header recovery, `0x14` `LINK_STATISTICS` health, FIFO-safe `0x80` (`0xF2`, `count` `1..9`, `<= 5 Hz` dirty-slot + `1 Hz` refresh) + `0x08` + `0x21` telemetry codec/scheduler, and non-blocking `ElrsParamConfigurator` (`0x28/0x29/0x2C/0x2B/0x2D`).
- `include/r2mote_rumble.h` & `src/core/r2mote_rumble.cpp` — Deterministic per-category multi-pulse `RumbleEngine` (`<= 10 Hz` / `>= 100 ms` rate cap, gated by `-DR2MOTE_ENABLE_RUMBLE` & individual NVS toggles across `LinkReady`, `RfFailsafe`, `DroidAlarm`, `OperatorLowBattery`, and `DroidNotify`, with strict zero vibration on `sound_seq` / `fx_seq`).
- `src/hal/hal_elrs_uart.h` & `src/hal/hal_elrs_uart.cpp` — `CPU1` `UART1` (`GPIO16/17`, `420,000` baud) real-time CRSF task, passthrough suspension, `RX_BIND` (`0x32/0x10/0x01`), dynamic TX Wi-Fi trigger, and thread-safe `getLatestElrsRxControlSnapshot(...)` / `updateRxDroidTelemetry(...)` / `getLatestDroidTelemetryState()` hooks for `#16` & `#17`.
- `include/r2mote_rx_bridge.h` & `src/core/r2mote_rx_bridge.cpp` — Portable **R2Mote RX** CAN bridge engine (`#16`): exact 16-bit `mapR2BtnMaskToC2B5CanMask` (`R2Btn` <-> `c2b5::proto::ControllerButton`), `0x011 -> 0x010` (`BoardId::R2MoteRx = 4`) announce, continuous `50 Hz` / `100 Hz` + rising-edge `0x100` (`6 B`) & `0x101` (`6 B`, `127 = 0.0f` neutral) broadcast, deterministic `< 250 ms` Hop-2 **End-to-End Failsafe**, `200 ms` continuous neutral-stick anti-lurch recovery, and `0x010`/`0x300`/`0x310`/`0x311` + `ADC_PWR` (`rxVin_mV`) telemetry snooping into `DroidTelemetryState`.
- `src/hal/hal_can_rx.h` & `src/hal/hal_can_rx.cpp` — **R2Mote RX**-only (`#ifdef R2MOTE_ROLE_RX`) ESP-IDF `TWAI` driver (`GPIO4` TX / `GPIO36` RX at `125k–1M` NVS bitrate, automatic `TWAI_STATE_BUS_OFF` recovery, unstarted with `GPIO4` recessive HIGH in Maintenance Mode).
- `include/r2mote_osd.h`, `src/core/r2mote_osd.cpp`, `src/hal/hal_display.h`, & `src/hal/hal_display.cpp` — Shared zero-idle-RAM (`0 B` heap when `disp_type = 0`) diagnostic OSD across **R2Mote Lite** and **R2Mote RX** (`I2C` `400 kHz` `SSD1306`/`SH1106` `128×32` & `128×64`, `VSPI` + `GPIO15` `LEDC` `ST7735S` `160×80` & `ST7789` `240×240` RGB565, rotations `0..3`, `~10 Hz` on `CPU1`, and `disp_sleep_s` `15%` dim / hardware sleep / event-wake controller).
- `include/r2mote_nvs.h` & `src/core/r2mote_nvs_schema.cpp` — Canonical 26-key `"r2mote"` NVS schema at `0x9000` (`20 KB`) with `<= 15`-char keys, role-specific defaults (`osd_cycle_s = 30` on Lite, `0` on RX), and strict validation (`0 B` idle RAM when optional displays/buses are disabled).
- `include/r2mote_sentinel.h` & `src/core/r2mote_sentinel.cpp` — Packed 64-byte `0xBEEFCAFE` + `"R2MOTE_LITE"` / `"R2MOTE_RX"` sentinel in `.rodata_custom_desc` (`0x120` in `firmware.bin`), streaming `OtaSentinelStreamValidator`, and XOR-protected `RTC_NOINIT_ATTR` Maintenance Mode boot token.
- [`docs/protocol-and-nvs.md`](./docs/protocol-and-nvs.md) — Full byte-exact NVS key table, sentinel offsets, WebSerial framing (`R2MOTE:<json>@XX\r\n`), `"telemetry"` status schema, `TEST_RUMBLE`, and HTTP REST specification for **R2Mote Web Flasher** (`#17`).
