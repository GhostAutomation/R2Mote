// Standards-Based Espressif SLIP Serial ROM Bootloader Protocol over W3C WebSerial
// Supports ESP32 (Classic WROOM-32E), ESP32-C3 (RadioMaster XR1), and ESP8266/ESP8285 (RP1/RP2/RP3 V2)
// Used when flashing without external npm packages AND for passthrough bootloader targets.

import pako from 'pako';
import { md5Hex } from './crc';

export interface WebSerialSignals {
  dataTerminalReady?: boolean;
  requestToSend?: boolean;
  break?: boolean;
}

export interface MinimalSerialPort {
  readonly readable: ReadableStream<Uint8Array> | null;
  readonly writable: WritableStream<Uint8Array> | null;
  open(options: { baudRate: number; bufferSize?: number }): Promise<void>;
  close(): Promise<void>;
  setSignals?(signals: WebSerialSignals): Promise<void>;
}

export const SLIP_END = 0xc0;
export const SLIP_ESC = 0xdb;
export const SLIP_ESC_END = 0xdc;
export const SLIP_ESC_ESC = 0xdd;

export const ESP_ROM_CMDS = {
  FLASH_BEGIN: 0x02,
  FLASH_DATA: 0x03,
  FLASH_END: 0x04,
  SYNC: 0x08,
  READ_REG: 0x0a,
  SPI_SET_PARAMS: 0x0b,
  SPI_ATTACH: 0x0d,
  CHANGE_BAUDRATE: 0x0f,
  FLASH_DEFL_BEGIN: 0x10,
  FLASH_DEFL_DATA: 0x11,
  FLASH_DEFL_END: 0x12,
  SPI_FLASH_MD5: 0x13,
} as const;

const CHIP_DETECT_MAGIC_REG_ADDR = 0x40001000;
const FLASH_WRITE_BLOCK_SIZE = 0x4000; // 16 KB compressed blocks
const FLASH_SECTOR_SIZE = 0x1000; // 4 KB

export function slipEncode(packet: Uint8Array): Uint8Array {
  let extra = 2; // leading + trailing 0xC0
  for (let i = 0; i < packet.length; i++) {
    if (packet[i] === SLIP_END || packet[i] === SLIP_ESC) extra++;
  }
  const out = new Uint8Array(packet.length + extra);
  let pos = 0;
  out[pos++] = SLIP_END;
  for (let i = 0; i < packet.length; i++) {
    const b = packet[i];
    if (b === SLIP_END) {
      out[pos++] = SLIP_ESC;
      out[pos++] = SLIP_ESC_END;
    } else if (b === SLIP_ESC) {
      out[pos++] = SLIP_ESC;
      out[pos++] = SLIP_ESC_ESC;
    } else {
      out[pos++] = b;
    }
  }
  out[pos++] = SLIP_END;
  return out;
}

export class SlipFrameDecoder {
  private inFrame = false;
  private escaping = false;
  private buf: number[] = [];

  feed(chunk: Uint8Array): Uint8Array[] {
    const packets: Uint8Array[] = [];
    for (let i = 0; i < chunk.length; i++) {
      const b = chunk[i];
      if (b === SLIP_END) {
        if (this.inFrame && this.buf.length > 0) {
          packets.push(new Uint8Array(this.buf));
        }
        this.buf = [];
        this.inFrame = true;
        this.escaping = false;
        continue;
      }
      if (!this.inFrame) {
        continue;
      }
      if (this.escaping) {
        this.escaping = false;
        if (b === SLIP_ESC_END) {
          this.buf.push(SLIP_END);
        } else if (b === SLIP_ESC_ESC) {
          this.buf.push(SLIP_ESC);
        } else {
          // Protocol error, reset frame
          this.inFrame = false;
          this.buf = [];
        }
      } else if (b === SLIP_ESC) {
        this.escaping = true;
      } else {
        this.buf.push(b);
      }
    }
    return packets;
  }
}

export function espChecksum(data: Uint8Array): number {
  let cs = 0xef;
  for (let i = 0; i < data.length; i++) {
    cs ^= data[i];
  }
  return cs & 0xff;
}

export function buildEspCommandPacket(
  op: number,
  data: Uint8Array,
  checksum = 0
): Uint8Array {
  const pkt = new Uint8Array(8 + data.length);
  const dv = new DataView(pkt.buffer);
  pkt[0] = 0x00; // direction = request
  pkt[1] = op & 0xff;
  dv.setUint16(2, data.length, true);
  dv.setUint32(4, checksum >>> 0, true);
  pkt.set(data, 8);
  return slipEncode(pkt);
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function describeMagicChip(magic: number): { name: string; isEsp8266: boolean } {
  switch (magic >>> 0) {
    case 0x00f01d83:
      return { name: 'ESP32 (Xtensa Dual-Core)', isEsp8266: false };
    case 0x6921506f:
    case 0x1b31506f:
    case 0x4881606f:
    case 0x4361606f:
      return { name: 'ESP32-C3 (RISC-V)', isEsp8266: false };
    case 0xfff0c101:
      return { name: 'ESP8266 / ESP8285', isEsp8266: true };
    case 0x00000009:
      return { name: 'ESP32-S3', isEsp8266: false };
    default:
      return { name: `ESP Bootloader (0x${(magic >>> 0).toString(16)})`, isEsp8266: false };
  }
}

export interface SlipFlashFileItem {
  data: Uint8Array;
  address: number;
}

export interface SlipFlashSessionOptions {
  port: MinimalSerialPort;
  baudRate?: number;
  initialBaudRate?: number;
  resetMode?: 'classic_reset' | 'no_reset_passthrough';
  onLog?: (msg: string) => void;
  onProgress?: (fileIndex: number, written: number, total: number) => void;
}

export class EspRomSlipFlasher {
  private reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
  private writer: WritableStreamDefaultWriter<Uint8Array> | null = null;
  private decoder = new SlipFrameDecoder();
  private rxQueue: Uint8Array[] = [];
  private readPumpPromise: Promise<void> | null = null;
  private closing = false;
  private isEsp8266 = false;
  chipName = 'ESP32';

  constructor(private readonly opts: SlipFlashSessionOptions) {}

  private log(msg: string): void {
    this.opts.onLog?.(msg);
  }

  async connectAndSync(): Promise<string> {
    const initialBaud = this.opts.initialBaudRate ?? 115200;
    await this.opts.port.open({ baudRate: initialBaud, bufferSize: 65536 });

    if (!this.opts.port.readable || !this.opts.port.writable) {
      throw new Error('SerialPort streams are unavailable after opening.');
    }

    this.closing = false;
    this.reader = this.opts.port.readable.getReader();
    this.writer = this.opts.port.writable.getWriter();
    this.startReadPump();

    if ((this.opts.resetMode ?? 'classic_reset') === 'classic_reset' && this.opts.port.setSignals) {
      this.log('Asserting DTR/RTS ClassicReset into ESP ROM bootloader...');
      await this.opts.port.setSignals({ dataTerminalReady: false, requestToSend: true });
      await sleep(100);
      await this.opts.port.setSignals({ dataTerminalReady: true, requestToSend: false });
      await sleep(50);
      await this.opts.port.setSignals({ dataTerminalReady: false, requestToSend: false });
      await sleep(50);
    } else {
      this.log('Passthrough mode: syncing directly with sub-module bootloader...');
    }

    // Build 36-byte SYNC payload: 0x07 0x07 0x12 0x20 + 32 x 0x55
    const syncData = new Uint8Array(36);
    syncData[0] = 0x07;
    syncData[1] = 0x07;
    syncData[2] = 0x12;
    syncData[3] = 0x20;
    syncData.fill(0x55, 4);

    let synced = false;
    for (let attempt = 1; attempt <= 10 && !synced; attempt++) {
      this.rxQueue = [];
      await this.writer.write(buildEspCommandPacket(ESP_ROM_CMDS.SYNC, syncData, 0));
      try {
        await this.waitResponse(ESP_ROM_CMDS.SYNC, 350);
        // Drain up to 7 additional sync responses
        for (let i = 0; i < 7; i++) {
          try {
            await this.waitResponse(ESP_ROM_CMDS.SYNC, 60);
          } catch {
            break;
          }
        }
        synced = true;
      } catch {
        this.log(`Bootloader sync attempt ${attempt}/10...`);
      }
    }

    if (!synced) {
      throw new Error(
        'Failed to sync with ESP ROM bootloader. Hold BOOT while clicking Flash (or check USB data cable).'
      );
    }

    // Detect chip magic register
    const regReq = new Uint8Array(4);
    new DataView(regReq.buffer).setUint32(0, CHIP_DETECT_MAGIC_REG_ADDR, true);
    await this.writer.write(buildEspCommandPacket(ESP_ROM_CMDS.READ_REG, regReq, 0));
    const regResp = await this.waitResponse(ESP_ROM_CMDS.READ_REG, 1000);
    const chipInfo = describeMagicChip(regResp.value);
    this.chipName = chipInfo.name;
    this.isEsp8266 = chipInfo.isEsp8266;
    this.log(`Connected to ${this.chipName}`);

    if (!this.isEsp8266) {
      // Attach default SPI flash pins on ESP32 / ESP32-C3
      const attachData = new Uint8Array(8); // 8 zero bytes for ROM bootloader
      await this.writer.write(buildEspCommandPacket(ESP_ROM_CMDS.SPI_ATTACH, attachData, 0));
      await this.waitResponse(ESP_ROM_CMDS.SPI_ATTACH, 1500);

      // Configure SPI flash size to 16 MB upper bound so ROM allows 4 MB & 8 MB addresses
      const spiParams = new Uint8Array(24);
      const spDv = new DataView(spiParams.buffer);
      spDv.setUint32(0, 0, true); // fl_id
      spDv.setUint32(4, 16 * 1024 * 1024, true); // total_size
      spDv.setUint32(8, 64 * 1024, true); // block_size
      spDv.setUint32(12, 4 * 1024, true); // sector_size
      spDv.setUint32(16, 256, true); // page_size
      spDv.setUint32(20, 0xffff, true); // status_mask
      await this.writer.write(buildEspCommandPacket(ESP_ROM_CMDS.SPI_SET_PARAMS, spiParams, 0));
      await this.waitResponse(ESP_ROM_CMDS.SPI_SET_PARAMS, 1500);
    }

    return this.chipName;
  }

  async writeFlashFiles(files: SlipFlashFileItem[], compress = true): Promise<void> {
    if (!this.writer) {
      throw new Error('Flasher not connected');
    }

    for (let idx = 0; idx < files.length; idx++) {
      const item = files[idx];
      const raw = item.data;
      const md5Expected = md5Hex(raw);
      const useDeflate = compress && !this.isEsp8266;
      const payload = useDeflate ? pako.deflate(raw, { level: 9 }) : raw;
      const numBlocks = Math.ceil(payload.length / FLASH_WRITE_BLOCK_SIZE);
      const eraseBlocks = Math.ceil(raw.length / FLASH_SECTOR_SIZE) * FLASH_SECTOR_SIZE;

      this.log(
        `Flashing 0x${item.address.toString(16).toUpperCase().padStart(6, '0')} (${raw.length.toLocaleString()} B${
          useDeflate ? ` -> ${payload.length.toLocaleString()} B compressed` : ''
        }, MD5 ${md5Expected.slice(0, 8)}...)`
      );

      // Begin packet: [erase_size/uncompressed_size, num_blocks, block_size, offset]
      const beginBuf = new Uint8Array(16);
      const bDv = new DataView(beginBuf.buffer);
      bDv.setUint32(0, useDeflate ? raw.length : eraseBlocks, true);
      bDv.setUint32(4, numBlocks, true);
      bDv.setUint32(8, FLASH_WRITE_BLOCK_SIZE, true);
      bDv.setUint32(12, item.address >>> 0, true);

      const beginOp = useDeflate ? ESP_ROM_CMDS.FLASH_DEFL_BEGIN : ESP_ROM_CMDS.FLASH_BEGIN;
      const dataOp = useDeflate ? ESP_ROM_CMDS.FLASH_DEFL_DATA : ESP_ROM_CMDS.FLASH_DATA;

      await this.writer.write(buildEspCommandPacket(beginOp, beginBuf, 0));
      await this.waitResponse(beginOp, 15000);

      this.opts.onProgress?.(idx, 0, raw.length);

      for (let seq = 0; seq < numBlocks; seq++) {
        const start = seq * FLASH_WRITE_BLOCK_SIZE;
        const end = Math.min(start + FLASH_WRITE_BLOCK_SIZE, payload.length);
        const slice = payload.subarray(start, end);

        let blockData: Uint8Array;
        if (!useDeflate && slice.length < FLASH_WRITE_BLOCK_SIZE) {
          blockData = new Uint8Array(FLASH_WRITE_BLOCK_SIZE);
          blockData.fill(0xff);
          blockData.set(slice, 0);
        } else {
          blockData = slice;
        }

        const hdrAndBlock = new Uint8Array(16 + blockData.length);
        const dDv = new DataView(hdrAndBlock.buffer);
        dDv.setUint32(0, blockData.length, true);
        dDv.setUint32(4, seq, true);
        dDv.setUint32(8, 0, true);
        dDv.setUint32(12, 0, true);
        hdrAndBlock.set(blockData, 16);

        await this.writer.write(
          buildEspCommandPacket(dataOp, hdrAndBlock, espChecksum(blockData))
        );
        await this.waitResponse(dataOp, 10000);

        const approxRawDone = Math.min(
          raw.length,
          Math.round(((seq + 1) / numBlocks) * raw.length)
        );
        this.opts.onProgress?.(idx, approxRawDone, raw.length);
      }

      // Verify SPI_FLASH_MD5 on ESP32 / ESP32-C3
      if (!this.isEsp8266) {
        const md5Req = new Uint8Array(16);
        const mDv = new DataView(md5Req.buffer);
        mDv.setUint32(0, item.address >>> 0, true);
        mDv.setUint32(4, raw.length >>> 0, true);
        await this.writer.write(buildEspCommandPacket(ESP_ROM_CMDS.SPI_FLASH_MD5, md5Req, 0));
        const md5Resp = await this.waitResponse(ESP_ROM_CMDS.SPI_FLASH_MD5, 10000);
        if (md5Resp.body.length >= 16) {
          // ROM bootloader returns 32 ASCII hex bytes; stub returns 16 raw bytes
          let deviceMd5 = '';
          if (md5Resp.body.length >= 32) {
            deviceMd5 = new TextDecoder()
              .decode(md5Resp.body.subarray(0, 32))
              .toLowerCase();
          } else {
            for (let i = 0; i < 16; i++) {
              deviceMd5 += md5Resp.body[i].toString(16).padStart(2, '0');
            }
          }
          if (/^[0-9a-f]{32}$/.test(deviceMd5) && deviceMd5 !== md5Expected) {
            throw new Error(
              `Flash MD5 mismatch at 0x${item.address.toString(16)}: expected ${md5Expected}, got ${deviceMd5}`
            );
          }
          this.log(`Verified MD5 @ 0x${item.address.toString(16).toUpperCase()}: ${md5Expected}`);
        }
      }
    }

    // Leave bootloader & hard-reset via RTS
    const endBuf = new Uint8Array(4);
    new DataView(endBuf.buffer).setUint32(0, 1, true); // stay_in_loader = 1 (we toggle RTS cleanly)
    await this.writer.write(buildEspCommandPacket(ESP_ROM_CMDS.FLASH_END, endBuf, 0));
    try {
      await this.waitResponse(ESP_ROM_CMDS.FLASH_END, 800);
    } catch {
      // Ignore if chip already rebooted
    }
  }

  async hardResetAndClose(): Promise<void> {
    try {
      if (this.opts.port.setSignals && (this.opts.resetMode ?? 'classic_reset') === 'classic_reset') {
        this.log('Hard-resetting board via RTS...');
        await this.opts.port.setSignals({ dataTerminalReady: false, requestToSend: true });
        await sleep(120);
        await this.opts.port.setSignals({ dataTerminalReady: false, requestToSend: false });
      }
    } finally {
      await this.disconnect();
    }
  }

  async disconnect(): Promise<void> {
    this.closing = true;
    try {
      await this.reader?.cancel();
    } catch {
      // ignore
    }
    try {
      this.reader?.releaseLock();
    } catch {
      // ignore
    }
    try {
      this.writer?.releaseLock();
    } catch {
      // ignore
    }
    this.reader = null;
    this.writer = null;
    if (this.readPumpPromise) {
      await this.readPumpPromise.catch(() => {});
      this.readPumpPromise = null;
    }
    try {
      await this.opts.port.close();
    } catch {
      // ignore
    }
  }

  private startReadPump(): void {
    const reader = this.reader;
    if (!reader) return;
    this.readPumpPromise = (async () => {
      while (!this.closing) {
        const { value, done } = await reader.read();
        if (done) break;
        if (value && value.length > 0) {
          const decoded = this.decoder.feed(value);
          for (const pkt of decoded) {
            this.rxQueue.push(pkt);
          }
        }
      }
    })();
  }

  private async waitResponse(
    expectedOp: number,
    timeoutMs: number
  ): Promise<{ value: number; body: Uint8Array }> {
    const deadline = Date.now() + timeoutMs;
    while (Date.now() < deadline) {
      for (let i = 0; i < this.rxQueue.length; i++) {
        const pkt = this.rxQueue[i];
        if (pkt.length >= 8 && pkt[0] === 0x01 && pkt[1] === expectedOp) {
          this.rxQueue.splice(i, 1);
          const dv = new DataView(pkt.buffer, pkt.byteOffset, pkt.byteLength);
          const size = dv.getUint16(2, true);
          const value = dv.getUint32(4, true);
          const body = pkt.subarray(8, 8 + size);
          // Last 2 or 4 status bytes: byte 0 == 0 means success
          if (body.length >= 2 && body[body.length - 2] !== 0 && expectedOp !== ESP_ROM_CMDS.SPI_FLASH_MD5) {
            throw new Error(
              `ESP ROM command 0x${expectedOp.toString(16)} failed (status=0x${body[
                body.length - 2
              ].toString(16)}, err=0x${body[body.length - 1].toString(16)})`
            );
          }
          return { value, body };
        }
      }
      await sleep(8);
    }
    throw new Error(`Timeout waiting for ESP ROM response 0x${expectedOp.toString(16)}`);
  }
}
