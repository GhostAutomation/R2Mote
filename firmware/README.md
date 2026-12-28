# R2Mote Firmware Monorepo (`firmware/`)

Unified PlatformIO + ESP-IDF (`espressif32@6.9.0`, `framework = espidf`) firmware monorepo for **R2Mote Lite** (portable gamepad-to-ELRS bridge TX) and **R2Mote RX** (universal droid-side ELRS receiver), implementing [ADR 0002](../docs/adr/0002-r2mote-lite-esp32-optional-max3421e-and-dual-1s-power.md), [ADR 0003](../docs/adr/0003-static-web-flasher-nvs-split-and-button-ota-workflow.md), [ADR 0004](../docs/adr/0004-r2mote-rx-interfaces-shared-display-footprints-and-end-to-end-failsafe.md), and [ADR 0007](../docs/adr/0007-stage1-carrier-board-pinout-power-bom-and-pcb-layout.md).

---

## 1. Build Matrix & Environments

All four ESP32 firmware targets compile custom bootloaders from source with **`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`** and **`CONFIG_UART_ISR_IN_IRAM=y`**, targeting Classic `ESP32-WROOM-32E` / `WROOM-32` (`No PSRAM` — `WROVER` modules are strictly forbidden so `GPIO16`/`GPIO17` remain free for `420,000` baud ExpressLRS CRSF):

| Environment | Board Role | Flash Layout | Dual-OTA App Slot | Bluetooth Stack | Compile Flags |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `lite-4mb` | **R2Mote Lite** | `partitions/min_spiffs_4mb.csv` (Stage 1 DevKit) | `1,920 KB` (`0x1E0000`) | Dual-Mode `BTDM` (`BR/EDR + BLE`, `MODEM_SLEEP=n`, VHCI ready for Bluepad32/BTstack) | `-DR2MOTE_ROLE_LITE=1 -DR2MOTE_ENABLE_RUMBLE=1 -DR2MOTE_FLASH_MB=4` |
| `lite-8mb` | **R2Mote Lite** | `partitions/default_8mb.csv` (Stage 2 SMD PCBA) | `3,264 KB` (`0x330000`) | Dual-Mode `BTDM` (`BR/EDR + BLE`, `MODEM_SLEEP=n`) | `-DR2MOTE_ROLE_LITE=1 -DR2MOTE_ENABLE_RUMBLE=1 -DR2MOTE_FLASH_MB=8` |
| `rx-4mb` | **R2Mote RX** | `partitions/min_spiffs_4mb.csv` (Stage 1 DevKit) | `1,920 KB` (`0x1E0000`) | **Omitted at compile time (`CONFIG_BT_ENABLED=n`, `0` BT symbols)** | `-DR2MOTE_ROLE_RX=1 -DR2MOTE_FLASH_MB=4` |
| `rx-8mb` | **R2Mote RX** | `partitions/default_8mb.csv` (Stage 2 SMD PCBA) | `3,264 KB` (`0x330000`) | **Omitted at compile time (`CONFIG_BT_ENABLED=n`, `0` BT symbols)** | `-DR2MOTE_ROLE_RX=1 -DR2MOTE_FLASH_MB=8` |
| `native` | Host Unit Tests | Host `g++` (`C++17`) | — | — | `-DR2MOTE_NATIVE_TEST=1` |

### Local Commands

```bash
cd firmware

# 1. Run host unit tests (GPIO traps, NVS schema, 0xBEEFCAFE sentinel, 5s button FSM, ADC scaling, WebSerial codec)
pio test -e native -v

# 2. Build all 4 ESP32 firmware targets
pio run -e lite-4mb -e lite-8mb -e rx-4mb -e rx-8mb

# 3. Verify slot bounds, 0xBEEFCAFE @ 0x120 sentinels, sdkconfig flags, and 0 RX Bluetooth symbols
python3 scripts/verify_ci_artifacts.py
```

---

## 2. Enabling GitHub Actions CI

A complete ready-to-run GitHub Actions workflow is staged at [`ci/firmware-ci.yml`](./ci/firmware-ci.yml) (placed under `firmware/ci/` when pushed from an integration token without `workflows: write` scope). To activate it on GitHub Actions, a maintainer with `workflows` permission can move it into `.github/workflows/`:

```bash
mkdir -p .github/workflows
git mv firmware/ci/firmware-ci.yml .github/workflows/firmware-ci.yml
git commit -m "ci: activate firmware-ci.yml workflow"
```

---

## 3. Directory Structure & Architecture

- `include/pins_common.h` — Unified Stage 1 & Stage 2 GPIO map with compile-time `static_assert` guards forbidding ESP32 silicon-trap pins (`0, 6..11, 12`), unbonded pins, and duplicate role assignments.
- `include/r2mote_types.h` — Shared domain structs (`GamepadState`, `RumbleCategory`, `RumbleNotifyPattern`, `DroidTelemetryState`, `SystemHealthState`, C2B5 CAN IDs, and CRSF `0x80` `0x5200–0x520F` `appid` constants) ready for `#14`, `#15`, and `#16`.
- `include/r2mote_nvs.h` & `src/core/r2mote_nvs_schema.cpp` — Canonical 26-key `"r2mote"` NVS schema at `0x9000` (`20 KB`) with `<= 15`-char keys, role-specific defaults (`osd_cycle_s = 30` on Lite, `0` on RX), and strict validation (`0 B` idle RAM when optional displays/buses are disabled).
- `include/r2mote_sentinel.h` & `src/core/r2mote_sentinel.cpp` — Packed 64-byte `0xBEEFCAFE` + `"R2MOTE_LITE"` / `"R2MOTE_RX"` sentinel in `.rodata_custom_desc` (`0x120` in `firmware.bin`), streaming `OtaSentinelStreamValidator`, and XOR-protected `RTC_NOINIT_ATTR` Maintenance Mode boot token.
- `src/hal/` — ESP-IDF v5.x hardware abstraction (`hal_nvs`, `hal_storage` mounting `joltwallet/littlefs` at `/lfs`, `hal_adc` calibrated `ADC1_CH6` `GPIO34` reader, `hal_gpio` safe RX Failsafe pin lock + `GPIO2` LED + `GPIO35`/`GPIO36` buttons, `hal_ota_boot` rollback confirmation, `hal_elrs_uart` `420,000` baud CRSF bind/Wi-Fi/passthrough hooks, `hal_webserial` `UART0` `115,200` baud framed JSON-line service, and `hal_maintenance` Wi-Fi-only SoftAP `10.0.0.1` / STA + mDNS + HTTP OTA server with `5 min` idle auto-exit).
- [`docs/protocol-and-nvs.md`](./docs/protocol-and-nvs.md) — Full byte-exact NVS key table, sentinel offsets, WebSerial framing (`R2MOTE:<json>@XX\r\n`), and HTTP REST specification for **R2Mote Web Flasher** (`#17`).
