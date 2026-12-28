// Unified Dual-Transport Client (`src/lib/transport.ts`)
// 1. USB WebSerial (`115,200` 8N1 `R2MOTE:<json>@<XX>\r\n`, CRC-8/DVB-S2 `0xD5`)
// 2. Maintenance Mode Wi-Fi HTTP (`10.0.0.1`, `r2mote-lite.local`, `r2mote-rx.local`, or custom IP)
//    including streaming `POST /update` Wi-Fi OTA with pre-flight `0xBEEFCAFE` sentinel check
// 3. Offline Demo / Convention Simulation Transport for live UI preview without hardware attached

import {
  type BoardRole,
  createDefaultConfig,
  type FirmwareInfoSnapshot,
  R2_BUTTONS,
  type R2MoteConfig,
  type SystemStatusSnapshot,
  validateConfig,
} from '../types/r2mote';
import type { MinimalSerialPort } from './espRomSlipFlasher';
import { requestBrowserSerialPort } from './espFlasher';
import { formatWebSerialFrame, WebSerialLineAccumulator } from './protocol';
import { validateFirmwareSentinel } from './sentinel';

export type TransportKind = 'usb_webserial' | 'wifi_http' | 'demo_sim';

export interface ConsoleLogEntry {
  id: number;
  timestamp: string;
  direction: 'rx' | 'tx' | 'sys' | 'err';
  text: string;
}

export interface RumbleTestResponse {
  ok: boolean;
  weak: number;
  strong: number;
  duration_ms: number;
  triggered?: boolean;
  gamepad_connected?: boolean;
  mode?: string;
  error?: string;
  detail?: string;
}

export interface R2MoteTransportClient {
  readonly kind: TransportKind;
  readonly endpointLabel: string;
  connect(): Promise<FirmwareInfoSnapshot>;
  disconnect(): Promise<void>;
  getInfo(): Promise<FirmwareInfoSnapshot>;
  getConfig(): Promise<R2MoteConfig>;
  setConfig(patch: Partial<R2MoteConfig>): Promise<R2MoteConfig>;
  getStatus(): Promise<SystemStatusSnapshot>;
  testRumble(params?: {
    weak?: number;
    strong?: number;
    duration_ms?: number;
  }): Promise<RumbleTestResponse>;
  triggerElrsWifi(): Promise<{ ok: boolean }>;
  enterMaintenanceMode?(): Promise<{ ok: boolean; rebooting?: boolean }>;
  reboot(force?: boolean): Promise<{ ok: boolean; rebooting?: boolean }>;
  uploadOtaFirmware?(
    firmwareBin: Uint8Array,
    expectedRole: BoardRole,
    onProgress?: (pct: number, loaded: number, total: number) => void
  ): Promise<{ ok: boolean; rebooting?: boolean }>;
}

function nowTimeStr(): string {
  const d = new Date();
  return d.toISOString().slice(11, 23);
}

// ---------------------------------------------------------------------------
// 1. USB WebSerial Transport (`115,200` 8N1, `R2MOTE:<json>@<XX>\r\n`)
// ---------------------------------------------------------------------------

interface PendingRpc {
  resolve: (payload: Record<string, unknown>) => void;
  reject: (err: Error) => void;
  timer: ReturnType<typeof setTimeout>;
}

export class WebSerialR2MoteTransport implements R2MoteTransportClient {
  readonly kind: TransportKind = 'usb_webserial';
  readonly endpointLabel = 'USB WebSerial (115,200 8N1)';

  private port: MinimalSerialPort | null = null;
  private reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
  private writer: WritableStreamDefaultWriter<Uint8Array> | null = null;
  private pumpTask: Promise<void> | null = null;
  private closing = false;
  private nextId = 1;
  private pending = new Map<number, PendingRpc>();
  private encoder = new TextEncoder();

  constructor(
    private readonly onConsoleLine?: (entry: Omit<ConsoleLogEntry, 'id'>) => void,
    private readonly injectedPort?: MinimalSerialPort
  ) {}

  private emitLog(direction: ConsoleLogEntry['direction'], text: string): void {
    this.onConsoleLine?.({ timestamp: nowTimeStr(), direction, text });
  }

  async connect(): Promise<FirmwareInfoSnapshot> {
    this.port = this.injectedPort ?? (await requestBrowserSerialPort());
    await this.port.open({ baudRate: 115200, bufferSize: 65536 });

    if (!this.port.readable || !this.port.writable) {
      throw new Error('WebSerial port readable/writable streams unavailable.');
    }

    this.closing = false;
    this.reader = this.port.readable.getReader();
    this.writer = this.port.writable.getWriter();

    const acc = new WebSerialLineAccumulator(
      (frame) => {
        if (!frame.ok || !frame.parsed) {
          this.emitLog('err', frame.error ?? 'Malformed R2MOTE frame');
          return;
        }
        const reqId = typeof frame.parsed.id === 'number' ? frame.parsed.id : undefined;
        if (reqId !== undefined && this.pending.has(reqId)) {
          const waiter = this.pending.get(reqId)!;
          this.pending.delete(reqId);
          clearTimeout(waiter.timer);
          if (frame.parsed.ok === false) {
            const detail =
              frame.parsed.detail || frame.parsed.error || 'Command rejected by firmware';
            waiter.reject(
              new Error(
                `${frame.parsed.field ? `[${String(frame.parsed.field)}] ` : ''}${String(detail)}`
              )
            );
          } else {
            waiter.resolve(frame.parsed);
          }
        }
      },
      (rawLine) => {
        this.emitLog('rx', rawLine);
      }
    );

    const activeReader = this.reader;
    this.pumpTask = (async () => {
      while (!this.closing) {
        try {
          const { value, done } = await activeReader.read();
          if (done) break;
          if (value) acc.feedChunk(value);
        } catch (err) {
          if (!this.closing) {
            this.emitLog('err', `Serial read interrupted: ${err instanceof Error ? err.message : String(err)}`);
          }
          break;
        }
      }
    })();

    this.emitLog('sys', 'Opened USB UART0 @ 115,200 8N1. Querying GET_INFO...');
    return this.getInfo();
  }

  async disconnect(): Promise<void> {
    this.closing = true;
    for (const [, waiter] of this.pending.entries()) {
      clearTimeout(waiter.timer);
      waiter.reject(new Error('Serial port disconnected'));
    }
    this.pending.clear();

    await this.reader?.cancel().catch(() => {});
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
    if (this.pumpTask) {
      await this.pumpTask.catch(() => {});
      this.pumpTask = null;
    }
    await this.port?.close().catch(() => {});
    this.port = null;
    this.emitLog('sys', 'Disconnected USB WebSerial.');
  }

  private async sendCommand(
    cmd: string,
    extra: Record<string, unknown> = {},
    timeoutMs = 2000
  ): Promise<Record<string, unknown>> {
    if (!this.writer) {
      throw new Error('USB WebSerial is not connected.');
    }
    const id = this.nextId++;
    const payload = { cmd, id, ...extra };
    const framed = formatWebSerialFrame(payload);
    this.emitLog('tx', framed.trimEnd());

    const promise = new Promise<Record<string, unknown>>((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id);
        reject(new Error(`${cmd} timed out after ${timeoutMs} ms over WebSerial`));
      }, timeoutMs);
      this.pending.set(id, { resolve, reject, timer });
    });

    await this.writer.write(this.encoder.encode(framed));
    return promise;
  }

  async getInfo(): Promise<FirmwareInfoSnapshot> {
    const res = await this.sendCommand('GET_INFO');
    return res as unknown as FirmwareInfoSnapshot;
  }

  async getConfig(): Promise<R2MoteConfig> {
    const res = await this.sendCommand('GET_CONFIG');
    return res.config as R2MoteConfig;
  }

  async setConfig(patch: Partial<R2MoteConfig>): Promise<R2MoteConfig> {
    const res = await this.sendCommand('SET_CONFIG', { config: patch });
    return res.config as R2MoteConfig;
  }

  async getStatus(): Promise<SystemStatusSnapshot> {
    const res = await this.sendCommand('GET_STATUS', {}, 1500);
    return res as unknown as SystemStatusSnapshot;
  }

  async testRumble(params?: {
    weak?: number;
    strong?: number;
    duration_ms?: number;
  }): Promise<RumbleTestResponse> {
    const res = await this.sendCommand('TEST_RUMBLE', {
      weak: params?.weak ?? 180,
      strong: params?.strong ?? 180,
      duration_ms: params?.duration_ms ?? 200,
    });
    return res as unknown as RumbleTestResponse;
  }

  async triggerElrsWifi(): Promise<{ ok: boolean }> {
    await this.sendCommand('TRIGGER_ELRS_WIFI');
    return { ok: true };
  }

  async enterMaintenanceMode(): Promise<{ ok: boolean; rebooting?: boolean }> {
    const res = await this.sendCommand('ENTER_MAINTENANCE');
    return { ok: true, rebooting: Boolean(res.rebooting) };
  }

  async reboot(force = false): Promise<{ ok: boolean; rebooting?: boolean }> {
    const res = await this.sendCommand('REBOOT', force ? { force: true } : {});
    return { ok: true, rebooting: Boolean(res.rebooting) };
  }
}

// ---------------------------------------------------------------------------
// 2. Maintenance Mode Wi-Fi HTTP Client (`hal_maintenance.cpp`)
// ---------------------------------------------------------------------------

export function normalizeMaintenanceBaseUrl(rawHostOrUrl: string): string {
  const trimmed = rawHostOrUrl.trim().replace(/\/+$/, '');
  if (!trimmed) return 'http://10.0.0.1';
  if (/^https?:\/\//i.test(trimmed)) return trimmed;
  return `http://${trimmed}`;
}

export const MAINTENANCE_HOST_PRESETS = [
  { label: 'SoftAP Default (10.0.0.1)', value: 'http://10.0.0.1' },
  { label: 'R2Mote Lite mDNS (r2mote-lite.local)', value: 'http://r2mote-lite.local' },
  { label: 'R2Mote RX mDNS (r2mote-rx.local)', value: 'http://r2mote-rx.local' },
] as const;

export class MaintenanceHttpTransport implements R2MoteTransportClient {
  readonly kind: TransportKind = 'wifi_http';
  readonly baseUrl: string;
  readonly endpointLabel: string;

  constructor(
    hostOrUrl: string,
    private readonly onConsoleLine?: (entry: Omit<ConsoleLogEntry, 'id'>) => void,
    private readonly fetchImpl: typeof fetch = fetch
  ) {
    this.baseUrl = normalizeMaintenanceBaseUrl(hostOrUrl);
    this.endpointLabel = `Maintenance Wi-Fi (${this.baseUrl})`;
  }

  private emitLog(direction: ConsoleLogEntry['direction'], text: string): void {
    this.onConsoleLine?.({ timestamp: nowTimeStr(), direction, text });
  }

  private async requestJson<T>(path: string, init?: RequestInit): Promise<T> {
    const method = init?.method ?? 'GET';
    this.emitLog('tx', `${method} ${this.baseUrl}${path}`);
    const res = await this.fetchImpl(`${this.baseUrl}${path}`, {
      ...init,
      headers: {
        ...(init?.body ? { 'Content-Type': 'application/json' } : {}),
        ...(init?.headers ?? {}),
      },
    });
    const text = await res.text();
    this.emitLog(res.ok ? 'rx' : 'err', `HTTP ${res.status}: ${text.slice(0, 260)}`);

    let parsed: Record<string, unknown> = {};
    try {
      parsed = JSON.parse(text) as Record<string, unknown>;
    } catch {
      throw new Error(`Invalid JSON from ${this.baseUrl}${path} (HTTP ${res.status})`);
    }

    if (!res.ok || parsed.ok === false) {
      const detail = parsed.detail || parsed.reason || parsed.error || `HTTP ${res.status}`;
      throw new Error(
        `${parsed.field ? `[${String(parsed.field)}] ` : ''}${String(detail)}`
      );
    }

    return parsed as unknown as T;
  }

  async connect(): Promise<FirmwareInfoSnapshot> {
    return this.getInfo();
  }

  async disconnect(): Promise<void> {
    this.emitLog('sys', `Closed Maintenance HTTP session (${this.baseUrl}).`);
  }

  async getInfo(): Promise<FirmwareInfoSnapshot> {
    return this.requestJson<FirmwareInfoSnapshot>('/api/info');
  }

  async getConfig(): Promise<R2MoteConfig> {
    const env = await this.requestJson<{ ok: boolean; config: R2MoteConfig }>('/api/config');
    return env.config;
  }

  async setConfig(patch: Partial<R2MoteConfig>): Promise<R2MoteConfig> {
    const env = await this.requestJson<{ ok: boolean; config: R2MoteConfig }>('/api/config', {
      method: 'POST',
      body: JSON.stringify({ config: patch }),
    });
    return env.config;
  }

  async getStatus(): Promise<SystemStatusSnapshot> {
    return this.requestJson<SystemStatusSnapshot>('/api/status');
  }

  async testRumble(params?: {
    weak?: number;
    strong?: number;
    duration_ms?: number;
  }): Promise<RumbleTestResponse> {
    return this.requestJson<RumbleTestResponse>('/api/rumble/test', {
      method: 'POST',
      body: JSON.stringify({
        weak: params?.weak ?? 180,
        strong: params?.strong ?? 180,
        duration_ms: params?.duration_ms ?? 200,
      }),
    });
  }

  async triggerElrsWifi(): Promise<{ ok: boolean }> {
    return this.requestJson<{ ok: boolean }>('/api/elrs/wifi', { method: 'POST' });
  }

  async reboot(): Promise<{ ok: boolean; rebooting?: boolean }> {
    return this.requestJson<{ ok: boolean; rebooting?: boolean }>('/api/reboot', {
      method: 'POST',
    });
  }

  /**
   * Streams raw `firmware.bin` (`application/octet-stream`) to `POST /update` after
   * verifying the `0xBEEFCAFE` role sentinel locally BEFORE transmitting a single byte!
   */
  async uploadOtaFirmware(
    firmwareBin: Uint8Array,
    expectedRole: BoardRole,
    onProgress?: (pct: number, loaded: number, total: number) => void
  ): Promise<{ ok: boolean; rebooting?: boolean }> {
    const sentinel = validateFirmwareSentinel(firmwareBin, expectedRole);
    if (!sentinel.ok) {
      throw new Error(sentinel.message);
    }

    this.emitLog(
      'sys',
      `Pre-OTA sentinel verified (${sentinel.sentinel?.role} v${sentinel.sentinel?.fwVersion}). Streaming ${firmwareBin.length.toLocaleString()} B to ${this.baseUrl}/update...`
    );

    if (typeof XMLHttpRequest !== 'undefined') {
      return new Promise((resolve, reject) => {
        const xhr = new XMLHttpRequest();
        xhr.open('POST', `${this.baseUrl}/update`, true);
        xhr.setRequestHeader('Content-Type', 'application/octet-stream');

        xhr.upload.onprogress = (ev) => {
          if (ev.lengthComputable) {
            const pct = Math.min(100, Math.round((ev.loaded / ev.total) * 100));
            onProgress?.(pct, ev.loaded, ev.total);
          }
        };

        xhr.onload = () => {
          try {
            const parsed = JSON.parse(xhr.responseText) as Record<string, unknown>;
            if (xhr.status >= 200 && xhr.status < 300 && parsed.ok === true) {
              onProgress?.(100, firmwareBin.length, firmwareBin.length);
              this.emitLog('rx', `OTA complete: ${xhr.responseText}`);
              resolve({ ok: true, rebooting: Boolean(parsed.rebooting) });
            } else {
              reject(
                new Error(
                  String(parsed.reason || parsed.error || `OTA failed with HTTP ${xhr.status}`)
                )
              );
            }
          } catch {
            reject(new Error(`Unexpected OTA response (HTTP ${xhr.status}): ${xhr.responseText}`));
          }
        };

        xhr.onerror = () => {
          reject(new Error(`Network error during Wi-Fi OTA upload to ${this.baseUrl}/update`));
        };

        const bodyBuf = new Uint8Array(firmwareBin).buffer;
        xhr.send(bodyBuf);
      });
    }

    // Node/non-XHR fallback
    onProgress?.(0, 0, firmwareBin.length);
    const res = await this.fetchImpl(`${this.baseUrl}/update`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/octet-stream' },
      body: new Uint8Array(firmwareBin),
    });
    const body = (await res.json()) as { ok: boolean; rebooting?: boolean; error?: string };
    if (!res.ok || !body.ok) {
      throw new Error(body.error ?? `OTA HTTP ${res.status}`);
    }
    onProgress?.(100, firmwareBin.length, firmwareBin.length);
    return body;
  }
}

// ---------------------------------------------------------------------------
// 3. Convention Demo / Simulation Transport (Offline Interactive Preview)
// ---------------------------------------------------------------------------

export class DemoSimulationTransport implements R2MoteTransportClient {
  readonly kind: TransportKind = 'demo_sim';
  readonly endpointLabel: string;
  private config: R2MoteConfig;
  private bootEpoch = Date.now();
  private frameSeq = 0;

  constructor(
    private readonly role: BoardRole = 'R2MOTE_LITE',
    private readonly onConsoleLine?: (entry: Omit<ConsoleLogEntry, 'id'>) => void
  ) {
    this.endpointLabel = `Simulated ${role} (Convention Demo)`;
    this.config = {
      ...createDefaultConfig(role),
      paired_mac: 'A4:C1:38:19:14:01',
      can_kbps: 500,
    };
  }

  private emitLog(direction: ConsoleLogEntry['direction'], text: string): void {
    this.onConsoleLine?.({ timestamp: nowTimeStr(), direction, text });
  }

  async connect(): Promise<FirmwareInfoSnapshot> {
    this.emitLog('sys', `Started interactive offline simulation for ${this.role}.`);
    return this.getInfo();
  }

  async disconnect(): Promise<void> {
    this.emitLog('sys', 'Stopped offline simulation.');
  }

  async getInfo(): Promise<FirmwareInfoSnapshot> {
    const uptime = Date.now() - this.bootEpoch;
    return {
      ok: true,
      cmd: 'GET_INFO',
      role: this.role,
      flash_mb: 4,
      fw_version: '0.1.0-sim',
      nvs_offset: 0x9000,
      nvs_size: 20480,
      running_partition: 'app0',
      running_partition_addr: 0x10000,
      running_partition_size: 0x1e0000,
      next_ota_partition: 'app1',
      mac: this.role === 'R2MOTE_LITE' ? '24:6F:28:AA:10:01' : '24:6F:28:BB:20:02',
      hostname: this.role === 'R2MOTE_LITE' ? 'r2mote-lite.local' : 'r2mote-rx.local',
      sentinel_magic: '0xBEEFCAFE',
      mode: 'normal',
      reset_reason: 1,
      uptime_ms: uptime,
    };
  }

  async getConfig(): Promise<R2MoteConfig> {
    return { ...this.config };
  }

  async setConfig(patch: Partial<R2MoteConfig>): Promise<R2MoteConfig> {
    const next: R2MoteConfig = { ...this.config, ...patch };
    const vr = validateConfig(next);
    if (!vr.ok) {
      throw new Error(`[${vr.field ?? 'config'}] ${vr.detail ?? 'invalid'}`);
    }
    this.config = next;
    const framed = formatWebSerialFrame({ cmd: 'SET_CONFIG', config: patch });
    this.emitLog('tx', framed.trimEnd());
    this.emitLog('rx', `R2MOTE:{"ok":true,"cmd":"SET_CONFIG"} (Committed to simulated NVS)`);
    return { ...this.config };
  }

  async getStatus(): Promise<SystemStatusSnapshot> {
    const t = (Date.now() - this.bootEpoch) / 1000;
    this.frameSeq = (this.frameSeq + 1) & 0x0f;

    const lx = Math.round(Math.sin(t * 1.4) * 24500);
    const ly = Math.round(Math.cos(t * 1.1) * 28000);
    const rx = Math.round(Math.sin(t * 0.8 + 1.1) * 19500);
    const ry = Math.round(Math.cos(t * 1.7) * 14000);
    const lt = Math.round(((Math.sin(t * 0.9) + 1) * 0.5) * 1023);
    const rt = Math.round(((Math.cos(t * 1.3) + 1) * 0.5) * 1023);

    const activeButtonIdx = Math.floor(t * 2) % R2_BUTTONS.length;
    const buttons = R2_BUTTONS[activeButtonIdx].mask | (rt > 560 ? R2_BUTTONS[0].mask : 0);

    return {
      ok: true,
      cmd: 'GET_STATUS',
      role: this.role,
      mode: 'normal',
      self_test_passed: true,
      nvs_ready: true,
      littlefs_ready: true,
      adc_ready: true,
      ota_pending_verify: false,
      ota_marked_valid: true,
      armed: true,
      failsafe_active: false,
      pairing_active: false,
      rf_linked: true,
      rf_lq_pct: 99 - (Math.floor(t) % 2),
      rf_rssi_dbm: -46 - (Math.floor(t * 1.5) % 4),
      adc_pwr_mv: this.role === 'R2MOTE_LITE' ? 4040 : 25200,
      vbat_mv: this.role === 'R2MOTE_LITE' ? 4040 : 0,
      vbat_pct: this.role === 'R2MOTE_LITE' ? 88 : 0,
      rx_vin_mv: 25200,
      btn_bind_wifi: false,
      btn_pair: false,
      free_heap_bytes: this.role === 'R2MOTE_LITE' ? 118400 : 214600,
      min_free_heap_bytes: this.role === 'R2MOTE_LITE' ? 104200 : 198000,
      littlefs_total_bytes: 131072,
      littlefs_used_bytes: 4096,
      maintenance_idle_remaining_ms: 0,
      uptime_ms: Math.round(t * 1000),
      gamepad: {
        connected: true,
        armed: true,
        transport: 'ble',
        lx,
        ly,
        rx,
        ry,
        lt,
        rt,
        buttons,
        battery_pct: 84,
        age_ms: 8,
      },
      telemetry: {
        online_boards_mask: 0b11111, // Kernel + FrontPanel + Drive + Dome + R2Mote RX all online
        status_flags: 0x01, // Drive armed
        proto_ver: 1,
        frame_seq: this.frameSeq,
        rx_vin_mv: 25200,
        battery_left: { present: true, level: 2, pct: 86, mv: 25150 },
        battery_right: { present: true, level: 2, pct: 85, mv: 25080 },
        battery_dome: { present: true, level: 2, pct: 91, mv: 12400 },
        active_effect_id: 8,
        fx_seq: 4,
        rumble_cmd: 1,
        rumble_seq: 2,
        sound_playing: Math.floor(t / 3) % 2 === 0,
        sound_seq: 14,
        sound_bank: 2,
        sound_track: 42,
        custom_0: 0,
        custom_1: 0,
        flight_mode_label: 'ARMED FX#8',
        age_ms: 32,
      },
    };
  }

  async testRumble(params?: {
    weak?: number;
    strong?: number;
    duration_ms?: number;
  }): Promise<RumbleTestResponse> {
    if (this.role !== 'R2MOTE_LITE') {
      throw new Error('TEST_RUMBLE is only supported on R2MOTE_LITE');
    }
    const weak = params?.weak ?? 180;
    const strong = params?.strong ?? 180;
    const duration_ms = params?.duration_ms ?? 200;
    this.emitLog(
      'sys',
      `Simulated TEST_RUMBLE pulse (weak=${weak}, strong=${strong}, duration=${duration_ms}ms) -> controller vibrated!`
    );
    return {
      ok: true,
      weak,
      strong,
      duration_ms,
      triggered: true,
      gamepad_connected: true,
      mode: 'normal',
    };
  }

  async triggerElrsWifi(): Promise<{ ok: boolean }> {
    this.emitLog(
      'sys',
      'Simulated CRSF 0x2D PARAMETER_WRITE -> 0xEE: ExpressLRS TX Wi-Fi AP started at http://10.0.0.1'
    );
    return { ok: true };
  }

  async enterMaintenanceMode(): Promise<{ ok: boolean; rebooting?: boolean }> {
    this.emitLog('sys', 'Simulated RTC_NOINIT_ATTR token + <300ms warm reboot into Maintenance Mode.');
    return { ok: true, rebooting: true };
  }

  async reboot(): Promise<{ ok: boolean; rebooting?: boolean }> {
    this.bootEpoch = Date.now();
    this.emitLog('sys', 'Simulated clean warm reboot into Normal Mode.');
    return { ok: true, rebooting: true };
  }

  async uploadOtaFirmware(
    firmwareBin: Uint8Array,
    expectedRole: BoardRole,
    onProgress?: (pct: number, loaded: number, total: number) => void
  ): Promise<{ ok: boolean; rebooting?: boolean }> {
    const check = validateFirmwareSentinel(firmwareBin, expectedRole);
    if (!check.ok) {
      throw new Error(check.message);
    }
    for (let pct = 20; pct <= 100; pct += 20) {
      await new Promise((r) => setTimeout(r, 40));
      onProgress?.(pct, Math.round((pct / 100) * firmwareBin.length), firmwareBin.length);
    }
    this.emitLog(
      'sys',
      `Simulated OTA upload verified 0xBEEFCAFE (${check.sentinel?.role} v${check.sentinel?.fwVersion}) -> booting app1!`
    );
    return { ok: true, rebooting: true };
  }
}
