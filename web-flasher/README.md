# R2Mote Web Flasher & Live Configurator (`web-flasher/`)

Zero-backend static Progressive Web App (PWA) for **R2Mote Lite** (portable gamepad-to-RF bridge TX) and **R2Mote RX** (droid-side ELRS-to-CAN receiver), implementing **GitHub Issue #17** and **[ADR 0003](../docs/adr/0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)**.

---

## Key Capabilities (Tier 1 — C2B5 Convention MVP)

1. **Pure TypeScript `20 KB` (`20,480` B) ESP-IDF NVS v2 (`0xFE`) Synthesizer & Parser (`src/lib/nvsBinary.ts`)**:
   - Synthesizes a byte-exact `5 × 4,096 B` NVS partition at `0x009000` in `< 1 ms` inside the browser (Page `0` `ACTIVE`, Pages `1..3` `EMPTY`, Page `4` `0xFF` wear-leveling swap page) with `esp_rom_crc32_le(0xFFFFFFFF, ...)` header/item/payload checksums, 2-bit LSB-first entry bitmap, `"r2mote"` namespace entry, and all **26 canonical keys** (`U8`, `U16`, `SZ` strings, and NVS v2 `BLOB_DATA` `0x42` + `BLOB_IDX` `0x48` `paired_mac`).
   - Supports full binary round-trip inspection (`parseNvsPartition` / `inspectNvsPartition`) and standalone `nvs.bin` downloads.
2. **Tab 1 — Multi-Offset USB Flashing & Binary Sentinel Protection (`0xBEEFCAFE` @ `0x120`)**:
   - Supports **Stage 1 Carrier DevKits (`4 MB` `min_spiffs_4mb.csv`, default)** and **Stage 2 SMD PCBA (`8 MB` `default_8mb.csv`)** across **R2Mote Lite** and **R2Mote RX**, with prominent hardware warnings against `ESP32-WROVER` / `-VE` PSRAM modules (`GPIO16/17` conflict).
   - Verifies `0xE9` @ `0x000`, `0xABCD5432` @ `0x020`, and `R2MoteImageSentinel` (`0xBEEFCAFE` + `"R2MOTE_LITE"` / `"R2MOTE_RX"`) @ `0x120` **before** touching SPI flash so cross-board flashing is impossible.
   - **Clean Install**: Flashes `0x001000` (`bootloader.bin`), `0x008000` (`partitions.bin`), `0x009000` (synthesized `20 KB` `nvs.bin`), `0x00E000` (`otadata`), and `0x010000` (`firmware.bin`).
   - **Update Firmware Only**: Uses `eraseAll: false` and **skips `0x009000`**, preserving all NVS settings and **Convention Lock** Bluetooth MAC bonds.
3. **Tab 2 — Stock ExpressLRS v4 Radio Sub-Module Wizard (`EU_CE_2400`, `wifi-on-interval = -1`)**:
   - Enforces the **ADR 0001** RF Power Amplifier matrix: **R2Mote Lite** (`Internal RX_AS_TX` `100 mW`) permits only PA-equipped **`RadioMaster XR1`** and **`RadioMaster RP3 V2`** (explicitly excluding `10 mW` PA-less `RP1` / `RP2`), while **R2Mote RX** supports **`XR1`**, **`RP3 V2`**, **`RP1`**, and **`RP2`**.
   - **Initial Factory Conversion (`Lite`) & All `RX` Updates**: Bridges `UART0 <-> UART1` at `420,000` baud (`ENTER_ELRS_PASSTHROUGH` + CRSF `['b','l']`) to flash bundled presets or custom `.bin` files over the board's single USB cable.
   - **Subsequent Radio Updates on `R2Mote Lite`**: 1-click **Start ELRS TX Wi-Fi Update** sending CRSF `0x2D` `PARAMETER_WRITE` (`0xEE`) over WebSerial or Maintenance HTTP (`POST /api/elrs/wifi`), plus the `JP_ELRS_BOOT` recovery pad guide.
4. **Tab 3 — Live Configure & Real-Time Diagnostics (USB WebSerial + Maintenance Wi-Fi)**:
   - **USB WebSerial**: `115,200` 8N1 line-framed `R2MOTE:<json>@<XX>\r\n` (`CRC-8/DVB-S2` `0xD5`), filtering ESP-IDF boot logs into a collapsible raw console drawer.
   - **Maintenance Mode Wi-Fi**: Connects to `http://10.0.0.1`, `http://r2mote-lite.local`, `http://r2mote-rx.local`, or custom IP, including streaming **Wi-Fi OTA Firmware Updates** (`POST /update`) with pre-flight `0xBEEFCAFE` verification.
   - **Full 26-Key NVS Configurator**: CAN bitrate/rate/failsafe, display & OLED burn-in sleep, deadzone/axis inversion/Convention Lock, ExpressLRS ratio/power, **Per-Category Controller Rumble** (master + all 5 individual toggles including vital safety alerts + **1-Click Test Rumble**), Maintenance Wi-Fi, and `.json` profile export/import.
   - **Real-Time Diagnostics (+ Offline Demo Simulation)**: Dual 2D stick pads (`LX/LY`, `RX/RY`), `LT`/`RT` trigger bars, 16-button chord matrix, `RF LQ`/`RSSI`, `1S`/`rxVin` rails, C2B5 `Left`/`Right`/`Dome` batteries, `CAN` node pills (`Kernel`, `FrontPanel`, `Drive`, `Dome`, `R2Mote RX`), and active `FX`/`Sound` telemetry.
5. **Offline Convention PWA (`public/manifest.webmanifest` + `public/sw.js`)**:
   - Stale-while-revalidate app shell + dedicated `r2mote-firmware-v1` binary cache for convention venues without internet.

---

## Local Development, Testing, & Building

```bash
cd web-flasher
npm install

# Run automated unit & integration tests (NVS v2, 0xBEEFCAFE sentinel, CRC-8 framing, ELRS matrix, SSR)
npm run test

# Start local Vite development server
npm run dev

# Build production static bundle into web-flasher/dist/
npm run build
```

For offline / pre-provisioned container environments without npm registry access, `npm run build:standalone` (`node scripts/build-standalone.mjs`) builds the minified production bundle using `esbuild` and Tailwind CSS v4's programmatic compiler.

---

## Enabling GitHub Pages CI/CD Deployment

A ready-to-enable GitHub Actions workflow is staged at **`web-flasher/ci/web-flasher.yml`**. To activate automatic PR testing and GitHub Pages deployment on pushes to `main`:

1. Copy or move the workflow into `.github/workflows/`:
   ```bash
   mkdir -p .github/workflows
   cp web-flasher/ci/web-flasher.yml .github/workflows/web-flasher.yml
   ```
2. In GitHub Repository **Settings → Pages → Build and deployment**, set **Source** to **GitHub Actions**.
3. Push to `main` — `actions/deploy-pages@v4` will test, build `web-flasher/dist`, and publish the PWA automatically.
