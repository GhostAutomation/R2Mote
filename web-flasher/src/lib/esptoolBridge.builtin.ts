// Offline / Standalone WebSerial Flasher Bridge (uses built-in EspRomSlipFlasher)
// Selected automatically when building in offline environments without npm `esptool-js`.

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

export const ESPTOOL_ENGINE_NAME = 'esp-rom-slip-builtin';

export async function executeBridgeFlash(req: BridgeFlashRequest): Promise<{ chipName: string }> {
  const flasher = new EspRomSlipFlasher({
    port: req.port,
    baudRate: req.baudRate,
    initialBaudRate: req.initialBaudRate ?? 115200,
    resetMode: req.resetMode ?? 'classic_reset',
    onLog: req.onLog,
    onProgress: req.onProgress,
  });

  try {
    const chipName = await flasher.connectAndSync();
    await flasher.writeFlashFiles(req.files, req.compress);
    await flasher.hardResetAndClose();
    return { chipName };
  } catch (err) {
    await flasher.disconnect();
    throw err;
  }
}
