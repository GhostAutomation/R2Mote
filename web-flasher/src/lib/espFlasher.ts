// High-Level WebSerial Flashing Coordinator for R2Mote Host ESP32 & ELRS Sub-Module Passthrough

import {
  ESPTOOL_ENGINE_NAME,
  executeBridgeFlash,
  type BridgeFlashRequest,
} from '@r2mote/esptool-bridge';
import { buildCrsfBootloaderFrame } from './crc';
import type { MinimalSerialPort } from './espRomSlipFlasher';
import { formatWebSerialFrame, WebSerialLineAccumulator } from './protocol';
import type { UsbFlashPlan } from './releases';

export { ESPTOOL_ENGINE_NAME };

export function isWebSerialSupported(): boolean {
  return typeof navigator !== 'undefined' && 'serial' in navigator;
}

export async function requestBrowserSerialPort(): Promise<MinimalSerialPort> {
  if (!isWebSerialSupported()) {
    throw new Error(
      'WebSerial API is not available in this browser. Open R2Mote Web Flasher in desktop Google Chrome, Microsoft Edge (v89+), or Android Chrome over HTTPS/localhost.'
    );
  }
  const nav = navigator as unknown as {
    serial: { requestPort: () => Promise<MinimalSerialPort> };
  };
  return nav.serial.requestPort();
}

export interface FlashExecutionCallbacks {
  onLog?: (line: string) => void;
  onSegmentProgress?: (
    segmentIndex: number,
    segmentLabel: string,
    written: number,
    total: number,
    overallPct: number
  ) => void;
  bridgeOverride?: (req: BridgeFlashRequest) => Promise<{ chipName: string }>;
}

/**
 * Executes a validated `UsbFlashPlan` onto R2Mote Lite or R2Mote RX over WebSerial.
 */
export async function executeR2MoteUsbFlash(
  port: MinimalSerialPort,
  plan: UsbFlashPlan,
  baudRate = 460800,
  callbacks?: FlashExecutionCallbacks
): Promise<{ chipName: string }> {
  const totalBytes = plan.segments.reduce((acc, seg) => acc + seg.data.length, 0);
  const completedSegmentBytes = plan.segments.map(() => 0);

  const runner = callbacks?.bridgeOverride ?? executeBridgeFlash;

  callbacks?.onLog?.(
    `Starting ${
      plan.installMode === 'clean_install'
        ? 'Clean Install (with synthesized 20 KB nvs.bin @ 0x9000)'
        : 'Firmware-Only Update (skipping 0x9000 — preserving NVS & Convention Lock MAC)'
    } for ${plan.role} (${plan.flashMb} MB) using ${ESPTOOL_ENGINE_NAME}...`
  );

  return runner({
    port,
    baudRate,
    initialBaudRate: 115200,
    resetMode: 'classic_reset',
    flashSizeLabel: plan.flashMb === 8 ? '8MB' : '4MB',
    eraseAll: false,
    compress: plan.compress,
    files: plan.segments.map((s) => ({ address: s.address, data: s.data })),
    onLog: callbacks?.onLog,
    onProgress: (fileIndex, written, total) => {
      completedSegmentBytes[fileIndex] = written;
      const sumDone = completedSegmentBytes.reduce((a, b) => a + b, 0);
      const overallPct = totalBytes > 0 ? Math.min(100, Math.round((sumDone / totalBytes) * 100)) : 0;
      const seg = plan.segments[fileIndex];
      callbacks?.onSegmentProgress?.(
        fileIndex,
        seg ? `${seg.fileName} @ 0x${seg.address.toString(16).toUpperCase()}` : `Segment #${fileIndex}`,
        written,
        total,
        overallPct
      );
    },
  });
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

/**
 * Enters 420,000-baud transparent UART passthrough on the host R2Mote ESP32, transmits
 * the Stock ExpressLRS CRSF `'b','l'` bootloader entry command (`[0xEC, 0x04, 0x32, 'b', 'l', crc]`),
 * and flashes the attached RadioMaster sub-module (`XR1`, `RP3 V2`, `RP1`, or `RP2`) at offset `0x0000`.
 */
export async function executeElrsPassthroughFlash(params: {
  port: MinimalSerialPort;
  elrsFirmware: Uint8Array;
  moduleName: string;
  onLog?: (line: string) => void;
  onProgress?: (pct: number, written: number, total: number) => void;
  bridgeOverride?: (req: BridgeFlashRequest) => Promise<{ chipName: string }>;
}): Promise<{ chipName: string }> {
  const { port, elrsFirmware, moduleName, onLog, onProgress, bridgeOverride } = params;
  if (elrsFirmware.length < 256) {
    throw new Error(`Invalid ExpressLRS binary (${elrsFirmware.length} bytes).`);
  }

  onLog?.('Step 1/4: Opening host R2Mote USB UART0 at 115,200 baud...');
  await port.open({ baudRate: 115200, bufferSize: 65536 });

  let passthroughAck = false;
  let passthroughErr: string | null = null;

  try {
    if (!port.readable || !port.writable) {
      throw new Error('SerialPort streams unavailable.');
    }
    const reader = port.readable.getReader();
    const writer = port.writable.getWriter();

    const acc = new WebSerialLineAccumulator((frame) => {
      if (frame.parsed?.cmd === 'ENTER_ELRS_PASSTHROUGH') {
        if (frame.parsed.ok === true) {
          passthroughAck = true;
        } else {
          passthroughErr = String(frame.parsed.detail || frame.parsed.error || 'Command rejected');
        }
      }
    }, onLog);

    const cmdLine = formatWebSerialFrame({ cmd: 'ENTER_ELRS_PASSTHROUGH', id: 601 });
    onLog?.('Step 2/4: Requesting ENTER_ELRS_PASSTHROUGH (pausing 333 Hz CRSF & locking failsafe)...');
    await writer.write(new TextEncoder().encode(cmdLine));

    const deadline = Date.now() + 2000;
    while (Date.now() < deadline && !passthroughAck && !passthroughErr) {
      const readRace = await Promise.race([
        reader.read(),
        sleep(150).then(() => ({ value: undefined, done: false, timeout: true })),
      ]);
      if ('value' in readRace && readRace.value) {
        acc.feedChunk(readRace.value);
      }
    }

    await reader.cancel().catch(() => {});
    reader.releaseLock();
    writer.releaseLock();
  } finally {
    await port.close().catch(() => {});
  }

  if (passthroughErr) {
    throw new Error(`Host R2Mote refused ELRS passthrough: ${passthroughErr}`);
  }
  if (!passthroughAck) {
    onLog?.(
      'Note: No JSON ack @ 115,200 (board may already be in 420,000 passthrough); proceeding to 420,000 baud...'
    );
  } else {
    onLog?.('Host ESP32 bridged UART0 <-> UART1 at 420,000 baud.');
  }

  await sleep(120);

  // Send CRSF 'b','l' reboot-to-bootloader frame at 420,000 baud just in case sub-module is still in CRSF RX loop
  onLog?.("Step 3/4: Sending CRSF ['b','l'] bootloader entry frame at 420,000 baud...");
  await port.open({ baudRate: 420000, bufferSize: 65536 });
  try {
    if (port.writable) {
      const writer = port.writable.getWriter();
      const blFrame = buildCrsfBootloaderFrame();
      await writer.write(blFrame);
      await sleep(80);
      await writer.write(blFrame);
      writer.releaseLock();
    }
  } finally {
    await port.close().catch(() => {});
  }

  await sleep(150);

  onLog?.(`Step 4/4: Flashing ${moduleName} (${elrsFirmware.length.toLocaleString()} B) @ 0x0000...`);
  const runner = bridgeOverride ?? executeBridgeFlash;
  return runner({
    port,
    baudRate: 420000,
    initialBaudRate: 420000,
    resetMode: 'no_reset_passthrough',
    flashSizeLabel: 'keep',
    eraseAll: false,
    compress: true,
    files: [{ address: 0x0000, data: elrsFirmware }],
    onLog,
    onProgress: (_idx, written, total) => {
      const pct = total > 0 ? Math.min(100, Math.round((written / total) * 100)) : 0;
      onProgress?.(pct, written, total);
    },
  });
}
