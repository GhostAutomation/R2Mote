// Official `esptool-js` Bridge (bundled automatically by Vite in GitHub Actions / Production)

import { ESPLoader, Transport } from 'esptool-js';
import { md5Hex } from './crc';
import {
  EspRomSlipFlasher,
  type MinimalSerialPort,
  type SlipFlashFileItem,
} from './espRomSlipFlasher';

export interface BridgeFlashRequest {
  port: MinimalSerialPort;
  baudRate: number;
  initialBaudRate?: number;
  resetMode?: 'classic_reset' | 'no_reset_passthrough';
  flashSizeLabel: '4MB' | '8MB' | 'keep';
  eraseAll: boolean;
  compress: boolean;
  files: SlipFlashFileItem[];
  onLog?: (line: string) => void;
  onProgress?: (fileIndex: number, written: number, total: number) => void;
}

export const ESPTOOL_ENGINE_NAME = 'esptool-js';

export async function executeBridgeFlash(req: BridgeFlashRequest): Promise<{ chipName: string }> {
  // For 420,000-baud UART passthrough ('b','l' ELRS RX -> Internal RX_AS_TX conversion),
  // use direct no-reset SLIP sync at 420,000 baud so DTR/RTS never resets the host ESP32!
  if (req.resetMode === 'no_reset_passthrough') {
    const slip = new EspRomSlipFlasher({
      port: req.port,
      baudRate: req.baudRate,
      initialBaudRate: req.initialBaudRate ?? 420000,
      resetMode: 'no_reset_passthrough',
      onLog: req.onLog,
      onProgress: req.onProgress,
    });
    try {
      const chipName = await slip.connectAndSync();
      await slip.writeFlashFiles(req.files, req.compress);
      await slip.disconnect();
      return { chipName };
    } catch (err) {
      await slip.disconnect();
      throw err;
    }
  }

  type NativeTransportPort = ConstructorParameters<typeof Transport>[0];
  const transport = new Transport(req.port as unknown as NativeTransportPort, false);
  const terminal = {
    clean: () => {},
    writeLine: (data: string) => req.onLog?.(data),
    write: (data: string) => {
      const trimmed = data.trim();
      if (trimmed) req.onLog?.(trimmed);
    },
  };

  const loader = new ESPLoader({
    transport,
    baudrate: req.baudRate,
    romBaudrate: req.initialBaudRate ?? 115200,
    terminal,
  });

  try {
    const chipName = await loader.main();
    req.onLog?.(`Detected silicon via esptool-js: ${chipName}`);

    // esptool-js >= 0.6.0 requires Uint8Array in fileArray[].data; legacy <= 0.5.x exposed ui8ToBstr
    const legacyUi8ToBstr = (loader as unknown as { ui8ToBstr?: (d: Uint8Array) => string })
      .ui8ToBstr;

    const fileArray = req.files.map((f) => ({
      address: f.address,
      data: typeof legacyUi8ToBstr === 'function' ? legacyUi8ToBstr(f.data) : f.data,
    }));

    await loader.writeFlash({
      fileArray: fileArray as never,
      flashSize: req.flashSizeLabel,
      flashMode: 'dio',
      flashFreq: '40m',
      eraseAll: req.eraseAll,
      compress: req.compress,
      reportProgress: (fileIndex: number, written: number, total: number) => {
        req.onProgress?.(fileIndex, written, total);
      },
      calculateMD5Hash: (image: Uint8Array | string) => {
        if (typeof image === 'string') {
          const bytes = new Uint8Array(image.length);
          for (let i = 0; i < image.length; i++) bytes[i] = image.charCodeAt(i) & 0xff;
          return md5Hex(bytes);
        }
        return md5Hex(image);
      },
    });

    if (typeof (loader as unknown as { after?: (mode?: string) => Promise<void> }).after === 'function') {
      await (loader as unknown as { after: (mode?: string) => Promise<void> }).after('hard_reset');
    }
    await transport.disconnect();
    return { chipName };
  } catch (err) {
    await transport.disconnect().catch(() => {});
    throw err;
  }
}
