// Stock ExpressLRS v4 Hardware Matrix & Unified Firmware Provisioning Catalog
// Grounded in ADR 0001 & ADR 0003:
// - R2Mote Lite (`Internal RX_AS_TX` 100 mW): ONLY PA-equipped `RadioMaster XR1` & `RadioMaster RP3 V2`!
//   `RadioMaster RP1` & `RP2` (10 mW PA-less) are strictly excluded on R2Mote Lite.
// - R2Mote RX (`RX`): `RadioMaster XR1`, `RadioMaster RP3 V2`, `RadioMaster RP1`, and `RadioMaster RP2`.
// - All bundled presets enforce `EU_CE_2400` LBT and `wifi-on-interval = -1` (zero convention auto-AP).

import type { BoardRole } from '../types/r2mote';

export type ElrsModuleId =
  | 'radiomaster_xr1'
  | 'radiomaster_rp3_v2'
  | 'radiomaster_rp1'
  | 'radiomaster_rp2';

export type ElrsChipPlatform = 'ESP32-C3' | 'ESP8285';

export interface ElrsHardwareModule {
  id: ElrsModuleId;
  name: string;
  vendor: 'RadioMaster';
  mcu: ElrsChipPlatform;
  rfChip: string;
  hasExternalPa: boolean;
  maxPowerMw: 10 | 100;
  antennaConfig: string;
  supportedBoardRoles: readonly BoardRole[];
  elrsTargetRx: string;
  elrsTargetRxAsTx?: string;
  bundledFirmwareFileByRole: Partial<Record<BoardRole, string>>;
  recommendedUse: string;
  exclusionReasonOnLite?: string;
}

export const ELRS_STOCK_VERSION = '4.0.2';
export const ELRS_REGULATORY_DOMAIN = 'EU_CE_2400';
export const ELRS_AUTO_WIFI_INTERVAL = -1; // Disabled per ADR 0003 so unbound RX never opens convention AP

export const ELRS_HARDWARE_MODULES: readonly ElrsHardwareModule[] = [
  {
    id: 'radiomaster_xr1',
    name: 'RadioMaster XR1 Nano',
    vendor: 'RadioMaster',
    mcu: 'ESP32-C3',
    rfChip: 'Semtech LR1121 (2.4 GHz + Integrated 100 mW PA)',
    hasExternalPa: true,
    maxPowerMw: 100,
    antennaConfig: 'Single U.FL T-Antenna (100 mW / +20 dBm)',
    supportedBoardRoles: ['R2MOTE_LITE', 'R2MOTE_RX'],
    elrsTargetRx: 'RadioMaster XR1 2.4/900 RX',
    elrsTargetRxAsTx: 'RadioMaster XR1 2.4/900 RX (Internal RX_AS_TX 100mW)',
    bundledFirmwareFileByRole: {
      R2MOTE_LITE: 'elrs-v4.0.2-xr1-rx_as_tx-eu_ce_2400-nowifi.bin',
      R2MOTE_RX: 'elrs-v4.0.2-xr1-rx-eu_ce_2400-nowifi.bin',
    },
    recommendedUse:
      'Primary Stage 1 & Stage 2 choice for R2Mote Lite (100 mW TX) and long-range R2Mote RX.',
  },
  {
    id: 'radiomaster_rp3_v2',
    name: 'RadioMaster RP3 V2 Diversity',
    vendor: 'RadioMaster',
    mcu: 'ESP8285',
    rfChip: 'Semtech SX1280 + SKY65383-11 PA/LNA',
    hasExternalPa: true,
    maxPowerMw: 100,
    antennaConfig: 'Dual U.FL Switched Antenna Diversity (100 mW / +20 dBm)',
    supportedBoardRoles: ['R2MOTE_LITE', 'R2MOTE_RX'],
    elrsTargetRx: 'RadioMaster RP3 V2 2400 RX',
    elrsTargetRxAsTx: 'RadioMaster RP3 V2 2400 RX (Internal RX_AS_TX 100mW)',
    bundledFirmwareFileByRole: {
      R2MOTE_LITE: 'elrs-v4.0.2-rp3_v2-rx_as_tx-eu_ce_2400-nowifi.bin',
      R2MOTE_RX: 'elrs-v4.0.2-rp3_v2-rx-eu_ce_2400-nowifi.bin',
    },
    recommendedUse:
      'Recommended Diversity RX for aluminum-skinned droids (C2B5) and verified 100 mW TX option on R2Mote Lite.',
  },
  {
    id: 'radiomaster_rp1',
    name: 'RadioMaster RP1 Nano',
    vendor: 'RadioMaster',
    mcu: 'ESP8285',
    rfChip: 'Semtech SX1280 (Bare RF Output — No External PA)',
    hasExternalPa: false,
    maxPowerMw: 10,
    antennaConfig: 'Single U.FL T-Antenna (10 mW / +10 dBm max)',
    supportedBoardRoles: ['R2MOTE_RX'],
    elrsTargetRx: 'RadioMaster RP1 2400 RX',
    bundledFirmwareFileByRole: {
      R2MOTE_RX: 'elrs-v4.0.2-rp1-rx-eu_ce_2400-nowifi.bin',
    },
    recommendedUse: 'Economy R2Mote RX receiver for styrene/3D-printed droids at moderate range.',
    exclusionReasonOnLite:
      'Excluded on R2Mote Lite (ADR 0001): RP1 lacks an RF Power Amplifier and tops out at 10 mW (+10 dBm), sacrificing 10 dB of convention link margin.',
  },
  {
    id: 'radiomaster_rp2',
    name: 'RadioMaster RP2 Ceramic Tower',
    vendor: 'RadioMaster',
    mcu: 'ESP8285',
    rfChip: 'Semtech SX1280 (Onboard SMD Ceramic Antenna — No PA)',
    hasExternalPa: false,
    maxPowerMw: 10,
    antennaConfig: 'Integrated SMD Ceramic Antenna (10 mW / +10 dBm max)',
    supportedBoardRoles: ['R2MOTE_RX'],
    elrsTargetRx: 'RadioMaster RP2 2400 RX',
    bundledFirmwareFileByRole: {
      R2MOTE_RX: 'elrs-v4.0.2-rp2-rx-eu_ce_2400-nowifi.bin',
    },
    recommendedUse: 'Compact zero-wire bench/plastic R2Mote RX receiver (not for metal domes/bodies).',
    exclusionReasonOnLite:
      'Excluded on R2Mote Lite (ADR 0001): RP2 has no RF Power Amplifier (10 mW max) and an internal ceramic antenna susceptible to hand detuning.',
  },
] as const;

/**
 * Returns ONLY the hardware modules permitted for `role`:
 * - `R2MOTE_LITE` -> `[XR1, RP3 V2]` (100 mW PA-equipped only; RP1 & RP2 strictly excluded!)
 * - `R2MOTE_RX`   -> `[XR1, RP3 V2, RP1, RP2]`
 */
export function getCompatibleElrsModules(role: BoardRole): ElrsHardwareModule[] {
  return ELRS_HARDWARE_MODULES.filter((m) => m.supportedBoardRoles.includes(role));
}

/**
 * Returns modules explicitly excluded for `role` so the UI can display an educational hardware warning badge.
 */
export function getExcludedElrsModules(role: BoardRole): ElrsHardwareModule[] {
  return ELRS_HARDWARE_MODULES.filter((m) => !m.supportedBoardRoles.includes(role));
}

export interface ElrsPresetOptions {
  domain: 'EU_CE_2400';
  wifiOnInterval: -1;
  rcvrUartBaud: 420000;
  lockOnFirstConnection: true;
  isAirport: false;
  flashDiscriminator: number;
}

/**
 * Builds the canonical Stock ExpressLRS v4 `options.json` payload matching R2Mote ADR 0001 & ADR 0003:
 * - `domain: 3` (`EU_CE_2400` LBT)
 * - `wifi-on-interval: -1` (never auto-start Wi-Fi AP on convention floor)
 * - `rcvr-uart-baud: 420000`
 */
export function buildElrsOptionsPayload(flashDiscriminator = 0x52324d54): Record<string, unknown> {
  return {
    domain: 3, // EU_CE_2400 LBT
    'domain-name': ELRS_REGULATORY_DOMAIN,
    'wifi-on-interval': ELRS_AUTO_WIFI_INTERVAL,
    'rcvr-uart-baud': 420000,
    'lock-on-first-connection': true,
    'is-airport': false,
    'flash-discriminator': flashDiscriminator >>> 0,
  };
}
