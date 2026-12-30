// Automated Unit & Integration Test Suite for R2Mote Web Flasher (#17)
// Verifies byte-for-byte parity with R2Mote ESP32 C++ firmware contracts!

import assert from 'node:assert/strict';
import zlib from 'node:zlib';

import { renderToStaticMarkup } from 'react-dom/server';
import React from 'react';

import { App } from '../src/App';
import {
  buildCrsfBootloaderFrame,
  buildCrsfElrsTxWifiFrame,
  buildCrsfRxBindFrame,
  crc8DvbS2,
  espRomCrc32Le,
  md5Hex,
} from '../src/lib/crc';
import {
  ELRS_AUTO_WIFI_INTERVAL,
  ELRS_REGULATORY_DOMAIN,
  getCompatibleElrsModules,
  getExcludedElrsModules,
} from '../src/lib/elrsCatalog';
import {
  executeElrsPassthroughFlash,
  executeR2MoteUsbFlash,
} from '../src/lib/espFlasher';
import {
  SlipFrameDecoder,
  SLIP_END,
  SLIP_ESC,
  slipEncode,
  type MinimalSerialPort,
} from '../src/lib/espRomSlipFlasher';
import {
  computeItemHeaderCrc32,
  computePageHeaderCrc32,
  getEntryBitmapState,
  inspectNvsPartition,
  NVS_ENTRY_STATE,
  NVS_FIRST_ENTRY_OFFSET,
  NVS_ITEM_TYPE,
  NVS_PAGE_SIZE,
  NVS_PAGE_STATE,
  NVS_VERSION_V2,
  parseNvsPartition,
  synthesizeNvsPartition,
} from '../src/lib/nvsBinary';
import {
  exportConfigProfileJson,
  formatWebSerialFrame,
  importConfigProfileJson,
  unwrapWebSerialFrame,
  WebSerialLineAccumulator,
} from '../src/lib/protocol';
import { buildUsbFlashPlan } from '../src/lib/releases';
import {
  buildSyntheticFirmwareImage,
  R2MOTE_SENTINEL_MAGIC,
  R2MOTE_SENTINEL_OFFSET,
  validateFirmwareSentinel,
} from '../src/lib/sentinel';
import {
  DemoSimulationTransport,
  MaintenanceHttpTransport,
  WebSerialR2MoteTransport,
} from '../src/lib/transport';
import {
  ALL_R2MOTE_NVS_KEYS,
  createDefaultConfig,
  FLASH_OFFSETS,
  NVS_PARTITION_SIZE_BYTES,
  type R2MoteConfig,
  validateConfig,
} from '../src/types/r2mote';
import {
  buildTailoredShoppingList,
  formatShoppingListCsv,
  HARDWARE_TRAP_WARNINGS,
} from '../src/lib/hardwareCatalog';
import { detectInitialLocale, TRANSLATIONS } from '../src/lib/i18n';
import {
  applyPlannerToNvsConfig,
  createDefaultPlannerState,
  hasTier2HardwareSelection,
  parsePortalHash,
  serializePortalHash,
} from '../src/lib/portalState';

let passed = 0;
let failed = 0;

async function runTest(name: string, fn: () => void | Promise<void>): Promise<void> {
  try {
    await fn();
    passed++;
    console.log(`[PASS] ${name}`);
  } catch (err) {
    failed++;
    console.error(`[FAIL] ${name}`);
    console.error(err);
  }
}

async function main(): Promise<void> {
  console.log('=== R2Mote Web Flasher MVP (#17) Automated Test Suite ===\n');

  // 1. ESP-IDF ROM CRC32 (`esp_rom_crc32_le(0xFFFFFFFF, ...)`) & RFC 1321 MD5 Parity
  await runTest('espRomCrc32Le(0xFFFFFFFF, ...) matches Node zlib.crc32(..., 0xFFFFFFFF) byte-for-byte', () => {
    const sample = Buffer.from('r2mote\0\0\0\0\0\0\0\0\0\0', 'binary');
    const expectedZlib = zlib.crc32(sample, 0xffffffff) >>> 0;
    const actualEsp = espRomCrc32Le(0xffffffff, new Uint8Array(sample));
    assert.equal(actualEsp, 0xd773092d);
    assert.equal(actualEsp, expectedZlib);

    // Verify RFC 1321 MD5 standard vectors for esptool-js SPI_FLASH_MD5
    assert.equal(md5Hex(new Uint8Array(0)), 'd41d8cd98f00b204e9800998ecf8427e');
    assert.equal(
      md5Hex(new TextEncoder().encode('abc')),
      '900150983cd24fb0d6963f7d28e17f72'
    );
    assert.equal(
      md5Hex(new TextEncoder().encode('R2Mote Convention Lock')),
      md5Hex(Buffer.from('R2Mote Convention Lock', 'utf8'))
    );
  });

  // 2. 20,480-byte ESP-IDF NVS v2 Synthesis & Round-Trip (R2Mote Lite & RX Defaults)
  await runTest('NVS v2 20,480-byte synthesis & round-trip across Lite & RX defaults', () => {
    for (const role of ['R2MOTE_LITE', 'R2MOTE_RX'] as const) {
      const defaults = createDefaultConfig(role);
      const bin = synthesizeNvsPartition(defaults);

      // Total size = 20,480 B (0x5000 = 5 x 4,096 B)
      assert.equal(bin.length, NVS_PARTITION_SIZE_BYTES);
      assert.equal(bin.length, 20480);

      // Verify Page 0 header: ACTIVE (0xFFFFFFFE), seq_no = 0, version = 0xFE, unused[9..27] = 0xFF, valid CRC32
      const dv = new DataView(bin.buffer, bin.byteOffset, bin.byteLength);
      assert.equal(dv.getUint32(0, true), NVS_PAGE_STATE.ACTIVE);
      assert.equal(dv.getUint32(4, true), 0);
      assert.equal(bin[8], NVS_VERSION_V2);
      for (let i = 9; i <= 27; i++) {
        assert.equal(bin[i], 0xff);
      }
      const headerCrc = dv.getUint32(28, true);
      assert.equal(headerCrc, computePageHeaderCrc32(bin.subarray(0, NVS_PAGE_SIZE)));
      assert.equal(
        headerCrc,
        zlib.crc32(bin.subarray(4, 28), 0xffffffff) >>> 0
      );

      // Pages 1..3 (empty writeable) & Page 4 (mandatory spare swap page) must be 100% 0xFF
      for (let p = 1; p < 5; p++) {
        const pageSlice = bin.subarray(p * NVS_PAGE_SIZE, (p + 1) * NVS_PAGE_SIZE);
        assert.ok(pageSlice.every((b) => b === 0xff), `Page ${p} must be all 0xFF`);
      }

      // Entry 0 must register namespace "r2mote" -> ID 1
      assert.equal(getEntryBitmapState(bin, 0), NVS_ENTRY_STATE.WRITTEN);
      const entry0 = bin.subarray(NVS_FIRST_ENTRY_OFFSET, NVS_FIRST_ENTRY_OFFSET + 32);
      assert.equal(entry0[0], 0); // nsIndex = 0
      assert.equal(entry0[1], NVS_ITEM_TYPE.U8);
      assert.equal(entry0[2], 1); // span = 1
      assert.equal(entry0[3], 0xff); // chunkIndex = CHUNK_ANY
      assert.equal(entry0[24], 1); // assigned namespace ID = 1
      assert.equal(
        new DataView(entry0.buffer, entry0.byteOffset, 32).getUint32(4, true),
        computeItemHeaderCrc32(entry0)
      );

      // Inspect structural diagnostics (BLOB_DATA 0x42 + BLOB_IDX 0x48 present)
      const diag = inspectNvsPartition(bin);
      assert.equal(diag.anomalies.length, 0);
      assert.equal(diag.pageCount, 5);
      assert.equal(diag.activePageCount, 1);
      assert.equal(diag.emptyPageCount, 4);
      assert.equal(diag.sparePageAllFf, true);
      assert.equal(diag.page0HeaderCrcValid, true);

      const blobDataEntry = diag.entries.find(
        (e) => e.key === 'paired_mac' && e.datatype === NVS_ITEM_TYPE.BLOB_DATA
      );
      const blobIdxEntry = diag.entries.find(
        (e) => e.key === 'paired_mac' && e.datatype === NVS_ITEM_TYPE.BLOB_IDX
      );
      assert.ok(blobDataEntry, 'paired_mac BLOB_DATA (0x42) entry must exist');
      assert.equal(blobDataEntry.span, 2);
      assert.equal(blobDataEntry.chunkIndex, 0);
      assert.ok(blobIdxEntry, 'paired_mac BLOB_IDX (0x48) entry must exist');
      assert.equal(blobIdxEntry.span, 1);
      assert.equal(blobIdxEntry.chunkIndex, 0xff);

      // Round-trip parse all 26 keys
      const parsed = parseNvsPartition(bin);
      assert.equal(Object.keys(parsed).length, ALL_R2MOTE_NVS_KEYS.length);
      assert.deepEqual(parsed, defaults);
    }
  });

  // 3. NVS v2 Custom Multi-Slot Strings, Non-Zero MAC Blob, & Corruption Rejection
  await runTest('NVS v2 custom 32-char SSID, 63-char WPA2 passphrase, paired MAC, & CRC tamper guard', () => {
    const custom: R2MoteConfig = {
      schema_ver: 1,
      disp_type: 4,
      disp_rot: 2,
      disp_bright: 145,
      disp_sleep_s: 600,
      osd_cycle_s: 15,
      telem_ratio: 4,
      tx_pwr_mw: 50,
      deadzone_pct: 12,
      axis_inv_mask: 0b1010,
      lock_enabled: 1,
      paired_mac: 'A4:C1:38:19:14:01',
      rumble_en: 1,
      rmb_ready: 0,
      rmb_failsafe: 1,
      rmb_droid_alm: 1,
      rmb_op_bat: 1,
      rmb_notify: 0,
      can_kbps: 500,
      can_rate_hz: 100,
      fs_timeout_ms: 320,
      serial_mode: 2,
      pwm_en_mask: 0b0101,
      wifi_mode: 1,
      wifi_ssid: 'CelebrationEuropePitWiFi_32Chars', // Exact 32-char max -> 33B w/ NUL -> 2 data slots (span = 3)!
      wifi_pass: 'SuperSecretAstromechConventionPassphrase_With63CharactersExact!', // 63 chars -> 64B w/ NUL -> 2 data slots (span = 3)!
    };

    assert.equal(custom.wifi_ssid.length, 32);
    assert.equal(custom.wifi_pass.length, 63);
    assert.equal(validateConfig(custom).ok, true);

    const bin = synthesizeNvsPartition(custom);
    const diag = inspectNvsPartition(bin);
    assert.equal(diag.anomalies.length, 0);

    const ssidEntry = diag.entries.find((e) => e.key === 'wifi_ssid');
    assert.equal(ssidEntry?.span, 3); // 1 header + ceil(33 / 32) = 3 slots

    const decoded = parseNvsPartition(bin);
    assert.deepEqual(decoded, custom);

    // Tamper Page 0 header CRC -> parseNvsPartition must throw
    const tampered = new Uint8Array(bin);
    tampered[28] ^= 0xff;
    assert.throws(() => parseNvsPartition(tampered), /CRC32 mismatch/);
  });

  // 4. Binary Sentinel Validator (`0xBEEFCAFE` @ `0x120`)
  await runTest('0xBEEFCAFE @ 0x120 sentinel accepts matching role and blocks cross-board mismatches', () => {
    const liteImg = buildSyntheticFirmwareImage({
      role: 'R2MOTE_LITE',
      fwVersion: '0.1.0',
      flashMb: 4,
      rumbleCompiled: true,
    });
    const rxImg = buildSyntheticFirmwareImage({
      role: 'R2MOTE_RX',
      fwVersion: '0.1.0',
      flashMb: 8,
      rumbleCompiled: false,
    });

    // Verify exact magic offset 0x120
    const dv = new DataView(liteImg.buffer);
    assert.equal(dv.getUint32(R2MOTE_SENTINEL_OFFSET, true), R2MOTE_SENTINEL_MAGIC);

    const okLite = validateFirmwareSentinel(liteImg, 'R2MOTE_LITE', 4);
    assert.equal(okLite.ok, true);
    assert.equal(okLite.sentinel?.role, 'R2MOTE_LITE');
    assert.equal(okLite.sentinel?.fwVersion, '0.1.0');

    const okRx = validateFirmwareSentinel(rxImg, 'R2MOTE_RX', 8);
    assert.equal(okRx.ok, true);
    assert.equal(okRx.sentinel?.role, 'R2MOTE_RX');

    // Cross-board Lite -> RX and RX -> Lite MUST be blocked!
    const cross1 = validateFirmwareSentinel(liteImg, 'R2MOTE_RX');
    assert.equal(cross1.ok, false);
    assert.equal(cross1.status, 'role_mismatch');

    const cross2 = validateFirmwareSentinel(rxImg, 'R2MOTE_LITE');
    assert.equal(cross2.ok, false);
    assert.equal(cross2.status, 'role_mismatch');

    // Corrupt sentinel magic
    const badMagic = buildSyntheticFirmwareImage({
      role: 'R2MOTE_LITE',
      sentinelMagic: 0xdeadbeef,
    });
    assert.equal(validateFirmwareSentinel(badMagic, 'R2MOTE_LITE').status, 'bad_sentinel_magic');

    // ZIP archive uploaded by mistake (PK\x03\x04)
    const zipBytes = new Uint8Array(512);
    zipBytes.set([0x50, 0x4b, 0x03, 0x04], 0);
    assert.equal(validateFirmwareSentinel(zipBytes, 'R2MOTE_LITE').status, 'bad_esp_image_header');

    // Truncated < 352 B image
    assert.equal(
      validateFirmwareSentinel(liteImg.subarray(0, 200), 'R2MOTE_LITE').status,
      'truncated_image'
    );
  });

  // 5. Multi-Offset USB Flash Plan (Clean Install vs Update Firmware Only)
  await runTest('buildUsbFlashPlan & executeR2MoteUsbFlash include 0x9000 on Clean Install and skip 0x9000 on Update', async () => {
    const bootloader = new Uint8Array(2048).fill(0xff);
    bootloader[0] = 0xe9;
    const partitions = new Uint8Array(3072).fill(0xff);
    const firmware = buildSyntheticFirmwareImage({
      role: 'R2MOTE_LITE',
      fwVersion: '0.1.0',
      flashMb: 4,
    });
    const cfg = createDefaultConfig('R2MOTE_LITE');

    const cleanPlan = buildUsbFlashPlan({
      role: 'R2MOTE_LITE',
      flashMb: 4,
      installMode: 'clean_install',
      binaries: { bootloader, partitions, firmware },
      config: cfg,
    });

    assert.equal(cleanPlan.eraseAll, false);
    assert.equal(cleanPlan.nvsIncluded, true);
    assert.deepEqual(
      cleanPlan.segments.map((s) => s.address),
      [
        FLASH_OFFSETS.BOOTLOADER, // 0x1000
        FLASH_OFFSETS.PARTITIONS, // 0x8000
        FLASH_OFFSETS.NVS,        // 0x9000
        FLASH_OFFSETS.OTADATA,    // 0xE000
        FLASH_OFFSETS.APP0,       // 0x10000
      ]
    );
    assert.equal(cleanPlan.segments[2].data.length, 20480);

    const updatePlan = buildUsbFlashPlan({
      role: 'R2MOTE_LITE',
      flashMb: 4,
      installMode: 'firmware_only',
      binaries: { bootloader, partitions, firmware },
    });

    assert.equal(updatePlan.eraseAll, false);
    assert.equal(updatePlan.nvsIncluded, false);
    assert.deepEqual(
      updatePlan.segments.map((s) => s.address),
      [
        FLASH_OFFSETS.BOOTLOADER, // 0x1000
        FLASH_OFFSETS.PARTITIONS, // 0x8000
        FLASH_OFFSETS.OTADATA,    // 0xE000
        FLASH_OFFSETS.APP0,       // 0x10000
      ]
    );
    assert.ok(!updatePlan.segments.some((s) => s.address === 0x9000));

    // Verify bridge execution passes exact addresses & eraseAll=false
    let capturedAddresses: number[] = [];
    let capturedEraseAll = true;
    const dummyPort = {} as MinimalSerialPort;
    await executeR2MoteUsbFlash(dummyPort, updatePlan, 460800, {
      bridgeOverride: async (req) => {
        capturedAddresses = req.files.map((f) => f.address);
        capturedEraseAll = req.eraseAll;
        return { chipName: 'ESP32-D0WD-V3' };
      },
    });
    assert.equal(capturedEraseAll, false);
    assert.deepEqual(capturedAddresses, [0x1000, 0x8000, 0xe000, 0x10000]);
  });

  // 6. WebSerial CRC-8/DVB-S2 Framing & C++ Firmware Test Vectors (`test_main.cpp`)
  await runTest('WebSerial R2MOTE:<json>@<XX> CRC-8/DVB-S2 matches C++ test_main.cpp vectors & filters boot noise', () => {
    // Vector 1: ESP-IDF boot log ignored
    const bootNoise = unwrapWebSerialFrame('I (245) r2mote_main: Booted R2MOTE_LITE\r\n');
    assert.equal(bootNoise.isR2MoteFrame, false);
    assert.equal(bootNoise.ok, false);

    // Vector 2: Un-CRC'd frame accepted
    const unCrc = unwrapWebSerialFrame('R2MOTE:{"cmd":"GET_INFO","id":7}\n');
    assert.equal(unCrc.isR2MoteFrame, true);
    assert.equal(unCrc.ok, true);
    assert.equal(unCrc.parsed?.cmd, 'GET_INFO');
    assert.equal(unCrc.parsed?.id, 7);

    // Vector 3: Corrupted @00 CRC8 rejected with crcMismatch = true
    const badCrc = unwrapWebSerialFrame('R2MOTE:{"cmd":"GET_INFO"}@00\r\n');
    assert.equal(badCrc.isR2MoteFrame, true);
    assert.equal(badCrc.crcMismatch, true);
    assert.equal(badCrc.ok, false);

    // Vector 4: Exact SET_CONFIG vector from test_main.cpp
    const cppPayload =
      '{"cmd":"SET_CONFIG","id":42,"config":{"can_kbps":500,"fs_timeout_ms":200,' +
      '"rmb_notify":0,"paired_mac":"11:22:33:44:55:66","wifi_ssid":"DroidPit"}}';
    const framed = formatWebSerialFrame(cppPayload);
    assert.ok(framed.startsWith('R2MOTE:{'));
    assert.ok(/@[0-9A-F]{2}\r\n$/.test(framed));

    const unwrapped = unwrapWebSerialFrame(framed);
    assert.equal(unwrapped.ok, true);
    assert.equal(unwrapped.crcMismatch, false);
    assert.equal(unwrapped.jsonText, cppPayload);

    // Vector 5: Fragmented USB stream across arbitrary byte chunks mixed with boot banners
    const seenFrames: Record<string, unknown>[] = [];
    const seenRawLines: string[] = [];
    const acc = new WebSerialLineAccumulator(
      (f) => {
        if (f.ok && f.parsed) seenFrames.push(f.parsed);
      },
      (ln) => seenRawLines.push(ln)
    );

    const streamText =
      'ets Jul 29 2019 12:21:46\r\n' +
      'I (12) boot: ESP-IDF v5.3\r\n' +
      framed +
      formatWebSerialFrame({ ok: true, cmd: 'GET_STATUS', rf_lq_pct: 99 });

    const streamBytes = new TextEncoder().encode(streamText);
    for (let i = 0; i < streamBytes.length; i += 7) {
      acc.feedChunk(streamBytes.subarray(i, Math.min(i + 7, streamBytes.length)));
    }

    assert.equal(seenFrames.length, 2);
    assert.equal(seenFrames[0].id, 42);
    assert.equal(seenFrames[1].rf_lq_pct, 99);
    assert.equal(seenRawLines.length, 4);

    // Vector 6: CRSF frame builders match C++ test_led_patterns_and_crsf_frames
    const bind = buildCrsfRxBindFrame(0xec);
    assert.equal(bind.length, 9);
    assert.equal(bind[2], 0x32);
    assert.equal(bind[5], 0x10);
    assert.equal(bind[6], 0x01);
    assert.equal(bind[8], crc8DvbS2(bind.subarray(2, 8)));

    const wifi = buildCrsfElrsTxWifiFrame();
    assert.equal(wifi.length, 8);
    assert.equal(wifi[2], 0x2d);
    assert.equal(wifi[3], 0xee);
    assert.equal(wifi[7], crc8DvbS2(wifi.subarray(2, 7)));

    const bl = buildCrsfBootloaderFrame();
    assert.deepEqual([...bl.subarray(0, 5)], [0xec, 0x04, 0x32, 0x62, 0x6c]);
    assert.equal(bl[5], crc8DvbS2(bl.subarray(2, 5)));
  });

  // 7. JSON Profile Import / Export Validation
  await runTest('.json profile export & import round-trips cleanly and rejects out-of-range fields', () => {
    const base = createDefaultConfig('R2MOTE_RX');
    base.can_kbps = 500;
    base.paired_mac = 'bc:05:4c:0c:e6:77'.toUpperCase();

    const exported = exportConfigProfileJson(base, 'R2MOTE_RX', 'C2B5 convention profile');
    const imported = importConfigProfileJson(exported);
    assert.equal(imported.ok, true);
    assert.equal(imported.targetRole, 'R2MOTE_RX');
    assert.deepEqual(imported.config, base);

    // Also accept 6-byte array paired_mac & boolean rumble toggles
    const altImported = importConfigProfileJson(
      JSON.stringify({
        can_kbps: 250,
        rumble_en: false,
        paired_mac: [0x11, 0x22, 0x33, 0x44, 0x55, 0x66],
      }),
      'R2MOTE_LITE'
    );
    assert.equal(altImported.ok, true);
    assert.equal(altImported.config?.rumble_en, 0);
    assert.equal(altImported.config?.paired_mac, '11:22:33:44:55:66');

    // Reject invalid CAN speed, invalid telem_ratio, and short Wi-Fi password
    assert.equal(importConfigProfileJson('{"can_kbps":333}').ok, false);
    assert.equal(importConfigProfileJson('{"can_kbps":333}').field, 'can_kbps');
    assert.equal(importConfigProfileJson('{"telem_ratio":64}').ok, false);
    assert.equal(importConfigProfileJson('{"wifi_pass":"short"}').field, 'wifi_pass');
  });

  // 8. ELRS Sub-Module Catalog Hardware Matrix Filtering
  await runTest('ELRS catalog excludes RP1 & RP2 on R2Mote Lite and includes all 4 modules on R2Mote RX', () => {
    const liteMods = getCompatibleElrsModules('R2MOTE_LITE');
    const liteExcluded = getExcludedElrsModules('R2MOTE_LITE');
    const rxMods = getCompatibleElrsModules('R2MOTE_RX');
    const rxExcluded = getExcludedElrsModules('R2MOTE_RX');

    assert.deepEqual(
      liteMods.map((m) => m.id),
      ['radiomaster_xr1', 'radiomaster_rp3_v2']
    );
    assert.ok(liteMods.every((m) => m.hasExternalPa && m.maxPowerMw === 100));
    assert.deepEqual(
      liteExcluded.map((m) => m.id),
      ['radiomaster_rp1', 'radiomaster_rp2']
    );

    assert.deepEqual(
      rxMods.map((m) => m.id),
      ['radiomaster_xr1', 'radiomaster_rp3_v2', 'radiomaster_rp1', 'radiomaster_rp2']
    );
    assert.equal(rxExcluded.length, 0);
    assert.equal(ELRS_REGULATORY_DOMAIN, 'EU_CE_2400');
    assert.equal(ELRS_AUTO_WIFI_INTERVAL, -1);
  });

  // 9. SLIP Bootloader Codec & Transports + SSR Smoke Render of Full React App
  await runTest('SLIP codec, Maintenance HTTP OTA sentinel guard, Demo Simulation, & React App SSR render', async () => {
    // SLIP round-trip with special 0xC0 and 0xDB bytes
    const rawPkt = new Uint8Array([0x00, 0x08, SLIP_END, 0x42, SLIP_ESC, 0xff]);
    const encoded = slipEncode(rawPkt);
    const dec = new SlipFrameDecoder();
    const out = dec.feed(encoded);
    assert.equal(out.length, 1);
    assert.deepEqual(out[0], rawPkt);

    // MaintenanceHttpTransport pre-flight OTA sentinel block MUST reject before calling fetch!
    let fetchCalled = false;
    const http = new MaintenanceHttpTransport('10.0.0.1', undefined, (async () => {
      fetchCalled = true;
      return new Response('{"ok":true}', { status: 200 });
    }) as unknown as typeof fetch);

    const wrongRoleImg = buildSyntheticFirmwareImage({ role: 'R2MOTE_RX' });
    await assert.rejects(
      () => http.uploadOtaFirmware(wrongRoleImg, 'R2MOTE_LITE'),
      /Board role mismatch blocked/
    );
    assert.equal(fetchCalled, false);

    // DemoSimulationTransport round-trip
    const sim = new DemoSimulationTransport('R2MOTE_LITE');
    const info = await sim.connect();
    assert.equal(info.role, 'R2MOTE_LITE');
    const st = await sim.getStatus();
    assert.equal(st.rf_linked, true);
    assert.equal(st.telemetry.online_boards_mask, 0b11111);
    const rmb = await sim.testRumble();
    assert.equal(rmb.ok, true);
    await sim.disconnect();

    // Render Showcase (default #/), Guided Wizard (#/configure), and Advanced (#/configure?mode=advanced)
    const showcaseHtmlEn = renderToStaticMarkup(
      React.createElement(App, { initialHash: '#/', initialLocale: 'en' })
    );
    assert.ok(showcaseHtmlEn.includes('R2MOTE'));
    assert.ok(showcaseHtmlEn.includes('Configure'));
    assert.ok(showcaseHtmlEn.includes('Early Development'));
    assert.ok(showcaseHtmlEn.includes('ESP32-WROVER'));
    assert.ok(!showcaseHtmlEn.toLowerCase().includes('ko-fi'), 'Ko-fi must remain deferred (#31)');

    const showcaseHtmlFr = renderToStaticMarkup(
      React.createElement(App, { initialHash: '#/', initialLocale: 'fr' })
    );
    assert.ok(showcaseHtmlFr.includes('Choix matériel'));
    assert.ok(showcaseHtmlFr.includes('Early Development'));

    const advHtml = renderToStaticMarkup(
      React.createElement(App, {
        initialHash: '#/configure?mode=advanced&tab=install',
        initialLocale: 'en',
      })
    );
    assert.ok(advHtml.includes('0x009000'));
    assert.ok(advHtml.includes('Wizard Mode'));
    assert.ok(advHtml.includes('Advanced Mode'));
  });

  // 10. End-to-End WebSerialR2MoteTransport & ELRS 420,000-Baud Passthrough Handshake
  await runTest('WebSerialR2MoteTransport RPC & executeElrsPassthroughFlash handshake over simulated SerialPort', async () => {
    const openedBauds: number[] = [];
    const writtenPayloads: Uint8Array[] = [];
    let rxController: ReadableStreamDefaultController<Uint8Array> | null = null;

    const createMockPort = (): MinimalSerialPort => {
      let readable: ReadableStream<Uint8Array> | null = null;
      let writable: WritableStream<Uint8Array> | null = null;

      return {
        get readable() {
          return readable;
        },
        get writable() {
          return writable;
        },
        async open(opts) {
          openedBauds.push(opts.baudRate);
          readable = new ReadableStream<Uint8Array>({
            start(ctrl) {
              rxController = ctrl;
            },
          });
          writable = new WritableStream<Uint8Array>({
            write(chunk) {
              writtenPayloads.push(new Uint8Array(chunk));
              const txt = new TextDecoder().decode(chunk);
              const unwrapped = unwrapWebSerialFrame(txt);
              if (unwrapped.ok && unwrapped.parsed) {
                const id = unwrapped.parsed.id;
                const cmd = unwrapped.parsed.cmd;
                if (cmd === 'GET_INFO') {
                  // Emit boot noise line first, then valid CRC8 frame
                  rxController?.enqueue(
                    new TextEncoder().encode('I (300) r2mote: Ready\r\n')
                  );
                  rxController?.enqueue(
                    new TextEncoder().encode(
                      formatWebSerialFrame({
                        ok: true,
                        cmd: 'GET_INFO',
                        id,
                        role: 'R2MOTE_LITE',
                        flash_mb: 4,
                        fw_version: '0.1.0',
                        sentinel_magic: '0xBEEFCAFE',
                        mode: 'normal',
                      })
                    )
                  );
                } else if (cmd === 'SET_CONFIG') {
                  const cfg = {
                    ...createDefaultConfig('R2MOTE_LITE'),
                    ...(unwrapped.parsed.config as Partial<R2MoteConfig>),
                  };
                  rxController?.enqueue(
                    new TextEncoder().encode(
                      formatWebSerialFrame({ ok: true, cmd: 'SET_CONFIG', id, config: cfg })
                    )
                  );
                } else if (cmd === 'ENTER_ELRS_PASSTHROUGH') {
                  rxController?.enqueue(
                    new TextEncoder().encode(
                      formatWebSerialFrame({
                        ok: true,
                        cmd: 'ENTER_ELRS_PASSTHROUGH',
                        id,
                        baud: 420000,
                      })
                    )
                  );
                }
              }
            },
          });
        },
        async close() {
          readable = null;
          writable = null;
        },
      };
    };

    const port1 = createMockPort();
    const usbClient = new WebSerialR2MoteTransport(undefined, port1);
    const info = await usbClient.connect();
    assert.equal(info.role, 'R2MOTE_LITE');
    const updatedCfg = await usbClient.setConfig({ can_kbps: 500, rmb_failsafe: 0 });
    assert.equal(updatedCfg.can_kbps, 500);
    assert.equal(updatedCfg.rmb_failsafe, 0);
    await usbClient.disconnect();

    // Test ELRS passthrough sequence: 115200 ENTER_ELRS_PASSTHROUGH -> 420000 CRSF 'b','l' -> no_reset_passthrough flash @ 0x0000
    openedBauds.length = 0;
    writtenPayloads.length = 0;
    const port2 = createMockPort();
    let capturedResetMode = '';
    let capturedBaud = 0;

    await executeElrsPassthroughFlash({
      port: port2,
      elrsFirmware: new Uint8Array(1024).fill(0xaa),
      moduleName: 'RadioMaster XR1 Nano',
      bridgeOverride: async (req) => {
        capturedResetMode = req.resetMode ?? '';
        capturedBaud = req.baudRate;
        return { chipName: 'ESP32-C3 (RISC-V)' };
      },
    });

    assert.deepEqual(openedBauds, [115200, 420000]);
    assert.equal(capturedResetMode, 'no_reset_passthrough');
    assert.equal(capturedBaud, 420000);
    // Verify 6-byte CRSF ['b','l'] bootloader frame was sent at 420,000 baud
    const expectedBl = buildCrsfBootloaderFrame();
    assert.ok(
      writtenPayloads.some(
        (p) => p.length === 6 && p.every((b, idx) => b === expectedBl[idx])
      )
    );
  });

  // 11. Shareable URL Hash-Query Router & Refresh Persistence (#28, #30)
  await runTest('parsePortalHash & serializePortalHash round-trip Wizard/Advanced state across browser refreshes', () => {
    const rootParsed = parsePortalHash('', { navigatorLang: 'fr-FR' });
    assert.equal(rootParsed.view, 'showcase');
    assert.equal(rootParsed.configureMode, 'wizard');
    assert.equal(rootParsed.locale, 'fr');
    assert.equal(serializePortalHash(rootParsed), '#/');

    // Entering #/configure with no params defaults to Wizard Step 1 on R2Mote Lite 4MB with zero locked choices
    const bareCfg = parsePortalHash('#/configure', { navigatorLang: 'en-US' });
    assert.equal(bareCfg.view, 'configure');
    assert.equal(bareCfg.configureMode, 'wizard');
    assert.equal(bareCfg.wizardStep, 1);
    assert.equal(bareCfg.role, 'R2MOTE_LITE');
    assert.equal(bareCfg.flashMb, 4);
    assert.equal(bareCfg.hasExplicitQuerySelections, false);

    // Complex Wizard Step 3 state on RX 8MB with custom hardware options survives F5 round-trip
    const customHash =
      '#/configure?mode=wizard&step=3&role=rx&flash=8&txElrs=rp3_v2&rxElrs=rp1&txDisp=2&rxDisp=4&bat=lipo&pad=usb360&bus=uart&can=500&lang=fr';
    const parsed = parsePortalHash(customHash);
    assert.equal(parsed.view, 'configure');
    assert.equal(parsed.configureMode, 'wizard');
    assert.equal(parsed.wizardStep, 3);
    assert.equal(parsed.role, 'R2MOTE_RX');
    assert.equal(parsed.flashMb, 8);
    assert.equal(parsed.planner.liteElrs, 'radiomaster_rp3_v2');
    assert.equal(parsed.planner.rxElrs, 'radiomaster_rp1');
    assert.equal(parsed.planner.liteDisplay, 2);
    assert.equal(parsed.planner.rxDisplay, 4);
    assert.equal(parsed.planner.liteBattery, 'lipo_jst');
    assert.equal(parsed.planner.gamepad, 'usb_xbox360');
    assert.equal(parsed.planner.droidBus, 'framed_uart');
    assert.equal(parsed.planner.canKbps, 500);
    assert.equal(parsed.locale, 'fr');
    assert.equal(parsed.hasExplicitQuerySelections, true);

    const reserialized = serializePortalHash(parsed);
    const reparsed = parsePortalHash(reserialized);
    assert.deepEqual(reparsed, parsed);
  });

  // 12. Non-Blocking Hardware Planner, Tier Maturity Badges, & NVS Mapping (#29)
  await runTest('Hardware Planner generates Early Development vs Tier 2 BOMs and maps non-destructively to NVS', () => {
    assert.equal(HARDWARE_TRAP_WARNINGS.length, 5);

    const defPlan = createDefaultPlannerState();
    assert.equal(hasTier2HardwareSelection('R2MOTE_LITE', defPlan), false);
    assert.equal(hasTier2HardwareSelection('R2MOTE_RX', defPlan), false);

    const baseItems = buildTailoredShoppingList(defPlan);
    assert.ok(baseItems.every((i) => i.tier === 'early_dev'));
    assert.ok(baseItems.some((i) => i.id === 'lite_bat_18650'));
    assert.ok(!baseItems.some((i) => i.id === 'lite_bat_lipo'));
    assert.ok(!baseItems.some((i) => i.id === 'lite_usb_host'));

    // Selecting LiPo + USB Xbox 360 + PWM servos swaps battery and marks Tier 2 items accurately
    const tier2Plan = {
      ...defPlan,
      gamepad: 'usb_xbox360' as const,
      liteBattery: 'lipo_jst' as const,
      droidBus: 'pwm_servo' as const,
      liteDisplay: 2 as const,
      rxDisplay: 3 as const,
      canKbps: 500 as const,
    };
    assert.equal(hasTier2HardwareSelection('R2MOTE_LITE', tier2Plan), true);
    assert.equal(hasTier2HardwareSelection('R2MOTE_RX', tier2Plan), true);

    const t2Items = buildTailoredShoppingList(tier2Plan);
    assert.ok(!t2Items.some((i) => i.id === 'lite_bat_18650'));
    assert.ok(t2Items.some((i) => i.id === 'lite_bat_lipo'));
    assert.equal(t2Items.find((i) => i.id === 'lite_usb_host')?.tier, 'tier2_planned');
    assert.equal(t2Items.find((i) => i.id === 'rx_pwm_hdrs')?.tier, 'tier2_planned');
    assert.equal(t2Items.find((i) => i.id === 'lite_display')?.tier, 'early_dev');

    const csv = formatShoppingListCsv(t2Items, 'fr');
    assert.ok(csv.includes('Early Development (Tier 1)'));
    assert.ok(csv.includes('PCB Footprint Ready - Tier 2 Firmware Planned'));

    // Mapped NVS config must pass strict C++ parity validation and synthesize valid 20 KB nvs.bin
    const mappedRx = applyPlannerToNvsConfig(createDefaultConfig('R2MOTE_RX'), 'R2MOTE_RX', tier2Plan);
    assert.equal(mappedRx.disp_type, 3);
    assert.equal(mappedRx.can_kbps, 500);
    assert.equal(mappedRx.pwm_en_mask, 0x0f);
    assert.equal(validateConfig(mappedRx).ok, true);
    assert.equal(synthesizeNvsPartition(mappedRx).length, 20480);
  });

  // 13. Bilingual FR/EN Detection & All 5 Wizard Steps SSR Render (#28, #30)
  await runTest('Locale detection & all 5 Guided Wizard steps render cleanly in FR and EN', () => {
    assert.equal(detectInitialLocale({ navigatorLang: 'fr-FR' }), 'fr');
    assert.equal(detectInitialLocale({ navigatorLang: 'en-GB' }), 'en');
    assert.equal(detectInitialLocale({ storedLang: 'en', navigatorLang: 'fr-FR' }), 'en');
    assert.equal(detectInitialLocale({ urlLang: 'fr', storedLang: 'en', navigatorLang: 'en-US' }), 'fr');

    for (const lang of ['fr', 'en'] as const) {
      assert.ok(TRANSLATIONS[lang].hero.configureBtn.length > 0);
      for (const step of [1, 2, 3, 4, 5] as const) {
        const html = renderToStaticMarkup(
          React.createElement(App, {
            initialHash: `#/configure?mode=wizard&step=${step}&role=lite&lang=${lang}`,
            initialLocale: lang,
          })
        );
        const stepKey = `step${step}Title` as
          | 'step1Title'
          | 'step2Title'
          | 'step3Title'
          | 'step4Title'
          | 'step5Title';
        const expectedTitleHtml = TRANSLATIONS[lang].wizard[stepKey].replace(/&/g, '&amp;');
        assert.ok(html.includes(expectedTitleHtml));
      }
    }
  });

  console.log(`\nSummary: ${passed} passed, ${failed} failed.`);
  if (failed > 0) {
    process.exit(1);
  }
}

main();
