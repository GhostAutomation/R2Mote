// Pure TypeScript ESP-IDF NVS v2 (version = 0xFE) 20,480-Byte Partition Synthesizer & Parser
// Grounded in ESP-IDF components/nvs_flash/src/{nvs_types.hpp,nvs_types.cpp,nvs_page.cpp},
// esp-idf-nvs-partition-gen, and firmware/docs/protocol-and-nvs.md.

import { espRomCrc32Le } from './crc';
import {
  formatMacColonHex,
  MAX_NVS_KEY_LEN,
  NVS_NAMESPACE,
  NVS_PARTITION_SIZE_BYTES,
  parseMacColonHex,
  type R2MoteConfig,
  validateConfig,
} from '../types/r2mote';

export const NVS_PAGE_SIZE = 4096;
export const NVS_TOTAL_PAGES = 5; // 5 x 4,096 B = 20,480 B (0x5000)
export const NVS_HEADER_OFFSET = 0x000;
export const NVS_HEADER_SIZE = 32;
export const NVS_BITMAP_OFFSET = 0x020;
export const NVS_BITMAP_SIZE = 32;
export const NVS_FIRST_ENTRY_OFFSET = 0x040;
export const NVS_ENTRY_SIZE = 32;
export const NVS_ENTRIES_PER_PAGE = 126;
export const NVS_VERSION_V2 = 0xfe; // Multipage BLOB_DATA + BLOB_IDX format
export const NVS_CHUNK_ANY = 0xff;
export const NVS_VER_0_OFFSET = 0x00;

export const NVS_PAGE_STATE = {
  EMPTY: 0xffffffff,
  ACTIVE: 0xfffffffe,
  FULL: 0xfffffffc,
  FREEING: 0xfffffff8,
  CORRUPT: 0xfffffff0,
} as const;

export const NVS_ENTRY_STATE = {
  EMPTY: 0b11,
  WRITTEN: 0b10,
  ERASED: 0b00,
} as const;

export const NVS_ITEM_TYPE = {
  U8: 0x01,
  I8: 0x11,
  U16: 0x02,
  I16: 0x12,
  U32: 0x04,
  I32: 0x14,
  SZ: 0x21,
  BLOB_V1: 0x41,
  BLOB_DATA: 0x42,
  BLOB_IDX: 0x48,
} as const;

const utf8Encoder = new TextEncoder();
const utf8Decoder = new TextDecoder('utf-8', { fatal: false });

const U8_CONFIG_KEYS = [
  'disp_type',
  'disp_rot',
  'disp_bright',
  'osd_cycle_s',
  'telem_ratio',
  'deadzone_pct',
  'axis_inv_mask',
  'lock_enabled',
  'rumble_en',
  'rmb_ready',
  'rmb_failsafe',
  'rmb_droid_alm',
  'rmb_op_bat',
  'rmb_notify',
  'can_rate_hz',
  'serial_mode',
  'pwm_en_mask',
  'wifi_mode',
] as const;

const U16_CONFIG_KEYS = [
  'schema_ver',
  'disp_sleep_s',
  'tx_pwr_mw',
  'can_kbps',
  'fs_timeout_ms',
] as const;

const SZ_CONFIG_KEYS = ['wifi_ssid', 'wifi_pass'] as const;

const U8_KEY_SET = new Set<string>(U8_CONFIG_KEYS);
const U16_KEY_SET = new Set<string>(U16_CONFIG_KEYS);
const SZ_KEY_SET = new Set<string>(SZ_CONFIG_KEYS);

/**
 * Computes ESP-IDF Item header CRC32 over `[nsIndex, datatype, span, chunkIndex, key[16], data[8]]`
 * (28 bytes total, skipping bytes `4..7` where `crc32` itself resides).
 */
export function computeItemHeaderCrc32(entryHeader32: Uint8Array): number {
  const scratch = new Uint8Array(28);
  scratch.set(entryHeader32.subarray(0, 4), 0);
  scratch.set(entryHeader32.subarray(8, 32), 4);
  return espRomCrc32Le(0xffffffff, scratch);
}

/**
 * Computes ESP-IDF Page header CRC32 over bytes `[4..27]` (`seq_no`, `version`, `unused[19]`).
 */
export function computePageHeaderCrc32(pageBuf: Uint8Array): number {
  return espRomCrc32Le(0xffffffff, pageBuf.subarray(4, 28));
}

export function getEntryBitmapState(pageBuf: Uint8Array, entryIndex: number): number {
  if (entryIndex < 0 || entryIndex >= NVS_ENTRIES_PER_PAGE) {
    throw new RangeError(`NVS entry index out of bounds: ${entryIndex}`);
  }
  const byteOffset = NVS_BITMAP_OFFSET + (entryIndex >> 2);
  const shift = (entryIndex & 0x03) * 2;
  return (pageBuf[byteOffset] >>> shift) & 0x03;
}

function setEntryBitmapRangeState(
  pageBuf: Uint8Array,
  startEntry: number,
  span: number,
  state: number
): void {
  if (startEntry < 0 || span < 1 || startEntry + span > NVS_ENTRIES_PER_PAGE) {
    throw new RangeError(
      `NVS entry span overflow: start=${startEntry}, span=${span}, max=${NVS_ENTRIES_PER_PAGE}`
    );
  }
  for (let idx = startEntry; idx < startEntry + span; idx++) {
    const byteOffset = NVS_BITMAP_OFFSET + (idx >> 2);
    const shift = (idx & 0x03) * 2;
    pageBuf[byteOffset] = (pageBuf[byteOffset] & ~(0x03 << shift)) | ((state & 0x03) << shift);
  }
}

function encodeKey16(key: string): Uint8Array {
  const bytes = utf8Encoder.encode(key);
  if (bytes.length === 0 || bytes.length > MAX_NVS_KEY_LEN) {
    throw new Error(`Invalid NVS key "${key}": length ${bytes.length} must be 1..15 bytes`);
  }
  const out = new Uint8Array(16); // Zero-padded per ESP-IDF Item::key[16]
  out.set(bytes, 0);
  return out;
}

function decodeKey16(keySlice: Uint8Array): string {
  let end = keySlice.indexOf(0x00);
  if (end === -1) end = keySlice.length;
  return utf8Decoder.decode(keySlice.subarray(0, end));
}

class NvsPageWriter {
  readonly page: Uint8Array;
  private nextEntry = 0;

  constructor(seqNo = 0) {
    this.page = new Uint8Array(NVS_PAGE_SIZE);
    this.page.fill(0xff);

    const dv = new DataView(this.page.buffer, this.page.byteOffset, this.page.byteLength);
    dv.setUint32(0, NVS_PAGE_STATE.ACTIVE, true);
    dv.setUint32(4, seqNo >>> 0, true);
    this.page[8] = NVS_VERSION_V2;
    // Bytes 9..27 stay 0xFF
    const hdrCrc = computePageHeaderCrc32(this.page);
    dv.setUint32(28, hdrCrc, true);
  }

  get entriesUsed(): number {
    return this.nextEntry;
  }

  private allocateSlots(span: number): number {
    if (this.nextEntry + span > NVS_ENTRIES_PER_PAGE) {
      throw new Error(
        `NVS page capacity exceeded (${this.nextEntry + span} > ${NVS_ENTRIES_PER_PAGE})`
      );
    }
    const start = this.nextEntry;
    setEntryBitmapRangeState(this.page, start, span, NVS_ENTRY_STATE.WRITTEN);
    this.nextEntry += span;
    return start;
  }

  private writeHeaderSlot(
    slotIdx: number,
    nsIndex: number,
    datatype: number,
    span: number,
    chunkIndex: number,
    key: string,
    data8: Uint8Array
  ): void {
    const offset = NVS_FIRST_ENTRY_OFFSET + slotIdx * NVS_ENTRY_SIZE;
    const hdr = this.page.subarray(offset, offset + NVS_ENTRY_SIZE);
    hdr.fill(0xff);
    hdr[0] = nsIndex & 0xff;
    hdr[1] = datatype & 0xff;
    hdr[2] = span & 0xff;
    hdr[3] = chunkIndex & 0xff;
    hdr.set(encodeKey16(key), 8);
    hdr.set(data8, 24);

    const crc = computeItemHeaderCrc32(hdr);
    const dv = new DataView(hdr.buffer, hdr.byteOffset, hdr.byteLength);
    dv.setUint32(4, crc, true);
  }

  writeNamespace(namespaceName: string, assignedId: number): void {
    const slot = this.allocateSlots(1);
    const data8 = new Uint8Array(8);
    data8.fill(0xff);
    data8[0] = assignedId & 0xff;
    this.writeHeaderSlot(slot, 0, NVS_ITEM_TYPE.U8, 1, NVS_CHUNK_ANY, namespaceName, data8);
  }

  writeU8(nsIndex: number, key: string, value: number): void {
    const slot = this.allocateSlots(1);
    const data8 = new Uint8Array(8);
    data8.fill(0xff);
    data8[0] = value & 0xff;
    this.writeHeaderSlot(slot, nsIndex, NVS_ITEM_TYPE.U8, 1, NVS_CHUNK_ANY, key, data8);
  }

  writeU16(nsIndex: number, key: string, value: number): void {
    const slot = this.allocateSlots(1);
    const data8 = new Uint8Array(8);
    data8.fill(0xff);
    const dv = new DataView(data8.buffer);
    dv.setUint16(0, value & 0xffff, true);
    this.writeHeaderSlot(slot, nsIndex, NVS_ITEM_TYPE.U16, 1, NVS_CHUNK_ANY, key, data8);
  }

  writeString(nsIndex: number, key: string, value: string): void {
    const strBytes = utf8Encoder.encode(value);
    const payload = new Uint8Array(strBytes.length + 1); // NUL-terminated
    payload.set(strBytes, 0);
    payload[strBytes.length] = 0x00;

    const dataSlots = Math.ceil(payload.length / NVS_ENTRY_SIZE);
    const span = 1 + dataSlots;
    const slot = this.allocateSlots(span);

    const data8 = new Uint8Array(8);
    data8.fill(0xff);
    const dv = new DataView(data8.buffer);
    dv.setUint16(0, payload.length, true); // varLength.dataSize
    dv.setUint16(2, 0xffff, true);         // varLength.reserved
    dv.setUint32(4, espRomCrc32Le(0xffffffff, payload), true); // varLength.dataCrc32

    this.writeHeaderSlot(slot, nsIndex, NVS_ITEM_TYPE.SZ, span, NVS_CHUNK_ANY, key, data8);

    const payloadOffset = NVS_FIRST_ENTRY_OFFSET + (slot + 1) * NVS_ENTRY_SIZE;
    this.page.set(payload, payloadOffset); // Remaining bytes in final 32B slot stay 0xFF
  }

  writeBlobV2(nsIndex: number, key: string, rawBytes: Uint8Array): void {
    // Single-chunk multipage NVS v2 representation:
    // 1. BLOB_DATA (0x42, chunkIndex = 0, span = 1 + ceil(len / 32))
    // 2. BLOB_IDX  (0x48, chunkIndex = 0xFF, span = 1, dataSize, chunkCount = 1, chunkStart = 0)
    const dataSlots = Math.max(1, Math.ceil(rawBytes.length / NVS_ENTRY_SIZE));
    const dataSpan = 1 + dataSlots;
    const dataSlotIdx = this.allocateSlots(dataSpan);

    const chunkHdrData = new Uint8Array(8);
    chunkHdrData.fill(0xff);
    const chunkDv = new DataView(chunkHdrData.buffer);
    chunkDv.setUint16(0, rawBytes.length, true); // varLength.dataSize
    chunkDv.setUint16(2, 0xffff, true);          // varLength.reserved
    chunkDv.setUint32(4, espRomCrc32Le(0xffffffff, rawBytes), true); // varLength.dataCrc32

    this.writeHeaderSlot(
      dataSlotIdx,
      nsIndex,
      NVS_ITEM_TYPE.BLOB_DATA,
      dataSpan,
      NVS_VER_0_OFFSET, // chunkIndex = 0
      key,
      chunkHdrData
    );

    if (rawBytes.length > 0) {
      const payloadOffset = NVS_FIRST_ENTRY_OFFSET + (dataSlotIdx + 1) * NVS_ENTRY_SIZE;
      this.page.set(rawBytes, payloadOffset);
    }

    // Emit BLOB_IDX (0x48)
    const idxSlot = this.allocateSlots(1);
    const idxData = new Uint8Array(8);
    idxData.fill(0xff);
    const idxDv = new DataView(idxData.buffer);
    idxDv.setUint32(0, rawBytes.length >>> 0, true); // blobIndex.dataSize
    idxData[4] = 1;                                  // blobIndex.chunkCount = 1
    idxData[5] = NVS_VER_0_OFFSET;                   // blobIndex.chunkStart = 0
    idxDv.setUint16(6, 0xffff, true);                // blobIndex.reserved = 0xFFFF

    this.writeHeaderSlot(idxSlot, nsIndex, NVS_ITEM_TYPE.BLOB_IDX, 1, NVS_CHUNK_ANY, key, idxData);
  }
}

/**
 * Synthesizes a byte-exact `20,480`-byte (`0x5000` = `5 × 4,096 B`) ESP-IDF NVS v2 (`0xFE`)
 * partition containing the `"r2mote"` namespace and all 26 configuration keys.
 */
export function synthesizeNvsPartition(config: R2MoteConfig): Uint8Array {
  const vr = validateConfig(config);
  if (!vr.ok) {
    throw new Error(
      `Invalid R2MoteConfig on field "${vr.field ?? 'unknown'}": ${vr.detail ?? 'validation error'}`
    );
  }

  const macBytes = parseMacColonHex(config.paired_mac);
  if (!macBytes) {
    throw new Error(`Invalid paired_mac "${config.paired_mac}"`);
  }

  const partition = new Uint8Array(NVS_PARTITION_SIZE_BYTES);
  partition.fill(0xff); // Pages 1..3 (EMPTY) + Page 4 (spare swap page) remain 0xFF

  const writer = new NvsPageWriter(0);
  const nsId = 1;

  // Entry 0: register namespace "r2mote" -> ID 1
  writer.writeNamespace(NVS_NAMESPACE, nsId);

  // Exact key sequence matching firmware/src/hal/hal_nvs.cpp writeAllKeys()
  writer.writeU16(nsId, 'schema_ver', config.schema_ver);
  writer.writeU8(nsId, 'disp_type', config.disp_type);
  writer.writeU8(nsId, 'disp_rot', config.disp_rot);
  writer.writeU8(nsId, 'disp_bright', config.disp_bright);
  writer.writeU16(nsId, 'disp_sleep_s', config.disp_sleep_s);
  writer.writeU8(nsId, 'osd_cycle_s', config.osd_cycle_s);
  writer.writeU8(nsId, 'telem_ratio', config.telem_ratio);
  writer.writeU16(nsId, 'tx_pwr_mw', config.tx_pwr_mw);
  writer.writeU8(nsId, 'deadzone_pct', config.deadzone_pct);
  writer.writeU8(nsId, 'axis_inv_mask', config.axis_inv_mask);
  writer.writeU8(nsId, 'lock_enabled', config.lock_enabled);
  writer.writeBlobV2(nsId, 'paired_mac', macBytes);
  writer.writeU8(nsId, 'rumble_en', config.rumble_en);
  writer.writeU8(nsId, 'rmb_ready', config.rmb_ready);
  writer.writeU8(nsId, 'rmb_failsafe', config.rmb_failsafe);
  writer.writeU8(nsId, 'rmb_droid_alm', config.rmb_droid_alm);
  writer.writeU8(nsId, 'rmb_op_bat', config.rmb_op_bat);
  writer.writeU8(nsId, 'rmb_notify', config.rmb_notify);
  writer.writeU16(nsId, 'can_kbps', config.can_kbps);
  writer.writeU8(nsId, 'can_rate_hz', config.can_rate_hz);
  writer.writeU16(nsId, 'fs_timeout_ms', config.fs_timeout_ms);
  writer.writeU8(nsId, 'serial_mode', config.serial_mode);
  writer.writeU8(nsId, 'pwm_en_mask', config.pwm_en_mask);
  writer.writeU8(nsId, 'wifi_mode', config.wifi_mode);
  writer.writeString(nsId, 'wifi_ssid', config.wifi_ssid);
  writer.writeString(nsId, 'wifi_pass', config.wifi_pass);

  partition.set(writer.page, 0);
  return partition;
}

export interface NvsDiagnosticEntry {
  pageIndex: number;
  slotIndex: number;
  nsIndex: number;
  datatype: number;
  span: number;
  chunkIndex: number;
  key: string;
  crcValid: boolean;
  dataCrcValid: boolean;
}

export interface NvsInspectionSummary {
  totalBytes: number;
  pageCount: number;
  activePageCount: number;
  emptyPageCount: number;
  sparePageAllFf: boolean;
  page0HeaderCrcValid: boolean;
  page0Version: number;
  writtenSlotCount: number;
  entries: NvsDiagnosticEntry[];
  anomalies: string[];
}

interface BlobChunkRecord {
  chunkIndex: number;
  data: Uint8Array;
}

interface BlobIndexRecord {
  dataSize: number;
  chunkCount: number;
  chunkStart: number;
}

/**
 * Parses an ESP-IDF NVS v2 partition binary (`20,480` B or any multiple of `4,096` B)
 * back into `Partial<R2MoteConfig>`, verifying page header CRC32, item header CRC32,
 * string/blob payload CRC32, and reassembling `BLOB_DATA` (`0x42`) + `BLOB_IDX` (`0x48`).
 */
export function parseNvsPartition(buf: Uint8Array): Partial<R2MoteConfig> {
  if (buf.length < NVS_PAGE_SIZE || buf.length % NVS_PAGE_SIZE !== 0) {
    throw new Error(
      `Invalid NVS binary size ${buf.length} bytes (must be a positive multiple of 4,096)`
    );
  }

  const pageCount = buf.length / NVS_PAGE_SIZE;
  const usablePages: { pageIndex: number; seqNo: number; page: Uint8Array }[] = [];

  for (let p = 0; p < pageCount; p++) {
    const page = buf.subarray(p * NVS_PAGE_SIZE, (p + 1) * NVS_PAGE_SIZE);
    const dv = new DataView(page.buffer, page.byteOffset, page.byteLength);
    const state = dv.getUint32(0, true);
    if (state !== NVS_PAGE_STATE.ACTIVE && state !== NVS_PAGE_STATE.FULL) {
      continue;
    }
    const seqNo = dv.getUint32(4, true);
    const version = page[8];
    const storedCrc = dv.getUint32(28, true);
    const expectedCrc = computePageHeaderCrc32(page);
    if (storedCrc !== expectedCrc) {
      throw new Error(
        `NVS page ${p} header CRC32 mismatch: expected 0x${expectedCrc
          .toString(16)
          .toUpperCase()}, got 0x${storedCrc.toString(16).toUpperCase()}`
      );
    }
    if (version !== NVS_VERSION_V2) {
      throw new Error(`Unsupported NVS page version 0x${version.toString(16)} on page ${p}`);
    }
    usablePages.push({ pageIndex: p, seqNo, page });
  }

  // Sort ascending by sequence number so newer writes override older ones
  usablePages.sort((a, b) => a.seqNo - b.seqNo);

  const namespaces = new Map<string, number>();
  const rawValues = new Map<string, number | string | Uint8Array>();
  const blobChunks = new Map<string, Map<number, BlobChunkRecord>>();
  const blobIndices = new Map<string, BlobIndexRecord>();

  // Pass 1: discover namespaces across active/full pages
  for (const { page } of usablePages) {
    let slot = 0;
    while (slot < NVS_ENTRIES_PER_PAGE) {
      const bmState = getEntryBitmapState(page, slot);
      if (bmState !== NVS_ENTRY_STATE.WRITTEN) {
        slot++;
        continue;
      }
      const off = NVS_FIRST_ENTRY_OFFSET + slot * NVS_ENTRY_SIZE;
      const hdr = page.subarray(off, off + NVS_ENTRY_SIZE);
      const dv = new DataView(hdr.buffer, hdr.byteOffset, hdr.byteLength);
      const nsIndex = hdr[0];
      const datatype = hdr[1];
      const span = hdr[2];
      const storedCrc = dv.getUint32(4, true);
      if (span < 1 || slot + span > NVS_ENTRIES_PER_PAGE || storedCrc !== computeItemHeaderCrc32(hdr)) {
        slot++;
        continue;
      }
      if (nsIndex === 0 && datatype === NVS_ITEM_TYPE.U8 && span === 1) {
        const nsName = decodeKey16(hdr.subarray(8, 24));
        namespaces.set(nsName, hdr[24]);
      }
      slot += span;
    }
  }

  const r2moteNsId = namespaces.get(NVS_NAMESPACE);
  if (r2moteNsId === undefined) {
    return {};
  }

  // Pass 2: decode all written items belonging to namespace "r2mote"
  for (const { page } of usablePages) {
    let slot = 0;
    while (slot < NVS_ENTRIES_PER_PAGE) {
      const bmState = getEntryBitmapState(page, slot);
      if (bmState !== NVS_ENTRY_STATE.WRITTEN) {
        slot++;
        continue;
      }
      const off = NVS_FIRST_ENTRY_OFFSET + slot * NVS_ENTRY_SIZE;
      const hdr = page.subarray(off, off + NVS_ENTRY_SIZE);
      const dv = new DataView(hdr.buffer, hdr.byteOffset, hdr.byteLength);
      const nsIndex = hdr[0];
      const datatype = hdr[1];
      const span = hdr[2];
      const chunkIndex = hdr[3];
      const storedCrc = dv.getUint32(4, true);

      if (span < 1 || slot + span > NVS_ENTRIES_PER_PAGE || storedCrc !== computeItemHeaderCrc32(hdr)) {
        slot++;
        continue;
      }

      // Verify all spanned slots are also marked WRITTEN in bitmap
      let allWritten = true;
      for (let s = 1; s < span; s++) {
        if (getEntryBitmapState(page, slot + s) !== NVS_ENTRY_STATE.WRITTEN) {
          allWritten = false;
          break;
        }
      }
      if (!allWritten) {
        slot++;
        continue;
      }

      if (nsIndex === r2moteNsId) {
        const key = decodeKey16(hdr.subarray(8, 24));
        if (datatype === NVS_ITEM_TYPE.U8 && span === 1) {
          rawValues.set(key, hdr[24]);
        } else if (datatype === NVS_ITEM_TYPE.U16 && span === 1) {
          rawValues.set(key, dv.getUint16(24, true));
        } else if (datatype === NVS_ITEM_TYPE.SZ && span >= 2) {
          const dataSize = dv.getUint16(24, true);
          const expectedDataCrc = dv.getUint32(28, true);
          const maxCapacity = (span - 1) * NVS_ENTRY_SIZE;
          if (dataSize >= 1 && dataSize <= maxCapacity) {
            const payloadStart = NVS_FIRST_ENTRY_OFFSET + (slot + 1) * NVS_ENTRY_SIZE;
            const payload = page.subarray(payloadStart, payloadStart + dataSize);
            if (espRomCrc32Le(0xffffffff, payload) === expectedDataCrc) {
              const nulIdx = payload.indexOf(0x00);
              const textSlice = nulIdx >= 0 ? payload.subarray(0, nulIdx) : payload;
              rawValues.set(key, utf8Decoder.decode(textSlice));
            }
          }
        } else if (datatype === NVS_ITEM_TYPE.BLOB_V1 && span >= 2) {
          const dataSize = dv.getUint16(24, true);
          const expectedDataCrc = dv.getUint32(28, true);
          const maxCapacity = (span - 1) * NVS_ENTRY_SIZE;
          if (dataSize <= maxCapacity) {
            const payloadStart = NVS_FIRST_ENTRY_OFFSET + (slot + 1) * NVS_ENTRY_SIZE;
            const payload = page.subarray(payloadStart, payloadStart + dataSize);
            if (espRomCrc32Le(0xffffffff, payload) === expectedDataCrc) {
              rawValues.set(key, new Uint8Array(payload));
            }
          }
        } else if (datatype === NVS_ITEM_TYPE.BLOB_DATA && span >= 2) {
          const dataSize = dv.getUint16(24, true);
          const expectedDataCrc = dv.getUint32(28, true);
          const maxCapacity = (span - 1) * NVS_ENTRY_SIZE;
          if (dataSize <= maxCapacity) {
            const payloadStart = NVS_FIRST_ENTRY_OFFSET + (slot + 1) * NVS_ENTRY_SIZE;
            const payload = page.subarray(payloadStart, payloadStart + dataSize);
            if (espRomCrc32Le(0xffffffff, payload) === expectedDataCrc) {
              let byChunk = blobChunks.get(key);
              if (!byChunk) {
                byChunk = new Map();
                blobChunks.set(key, byChunk);
              }
              byChunk.set(chunkIndex, { chunkIndex, data: new Uint8Array(payload) });
            }
          }
        } else if (datatype === NVS_ITEM_TYPE.BLOB_IDX && span === 1) {
          const dataSize = dv.getUint32(24, true);
          const chunkCount = hdr[28];
          const chunkStart = hdr[29];
          blobIndices.set(key, { dataSize, chunkCount, chunkStart });
        }
      }

      slot += span;
    }
  }

  // Reassemble NVS v2 multipage blobs
  for (const [key, idxInfo] of blobIndices.entries()) {
    const byChunk = blobChunks.get(key);
    if (!byChunk) continue;
    const chunks: Uint8Array[] = [];
    let totalLen = 0;
    let complete = true;
    for (let c = 0; c < idxInfo.chunkCount; c++) {
      const rec = byChunk.get(idxInfo.chunkStart + c);
      if (!rec) {
        complete = false;
        break;
      }
      chunks.push(rec.data);
      totalLen += rec.data.length;
    }
    if (complete && totalLen === idxInfo.dataSize) {
      const merged = new Uint8Array(totalLen);
      let pos = 0;
      for (const ch of chunks) {
        merged.set(ch, pos);
        pos += ch.length;
      }
      rawValues.set(key, merged);
    }
  }

  const parsed: Partial<R2MoteConfig> = {};
  for (const [key, val] of rawValues.entries()) {
    if (U8_KEY_SET.has(key) && typeof val === 'number') {
      (parsed as Record<string, unknown>)[key] = val & 0xff;
    } else if (U16_KEY_SET.has(key) && typeof val === 'number') {
      (parsed as Record<string, unknown>)[key] = val & 0xffff;
    } else if (SZ_KEY_SET.has(key) && typeof val === 'string') {
      (parsed as Record<string, unknown>)[key] = val;
    } else if (key === 'paired_mac' && val instanceof Uint8Array && val.length === 6) {
      parsed.paired_mac = formatMacColonHex(val);
    }
  }

  return parsed;
}

/**
 * Detailed structural inspector used by unit tests and advanced binary diagnostics.
 */
export function inspectNvsPartition(buf: Uint8Array): NvsInspectionSummary {
  const anomalies: string[] = [];
  const entries: NvsDiagnosticEntry[] = [];

  if (buf.length % NVS_PAGE_SIZE !== 0 || buf.length === 0) {
    return {
      totalBytes: buf.length,
      pageCount: 0,
      activePageCount: 0,
      emptyPageCount: 0,
      sparePageAllFf: false,
      page0HeaderCrcValid: false,
      page0Version: 0,
      writtenSlotCount: 0,
      entries,
      anomalies: [`Buffer length ${buf.length} is not a multiple of 4096`],
    };
  }

  const pageCount = buf.length / NVS_PAGE_SIZE;
  let activePageCount = 0;
  let emptyPageCount = 0;
  let writtenSlotCount = 0;

  const page0 = buf.subarray(0, NVS_PAGE_SIZE);
  const p0Dv = new DataView(page0.buffer, page0.byteOffset, page0.byteLength);
  const page0HeaderCrcValid = p0Dv.getUint32(28, true) === computePageHeaderCrc32(page0);
  const page0Version = page0[8];

  const lastPage = buf.subarray((pageCount - 1) * NVS_PAGE_SIZE, pageCount * NVS_PAGE_SIZE);
  const sparePageAllFf = lastPage.every((b) => b === 0xff);

  for (let p = 0; p < pageCount; p++) {
    const page = buf.subarray(p * NVS_PAGE_SIZE, (p + 1) * NVS_PAGE_SIZE);
    const dv = new DataView(page.buffer, page.byteOffset, page.byteLength);
    const state = dv.getUint32(0, true);
    if (state === NVS_PAGE_STATE.EMPTY) {
      emptyPageCount++;
      if (!page.every((b) => b === 0xff)) {
        anomalies.push(`Page ${p} has EMPTY header state but non-0xFF payload bytes`);
      }
      continue;
    }
    if (state === NVS_PAGE_STATE.ACTIVE || state === NVS_PAGE_STATE.FULL) {
      activePageCount++;
    }

    for (let i = 0; i < NVS_ENTRIES_PER_PAGE; i++) {
      if (getEntryBitmapState(page, i) === NVS_ENTRY_STATE.WRITTEN) {
        writtenSlotCount++;
      }
    }

    let slot = 0;
    while (slot < NVS_ENTRIES_PER_PAGE) {
      if (getEntryBitmapState(page, slot) !== NVS_ENTRY_STATE.WRITTEN) {
        slot++;
        continue;
      }
      const off = NVS_FIRST_ENTRY_OFFSET + slot * NVS_ENTRY_SIZE;
      const hdr = page.subarray(off, off + NVS_ENTRY_SIZE);
      const hDv = new DataView(hdr.buffer, hdr.byteOffset, hdr.byteLength);
      const nsIndex = hdr[0];
      const datatype = hdr[1];
      const span = Math.max(1, hdr[2]);
      const chunkIndex = hdr[3];
      const crcValid = hDv.getUint32(4, true) === computeItemHeaderCrc32(hdr);
      const key = decodeKey16(hdr.subarray(8, 24));

      let dataCrcValid = true;
      if ((datatype === NVS_ITEM_TYPE.SZ || datatype === NVS_ITEM_TYPE.BLOB_DATA) && span >= 2) {
        const dataSize = hDv.getUint16(24, true);
        const expectedDataCrc = hDv.getUint32(28, true);
        const pStart = NVS_FIRST_ENTRY_OFFSET + (slot + 1) * NVS_ENTRY_SIZE;
        const payload = page.subarray(pStart, pStart + dataSize);
        dataCrcValid = espRomCrc32Le(0xffffffff, payload) === expectedDataCrc;
      }

      if (!crcValid) anomalies.push(`Page ${p} slot ${slot} ("${key}") header CRC mismatch`);
      if (!dataCrcValid) anomalies.push(`Page ${p} slot ${slot} ("${key}") payload CRC mismatch`);

      entries.push({
        pageIndex: p,
        slotIndex: slot,
        nsIndex,
        datatype,
        span,
        chunkIndex,
        key,
        crcValid,
        dataCrcValid,
      });

      slot += span;
    }
  }

  return {
    totalBytes: buf.length,
    pageCount,
    activePageCount,
    emptyPageCount,
    sparePageAllFf,
    page0HeaderCrcValid,
    page0Version,
    writtenSlotCount,
    entries,
    anomalies,
  };
}
