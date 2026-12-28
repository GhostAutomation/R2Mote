// Byte-exact CRC & Digest Primitives for R2Mote Web Flasher
// Mirrors firmware/src/core/r2mote_crsf_frames.cpp and ESP-IDF esp_rom_crc32_le()

const utf8Encoder = new TextEncoder();

function computeCrc8Poly(data: Uint8Array, poly: number): number {
  let crc = 0;
  for (let i = 0; i < data.length; i++) {
    crc ^= data[i];
    for (let bit = 0; bit < 8; bit++) {
      if ((crc & 0x80) !== 0) {
        crc = ((crc << 1) ^ poly) & 0xff;
      } else {
        crc = (crc << 1) & 0xff;
      }
    }
  }
  return crc & 0xff;
}

/**
 * CRC-8/DVB-S2 (poly = 0xD5, init = 0x00), used by CRSF and R2MOTE:<json>@<XX> WebSerial framing.
 */
export function crc8DvbS2(data: Uint8Array | string): number {
  const bytes = typeof data === 'string' ? utf8Encoder.encode(data) : data;
  return computeCrc8Poly(bytes, 0xd5);
}

/**
 * Extended CRSF Command CRC-8 (poly = 0xBA, init = 0x00), used inside CRSF_FRAMETYPE_COMMAND (0x32).
 */
export function crc8CrsfCommand(data: Uint8Array): number {
  return computeCrc8Poly(data, 0xba);
}

// Precomputed reflected IEEE 802.3 CRC32 table (0xEDB88320)
const CRC32_LE_TABLE = (() => {
  const table = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) {
      c = (c & 1) !== 0 ? (0xedb88320 ^ (c >>> 1)) >>> 0 : c >>> 1;
    }
    table[i] = c >>> 0;
  }
  return table;
})();

/**
 * Exact mirror of ESP32 ROM `esp_rom_crc32_le(uint32_t crc, const uint8_t *buf, uint32_t len)`
 * and Python `zlib.crc32(buf, crc) & 0xFFFFFFFF` used by ESP-IDF NVS v2 (`crc = 0xFFFFFFFF`).
 *
 * IMPORTANT: `esp_rom_crc32_le` performs `crc = ~crc` on entry and `return ~crc` on exit.
 * Therefore `espRomCrc32Le(0xFFFFFFFF, data)` initializes its internal state to `~0xFFFFFFFF = 0`
 * and returns `~state >>> 0`, matching `nvs_types.cpp`, `nvs_page.cpp`, and `nvs_partition_gen.py`.
 */
export function espRomCrc32Le(initCrc: number, data: Uint8Array): number {
  let crc = (~initCrc) >>> 0;
  for (let i = 0; i < data.length; i++) {
    crc = (CRC32_LE_TABLE[(crc ^ data[i]) & 0xff] ^ (crc >>> 8)) >>> 0;
  }
  return (~crc) >>> 0;
}

/**
 * Standard IEEE 802.3 CRC32 (equivalent to `esp_rom_crc32_le(0, data)` / `zlib.crc32(data, 0)`).
 */
export function ieeeCrc32(data: Uint8Array): number {
  return espRomCrc32Le(0x00000000, data);
}

// ---------------------------------------------------------------------------
// Stock ExpressLRS v4 CRSF Frame Builders (exact mirror of r2mote_crsf_frames.cpp)
// ---------------------------------------------------------------------------

/**
 * Standard 9-byte CRSF COMMAND (0x32) -> SUBCMD_RX (0x10) -> SUBCMD_RX_BIND (0x01)
 */
export function buildCrsfRxBindFrame(destAddr = 0xec): Uint8Array {
  const out = new Uint8Array(9);
  out[0] = destAddr & 0xff;
  out[1] = 0x07;
  out[2] = 0x32; // CRSF_FRAMETYPE_COMMAND
  out[3] = destAddr & 0xff;
  out[4] = 0xea; // CRSF_ADDRESS_RADIO_TRANSMITTER
  out[5] = 0x10; // CRSF_COMMAND_SUBCMD_RX
  out[6] = 0x01; // CRSF_COMMAND_SUBCMD_RX_BIND
  out[7] = crc8CrsfCommand(out.subarray(2, 7));
  out[8] = crc8DvbS2(out.subarray(2, 8));
  return out;
}

/**
 * Extended 8-byte CRSF PARAMETER_WRITE (0x2D) to 0xEE (CRSF_ADDRESS_CRSF_TRANSMITTER)
 * Triggers Stock ExpressLRS v4 Internal RX_AS_TX Wi-Fi update portal (ADR 0003).
 */
export function buildCrsfElrsTxWifiFrame(wifiParamNum = 0x0e, actionVal = 0x00): Uint8Array {
  const out = new Uint8Array(8);
  out[0] = 0xee;
  out[1] = 0x06;
  out[2] = 0x2d; // CRSF_FRAMETYPE_PARAMETER_WRITE
  out[3] = 0xee; // CRSF_ADDRESS_CRSF_TRANSMITTER
  out[4] = 0xea; // CRSF_ADDRESS_RADIO_TRANSMITTER
  out[5] = wifiParamNum & 0xff;
  out[6] = actionVal & 0xff;
  out[7] = crc8DvbS2(out.subarray(2, 7));
  return out;
}

/**
 * Stock ExpressLRS TARGET_RX reboot-to-bootloader command ('b', 'l')
 * Layout: [0xEC, 0x04, 0x32, 'b', 'l', crc_d5]
 */
export function buildCrsfBootloaderFrame(): Uint8Array {
  const out = new Uint8Array(6);
  out[0] = 0xec;
  out[1] = 0x04;
  out[2] = 0x32;
  out[3] = 0x62; // 'b'
  out[4] = 0x6c; // 'l'
  out[5] = crc8DvbS2(out.subarray(2, 5));
  return out;
}

// ---------------------------------------------------------------------------
// Pure TypeScript RFC 1321 MD5 (used for esptool-js SPI_FLASH_MD5 & ELRS UID)
// ---------------------------------------------------------------------------

const MD5_SHIFTS = [
  7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
  5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
];

const MD5_K = (() => {
  const k = new Uint32Array(64);
  for (let i = 0; i < 64; i++) {
    k[i] = Math.floor(Math.abs(Math.sin(i + 1)) * 0x100000000) >>> 0;
  }
  return k;
})();

export function md5Bytes(input: Uint8Array): Uint8Array {
  const origLenBitsLo = (input.length << 3) >>> 0;
  const origLenBitsHi = (input.length >>> 29) >>> 0;
  const padLen = (((56 - ((input.length + 1) % 64)) + 64) % 64);
  const totalLen = input.length + 1 + padLen + 8;

  const msg = new Uint8Array(totalLen);
  msg.set(input, 0);
  msg[input.length] = 0x80;

  const dv = new DataView(msg.buffer);
  dv.setUint32(totalLen - 8, origLenBitsLo, true);
  dv.setUint32(totalLen - 4, origLenBitsHi, true);

  let a0 = 0x67452301;
  let b0 = 0xefcdab89;
  let c0 = 0x98badcfe;
  let d0 = 0x10325476;

  const m = new Uint32Array(16);

  for (let offset = 0; offset < totalLen; offset += 64) {
    for (let j = 0; j < 16; j++) {
      m[j] = dv.getUint32(offset + j * 4, true);
    }

    let a = a0;
    let b = b0;
    let c = c0;
    let d = d0;

    for (let i = 0; i < 64; i++) {
      let f = 0;
      let g = 0;
      if (i < 16) {
        f = (b & c) | (~b & d);
        g = i;
      } else if (i < 32) {
        f = (d & b) | (~d & c);
        g = (5 * i + 1) % 16;
      } else if (i < 48) {
        f = b ^ c ^ d;
        g = (3 * i + 5) % 16;
      } else {
        f = c ^ (b | ~d);
        g = (7 * i) % 16;
      }

      const sum = (a + f + MD5_K[i] + m[g]) >>> 0;
      const s = MD5_SHIFTS[i];
      const rotated = ((sum << s) | (sum >>> (32 - s))) >>> 0;
      a = d;
      d = c;
      c = b;
      b = (b + rotated) >>> 0;
    }

    a0 = (a0 + a) >>> 0;
    b0 = (b0 + b) >>> 0;
    c0 = (c0 + c) >>> 0;
    d0 = (d0 + d) >>> 0;
  }

  const out = new Uint8Array(16);
  const outDv = new DataView(out.buffer);
  outDv.setUint32(0, a0, true);
  outDv.setUint32(4, b0, true);
  outDv.setUint32(8, c0, true);
  outDv.setUint32(12, d0, true);
  return out;
}

export function md5Hex(input: Uint8Array): string {
  const digest = md5Bytes(input);
  let hex = '';
  for (let i = 0; i < digest.length; i++) {
    hex += digest[i].toString(16).padStart(2, '0');
  }
  return hex;
}
