// Pre-Flash & Pre-OTA Binary Sentinel Validator (`0xBEEFCAFE` @ Offset `0x120`)
// Exact byte-for-byte mirror of firmware/include/r2mote_sentinel.h & r2mote_sentinel.cpp

import {
  type BoardRole,
  type FlashSizeMb,
  OTADATA_PARTITION_SIZE_BYTES,
} from '../types/r2mote';

export const ESP_IMAGE_HEADER_MAGIC = 0xe9;
export const ESP_APP_DESC_OFFSET = 0x020;
export const ESP_APP_DESC_MAGIC = 0xabcd5432;
export const R2MOTE_SENTINEL_OFFSET = 0x120; // 288 bytes into firmware.bin
export const R2MOTE_SENTINEL_SIZE = 64;
export const R2MOTE_SENTINEL_WINDOW_END = R2MOTE_SENTINEL_OFFSET + R2MOTE_SENTINEL_SIZE; // 0x160 = 352 B
export const R2MOTE_SENTINEL_MAGIC = 0xbeefcafe;
export const R2MOTE_SENTINEL_STRUCT_VERSION = 1;

export type SentinelStatus =
  | 'valid'
  | 'truncated_image'
  | 'bad_esp_image_header'
  | 'bad_sentinel_magic'
  | 'bad_sentinel_version'
  | 'unknown_role'
  | 'role_mismatch'
  | 'flash_size_warning';

export interface ParsedImageSentinel {
  magic: number;
  structVersion: number;
  headerSize: number;
  role: BoardRole;
  fwVersion: string;
  flashMb: number;
  featureFlags: number;
  rumbleCompiled: boolean;
}

export interface SentinelValidationResult {
  ok: boolean;
  status: SentinelStatus;
  message: string;
  sentinel?: ParsedImageSentinel;
  flashSizeMismatchWarning?: string;
}

const asciiDecoder = new TextDecoder('utf-8', { fatal: false });
const asciiEncoder = new TextEncoder();

function decodeNullPaddedAscii(slice: Uint8Array): string {
  const nulIdx = slice.indexOf(0x00);
  const sub = nulIdx >= 0 ? slice.subarray(0, nulIdx) : slice;
  return asciiDecoder.decode(sub);
}

/**
 * Validates `firmware.bin` at offset `0x000`, `0x020`, and `0x120..0x15F` (`R2MoteImageSentinel`)
 * BEFORE touching SPI flash or streaming OTA so a builder can never accidentally flash an
 * `R2MOTE_RX` image onto an `R2MOTE_LITE` board or vice versa.
 */
export function validateFirmwareSentinel(
  bin: Uint8Array,
  expectedRole?: BoardRole,
  expectedFlashMb?: FlashSizeMb
): SentinelValidationResult {
  if (bin.length < R2MOTE_SENTINEL_WINDOW_END) {
    return {
      ok: false,
      status: 'truncated_image',
      message: `Image too small (${bin.length} bytes; minimum ${R2MOTE_SENTINEL_WINDOW_END} bytes required to inspect 0x120 sentinel).`,
    };
  }

  if (bin[0] !== ESP_IMAGE_HEADER_MAGIC) {
    return {
      ok: false,
      status: 'bad_esp_image_header',
      message: `Invalid ESP-IDF image header magic at 0x000: expected 0xE9, found 0x${bin[0]
        .toString(16)
        .toUpperCase()
        .padStart(2, '0')} (ensure you selected firmware.bin and not a .zip archive).`,
    };
  }

  const dv = new DataView(bin.buffer, bin.byteOffset, bin.byteLength);
  const appDescMagic = dv.getUint32(ESP_APP_DESC_OFFSET, true);
  if (appDescMagic !== ESP_APP_DESC_MAGIC) {
    return {
      ok: false,
      status: 'bad_esp_image_header',
      message: `Invalid esp_app_desc_t magic at 0x020: expected 0xABCD5432, found 0x${appDescMagic
        .toString(16)
        .toUpperCase()
        .padStart(8, '0')} (did you select bootloader.bin or partitions.bin instead of firmware.bin?).`,
    };
  }

  const magic = dv.getUint32(R2MOTE_SENTINEL_OFFSET, true);
  if (magic !== R2MOTE_SENTINEL_MAGIC) {
    return {
      ok: false,
      status: 'bad_sentinel_magic',
      message: `Missing R2Mote sentinel at 0x120: expected 0xBEEFCAFE, found 0x${magic
        .toString(16)
        .toUpperCase()
        .padStart(8, '0')}.`,
    };
  }

  const structVersion = dv.getUint16(R2MOTE_SENTINEL_OFFSET + 4, true);
  const headerSize = dv.getUint16(R2MOTE_SENTINEL_OFFSET + 6, true);
  if (structVersion !== R2MOTE_SENTINEL_STRUCT_VERSION || headerSize !== R2MOTE_SENTINEL_SIZE) {
    return {
      ok: false,
      status: 'bad_sentinel_version',
      message: `Unsupported sentinel header version=${structVersion}, size=${headerSize} (expected v1, 64B).`,
    };
  }

  const roleRaw = decodeNullPaddedAscii(
    bin.subarray(R2MOTE_SENTINEL_OFFSET + 8, R2MOTE_SENTINEL_OFFSET + 24)
  );
  if (roleRaw !== 'R2MOTE_LITE' && roleRaw !== 'R2MOTE_RX') {
    return {
      ok: false,
      status: 'unknown_role',
      message: `Unrecognized R2Mote sentinel role "${roleRaw}" at 0x128.`,
    };
  }

  const fwVersion = decodeNullPaddedAscii(
    bin.subarray(R2MOTE_SENTINEL_OFFSET + 24, R2MOTE_SENTINEL_OFFSET + 40)
  );
  const flashMb = bin[R2MOTE_SENTINEL_OFFSET + 40];
  const featureFlags = bin[R2MOTE_SENTINEL_OFFSET + 41];

  const parsed: ParsedImageSentinel = {
    magic,
    structVersion,
    headerSize,
    role: roleRaw,
    fwVersion,
    flashMb,
    featureFlags,
    rumbleCompiled: (featureFlags & 0x01) !== 0,
  };

  if (expectedRole && parsed.role !== expectedRole) {
    return {
      ok: false,
      status: 'role_mismatch',
      sentinel: parsed,
      message: `Board role mismatch blocked: binary is compiled for ${parsed.role} (v${parsed.fwVersion}), but target is ${expectedRole}.`,
    };
  }

  let flashSizeMismatchWarning: string | undefined;
  if (expectedFlashMb && parsed.flashMb !== expectedFlashMb) {
    flashSizeMismatchWarning = `Binary sentinel indicates ${parsed.flashMb} MB build while ${expectedFlashMb} MB layout is selected.`;
  }

  return {
    ok: true,
    status: flashSizeMismatchWarning ? 'flash_size_warning' : 'valid',
    sentinel: parsed,
    flashSizeMismatchWarning,
    message: `Verified 0xBEEFCAFE sentinel: ${parsed.role} v${parsed.fwVersion} (${parsed.flashMb} MB${
      parsed.role === 'R2MOTE_LITE'
        ? parsed.rumbleCompiled
          ? ', Rumble enabled'
          : ', Rumble disabled'
        : ', Zero-BT RX'
    }).`,
  };
}

/**
 * Synthesizes a clean initial `8,192`-byte (`0x2000`) `otadata` partition (`0xFF`)
 * instructing the ESP-IDF 2nd-stage bootloader to boot `ota_0` (`app0` @ `0x10000`).
 */
export function synthesizeInitialOtadata(): Uint8Array {
  const buf = new Uint8Array(OTADATA_PARTITION_SIZE_BYTES);
  buf.fill(0xff);
  return buf;
}

/**
 * Helper used by unit tests and offline demo mode to construct a valid synthetic ESP-IDF
 * `firmware.bin` image embedding an authentic `R2MoteImageSentinel` at `0x120`.
 */
export function buildSyntheticFirmwareImage(options: {
  role: BoardRole;
  fwVersion?: string;
  flashMb?: FlashSizeMb;
  rumbleCompiled?: boolean;
  totalBytes?: number;
  espMagic?: number;
  appDescMagic?: number;
  sentinelMagic?: number;
}): Uint8Array {
  const size = Math.max(512, options.totalBytes ?? 1024);
  const buf = new Uint8Array(size);
  buf.fill(0xff);

  buf[0] = options.espMagic ?? ESP_IMAGE_HEADER_MAGIC;
  const dv = new DataView(buf.buffer);
  dv.setUint32(ESP_APP_DESC_OFFSET, options.appDescMagic ?? ESP_APP_DESC_MAGIC, true);

  // Zero-initialize 64-byte sentinel region at 0x120..0x15F
  buf.fill(0x00, R2MOTE_SENTINEL_OFFSET, R2MOTE_SENTINEL_WINDOW_END);
  dv.setUint32(R2MOTE_SENTINEL_OFFSET, options.sentinelMagic ?? R2MOTE_SENTINEL_MAGIC, true);
  dv.setUint16(R2MOTE_SENTINEL_OFFSET + 4, R2MOTE_SENTINEL_STRUCT_VERSION, true);
  dv.setUint16(R2MOTE_SENTINEL_OFFSET + 6, R2MOTE_SENTINEL_SIZE, true);

  const roleBytes = asciiEncoder.encode(options.role).subarray(0, 15);
  buf.set(roleBytes, R2MOTE_SENTINEL_OFFSET + 8);

  const verBytes = asciiEncoder.encode(options.fwVersion ?? '0.1.0').subarray(0, 15);
  buf.set(verBytes, R2MOTE_SENTINEL_OFFSET + 24);

  buf[R2MOTE_SENTINEL_OFFSET + 40] = options.flashMb ?? 4;
  buf[R2MOTE_SENTINEL_OFFSET + 41] = (options.rumbleCompiled ?? true) ? 0x01 : 0x00;

  return buf;
}
