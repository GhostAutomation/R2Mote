// Authoritative TypeScript Mirror of firmware/include/r2mote_types.h, r2mote_nvs.h,
// r2mote_sentinel.h, and firmware/docs/protocol-and-nvs.md (Tier 1 — C2B5 Convention MVP)

export type BoardRole = 'R2MOTE_LITE' | 'R2MOTE_RX';
export type FlashSizeMb = 4 | 8;
export type OperatingMode = 'normal' | 'maintenance' | 'elrs_passthrough';
export type GamepadTransportType = 'none' | 'ble' | 'bt_classic' | 'usb';

// Flash Offsets (Unified across 4 MB min_spiffs_4mb.csv and 8 MB default_8mb.csv)
export const FLASH_OFFSETS = {
  BOOTLOADER: 0x001000,
  PARTITIONS: 0x008000,
  NVS: 0x009000,
  OTADATA: 0x00e000,
  APP0: 0x010000,
  APP1_4MB: 0x1f0000,
  APP1_8MB: 0x340000,
  SPIFFS_4MB: 0x3d0000,
  SPIFFS_8MB: 0x670000,
} as const;

export const NVS_PARTITION_SIZE_BYTES = 0x5000; // 20,480 bytes (5 x 4,096 B pages)
export const OTADATA_PARTITION_SIZE_BYTES = 0x2000; // 8,192 bytes (2 x 4,096 B sectors)
export const NVS_NAMESPACE = 'r2mote';
export const NVS_SCHEMA_VERSION = 1;
export const MAX_NVS_KEY_LEN = 15;
export const WIFI_SSID_MAX_LEN = 32;
export const WIFI_PASS_MIN_LEN = 8;
export const WIFI_PASS_MAX_LEN = 63;

export const DISPLAY_TYPES = [
  { value: 0, label: 'None (0 B Idle RAM)', shortLabel: 'None' },
  { value: 1, label: 'I2C OLED 128×32 (SSD1306)', shortLabel: 'I2C 128×32' },
  { value: 2, label: 'I2C OLED 128×64 (SSD1306 / SH1106)', shortLabel: 'I2C 128×64' },
  { value: 3, label: 'SPI IPS TFT 160×80 (ST7735S)', shortLabel: 'SPI 160×80' },
  { value: 4, label: 'SPI IPS TFT 240×240 (ST7789)', shortLabel: 'SPI 240×240' },
] as const;

export const DISPLAY_ROTATIONS = [
  { value: 0, label: '0° (Landscape / Default)' },
  { value: 1, label: '90° Clockwise' },
  { value: 2, label: '180° Inverted' },
  { value: 3, label: '270° Counter-Clockwise' },
] as const;

export const SERIAL_MODES = [
  { value: 0, label: 'Disabled (0 B Idle RAM)' },
  { value: 1, label: 'R2Mote Framed UART (Tier 2)' },
  { value: 2, label: 'Inverted SBUS 100k 8E2 (Tier 2)' },
  { value: 3, label: 'FlySky IBUS 115.2k (Tier 2)' },
  { value: 4, label: 'CRSF Passthrough 420k (Tier 2)' },
] as const;

export const CAN_KBPS_OPTIONS = [125, 250, 500, 1000] as const;
export const CAN_RATE_HZ_OPTIONS = [50, 100] as const;
export const TELEM_RATIO_OPTIONS = [
  { value: 4, label: '1:4 (Maximum Telemetry Bandwidth)' },
  { value: 8, label: '1:8 (Recommended Convention Balance)' },
] as const;
export const TX_PWR_MW_OPTIONS = [10, 25, 50, 100] as const;

export const AXIS_INVERT_BITS = [
  { bit: 0, mask: 1 << 0, key: 'LX', label: 'Invert Left Stick X (LX)' },
  { bit: 1, mask: 1 << 1, key: 'LY', label: 'Invert Left Stick Y (LY)' },
  { bit: 2, mask: 1 << 2, key: 'RX', label: 'Invert Right Stick X (RX)' },
  { bit: 3, mask: 1 << 3, key: 'RY', label: 'Invert Right Stick Y (RY)' },
] as const;

// Canonical 26-key "r2mote" NVS Configuration
export interface R2MoteConfig {
  schema_ver: number;      // u16: 1
  disp_type: number;       // u8:  0..4
  disp_rot: number;        // u8:  0..3
  disp_bright: number;     // u8:  0..255
  disp_sleep_s: number;    // u16: 0..3600 (0 = never sleep)
  osd_cycle_s: number;     // u8:  0..255 (default 30 on Lite, 0 on RX)
  telem_ratio: number;     // u8:  4 or 8
  tx_pwr_mw: number;       // u16: 10, 25, 50, 100
  deadzone_pct: number;    // u8:  0..30
  axis_inv_mask: number;   // u8:  0..15
  lock_enabled: number;    // u8:  0..1
  paired_mac: string;      // 6-byte blob formatted as "AA:BB:CC:DD:EE:FF"
  rumble_en: number;       // u8:  0..1 (Master switch)
  rmb_ready: number;       // u8:  0..1 (Link Ready: 1x150ms Weak)
  rmb_failsafe: number;    // u8:  0..1 (RF Failsafe: 3x120ms Weak, vital safety alert)
  rmb_droid_alm: number;   // u8:  0..1 (Droid Battery / CAN Bus Alarm, vital safety alert)
  rmb_op_bat: number;      // u8:  0..1 (Operator Low Battery <25%/<20%, vital safety alert)
  rmb_notify: number;      // u8:  0..1 (Explicit droid rx.notify() commands)
  can_kbps: number;        // u16: 125, 250, 500, 1000
  can_rate_hz: number;     // u8:  50 or 100
  fs_timeout_ms: number;   // u16: 150..1000
  serial_mode: number;     // u8:  0..4
  pwm_en_mask: number;     // u8:  0..15
  wifi_mode: number;       // u8:  0 (SoftAP) or 1 (STA_Fallback)
  wifi_ssid: string;       // sz:  0..32 ASCII chars
  wifi_pass: string;       // sz:  8..63 ASCII chars
}

export const ALL_R2MOTE_NVS_KEYS: readonly (keyof R2MoteConfig)[] = [
  'schema_ver',
  'disp_type',
  'disp_rot',
  'disp_bright',
  'disp_sleep_s',
  'osd_cycle_s',
  'telem_ratio',
  'tx_pwr_mw',
  'deadzone_pct',
  'axis_inv_mask',
  'lock_enabled',
  'paired_mac',
  'rumble_en',
  'rmb_ready',
  'rmb_failsafe',
  'rmb_droid_alm',
  'rmb_op_bat',
  'rmb_notify',
  'can_kbps',
  'can_rate_hz',
  'fs_timeout_ms',
  'serial_mode',
  'pwm_en_mask',
  'wifi_mode',
  'wifi_ssid',
  'wifi_pass',
] as const;

export function createDefaultConfig(role: BoardRole): R2MoteConfig {
  return {
    schema_ver: NVS_SCHEMA_VERSION,
    disp_type: 0,
    disp_rot: 0,
    disp_bright: 200,
    disp_sleep_s: 120,
    osd_cycle_s: role === 'R2MOTE_RX' ? 0 : 30,
    telem_ratio: 8,
    tx_pwr_mw: 100,
    deadzone_pct: 5,
    axis_inv_mask: 0,
    lock_enabled: 1,
    paired_mac: '00:00:00:00:00:00',
    rumble_en: 1,
    rmb_ready: 1,
    rmb_failsafe: 1,
    rmb_droid_alm: 1,
    rmb_op_bat: 1,
    rmb_notify: 1,
    can_kbps: 125,
    can_rate_hz: 50,
    fs_timeout_ms: 250,
    serial_mode: 0,
    pwm_en_mask: 0,
    wifi_mode: 0,
    wifi_ssid: '',
    wifi_pass: 'r2builders',
  };
}

export interface ConfigValidationResult {
  ok: boolean;
  field?: keyof R2MoteConfig | 'json';
  detail?: string;
}

export function parseMacColonHex(str: string): Uint8Array | null {
  if (typeof str !== 'string' || str.length !== 17) {
    return null;
  }
  const out = new Uint8Array(6);
  for (let i = 0; i < 6; i++) {
    const pos = i * 3;
    if (i < 5 && str[pos + 2] !== ':' && str[pos + 2] !== '-') {
      return null;
    }
    const hex = str.slice(pos, pos + 2);
    if (!/^[0-9a-fA-F]{2}$/.test(hex)) {
      return null;
    }
    out[i] = parseInt(hex, 16);
  }
  return out;
}

export function formatMacColonHex(bytes: ArrayLike<number>): string {
  if (bytes.length !== 6) {
    throw new Error(`Expected 6 MAC bytes, got ${bytes.length}`);
  }
  const parts: string[] = [];
  for (let i = 0; i < 6; i++) {
    parts.push((bytes[i] & 0xff).toString(16).toUpperCase().padStart(2, '0'));
  }
  return parts.join(':');
}

export function isNonZeroMac(macStr: string): boolean {
  const parsed = parseMacColonHex(macStr);
  if (!parsed) return false;
  return parsed.some((b) => b !== 0);
}

function isIntInRange(val: unknown, min: number, max: number): val is number {
  return typeof val === 'number' && Number.isInteger(val) && val >= min && val <= max;
}

function isAsciiWithin(str: unknown, minLen: number, maxLen: number): str is string {
  if (typeof str !== 'string') return false;
  if (str.length < minLen || str.length > maxLen) return false;
  for (let i = 0; i < str.length; i++) {
    const code = str.charCodeAt(i);
    if (code < 0x20 || code > 0x7e) {
      return false;
    }
  }
  return true;
}

// Byte-for-byte mirror of validateConfig() in firmware/src/core/r2mote_nvs_schema.cpp
export function validateConfig(cfg: R2MoteConfig): ConfigValidationResult {
  if (cfg.schema_ver !== NVS_SCHEMA_VERSION) {
    return { ok: false, field: 'schema_ver', detail: 'must equal 1' };
  }
  if (!isIntInRange(cfg.disp_type, 0, 4)) {
    return { ok: false, field: 'disp_type', detail: 'must be in range 0..4' };
  }
  if (!isIntInRange(cfg.disp_rot, 0, 3)) {
    return { ok: false, field: 'disp_rot', detail: 'must be in range 0..3' };
  }
  if (!isIntInRange(cfg.disp_bright, 0, 255)) {
    return { ok: false, field: 'disp_bright', detail: 'must be in range 0..255' };
  }
  if (!isIntInRange(cfg.disp_sleep_s, 0, 3600)) {
    return { ok: false, field: 'disp_sleep_s', detail: 'must be in range 0..3600' };
  }
  if (!isIntInRange(cfg.osd_cycle_s, 0, 255)) {
    return { ok: false, field: 'osd_cycle_s', detail: 'must be in range 0..255' };
  }
  if (cfg.telem_ratio !== 4 && cfg.telem_ratio !== 8) {
    return { ok: false, field: 'telem_ratio', detail: 'must be 4 or 8' };
  }
  if (
    cfg.tx_pwr_mw !== 10 &&
    cfg.tx_pwr_mw !== 25 &&
    cfg.tx_pwr_mw !== 50 &&
    cfg.tx_pwr_mw !== 100
  ) {
    return { ok: false, field: 'tx_pwr_mw', detail: 'must be 10, 25, 50, or 100' };
  }
  if (!isIntInRange(cfg.deadzone_pct, 0, 30)) {
    return { ok: false, field: 'deadzone_pct', detail: 'must be in range 0..30' };
  }
  if (!isIntInRange(cfg.axis_inv_mask, 0, 15)) {
    return { ok: false, field: 'axis_inv_mask', detail: 'must be in range 0..15' };
  }
  if (!isIntInRange(cfg.lock_enabled, 0, 1)) {
    return { ok: false, field: 'lock_enabled', detail: 'must be 0 or 1' };
  }
  if (parseMacColonHex(cfg.paired_mac) === null) {
    return { ok: false, field: 'paired_mac', detail: 'must be AA:BB:CC:DD:EE:FF' };
  }
  if (!isIntInRange(cfg.rumble_en, 0, 1)) {
    return { ok: false, field: 'rumble_en', detail: 'must be 0 or 1' };
  }
  if (!isIntInRange(cfg.rmb_ready, 0, 1)) {
    return { ok: false, field: 'rmb_ready', detail: 'must be 0 or 1' };
  }
  if (!isIntInRange(cfg.rmb_failsafe, 0, 1)) {
    return { ok: false, field: 'rmb_failsafe', detail: 'must be 0 or 1' };
  }
  if (!isIntInRange(cfg.rmb_droid_alm, 0, 1)) {
    return { ok: false, field: 'rmb_droid_alm', detail: 'must be 0 or 1' };
  }
  if (!isIntInRange(cfg.rmb_op_bat, 0, 1)) {
    return { ok: false, field: 'rmb_op_bat', detail: 'must be 0 or 1' };
  }
  if (!isIntInRange(cfg.rmb_notify, 0, 1)) {
    return { ok: false, field: 'rmb_notify', detail: 'must be 0 or 1' };
  }
  if (
    cfg.can_kbps !== 125 &&
    cfg.can_kbps !== 250 &&
    cfg.can_kbps !== 500 &&
    cfg.can_kbps !== 1000
  ) {
    return { ok: false, field: 'can_kbps', detail: 'must be 125, 250, 500, or 1000' };
  }
  if (cfg.can_rate_hz !== 50 && cfg.can_rate_hz !== 100) {
    return { ok: false, field: 'can_rate_hz', detail: 'must be 50 or 100' };
  }
  if (!isIntInRange(cfg.fs_timeout_ms, 150, 1000)) {
    return { ok: false, field: 'fs_timeout_ms', detail: 'must be in range 150..1000' };
  }
  if (!isIntInRange(cfg.serial_mode, 0, 4)) {
    return { ok: false, field: 'serial_mode', detail: 'must be in range 0..4' };
  }
  if (!isIntInRange(cfg.pwm_en_mask, 0, 15)) {
    return { ok: false, field: 'pwm_en_mask', detail: 'must be in range 0..15' };
  }
  if (!isIntInRange(cfg.wifi_mode, 0, 1)) {
    return { ok: false, field: 'wifi_mode', detail: 'must be 0 (SoftAP) or 1 (STA_Fallback)' };
  }
  if (!isAsciiWithin(cfg.wifi_ssid, 0, WIFI_SSID_MAX_LEN)) {
    return { ok: false, field: 'wifi_ssid', detail: 'must be 0..32 printable ASCII characters' };
  }
  if (!isAsciiWithin(cfg.wifi_pass, WIFI_PASS_MIN_LEN, WIFI_PASS_MAX_LEN)) {
    return {
      ok: false,
      field: 'wifi_pass',
      detail: 'WPA2 passphrase must be 8..63 printable ASCII characters',
    };
  }
  return { ok: true };
}

// Unified 16-button digital bitmask (ADR 0006 & r2mote_types.h)
export const R2_BUTTONS = [
  { bit: 0, mask: 1 << 0, xbox: 'A', ps: 'Cross', short: 'A / ×', group: 'face' },
  { bit: 1, mask: 1 << 1, xbox: 'B', ps: 'Circle', short: 'B / ○', group: 'face' },
  { bit: 2, mask: 1 << 2, xbox: 'X', ps: 'Square', short: 'X / □', group: 'face' },
  { bit: 3, mask: 1 << 3, xbox: 'Y', ps: 'Triangle', short: 'Y / △', group: 'face' },
  { bit: 4, mask: 1 << 4, xbox: 'LB', ps: 'L1', short: 'LB / L1', group: 'shoulder' },
  { bit: 5, mask: 1 << 5, xbox: 'RB', ps: 'R1', short: 'RB / R1', group: 'shoulder' },
  { bit: 6, mask: 1 << 6, xbox: 'L3', ps: 'L3', short: 'L3', group: 'stick' },
  { bit: 7, mask: 1 << 7, xbox: 'R3', ps: 'R3', short: 'R3', group: 'stick' },
  { bit: 8, mask: 1 << 8, xbox: 'D-Up', ps: 'D-Up', short: '▲ Up', group: 'dpad' },
  { bit: 9, mask: 1 << 9, xbox: 'D-Down', ps: 'D-Down', short: '▼ Down', group: 'dpad' },
  { bit: 10, mask: 1 << 10, xbox: 'D-Left', ps: 'D-Left', short: '◀ Left', group: 'dpad' },
  { bit: 11, mask: 1 << 11, xbox: 'D-Right', ps: 'D-Right', short: '▶ Right', group: 'dpad' },
  { bit: 12, mask: 1 << 12, xbox: 'View', ps: 'Create', short: 'View', group: 'system' },
  { bit: 13, mask: 1 << 13, xbox: 'Menu', ps: 'Options', short: 'Menu', group: 'system' },
  { bit: 14, mask: 1 << 14, xbox: 'Xbox', ps: 'PS', short: 'Guide', group: 'system' },
  { bit: 15, mask: 1 << 15, xbox: 'Share', ps: 'Mic/Aux', short: 'Share', group: 'system' },
] as const;

// C2B5 CAN Node Presence Bitmask (ADR 0005 0x5200 [15:0] & ADR 0006 BoardId::R2MoteRx = 4)
export const C2B5_CAN_BOARDS = [
  { bit: 0, mask: 1 << 0, id: 'kernel', name: 'Kernel', role: 'ESP32-S3 Body Master' },
  { bit: 1, mask: 1 << 1, id: 'front_panel', name: 'FrontPanel', role: 'Body Logic & Indicators' },
  { bit: 2, mask: 1 << 2, id: 'drive', name: 'Drive', role: 'Differential Foot Drivetrain' },
  { bit: 3, mask: 1 << 3, id: 'dome', name: 'Dome', role: 'Holo / Periscope / Dome Node' },
  { bit: 4, mask: 1 << 4, id: 'r2mote_rx', name: 'R2Mote RX', role: 'ELRS-to-CAN Receiver (ID 4)' },
] as const;

export const RUMBLE_CMD_LABELS: Record<number, string> = {
  0: 'Idle (None)',
  1: 'ShortTick (1×50ms Weak)',
  2: 'DoubleTap (2×80ms Weak)',
  3: 'Warning (1×300ms Strong)',
  4: 'Critical (3×400ms Strong)',
};

export interface FirmwareInfoSnapshot {
  ok: boolean;
  cmd?: string;
  id?: number;
  role: BoardRole;
  flash_mb: number;
  fw_version: string;
  nvs_offset: number;
  nvs_size: number;
  running_partition: string;
  running_partition_addr: number;
  running_partition_size: number;
  next_ota_partition: string;
  mac: string;
  hostname: string;
  sentinel_magic: string;
  mode: OperatingMode;
  reset_reason: number;
  uptime_ms: number;
}

export interface GamepadSnapshot {
  connected: boolean;
  armed: boolean;
  transport: GamepadTransportType;
  lx: number;          // -32767..+32767
  ly: number;          // -32767..+32767
  rx: number;          // -32767..+32767
  ry: number;          // -32767..+32767
  lt: number;          // 0..1023
  rt: number;          // 0..1023
  buttons: number;     // 16-bit mask
  battery_pct: number; // 0..100, 255 = unknown
  age_ms: number;
}

export interface BatteryPackSnapshot {
  present: boolean;
  level: number; // 0=Low, 1=Med, 2=High, 3=Unknown
  pct: number;   // 0..100, 127 = unknown
  mv: number;    // 0 = unmeasured
}

export interface DroidTelemetrySnapshot {
  online_boards_mask: number;
  status_flags: number; // bit0=armed, bit1=failsafe, bit2=charging, bits[4:3]=alarm
  proto_ver: number;
  frame_seq: number;
  rx_vin_mv: number;
  battery_left: BatteryPackSnapshot;
  battery_right: BatteryPackSnapshot;
  battery_dome: BatteryPackSnapshot;
  active_effect_id: number;
  fx_seq: number;
  rumble_cmd: number;
  rumble_seq: number;
  sound_playing: boolean;
  sound_seq: number;
  sound_bank: number;
  sound_track: number;
  custom_0: number;
  custom_1: number;
  flight_mode_label: string;
  age_ms: number;
}

export interface SystemStatusSnapshot {
  ok: boolean;
  cmd?: string;
  id?: number;
  role: BoardRole;
  mode: OperatingMode;
  self_test_passed: boolean;
  nvs_ready: boolean;
  littlefs_ready: boolean;
  adc_ready: boolean;
  ota_pending_verify: boolean;
  ota_marked_valid: boolean;
  armed: boolean;
  failsafe_active: boolean;
  pairing_active: boolean;
  rf_linked: boolean;
  rf_lq_pct: number;
  rf_rssi_dbm: number;
  adc_pwr_mv: number;
  vbat_mv: number;
  vbat_pct: number;
  rx_vin_mv: number;
  btn_bind_wifi: boolean;
  btn_pair: boolean;
  free_heap_bytes: number;
  min_free_heap_bytes: number;
  littlefs_total_bytes: number;
  littlefs_used_bytes: number;
  maintenance_idle_remaining_ms: number;
  uptime_ms: number;
  gamepad: GamepadSnapshot;
  telemetry: DroidTelemetrySnapshot;
}

export interface R2MoteProfileExport {
  profile_format: 'r2mote-config-v1';
  exported_at: string;
  target_role?: BoardRole;
  notes?: string;
  config: R2MoteConfig;
}
