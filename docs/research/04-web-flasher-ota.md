# Engineering Research Report: Browser Web Flasher, Safe Paired OTA, and Compile-Flag vs. Runtime Configuration for R2Mote

**Issue Reference**: `GhostAutomation/R2-Remote#4` (`wayfinder:research`)  
**Date**: December 27, 2026  
**Scope**: Objective primary-source engineering analysis comparing browser firmware flashing architectures, MCU hardware/SDK memory & peripheral constraints (`ESP32`, `ESP32-S3`, `RP2350`), and brick-proof paired OTA update mechanisms for **R2Mote Lite (TX)** and **R2Mote RX**.

---

## 1. Three Web Flashing & Customization Architectures Compared

### Architecture Comparison Matrix

| Dimension | Architecture 1: Static CI Matrix + In-Browser Binary / NVS Patching (`esptool-js` on GitHub Pages) | Architecture 2: On-Demand Cloud Build Server (Betaflight Cloud Build / ESPHome Style) | Architecture 3: Single Universal Firmware + Live WebSerial / Wi-Fi Configurator (WLED / Betaflight MSP / TBS Agent Style) |
| :--- | :--- | :--- | :--- |
| **Representative Projects** | ExpressLRS Web Flasher (`ExpressLRS/web-flasher`), ELRS Mobile | Betaflight Cloud Build (`build.betaflight.com`), ESPHome Device Builder | WLED (`install.wled.me`), Betaflight Configurator (MSP over WebSerial), TBS Agent Web |
| **Backend Infrastructure** | **Zero backend** — 100% static files on GitHub Pages / CDN + client-side JavaScript (`esptool-js`) | **Stateful/Queued Build API + Worker Pool** — HTTP queue, Docker build workers, `ccache`/object cache, CDN storage | **Zero backend** — 100% static `.bin` releases on GitHub Pages/Releases + browser WebSerial / Wi-Fi HTTP/WebSocket UI |
| **Time from Click to Flash Start** | **< 1–2 seconds** (local `Uint8Array` binary append or `4 KB`–`20 KB` `nvs.bin` synthesis in browser RAM) | **0.5–2 s** on CDN cache hit; **5–25 s** warm `ccache` build; **60–180+ s** cold ESP32 build or release-day queue spike | **< 1 second** (downloads static `.bin` directly); post-flash option changes apply in **< 100 ms** without reflashing |
| **Post-Flash Option Tweaking UX** | Requires **reflashing** over USB/OTA unless paired with an on-device WebUI / serial configurator (which ELRS v3/v4 added) | Requires **recompiling in the cloud + reflashing** the entire firmware image for build-flag changes | **Instant live reconfiguration** over USB WebSerial or Wi-Fi AP (`10.0.0.1` / `.local`) with live telemetry & input testing |
| **Handles Mutually Exclusive SDK/MCU Variants?** | **Yes** — CI pre-builds the small matrix of incompatible targets (e.g., `ESP32` vs `ESP32-S3` vs `RP2350`, `TX` vs `RX`) | **Yes** — compiles arbitrary `-D` preprocessor permutations on demand, stripping unused drivers to save Flash | **Partially** — still requires 1 static `.bin` per incompatible MCU/stack variant (e.g., 2–4 CI targets), selected via manifest |
| **Offline / Convention Field Usability** | **High** — Progressive Web App (PWA) can cache `firmware.zip` (< 10 MB) and patch/flash offline on a laptop or Android phone | **Low** — requires live internet connectivity to `POST /api/builds` unless every permutation was pre-downloaded | **Very High** — PWA + on-device Wi-Fi captive portal allows full reconfiguration in convention halls with zero internet |
| **Server Cost & Maintenance** | **$0 / month**; zero server patching, zero queue outages | **$20–$200+ / month** (2–4 vCPU, 4+ GB RAM, 15+ GB SSD workers); toolchain/Docker upkeep & release-day scaling | **$0 / month**; firmware and WebSerial UI schema versioned together in Git |
| **Security Attack Surface** | Minimal (HTTPS static origin + MD5 verification in `esptool-js`) | **High** — RCE risk via `-D` flag injection or PlatformIO `extra_scripts` (CWE-78) and CPU/disk DoS via cache-busting builds | Minimal (HTTPS static origin; local physical USB WebSerial or WPA2 SoftAP access required) |

---

### 1.1 Architecture 1 — Static CI Matrix + In-Browser Binary / NVS Partition Generation (`esptool-js` on GitHub Pages)

#### How `esptool-js` Flashes Multiple Offsets Over WebSerial
Espressif's official `esptool-js` library ([`espressif/esptool-js`](https://github.com/espressif/esptool-js)) implements the ESP ROM serial bootloader and RAM stub protocol in TypeScript on top of the W3C **Web Serial API** (`navigator.serial`), supported in desktop Google Chrome and Microsoft Edge 89+, Opera, and Chrome on Android 61+ via `web-serial-polyfill` (Safari does not implement Web Serial) ([`esptool-js README.md`](https://raw.githubusercontent.com/espressif/esptool-js/main/README.md)).

1. **High-Throughput Serial Transport & Stub Upload**:
   - `Transport.connect()` opens the browser `SerialPort` with a **`64 KiB` `bufferSize`** (overriding Chrome's default `255`-byte buffer, which otherwise drops RX bytes at high baud rates such as `460800` or `921600`) ([`esptool-js README.md`](https://raw.githubusercontent.com/espressif/esptool-js/main/README.md)).
   - `esploader.main()` asserts DTR/RTS reset sequences (`ClassicReset` for UART bridges or `UsbJtagSerialReset` for native `ESP32-S3`/`C3` USB-Serial-JTAG), detects the silicon (`CHIP_NAME`), and uploads a precompiled JSON RAM flasher stub (`esp-flasher-stub`) supporting deflate decompression (`pako`) and `SPI_FLASH_MD5` readback verification ([`esptool-js README.md`](https://raw.githubusercontent.com/espressif/esptool-js/main/README.md)).
2. **Multi-Offset `writeFlash({ fileArray })` Execution**:
   - Unlike Nabu Casa's high-level `<esp-web-install-button>` wrapper ([`esphome/esp-web-tools`](https://esphome.github.io/esp-web-tools/)), which requires pre-merging ESP-IDF v4+ images into a single `merged-firmware.bin` at offset `0x0` because the button component does not dynamically patch flash headers or synthesize partitions on the fly, calling `esptool-js` directly accepts an arbitrary array of `{ data: Uint8Array, address: number }` segments in a single `writeFlash()` session ([`esptool-js README.md`](https://raw.githubusercontent.com/espressif/esptool-js/main/README.md), [`ExpressLRS/web-flasher src/js/configure.js`](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/configure.js), [`src/js/espflasher.js`](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/espflasher.js)):
     - **`0x1000` (classic `ESP32`) or `0x0000` (`ESP32-S3` / `ESP32-C3` / `ESP32-C6`)**: `bootloader.bin` (2nd-stage bootloader).
     - **`0x8000`**: `partitions.bin` (`0xC00` bytes table + MD5 digest occupying one `4 KiB` flash sector `0x8000–0x8FFF`) ([`ESP-IDF Partition Tables`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/partition-tables.html)).
     - **`0x9000`**: `nvs.bin` (`20 KiB` / `0x5000` Non-Volatile Storage partition dynamically generated in browser JS as a `Uint8Array`).
     - **`0xE000`**: `boot_app0.bin` (`8 KiB` / `0x2000` `otadata` partition selecting `app0` / `ota_0` for initial boot).
     - **`0x10000`**: `firmware.bin` (`64 KiB`-aligned `app0` / `ota_0` application binary).
   - **Critical Sector-Erase Behavior**: Espressif documents that flashing a padded `merged.bin` from `0x0` writes `0xFF` across inter-partition gaps and **erases every 4 KiB sector inside the span, wiping NVS** ([`esptool-js README.md`](https://raw.githubusercontent.com/espressif/esptool-js/main/README.md)). Passing discrete `fileArray` regions with `eraseAll: false` and `compress: true` erases **only** the `4 KiB` sectors touched by `fileArray`. Thus, a Web Flasher can include `{ data: nvsBytes, address: 0x9000 }` on "Clean Install / Apply Web Options" or **omit `0x9000`** on "Update Firmware Only" to leave user calibration and paired controller bonds intact.

#### In-Browser Dynamic `nvs.bin` Generation (Pure JavaScript, Zero Server)
Espressif's NVS partition binary layout is fully specified in the ESP-IDF Programming Guide ([`Non-Volatile Storage Library — Internals`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/nvs_flash.html#internals)) and implemented in reference Python in [`espressif/esp-idf-nvs-partition-gen`](https://github.com/espressif/esp-idf-nvs-partition-gen) ([`NVS Partition Generator Utility`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/nvs_partition_gen.html)):

- An NVS partition (minimum `12 KiB` / 3 sectors; standard `20 KiB` / 5 sectors = `20,480` bytes) is an array of **`4,096`-byte (`0x1000`) pages** (at least one trailing page left `0xFF` `Empty` as the wear-levelling swap sector).
- Each `4,096`-byte page has a fixed binary layout:
  1. **32-byte Page Header** (offset `0x000`): `State` (`uint32_t` = `0xFFFFFFFE` for `Active`), `Seq. no.` (`uint32_t` = `0`), `Version` (`uint8_t` = `0xFE` for NVS v2 multipage format), `Unused` (`19` bytes of `0xFF`), and `CRC32` (`uint32_t` IEEE 802.3 CRC32 computed over bytes `4..27`).
  2. **32-byte Entry State Bitmap** (offset `0x020`): 2 bits per entry for `126` entries (`2'b11` = Empty, `2'b10` = Written, `2'b00` = Erased; final 4 bits `0xF`).
  3. **126 × 32-byte Entries** (`4,032` bytes, offsets `0x040..0xFFF`):
     - `[NS (1 B) | Type (1 B) | Span (1 B) | ChunkIndex (1 B, 0xFF for primitives/strings) | CRC32 (4 B over entry excluding bytes 4..7) | Key (16 B zero-padded ASCII, max 15 chars) | Data (8 B)]`.
     - **Entry 0** registers a namespace: `NS = 0`, `Type = 0x01` (`U8`), `Span = 1`, `Key = "r2mote\0..."`, `Data[0] = 1` (namespace index `1`).
     - **Subsequent Entries (`NS = 1`)** encode primitive integers (`u8`, `i8`, `u16`, `u32` directly in `Data[0..7]` with `0xFF` right-padding, `Span = 1`) or variable-length strings (`Type = 0x21`, `Span = 1 + ceil((len + 1) / 32)`, `Data` holds `[uint16_t size, 0xFFFF, uint32_t data_crc32]`, followed immediately by `ceil((len + 1) / 32)` raw 32-byte string chunks).
- **Engineering Advantage**: Generating a `20 KiB` `nvs.bin` in ~150 lines of TypeScript takes **< 1 ms** in the browser and allows the ESP32 firmware to use standard `nvs_flash` / Arduino `Preferences` APIs uniformly whether settings came from the initial USB Web Flasher, a live WebSerial configurator, or an on-device Wi-Fi WebUI.

#### How the ExpressLRS Web Flasher (`ExpressLRS/web-flasher`) Patches Precompiled `.bin` Artifacts in JavaScript
Inspection of [`ExpressLRS/web-flasher`](https://github.com/ExpressLRS/web-flasher) ([`src/js/configure.js`](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/configure.js), [`src/js/firmware.js`](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/firmware.js), [`src/js/phrase.js`](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/phrase.js), [`get_artifacts.sh`](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/get_artifacts.sh)) and firmware [`ExpressLRS/ExpressLRS`](https://github.com/ExpressLRS/ExpressLRS) ([`src/lib/OPTIONS/options.h`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/OPTIONS/options.h), [`src/lib/OPTIONS/options.cpp`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/OPTIONS/options.cpp)) reveals two distinct browser-side binary customization techniques:

1. **ESP32 / ESP8285 "Unified Firmware" Post-Image Trailer Appending** (used for all ESP targets since ELRS v3.3+):
   - **Why ExpressLRS does NOT overwrite bytes inside the ESP32 `.bin` body**: An ESP-IDF application image (`app_image_format`) ends with a padded 16-byte XOR checksum and an optional **32-byte SHA-256 digest** verified by the 2nd-stage bootloader before boot. Mutating `const` structs inside compiled code segments would invalidate the image checksum and SHA-256 unless both are recomputed.
   - **Step 1 — Locate Exact End of ESP32 Application Image (`Configure.#findFirmwareEnd`)**: In `configure.js`, JS verifies the ESP image magic `0xE9` at byte `0`, reads segment count `binary[1]`, walks each `[load_addr (4B), data_len (4B), data...]` segment starting after the 24-byte `esp_image_header_t`, rounds up to the 16-byte checksum boundary `(pos + 16) & ~15`, and advances `+ 32` bytes past the appended ESP32 SHA-256 digest ([`configure.js` lines 106–119](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/configure.js)).
   - **Step 2 — Derive 6-Byte Binding UID in Browser (`phrase.js`)**: `uidBytesFromText(phrase)` hashes the exact C preprocessor string `-DMY_BINDING_PHRASE="${text}"` with MD5 in pure JS and extracts the first 6 bytes (`subarray(0, 6)`) ([`phrase.js` lines 69–73](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/phrase.js)), matching [`binary_configurator.py`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/python/binary_configurator.py).
   - **Step 3 — Resolve Hardware Pinout JSON + Overlay**: `Configure.download()` fetches the generic board layout (`hardware/{TX|RX}/{layout_file}.json`) and shallow-merges board-specific `overlay` overrides in JS (`{ ...layout, ...config.overlay }`) ([`configure.js` lines 168–186](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/configure.js)).
   - **Step 4 — Append Fixed-Width Null-Padded Blocks Past Image End**: JS slices `firmware.bin` at `end` and concatenates **2,704 bytes** (plus optional RGB565 boot logo) directly onto the end of `firmware.bin` ([`configure.js` lines 142–210](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/configure.js), [`options.h` lines 48–52](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/OPTIONS/options.h), [`ELRS Mobile Technical Architecture`](https://elrsmobile.com/technical_architecture/)):
     - `+0` (`128 B`): `product_name` (null-padded)
     - `+128` (`16 B`): `lua_name` / `device_name` (null-padded)
     - `+144` (`512 B`): `options` JSON (`uid`, `wifi-ssid`, `wifi-password`, `wifi-on-interval`, `rcvr-uart-baud` / `tlm-interval`, `domain`, and a random 31-bit integer `flash-discriminator`)
     - `+656` (`2,048 B`): `hardware` layout JSON (GPIO assignments for SPI radio, UART, I2C, PWM channels, OLED/TFT display, buttons, RGB LEDs)
     - `+2,704` (`variable`): optional RGB565 boot `logo_file`.
   - **Step 5 — Firmware Boot Hydration & `flash-discriminator` Reconciliation**: Because this trailer sits inside the `app0` (`0x10000`) or `app1` (`0x1F0000`) flash partition *after* the bootloader-verified image, both `esptool-js` USB flashing and single-file Wi-Fi OTA (`Update.write`) write the binary + trailer atomically in one file! On boot, `options_init()` (`options.cpp`) locates `esp_ota_get_running_partition()->address + ESP.getSketchSize()` and reads the trailer directly from SPI flash. If runtime edits exist in LittleFS (`/options.json`), `options.cpp` compares `flashDoc["flash-discriminator"] == spiffsDoc["flash-discriminator"]`: if equal, runtime WebUI edits take precedence; if reflashed with a new binary (new random `flash-discriminator`), the newly flashed options automatically override stale LittleFS settings ([`options.cpp` lines 96–151, 217–252](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/OPTIONS/options.cpp)).
2. **In-Place Magic-Byte Struct Patching (Used by ELRS Only for Legacy STM32)**:
   - For STM32 binaries (no SHA-256 trailer), `Configure.#configureSTM32()` scans the `.bin` for an 8-byte sentinel `0xBE, 0xEF, 0xBA, 0xBE, 0xCA, 0xFE, 0xF0, 0x0D` and pokes `domain`, `uid[6]`, `flash-discriminator`, and buzzer melody directly into the packed `firmware_options_t` struct ([`configure.js` lines 5–96](https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/configure.js)).

---

### 1.2 Architecture 2 — On-Demand Cloud Build Server (Betaflight / ESPHome Style)

#### Architecture & Request Lifecycle
Introduced in Betaflight 4.4 because 512 KB STM32F4/F7 flight controllers ran out of Flash when linking all receiver, OSD, VTX, and motor protocols simultaneously ([`betaflight/betaflight#12230`](https://github.com/betaflight/betaflight/issues/12230)), Betaflight's Cloud Build system ([`betaflight/cloudbuild`](https://github.com/betaflight/cloudbuild), [`betaflight-app BuildApi.ts`](https://raw.githubusercontent.com/betaflight/betaflight-app/8a8e47986c864b1cc4bfccff2dd590fd03153cd5/src/js/BuildApi.ts), [`useCloudBuild.ts`](https://raw.githubusercontent.com/betaflight/betaflight-app/8a8e47986c864b1cc4bfccff2dd590fd03153cd5/src/composables/useCloudBuild.ts)) operates as follows:

1. **Deterministic Build Key & Artifact Cache**: The browser client posts `{ target, release, options: ["CLOUD_BUILD", ...] }` to `POST https://build.betaflight.com/api/builds`, which hashes `(release/commit, target, canonicalized options)` into a 32-hex-char `key` and returns `{ key, url, file }`.
2. **Queue & Worker Polling**: The client calls `GET /api/builds/{key}/status`. If a previous user already requested the identical flag set, status is immediately `"success"` (cached artifact served from CDN). Otherwise status is `"queued"`, and `useCloudBuild.ts` polls every **`5 seconds`** (`nominalBuildTime = 30` s, `timeout = 120` s) while a worker container (`betaflight/betaflight-build:<sdk>-<version>`, built on `debian:13-slim` with `clang-18`, `gcc`, `cmake`, and pre-installed `/opt/betaflight/tools` for `arm`, `pico_sdk`, or `esp_idf`, ~`796 MB` compressed image) runs the build ([`cloudbuild Dockerfile`](https://raw.githubusercontent.com/betaflight/cloudbuild/769713483f62fd2ad0db1b7466a414aa1f01b7bc/Dockerfile), [`Docker Hub betaflight/cloudbuild`](https://hub.docker.com/layers/betaflight/cloudbuild/4.5-maintenance/images/sha256-4c086af34a6be6ad135fdd51ab3305d3d029734cffb6bc6e8c0385c5c01fcb10)).

#### Build Times & Server Resource Requirements for ESP32 / PlatformIO
Unlike STM32 bare-metal C builds, an ESP32 Arduino/ESP-IDF + Bluepad32/Bluetooth + Wi-Fi project compiles hundreds of C++ translation units and links multi-megabyte archives (`libbt.a`, `libnet80211.a`, `liblwip.a`, `libmbedtls.a`):
- **Compilation Wall Time**:
  - **Cold / uncached build**: **60 to 180+ seconds** on a 2–4 vCPU cloud VM (`45–75 s` on an 8–12 core host at 100% CPU) ([`ESPHome Device Builder Offload Measurements`](https://jirkovynavody.cz/en/homeassistant/integrations/esphome-vzdaleny-build/), [`r/esp32 Build Benchmarks`](https://www.reddit.com/r/esp32/comments/1fh7ves/why_does_it_take_100_cpu_and_several_minutes_to/)). Even after ESPHome 2026.2's selective Arduino component compilation (~36% faster), full ESP32 compiles remain CPU-bound ([`ESPHome 2026.2.0 Release Notes`](https://esphome.io/blog/2026/02/18/esphome-2026-2/)).
  - **Warm build with `ccache` + pre-warmed `.pio/build` libraries (auto-clean disabled)**: **4 to 20 seconds** ([`platformio/platformio-core#5018`](https://github.com/platformio/platformio-core/issues/5018), [`Community PlatformIO Incremental Timing`](https://community.platformio.org/t/esp32-insane-compile-times-everytime/22889)). **Caveat**: Passing user options as global `-D` compiler flags invalidates `ccache` across *every* source file that sees the command line unless `ccache` `sloppiness` is tuned and user flags are written into a single isolated `user_config.h` header; furthermore, GNU `ld` ELF linking (`--gc-sections`) is single-threaded and still takes **3–8 seconds** per unique permutation.
- **Worker Hardware Footprint**:
  - **CPU**: **2–4 dedicated vCPUs** per concurrent build worker (`xtensa-esp32-elf-g++` / `cc1plus` saturates all cores).
  - **RAM**: **2–4 GB RAM** per concurrent worker (`cc1plus` + `ld` linking Wi-Fi + Bluetooth + C++ templates peaks at `1.2–2.5 GB` RSS; 512 MB–1 GB VPS instances suffer Linux OOM-killer aborts under parallel `-j` jobs).
  - **Disk**: **8–20 GB SSD** (`framework-arduinoespressif32` / `esp-idf` + Xtensa/RISC-V toolchains + `pico-sdk` consume `~3–5 GB` base image, and PlatformIO/ccache directories accumulate `10–16+ GB` over time without scheduled eviction) ([`ESPHome Builder Cache Breakdown`](https://www.reddit.com/r/homeassistant/comments/1q8tjj8/psa_purge_your_esphome_builder_cache_mine_was/)).

#### Operational Maintenance & Security Surface
- **Single Point of Failure**: When the build API experiences load spikes or outages (e.g., [`betaflight/betaflight-app#3915`](https://github.com/betaflight/betaflight-app/issues/3915) during v4.5 release), users are blocked from flashing unless prebuilt binaries are mirrored.
- **RCE & DoS Surface**: Any endpoint invoking `pio run` or `make` with user-supplied strings must strictly allowlist enum tokens. Free-form defines or unvalidated Git/library inputs create critical command/hook injection vulnerabilities (cf. [`ExpressLRS/ExpressLRS-Configurator#818`](https://github.com/ExpressLRS/ExpressLRS-Configurator/issues/818), CWE-78 RCE via PlatformIO `extra_scripts`), and unique bind phrases passed as `-DMY_BINDING_PHRASE="..."` defeat cross-user artifact caching (forcing a fresh compile/link per user and enabling trivial CPU exhaustion DoS).

---

### 1.3 Architecture 3 — Single Universal Firmware + WebSerial / Wi-Fi Captive Portal Configurator

#### How TBS Agent Web, Betaflight Configurator, and WLED Combine Universal Binaries with Runtime NVS Config
1. **WLED (`install.wled.me` / [`wled/WLED-WebInstaller`](https://github.com/wled/WLED-WebInstaller))**:
   - Ships a small set of precompiled `.bin` variants per chip/flash class (`ESP32` 4 MB, `ESP32-S3` 8 MB QSPI/OPI PSRAM) via `esptool-js` / `ESP Web Tools` ([`install.wled.me`](https://install.wled.me/)).
   - Immediately after flashing, uses **Improv Wi-Fi Serial** ([`improv-wifi.com`](https://www.improv-wifi.com/)) over the same open WebSerial USB connection to provision Wi-Fi credentials and return the device's local URL, or boots a fallback `WLED-AP` captive portal (`4.3.2.1` / `wled.local`). All GPIO pin assignments, LED counts/protocols, buttons, and presets are configured live via WLED's JSON HTTP/WebSocket API and stored in flash without ever recompiling.
2. **Betaflight Configurator ([`betaflight/betaflight-app`](https://github.com/betaflight/betaflight-app)) & TBS Agent Web ([`team-blacksheep.com/software-updates`](https://www.team-blacksheep.com/software-updates))**:
   - In [`WebSerial.ts`](https://raw.githubusercontent.com/betaflight/betaflight-app/8a8e47986c864b1cc4bfccff2dd590fd03153cd5/src/js/protocols/WebSerial.ts), the browser opens the board's USB VCP/UART port via `navigator.serial.requestPort()` and runs a full-duplex `ReadableStream` / `WritableStream` framing loop (MSP binary packets in Betaflight; CRSF/Agent frames over WebUSB/WebSerial in TBS Agent Web).
   - Every port role (Serial RX protocol, UART baudrate, inversion, CAN/servo mapping, channel remap, failsafe) is mutated live in RAM, previewed in real time (live stick bars, link quality), and committed to non-volatile storage (`EEPROM` / `NVS`) on click.
   - Notably, `WebSerial.ts` exposes `getNativePort(path)` specifically so the same single-page web app can hand the raw `SerialPort` handle to `esptool-js` for firmware flashing, then reopen the port at `115200`/`460800` baud for live configuration ([`WebSerial.ts` lines 225–232](https://raw.githubusercontent.com/betaflight/betaflight-app/8a8e47986c864b1cc4bfccff2dd590fd03153cd5/src/js/protocols/WebSerial.ts)).

#### Hybrid Architecture 1 + 3 ("Zero-Backend Web Flasher + Live WebSerial/Wi-Fi Configurator")
Architectures 1 and 3 are **complementary rather than mutually exclusive**: a single static GitHub Pages app can let a builder pick their board + initial options (bind phrase, controller mode, display, RX output), synthesize a `20 KiB` `nvs.bin` (or ELRS-style trailer) in JS so the board works **immediately upon first USB flash with zero second step**, AND offer a **"Configure / Live Test"** tab over WebSerial + Wi-Fi AP that reads/writes the exact same NVS keys later without reflashing.

---

## 2. Compile-Time Flags vs. Runtime NVS Configuration on ESP32 / ESP32-S3 / RP2350

### 2.1 Hardware Silicon & Radio Matrix (Primary-Source Constraints)

A critical finding from the **Bluepad32** documentation ([`supported_gamepads.md`](https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/supported_gamepads.md), [`FAQ.md`](https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/FAQ.md)), **Espressif Datasheets / ESP-USB Docs** ([`usb_host.html`](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html)), and the **Raspberry Pi RP2350 Datasheet** ([`RP2350 Datasheet`](https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-2-rp2350-datasheet.pdf)) is that **R2Mote's three target controllers (`Xbox One`, `PS5 DualSense`, `Xbox 360`) use three different physical/link-layer transports**:

| Target Gamepad | Physical / Link Protocol | Original `ESP32` (`WROOM-32E`, LX6) | `ESP32-S3` (`WROOM-1`, LX7) | `RP2350` + `CYW43439` (`Pico 2 W`) |
| :--- | :--- | :--- | :--- | :--- |
| **Xbox Series X\|S (1914) & Xbox One (1708 fw ≥ 5.15)** | **Bluetooth LE (`BLE` HOGP `0x1812`)** | **Supported** (BLE 4.2) | **Supported** (BLE 5.0) | **Supported** (BLE 5.2 via CYW43439) |
| **Sony PS5 DualSense (`054c:0ce6`) & PS4 DS4** | **Bluetooth Classic (`BR/EDR` HID)** *(or Wired USB HID)* | **Supported Wirelessly** (`BR/EDR` hardware present) | **NOT Supported Wirelessly** (**No `BR/EDR` silicon on S3**; Wired USB Host only) | **Supported Wirelessly** (`BR/EDR` supported on CYW43439 + BTstack) |
| **Xbox 360 Wireless Controller** | **Proprietary 2.4 GHz via USB Wireless Receiver (`045e:0719`)** or Wired USB XInput | **NOT Supported Natively** (**No USB OTG silicon**; requires external SPI MAX3421E IC) | **Supported** (Native Full-Speed USB OTG 1.1 Host on `GPIO19`/`20`) | **Supported** (Native USB 1.1 Host **or** 2nd USB Host via `Pico-PIO-USB` on PIO) |
| **Internal SRAM / Usable RAM** | — | `520 KB` SRAM (`~320 KB` DRAM, `128 KB` IRAM after cache) | `512 KB` SRAM + optional `2–16 MB` QSPI/OPI PSRAM | `520 KB` contiguous SRAM (10 banks) + up to `16 MB` QSPI PSRAM |

### 2.2 Feature Classification Matrix: Compile-Time `.bin` Variant vs. Runtime NVS

| Feature / Subsystem | Coexistence Verdict | Flash Impact | Idle RAM / IRAM Impact | Technical Root Cause (SDK / Silicon Constraint) |
| :--- | :--- | :--- | :--- | :--- |
| **MCU Target (`ESP32` vs `ESP32-S3` vs `RP2350`)** | **Separate `.bin` / `.uf2` Required** | Full image | N/A | Incompatible CPU ISAs (Xtensa LX6 vs Xtensa LX7 vs ARM Cortex-M33/Hazard3) and bootloader offsets (`0x1000` vs `0x0000` vs UF2 `0x10000000`). |
| **Board Role (`Lite TX` vs `R2Mote RX`)** | **Separate `.bin` Recommended** *(2 CI targets per MCU)* | Saves `~300–450 KB` Flash on RX | Saves `~50–100 KB` DRAM on RX | RX inside the droid never pairs with Bluetooth/USB gamepads; omitting BTstack/Bluepad32 from RX frees Flash/RAM and prevents stray Bluetooth pairing inside the droid. |
| **Bluetooth Host Stack (`BTstack` / Bluepad32 vs `NimBLE` vs `Bluedroid`)** | **Mutually Exclusive at Compile Time** | `Bluedroid`: `~512 KB`<br>`BTstack`+BP32: `~280–350 KB`<br>`NimBLE`: `~160–250 KB` | `Bluedroid`: `~100–120 KB`<br>`BTstack`: `~45–65 KB`<br>`NimBLE`: `~15–35 KB` | ESP-IDF Kconfig (`CONFIG_BT_CONTROLLER_ONLY` for BTstack vs `CONFIG_BT_NIMBLE_ENABLED` vs `CONFIG_BT_BLUEDROID_ENABLED`) binds a single host stack to the controller's VHCI interface ([`Bluepad32 Architecture`](https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/architecture.md), [`ESP-IDF RAM Usage`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/performance/ram-usage.html)). |
| **Xbox BLE vs PS5 Classic (`BR/EDR`) *within* Bluepad32** | **Coexists in ONE Binary (Runtime NVS)** | Included in `BTstack` (`+0 KB` extra) | `0 B` extra (shared `uni_hid_device_t` pool) | On `ESP32` and `Pico 2 W`, Bluepad32 compiles **both** `uni_bt_bredr.c` (PS5/PS4/Switch) and `uni_bt_le.c` (Xbox BLE/Switch 2/Steam) into the **same firmware**, toggling BLE scan via NVS property `bp.ble.enabled` and MAC allowlist `bp.bt.allowlist` ([`Bluepad32 Architecture`](https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/architecture.md)). |
| **Wi-Fi WebUI / OTA Stack + Bluetooth Gamepad Stack** | **Coexists in Flash; Mutually Exclusive at Runtime Mode** | `+450–550 KB` Flash (`libnet80211` + `lwIP` + `AsyncWebServer`) | **`0 B` heap when Wi-Fi uninitialized** (`~150–190 KB` DRAM when active) | ESP-IDF allocates Wi-Fi/Bluetooth static & dynamic buffers **from heap on `esp_wifi_init()` / `esp_bt_controller_init()`** ([`ESP-IDF Minimizing RAM Usage`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/performance/ram-usage.html)). Running Wi-Fi `SOFTAP` + `BT/BLE` concurrently is rated **`C1` (Unstable)** in [`ESP-IDF RF Coexistence`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/coexist.html) and exhausts classic ESP32's `~320 KB` DRAM. Booting into *either* Normal Bridge Mode (BT on, Wi-Fi off) *or* Config/OTA Mode (Wi-Fi AP on, BT off) allows single-binary coexistence on ≥ 4 MB Flash (`min_spiffs.csv`) or 8 MB Flash. |
| **ESP32-S3 `USB-OTG Host` (Xbox 360) vs `USB-Serial-JTAG` / `CDC Device`** | **Boot-Selected via NVS** *(Cannot run concurrently on 1 PHY)* | `+35–60 KB` Flash (`usb_host_lib` + XInput driver) | `0 B` RAM when `usb_host_install()` not called | ESP32-S3's `USB-OTG` and `USB-Serial-JTAG` share **one internal PHY** (`GPIO19`/`20`) ([`ESP-USB Host Docs`](https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html)). Firmware can read NVS at boot to attach `USB-OTG Host` (with GPIO-gated 5V VBUS) OR keep `USB-Serial-JTAG` active in Config/Bootloader mode. |
| **Display Drivers (`None` / `I2C OLED 0.96"` / `SPI TFT`)** | **Runtime NVS** | `+25–45 KB` (`U8g2`)<br>`+35–65 KB` (`LovyanGFX` / `Arduino_GFX`) | **`0 B` idle RAM** when `None` (`1 KB` RAM for 128×64 OLED; `4–12 KB` DMA line buf for SPI TFT) | Proven in [`ExpressLRS esp32-tx.ini`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/targets/esp32-tx.ini), which links **both** `U8g2` and `Arduino_GFX` in one image. Instantiating the driver & framebuffer via `new` at boot from NVS `disp_type` / pin config uses **0 bytes of SRAM** when `None` is selected ([`LovyanGFX Releases`](https://github.com/lovyan03/LovyanGFX/releases)). |
| **RX Output Mode (`CAN / TWAI`, `UART`, `SBUS`, `PWM`)** | **Runtime NVS** | `TWAI`: `~8–12 KB`<br>`UART/SBUS`: `~4–8 KB`<br>`LEDC/MCPWM`: `~4–6 KB`<br>(**`< 25 KB` combined**) | **`0 B` idle RAM** for inactive drivers (`+1 KB` IRAM only if `CONFIG_TWAI_ISR_IN_IRAM=y`) | ESP32/S3 integrates hardware ISO 11898-1 `TWAI` (CAN 2.0B), hardware GPIO-matrix `UART` inversion (native `100000 8E2` inverted SBUS on any pin without external inverter), and `LEDC`/`MCPWM` ([`ESP-IDF TWAI Docs`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/twai.html)). Drivers allocate queues only when `*_driver_install()` is called at boot. |
| **Button Combos, Axis Deadzones, Pin Remap, Bind Phrase (`UID[6]`)** | **Runtime NVS** | `< 3–5 KB` parser/table logic | `< 256 B` struct in RAM | Bluepad32's full controller remapping matrix (`uni_gamepad_mappings_t`) is **28 bytes**, and ELRS's bind UID is **6 bytes** ([`Bluepad32 Architecture`](https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/architecture.md), [`options.h`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/OPTIONS/options.h)). |

---

## 3. Safe OTA Firmware Updates for Paired TX & RX Boards

### 3.1 ESP32 Dual-OTA Partition Table Sizing (`4 MB` vs. `8 MB` / `16 MB` Flash)

Per Espressif's [`Partition Tables Guide`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/partition-tables.html) and official [`arduino-esp32/tools/partitions/`](https://github.com/espressif/arduino-esp32/tree/master/tools/partitions) CSV definitions, `data` partitions align to `4 KB` (`0x1000`) sectors while `app` (`ota_0`, `ota_1`) partitions **must align to `64 KB` (`0x10000`) boundaries**:

| Partition Scheme | Total Flash | `nvs` (`0x9000`) | `otadata` (`0xE000`) | `app0` / `ota_0` (`0x10000`) | `app1` / `ota_1` | `spiffs` / `littlefs` | `coredump` | Fits Wi-Fi + BT + Display + OTA? |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Arduino `default.csv`** | **4 MB** (`4,096 KB`) | `20 KB` (`0x5000`) | `8 KB` (`0x2000`) | **`1,280 KB`** (`0x140000`) | **`1,280 KB`** (`0x140000`) | `1,408 KB` (`0x160000`) | `64 KB` (`0x10000`) | **NO** — Wi-Fi + BTstack/Bluedroid (`1.35–1.85 MB`) overflows `1.25 MB` slot! |
| **Arduino `min_spiffs.csv`** *(Used by ExpressLRS ESP32)* | **4 MB** (`4,096 KB`) | `20 KB` (`0x5000`) | `8 KB` (`0x2000`) | **`1,920 KB`** (`0x1E0000`) | **`1,920 KB`** (`0x1E0000`) | `128 KB` (`0x20000`) | `64 KB` (`0x10000`) | **YES (Tight)** — Fits Wi-Fi + `BTstack`/`NimBLE` + `U8g2` + `GFX` (`~1.4–1.75 MB` with `-Os` & gzipped WebUI); leaves ~150–450 KB headroom. |
| **Arduino `default_8MB.csv`** *(Recommended for S3 / WROOM-32E-N8)* | **8 MB** (`8,192 KB`) | `20 KB` (`0x5000`) | `8 KB` (`0x2000`) | **`3,264 KB`** (`0x330000`) | **`3,264 KB`** (`0x330000`) | `1,536 KB` (`0x180000`) | `64 KB` (`0x10000`) | **YES (Comfortable)** — `3.19 MB` per OTA slot fits full Wi-Fi + BT Classic/BLE + WebUI + TLS + displays with > 1.3 MB spare per slot. |
| **Arduino `default_16MB.csv`** | **16 MB** (`16,384 KB`) | `20 KB` (`0x5000`) | `8 KB` (`0x2000`) | **`6,400 KB`** (`0x640000`) | **`6,400 KB`** (`0x640000`) | `3,456 KB` (`0x360000`) | `64 KB` (`0x10000`) | **YES (Abundant)** — `6.25 MB` per OTA slot + `3.37 MB` LittleFS for audio/graphics/logs. |

**Estimated R2Mote Firmware Flash Budget (`-Os` Optimization)**:
- Base ESP-IDF / Arduino RTOS + NVS + OTA + JSON: `~320 KB`
- Wi-Fi (`libnet80211` + `lwIP`) + mDNS + `ESPAsyncWebServer` + gzipped single-page WebUI (`WebContent.h` PROGMEM): `~480–550 KB`
- Bluetooth Gamepad Host on **Lite TX** (`BTstack` + Bluepad32 parsers): `~300–360 KB` *(0 KB on **R2Mote RX**)*
- LoRa RF Driver (`SX128x` / `SX127x` / `LR1121`) + FHSS/CRSF protocol: `~65–95 KB`
- Runtime Display (`U8g2` + `LovyanGFX`) + Output Drivers (`TWAI` CAN + `UART`/`SBUS` + `LEDC` PWM): `~75–115 KB`
- **Total Estimated Image Size**:
  - **R2Mote Lite TX**: **`~1.25 MB – 1.45 MB`** (exceeds `default.csv`'s `1.25 MB`; fits `min_spiffs.csv`'s `1.875 MB` on 4 MB modules; utilizes < 45% of `default_8MB.csv`'s `3.19 MB` slot).
  - **R2Mote RX**: **`~0.95 MB – 1.15 MB`** (fits both `min_spiffs.csv` on 4 MB and `default_8MB.csv` on 8 MB with wide margin).

*(Note on **RP2350 / Pico 2 W**)*: Unlike RP2040, the **RP2350 Bootrom** natively implements signed/hashed **A/B Partition Tables** (`picotool partition create`, e.g., `Partition 0(A): 0x00002000->0x001FA000` and `Partition 1(B w/ 0): 0x001FA000->0x003F2000` plus a trailing NVS/TLV flash region on 4 MB flash) with hardware XIP address translation and bootrom **"Try-Before-You-Buy" (`TBYB`)** automatic rollback if the new image fails to clear its `TBYB` flag within ~16.7 seconds ([`raspberrypi/picotool README.md`](https://github.com/raspberrypi/picotool/blob/master/README.md), [`RP2350 Partition Forum Note`](https://forums.raspberrypi.com/viewtopic.php?t=391477)).

---

### 3.2 Bootloader Automatic Rollback (`esp_ota_mark_app_valid_cancel_rollback()`)

Espressif's [`Over The Air Updates (OTA)`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/ota.html) specification provides two independent hardware/bootloader protections against bricking a buried **R2Mote RX** inside an astromech chassis:

1. **Power-Cut Immunity During Upload & `otadata` Flip**:
   - Running firmware in `ota_0` writes incoming bytes exclusively to inactive `ota_1`. `nvs` (`0x9000`) and `ota_0` are never touched.
   - The `otadata` partition (`0xE000`, `8 KiB`) consists of **two independent `4 KiB` sectors**, each storing an incrementing `ota_seq` sequence number, `ota_state`, and `CRC32`. Sectors are erased and written one at a time; if droid battery power fails mid-erase, the bootloader falls back to the other valid `otadata` sector ([`ESP-IDF OTA Data Partition`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/ota.html#ota-data-partition)).
2. **Crash / Bad-Build Immunity (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`)**:
   - Note: `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` is **off by default** in stock Arduino-ESP32 prebuilt bootloaders unless enabled in custom `sdkconfig` / PlatformIO ESP-IDF+Arduino build or custom `bootloader.bin`!
   - When enabled, `esp_ota_set_boot_partition()` marks the newly written slot `ESP_OTA_IMG_NEW` in `otadata` and reboots.
   - On reset, the 2nd-stage bootloader sees `ESP_OTA_IMG_NEW`, **immediately mutates `otadata` in flash to `ESP_OTA_IMG_PENDING_VERIFY` before jumping into the new app**, and arms the RTC/Bootloader Watchdog Timer.
   - On first boot, the new firmware checks `esp_ota_get_state_partition(running, &ota_state) == ESP_OTA_IMG_PENDING_VERIFY`, runs a **hardware self-test** (verifies NVS mounts, SPI LoRa radio responds on bus, CAN/UART pins initialize without panic), and calls `esp_ota_mark_app_valid_cancel_rollback()` to transition `otadata` to `ESP_OTA_IMG_VALID`.
   - If the new firmware crashes, brown-outs, hits a watchdog reset, or explicitly calls `esp_ota_mark_app_invalid_rollback_and_reboot()` before confirming validity, the next reset finds `ESP_OTA_IMG_PENDING_VERIFY`, marks the bad slot `ESP_OTA_IMG_ABORTED`, and **automatically boots the previous working firmware slot** ([`ESP-IDF Rollback Process`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/ota.html#rollback-process)).

---

### 3.3 How ExpressLRS Prevents Bricking a Buried Receiver Over Wi-Fi OTA

Inspecting [`ExpressLRS/src/lib/WIFI/devWIFI.cpp`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/WIFI/devWIFI.cpp), [`ExpressLRS WebUI Docs`](https://github.com/ExpressLRS/Docs/blob/master/docs/quick-start/webui.md), [`Updating Steps`](https://www.expresslrs.org/quick-start/receivers/updating/), and [`ELRS Mobile Technical Architecture`](https://elrsmobile.com/technical_architecture/) highlights five field-tested patterns directly applicable to **R2Mote RX**:

1. **Dual Zero-Touch Wi-Fi Entry (Never Touching a Buried Button)**:
   - **Over-the-Air Trigger**: While TX and RX are bound, sending a "Start RX Wi-Fi" command from the TX (`setWifiUpdateModeLinkActive()` in `devWIFI.cpp`) turns on RX Wi-Fi on demand without opening the droid.
   - **60-Second Unbound Auto-Wi-Fi Failsafe (`AUTO_WIFI_ON_INTERVAL`)**: If the user powers **OFF** the R2Mote Lite TX and powers **ON** the droid, after **60 seconds** with no RF sync, RX calls `stopRadioForWifi()` and brings up Wi-Fi (`WIFI_STA` on configured home Wi-Fi `http://elrs_rx.local`, automatically falling back to `WIFI_AP` `"ExpressLRS RX"` at `http://10.0.0.1` with a DNS port-53 captive portal). Crucially, even if a user mistakenly updates the TX first to an incompatible RF packet version, turning the TX off and waiting 60 seconds **guarantees** the buried RX enters rescue Wi-Fi AP mode!
2. **Radio Shutdown Before Flash Writes (`stopRadioForWifi()`)**:
   - Before starting `Update.begin(filesize, U_FLASH)`, `devWIFI.cpp` halts hardware RF timers (`hwTimer::stop()`), drops RF TX power to minimum, and stops the LoRa radio (`Radio.End()`) ([`devWIFI.cpp` lines 88–103, 622`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/WIFI/devWIFI.cpp)). For a droid RX, this also ensures failsafe ("all motors stop" on CAN/UART/SBUS/PWM) is asserted cleanly before SPI flash sector erases stall XIP cache execution.
3. **In-Stream Magic Target Verification (`\xBE\xEF\xCA\xFE` + `TARGET_NAME`)**:
   - Every firmware embeds `const unsigned char target_name[] = "\xBE\xEF\xCA\xFE" STR(TARGET_NAME);` (`options.cpp` line 7).
   - As `WebUploadDataHandler` streams HTTP `POST /update` chunks into the inactive OTA partition via `Update.write(data, len)`, a byte-by-byte state machine searches for `\xBE\xEF\xCA\xFE` and extracts the uploaded image's target string ([`devWIFI.cpp` lines 639–667`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/WIFI/devWIFI.cpp)).
   - If the user accidentally uploads an `R2Mote_Lite_TX.bin` image to an `R2Mote_RX` receiver, `WebUploadResponseHandler` **refuses to call `Update.end()`** (so `otadata` is NOT switched!), returns `{"status": "mismatch", "msg": "Current target: ... Uploaded image: ..."}`, and calls `Update.abort()` if the user cancels via `/forceupdate` ([`devWIFI.cpp` lines 584–615, 674–683`](https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/WIFI/devWIFI.cpp)).
4. **Deferred Reboot After Explicit HTTP JSON Confirmation**:
   - `WebUploadResponseHandler` sends `{"status": "ok", "msg": "Update complete..."}` with `Connection: close` and schedules reboot `200 ms` later (`scheduleRebootTime(200)`), ensuring the browser receives confirmation that `Update.end()` verified the full image size and MD5/SHA-256 before Wi-Fi drops.
5. **Secondary UART Bootloader Passthrough Rescue (Optional Droid Backdoor)**:
   - Because ESP32's ROM bootloader in mask ROM is indestructible ([`ExpressLRS Unbricking Guide`](https://www.expresslrs.org/quick-start/unbricking/)), if `R2Mote RX` connects via UART to a primary droid controller (e.g., C2B5's `ESP32-S3` body kernel) with `BOOT`/`EN` lines routed or passthrough-enabled (`src/js/passthrough.js` in `ExpressLRS/web-flasher`), even a completely corrupted flash could be recovered over USB through the body controller without unbolting the receiver.

---

## 4. Primary Sources Referenced

1. **Espressif `esptool-js` Repository & API Docs**: https://github.com/espressif/esptool-js (`README.md`: https://raw.githubusercontent.com/espressif/esptool-js/main/README.md)
2. **Nabu Casa `ESP Web Tools` Docs & Manifest Specification**: https://esphome.github.io/esp-web-tools/ | https://github.com/esphome/esp-web-tools
3. **Improv Wi-Fi Open Serial/BLE Standard**: https://www.improv-wifi.com/
4. **ExpressLRS Web Flasher Source (`ExpressLRS/web-flasher`)**: https://github.com/ExpressLRS/web-flasher
   - Binary/Trailer Patcher (`configure.js`): https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/configure.js
   - WebSerial `esptool-js` Wrapper (`espflasher.js`): https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/espflasher.js
   - Option Builder (`firmware.js`): https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/firmware.js
   - Bind Phrase MD5 UID Generator (`phrase.js`): https://raw.githubusercontent.com/ExpressLRS/web-flasher/701ed9127da2269f78da35c2417c577e762a5508/src/js/phrase.js
5. **ExpressLRS Firmware Source & Docs (`ExpressLRS/ExpressLRS` & `ExpressLRS/Docs`)**:
   - Boot Trailer & LittleFS Option Loader (`options.h` / `options.cpp`): https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/OPTIONS/options.h | https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/OPTIONS/options.cpp
   - Wi-Fi WebUI & Safe OTA Handler (`devWIFI.cpp`): https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/lib/WIFI/devWIFI.cpp
   - Unified ESP32 / ESP32-S3 Build Configs (`common.ini`, `esp32-tx.ini`, `esp32s3-tx.ini`): https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/targets/common.ini | https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/targets/esp32-tx.ini | https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/11d9fc155b1a2cef8aa1e0021b748efe022a33be/src/targets/esp32s3-tx.ini
   - ExpressLRS WebUI, Updating & Unbricking Docs: https://www.expresslrs.org/quick-start/webui/ | https://www.expresslrs.org/quick-start/receivers/updating/ | https://www.expresslrs.org/quick-start/unbricking/
   - ELRS Mobile Unified Firmware Assembly Spec: https://elrsmobile.com/technical_architecture/
   - ExpressLRS Configurator RCE Advisory (`#818`): https://github.com/ExpressLRS/ExpressLRS-Configurator/issues/818
6. **Betaflight Cloud Build & WebSerial Configurator (`betaflight/cloudbuild` & `betaflight/betaflight-app`)**:
   - Toolchain Containers: https://github.com/betaflight/cloudbuild (`Dockerfile`: https://raw.githubusercontent.com/betaflight/cloudbuild/769713483f62fd2ad0db1b7466a414aa1f01b7bc/Dockerfile)
   - Cloud Build Client & Polling (`BuildApi.ts`, `useCloudBuild.ts`): https://raw.githubusercontent.com/betaflight/betaflight-app/8a8e47986c864b1cc4bfccff2dd590fd03153cd5/src/js/BuildApi.ts | https://raw.githubusercontent.com/betaflight/betaflight-app/8a8e47986c864b1cc4bfccff2dd590fd03153cd5/src/composables/useCloudBuild.ts
   - WebSerial MSP Transport (`WebSerial.ts`): https://raw.githubusercontent.com/betaflight/betaflight-app/8a8e47986c864b1cc4bfccff2dd590fd03153cd5/src/js/protocols/WebSerial.ts
   - PlatformIO `ccache` & ESPHome Build Benchmarks: https://github.com/platformio/platformio-core/issues/5018 | https://esphome.io/blog/2026/02/18/esphome-2026-2/
7. **WLED Web Installer & TBS Agent Web**: https://install.wled.me/ | https://github.com/wled/WLED-WebInstaller | https://www.team-blacksheep.com/software-updates
8. **Espressif Official ESP-IDF & Arduino-ESP32 Documentation**:
   - Non-Volatile Storage (NVS) Binary Page/Entry Format: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/nvs_flash.html
   - NVS Partition Generator (`nvs_partition_gen.py`): https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/nvs_partition_gen.html | https://github.com/espressif/esp-idf-nvs-partition-gen
   - Partition Tables & Alignment Rules: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/partition-tables.html
   - Arduino-ESP32 Partition CSVs (`default.csv`, `min_spiffs.csv`, `default_8MB.csv`, `default_16MB.csv`): https://raw.githubusercontent.com/espressif/arduino-esp32/master/tools/partitions/default.csv | https://raw.githubusercontent.com/espressif/arduino-esp32/master/tools/partitions/min_spiffs.csv | https://raw.githubusercontent.com/espressif/arduino-esp32/master/tools/partitions/default_8MB.csv | https://raw.githubusercontent.com/espressif/arduino-esp32/master/tools/partitions/default_16MB.csv
   - Over-The-Air Updates (OTA) & Rollback State Machine: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/ota.html
   - Minimizing Binary Size & RAM Usage: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/performance/size.html | https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/performance/ram-usage.html
   - Wi-Fi & Bluetooth RF Coexistence (`C1` SoftAP rating): https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/coexist.html
   - ESP32-S3 USB Host & USB Device PHY Sharing: https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_host.html | https://docs.espressif.com/projects/esp-usb/en/latest/esp32s3/usb_device.html
   - ESP-IDF TWAI (CAN 2.0B) Driver: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/twai.html
9. **Bluepad32 Gamepad Stack (`ricardoquesada/bluepad32`)**:
   - Supported Gamepads & `BR/EDR` vs `BLE` Matrix: https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/supported_gamepads.md
   - Chip Support FAQ (`ESP32` vs `ESP32-S3` vs `Pico 2 W`): https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/FAQ.md
   - BTstack Architecture & NVS Property Store: https://raw.githubusercontent.com/ricardoquesada/bluepad32/d49ff7afb30ea29317d913b1fdea4434515cfe6e/docs/architecture.md
10. **Raspberry Pi RP2350 Datasheet, `picotool` A/B Partitions & WebUSB Flashing**:
    - RP2350 Datasheet: https://pip-assets.raspberrypi.com/categories/1214-rp2350/documents/RP-008373-DS-2-rp2350-datasheet.pdf
    - `picotool` Partition Tables & TBYB: https://github.com/raspberrypi/picotool/blob/master/README.md
    - Browser WebUSB UF2 Flasher (`rp-webusb-picoflash`): https://github.com/sidecartridge/rp-webusb-picoflash
