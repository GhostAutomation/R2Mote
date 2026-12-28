// WebSerial Framing (`R2MOTE:<json>@<XX>\r\n`, CRC-8/DVB-S2 0xD5) & `.json` Profile Codec
// Mirrors firmware/src/core/r2mote_protocol.cpp byte-for-byte

import { crc8DvbS2 } from './crc';
import {
  ALL_R2MOTE_NVS_KEYS,
  type BoardRole,
  createDefaultConfig,
  formatMacColonHex,
  parseMacColonHex,
  type R2MoteConfig,
  type R2MoteProfileExport,
  validateConfig,
} from '../types/r2mote';

export const WEBSERIAL_FRAME_PREFIX = 'R2MOTE:';
export const WEBSERIAL_MAX_LINE_LEN = 2048;

export interface UnwrappedWebSerialFrame {
  ok: boolean;
  isR2MoteFrame: boolean;
  crcMismatch: boolean;
  jsonText?: string;
  parsed?: Record<string, unknown>;
  rawLine: string;
  error?: string;
}

/**
 * Formats a JSON string or object into a CRC-8/DVB-S2 framed WebSerial line:
 * `R2MOTE:<json>@<XX>\r\n`
 */
export function formatWebSerialFrame(payload: Record<string, unknown> | string): string {
  const jsonText = typeof payload === 'string' ? payload : JSON.stringify(payload);
  const crcHex = crc8DvbS2(jsonText).toString(16).toUpperCase().padStart(2, '0');
  const line = `${WEBSERIAL_FRAME_PREFIX}${jsonText}@${crcHex}\r\n`;
  if (line.length >= WEBSERIAL_MAX_LINE_LEN) {
    throw new Error(`WebSerial frame exceeds ${WEBSERIAL_MAX_LINE_LEN}-byte firmware limit`);
  }
  return line;
}

/**
 * Unwraps a single received WebSerial line, ignoring non-`R2MOTE:` ESP-IDF boot/debug logs
 * (`I (245) r2mote_main: ...`) while validating `@<XX>` CRC-8/DVB-S2 when present.
 */
export function unwrapWebSerialFrame(rawLine: string): UnwrappedWebSerialFrame {
  // Trim leading spaces/tabs only (matching r2mote_protocol.cpp)
  const leadingTrimmed = rawLine.replace(/^[ \t]+/, '');
  if (!leadingTrimmed.startsWith(WEBSERIAL_FRAME_PREFIX)) {
    return {
      ok: false,
      isR2MoteFrame: false,
      crcMismatch: false,
      rawLine,
    };
  }

  let body = leadingTrimmed.slice(WEBSERIAL_FRAME_PREFIX.length);
  body = body.replace(/[\r\n \t]+$/, '');

  if (body.length === 0 || rawLine.length > WEBSERIAL_MAX_LINE_LEN) {
    return {
      ok: false,
      isR2MoteFrame: true,
      crcMismatch: false,
      rawLine,
      error: 'Empty or oversized R2MOTE frame',
    };
  }

  // Optional @XX CRC-8/DVB-S2 suffix check
  if (body.length >= 4 && body[body.length - 3] === '@') {
    const crcStr = body.slice(body.length - 2);
    if (!/^[0-9a-fA-F]{2}$/.test(crcStr)) {
      return {
        ok: false,
        isR2MoteFrame: true,
        crcMismatch: true,
        rawLine,
        error: `Malformed CRC8 hex suffix "@${crcStr}"`,
      };
    }
    const expectedCrc = parseInt(crcStr, 16);
    const jsonBody = body.slice(0, body.length - 3);
    const actualCrc = crc8DvbS2(jsonBody);
    if (actualCrc !== expectedCrc) {
      return {
        ok: false,
        isR2MoteFrame: true,
        crcMismatch: true,
        rawLine,
        error: `CRC-8/DVB-S2 mismatch: expected 0x${expectedCrc
          .toString(16)
          .toUpperCase()
          .padStart(2, '0')}, computed 0x${actualCrc.toString(16).toUpperCase().padStart(2, '0')}`,
      };
    }
    body = jsonBody;
  }

  try {
    const parsed = JSON.parse(body) as Record<string, unknown>;
    if (typeof parsed !== 'object' || parsed === null || Array.isArray(parsed)) {
      return {
        ok: false,
        isR2MoteFrame: true,
        crcMismatch: false,
        rawLine,
        error: 'R2MOTE payload must be a JSON object',
      };
    }
    return {
      ok: true,
      isR2MoteFrame: true,
      crcMismatch: false,
      jsonText: body,
      parsed,
      rawLine,
    };
  } catch (err) {
    return {
      ok: false,
      isR2MoteFrame: true,
      crcMismatch: false,
      rawLine,
      error: err instanceof Error ? err.message : 'Invalid JSON in R2MOTE frame',
    };
  }
}

/**
 * Streaming line accumulator for `ReadableStream<Uint8Array>` WebSerial chunks.
 * Splits incoming UTF-8 chunks across arbitrary USB packet boundaries and dispatches
 * parsed `R2MOTE:` frames separately from raw ESP-IDF console log lines.
 */
export class WebSerialLineAccumulator {
  private buffer = '';
  private readonly decoder = new TextDecoder('utf-8', { fatal: false });

  constructor(
    private readonly onFrame: (frame: UnwrappedWebSerialFrame) => void,
    private readonly onRawLine?: (line: string) => void
  ) {}

  feedChunk(chunk: Uint8Array | string): void {
    const text =
      typeof chunk === 'string' ? chunk : this.decoder.decode(chunk, { stream: true });
    this.buffer += text;

    let newlineIdx = this.buffer.indexOf('\n');
    while (newlineIdx !== -1) {
      const rawLine = this.buffer.slice(0, newlineIdx + 1);
      this.buffer = this.buffer.slice(newlineIdx + 1);
      this.processLine(rawLine);
      newlineIdx = this.buffer.indexOf('\n');
    }

    // Guard against runaway non-terminated noise exceeding 4x max line length
    if (this.buffer.length > WEBSERIAL_MAX_LINE_LEN * 4) {
      const flushed = this.buffer;
      this.buffer = '';
      this.onRawLine?.(flushed);
    }
  }

  reset(): void {
    this.buffer = '';
  }

  private processLine(rawLine: string): void {
    const cleanForConsole = rawLine.replace(/\r?\n$/, '');
    if (cleanForConsole.length > 0) {
      this.onRawLine?.(cleanForConsole);
    }
    const unwrapped = unwrapWebSerialFrame(rawLine);
    if (unwrapped.isR2MoteFrame) {
      this.onFrame(unwrapped);
    }
  }
}

// ---------------------------------------------------------------------------
// `.json` Profile Export & Import Validation
// ---------------------------------------------------------------------------

export function exportConfigProfileJson(
  config: R2MoteConfig,
  targetRole?: BoardRole,
  notes?: string
): string {
  const vr = validateConfig(config);
  if (!vr.ok) {
    throw new Error(
      `Cannot export invalid config (${vr.field ?? 'unknown'}: ${vr.detail ?? 'invalid'})`
    );
  }
  const envelope: R2MoteProfileExport = {
    profile_format: 'r2mote-config-v1',
    exported_at: new Date().toISOString(),
    ...(targetRole ? { target_role: targetRole } : {}),
    ...(notes ? { notes } : {}),
    config: { ...config },
  };
  return JSON.stringify(envelope, null, 2) + '\n';
}

export interface ProfileImportResult {
  ok: boolean;
  config?: R2MoteConfig;
  targetRole?: BoardRole;
  error?: string;
  field?: string;
}

/**
 * Imports and strictly validates either a wrapped `R2MoteProfileExport` (`{ profile_format, config }`)
 * or a flat 26-key `R2MoteConfig` JSON object, normalizing boolean toggles (`true`/`false` -> `1`/`0`)
 * and `paired_mac` (`[AA,BB,...]` or `"aa:bb:..."` -> uppercase `"AA:BB:CC:DD:EE:FF"`).
 */
export function importConfigProfileJson(
  jsonString: string,
  fallbackRole: BoardRole = 'R2MOTE_LITE'
): ProfileImportResult {
  let root: unknown;
  try {
    root = JSON.parse(jsonString);
  } catch (err) {
    return {
      ok: false,
      field: 'json',
      error: err instanceof Error ? err.message : 'Malformed JSON file',
    };
  }

  if (typeof root !== 'object' || root === null || Array.isArray(root)) {
    return { ok: false, field: 'json', error: 'Expected top-level JSON object' };
  }

  const rootObj = root as Record<string, unknown>;
  let detectedRole: BoardRole = fallbackRole;
  if (rootObj.target_role === 'R2MOTE_LITE' || rootObj.target_role === 'R2MOTE_RX') {
    detectedRole = rootObj.target_role;
  }

  const rawCfg =
    typeof rootObj.config === 'object' &&
    rootObj.config !== null &&
    !Array.isArray(rootObj.config)
      ? (rootObj.config as Record<string, unknown>)
      : rootObj;

  const candidate: R2MoteConfig = createDefaultConfig(detectedRole);

  for (const key of ALL_R2MOTE_NVS_KEYS) {
    if (!(key in rawCfg) || rawCfg[key] === undefined) {
      continue;
    }
    const v = rawCfg[key];

    if (key === 'paired_mac') {
      if (typeof v === 'string') {
        const bytes = parseMacColonHex(v);
        if (!bytes) {
          return {
            ok: false,
            field: 'paired_mac',
            error: `Invalid MAC address "${v}" (expected AA:BB:CC:DD:EE:FF)`,
          };
        }
        candidate.paired_mac = formatMacColonHex(bytes);
      } else if (
        Array.isArray(v) &&
        v.length === 6 &&
        v.every((n) => typeof n === 'number' && Number.isInteger(n) && n >= 0 && n <= 255)
      ) {
        candidate.paired_mac = formatMacColonHex(v as number[]);
      } else {
        return {
          ok: false,
          field: 'paired_mac',
          error: 'paired_mac must be "AA:BB:CC:DD:EE:FF" or a 6-byte integer array',
        };
      }
      continue;
    }

    if (key === 'wifi_ssid' || key === 'wifi_pass') {
      if (typeof v !== 'string') {
        return { ok: false, field: key, error: `${key} must be a string` };
      }
      candidate[key] = v;
      continue;
    }

    // Numeric fields (also accept boolean true/false matching r2mote_protocol.cpp)
    if (typeof v === 'boolean') {
      (candidate as unknown as Record<string, number>)[key] = v ? 1 : 0;
    } else if (typeof v === 'number' && Number.isInteger(v)) {
      (candidate as unknown as Record<string, number>)[key] = v;
    } else {
      return {
        ok: false,
        field: key,
        error: `${key} must be an integer`,
      };
    }
  }

  const vr = validateConfig(candidate);
  if (!vr.ok) {
    return {
      ok: false,
      field: vr.field,
      error: `${vr.field}: ${vr.detail}`,
    };
  }

  return {
    ok: true,
    config: candidate,
    targetRole: detectedRole,
  };
}
