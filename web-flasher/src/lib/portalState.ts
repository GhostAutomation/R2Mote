// Shareable Hash-Query URL Router & Non-Blocking Hardware/Wizard State Sync (#28, #29, #30)
// Ensures:
// 1. Visiting `/` or `#/` opens the Showcase Landing Page (`view: 'showcase'`).
// 2. Visiting `#/configure` opens Configure in `Wizard` mode by default (`configureMode: 'wizard'`),
//    while `#/configure?mode=advanced` opens the full 3-tab `Advanced` workspace.
// 3. Selected board role, flash size, radio modules, display types, battery choice, droid bus,
//    CAN speed, wizard step, and language are persisted in the URL hash query string so `F5`
//    refresh retains every active selection without GitHub Pages 404s or locking any choice.

import type { ActiveTabId } from '../components/HeaderBar';
import type { ElrsModuleId } from './elrsCatalog';
import { detectInitialLocale, isLocale, type Locale } from './i18n';
import type { BoardRole, FlashSizeMb, R2MoteConfig } from '../types/r2mote';

export type PortalView = 'showcase' | 'configure';
export type ConfigureMode = 'wizard' | 'advanced';
export type WizardStep = 1 | 2 | 3 | 4 | 5;

export type GamepadChoice = 'ble_wireless' | 'usb_xbox360';
export type LiteBatteryChoice = '18650' | 'lipo_jst';
export type DroidBusChoice = 'c2b5_can' | 'framed_uart' | 'sbus_ibus' | 'pwm_servo';
export type LiteElrsChoice = 'radiomaster_xr1' | 'radiomaster_rp3_v2';
export type DisplayChoice = 0 | 1 | 2 | 3 | 4;
export type CanKbpsChoice = 125 | 250 | 500 | 1000;

export interface HardwarePlannerState {
  gamepad: GamepadChoice;
  liteBattery: LiteBatteryChoice;
  liteElrs: LiteElrsChoice;
  rxElrs: ElrsModuleId;
  droidBus: DroidBusChoice;
  liteDisplay: DisplayChoice;
  rxDisplay: DisplayChoice;
  canKbps: CanKbpsChoice;
}

export interface PortalUrlState {
  view: PortalView;
  configureMode: ConfigureMode;
  wizardStep: WizardStep;
  advTab: ActiveTabId;
  role: BoardRole;
  flashMb: FlashSizeMb;
  planner: HardwarePlannerState;
  locale: Locale;
  hasExplicitQuerySelections: boolean;
}

export function createDefaultPlannerState(): HardwarePlannerState {
  return {
    gamepad: 'ble_wireless',
    liteBattery: '18650',
    liteElrs: 'radiomaster_xr1',
    rxElrs: 'radiomaster_rp3_v2',
    droidBus: 'c2b5_can',
    liteDisplay: 0,
    rxDisplay: 0,
    canKbps: 125,
  };
}

export function createDefaultPortalState(locale?: Locale): PortalUrlState {
  return {
    view: 'showcase',
    configureMode: 'wizard',
    wizardStep: 1,
    advTab: 'install',
    role: 'R2MOTE_LITE',
    flashMb: 4,
    planner: createDefaultPlannerState(),
    locale: locale ?? detectInitialLocale(),
    hasExplicitQuerySelections: false,
  };
}

const ELRS_SHORT_TO_ID: Record<string, ElrsModuleId> = {
  xr1: 'radiomaster_xr1',
  rp3: 'radiomaster_rp3_v2',
  rp3_v2: 'radiomaster_rp3_v2',
  rp1: 'radiomaster_rp1',
  rp2: 'radiomaster_rp2',
  radiomaster_xr1: 'radiomaster_xr1',
  radiomaster_rp3_v2: 'radiomaster_rp3_v2',
  radiomaster_rp1: 'radiomaster_rp1',
  radiomaster_rp2: 'radiomaster_rp2',
};

const ELRS_ID_TO_SHORT: Record<ElrsModuleId, string> = {
  radiomaster_xr1: 'xr1',
  radiomaster_rp3_v2: 'rp3_v2',
  radiomaster_rp1: 'rp1',
  radiomaster_rp2: 'rp2',
};

function parseDisplayChoice(val: string | null, fallback: DisplayChoice): DisplayChoice {
  if (val === '0' || val === '1' || val === '2' || val === '3' || val === '4') {
    return Number(val) as DisplayChoice;
  }
  return fallback;
}

function parseCanKbps(val: string | null, fallback: CanKbpsChoice): CanKbpsChoice {
  if (val === '125' || val === '250' || val === '500' || val === '1000') {
    return Number(val) as CanKbpsChoice;
  }
  return fallback;
}

export function parsePortalHash(
  rawHash: string,
  opts?: { storedLang?: string | null; navigatorLang?: string | null }
): PortalUrlState {
  const cleaned = (rawHash || '').replace(/^#/, '').trim();
  const qIdx = cleaned.indexOf('?');
  const pathPart = (qIdx >= 0 ? cleaned.slice(0, qIdx) : cleaned).replace(/\/+$/, '') || '/';
  const queryStr = qIdx >= 0 ? cleaned.slice(qIdx + 1) : '';
  const params = new URLSearchParams(queryStr);

  const view: PortalView =
    pathPart === '/configure' || pathPart === 'configure' ? 'configure' : 'showcase';

  const modeParam = params.get('mode')?.toLowerCase();
  const configureMode: ConfigureMode = modeParam === 'advanced' ? 'advanced' : 'wizard';

  const stepNum = Number(params.get('step'));
  const wizardStep: WizardStep =
    stepNum === 1 || stepNum === 2 || stepNum === 3 || stepNum === 4 || stepNum === 5
      ? stepNum
      : 1;

  const tabParam = params.get('tab')?.toLowerCase();
  const advTab: ActiveTabId =
    tabParam === 'radio' || tabParam === 'configure' ? tabParam : 'install';

  const roleParam = params.get('role')?.toLowerCase();
  const role: BoardRole =
    roleParam === 'rx' || roleParam === 'r2mote_rx' ? 'R2MOTE_RX' : 'R2MOTE_LITE';

  const flashMb: FlashSizeMb = params.get('flash') === '8' ? 8 : 4;

  const defaults = createDefaultPlannerState();

  const padParam = params.get('pad')?.toLowerCase();
  const gamepad: GamepadChoice =
    padParam === 'usb360' || padParam === 'usb_xbox360' ? 'usb_xbox360' : defaults.gamepad;

  const batParam = params.get('bat')?.toLowerCase();
  const liteBattery: LiteBatteryChoice =
    batParam === 'lipo' || batParam === 'lipo_jst' ? 'lipo_jst' : defaults.liteBattery;

  const txElrsMapped = ELRS_SHORT_TO_ID[params.get('txElrs')?.toLowerCase() ?? ''];
  const liteElrs: LiteElrsChoice =
    txElrsMapped === 'radiomaster_rp3_v2' ? 'radiomaster_rp3_v2' : 'radiomaster_xr1';

  const rxElrsMapped = ELRS_SHORT_TO_ID[params.get('rxElrs')?.toLowerCase() ?? ''];
  const rxElrs: ElrsModuleId = rxElrsMapped ?? defaults.rxElrs;

  const busParam = params.get('bus')?.toLowerCase();
  const droidBus: DroidBusChoice =
    busParam === 'uart' || busParam === 'framed_uart'
      ? 'framed_uart'
      : busParam === 'sbus' || busParam === 'sbus_ibus'
        ? 'sbus_ibus'
        : busParam === 'pwm' || busParam === 'pwm_servo'
          ? 'pwm_servo'
          : 'c2b5_can';

  // Support shorthand `disp` alongside `txDisp` / `rxDisp`
  const genericDisp = params.get('disp');
  const liteDisplay = parseDisplayChoice(
    params.get('txDisp') ?? (role === 'R2MOTE_LITE' ? genericDisp : null),
    defaults.liteDisplay
  );
  const rxDisplay = parseDisplayChoice(
    params.get('rxDisp') ?? (role === 'R2MOTE_RX' ? genericDisp : null),
    defaults.rxDisplay
  );
  const canKbps = parseCanKbps(params.get('can'), defaults.canKbps);

  const urlLang = params.get('lang');
  const locale = detectInitialLocale({
    urlLang,
    storedLang: opts?.storedLang,
    navigatorLang: opts?.navigatorLang,
  });

  const selectionKeys = [
    'role',
    'flash',
    'pad',
    'bat',
    'txElrs',
    'rxElrs',
    'bus',
    'disp',
    'txDisp',
    'rxDisp',
    'can',
  ];
  const hasExplicitQuerySelections = selectionKeys.some((k) => params.has(k));

  return {
    view,
    configureMode,
    wizardStep,
    advTab,
    role,
    flashMb,
    planner: {
      gamepad,
      liteBattery,
      liteElrs,
      rxElrs,
      droidBus,
      liteDisplay,
      rxDisplay,
      canKbps,
    },
    locale,
    hasExplicitQuerySelections,
  };
}

export function serializePortalHash(state: PortalUrlState): string {
  if (state.view === 'showcase') {
    // Keep root showcase hash clean unless non-default planner selections were made
    const defaults = createDefaultPlannerState();
    const params = new URLSearchParams();
    if (state.planner.gamepad !== defaults.gamepad) {
      params.set('pad', state.planner.gamepad === 'usb_xbox360' ? 'usb360' : 'ble');
    }
    if (state.planner.liteBattery !== defaults.liteBattery) {
      params.set('bat', state.planner.liteBattery === 'lipo_jst' ? 'lipo' : '18650');
    }
    if (state.planner.liteElrs !== defaults.liteElrs) {
      params.set('txElrs', ELRS_ID_TO_SHORT[state.planner.liteElrs]);
    }
    if (state.planner.rxElrs !== defaults.rxElrs) {
      params.set('rxElrs', ELRS_ID_TO_SHORT[state.planner.rxElrs]);
    }
    if (state.planner.droidBus !== defaults.droidBus) {
      params.set(
        'bus',
        state.planner.droidBus === 'framed_uart'
          ? 'uart'
          : state.planner.droidBus === 'sbus_ibus'
            ? 'sbus'
            : state.planner.droidBus === 'pwm_servo'
              ? 'pwm'
              : 'can'
      );
    }
    if (state.planner.liteDisplay !== defaults.liteDisplay) {
      params.set('txDisp', String(state.planner.liteDisplay));
    }
    if (state.planner.rxDisplay !== defaults.rxDisplay) {
      params.set('rxDisp', String(state.planner.rxDisplay));
    }
    if (state.planner.canKbps !== defaults.canKbps) {
      params.set('can', String(state.planner.canKbps));
    }
    const qs = params.toString();
    return qs ? `#/?${qs}` : '#/';
  }

  // Configure workspace: always persist selected board, mode, step/tab, and hardware choices
  // so browser refresh (`F5`) or link sharing keeps every selected option intact.
  const params = new URLSearchParams();
  params.set('mode', state.configureMode);
  if (state.configureMode === 'wizard') {
    params.set('step', String(state.wizardStep));
  } else {
    params.set('tab', state.advTab);
  }
  params.set('role', state.role === 'R2MOTE_RX' ? 'rx' : 'lite');
  params.set('flash', String(state.flashMb));
  params.set('txElrs', ELRS_ID_TO_SHORT[state.planner.liteElrs]);
  params.set('rxElrs', ELRS_ID_TO_SHORT[state.planner.rxElrs]);
  params.set('txDisp', String(state.planner.liteDisplay));
  params.set('rxDisp', String(state.planner.rxDisplay));
  params.set('bat', state.planner.liteBattery === 'lipo_jst' ? 'lipo' : '18650');
  params.set('pad', state.planner.gamepad === 'usb_xbox360' ? 'usb360' : 'ble');
  params.set(
    'bus',
    state.planner.droidBus === 'framed_uart'
      ? 'uart'
      : state.planner.droidBus === 'sbus_ibus'
        ? 'sbus'
        : state.planner.droidBus === 'pwm_servo'
          ? 'pwm'
          : 'can'
  );
  params.set('can', String(state.planner.canKbps));
  if (isLocale(state.locale)) {
    params.set('lang', state.locale);
  }
  return `#/configure?${params.toString()}`;
}

/**
 * Applies HardwarePlannerState selections non-destructively onto an `R2MoteConfig` object
 * for the active `role` without locking or restricting any subsequent user edits.
 */
export function applyPlannerToNvsConfig(
  baseConfig: R2MoteConfig,
  role: BoardRole,
  planner: HardwarePlannerState
): R2MoteConfig {
  const dispType = role === 'R2MOTE_RX' ? planner.rxDisplay : planner.liteDisplay;
  const serialMode =
    planner.droidBus === 'framed_uart'
      ? 1
      : planner.droidBus === 'sbus_ibus'
        ? 2
        : 0;
  const pwmMask = planner.droidBus === 'pwm_servo' ? 0x0f : 0;

  return {
    ...baseConfig,
    disp_type: dispType,
    osd_cycle_s: role === 'R2MOTE_RX' ? 0 : baseConfig.osd_cycle_s || 30,
    can_kbps: planner.canKbps,
    serial_mode: serialMode,
    pwm_en_mask: pwmMask,
  };
}

export function hasTier2HardwareSelection(
  role: BoardRole,
  planner: HardwarePlannerState
): boolean {
  if (role === 'R2MOTE_LITE') {
    return planner.gamepad === 'usb_xbox360';
  }
  return planner.droidBus !== 'c2b5_can';
}
