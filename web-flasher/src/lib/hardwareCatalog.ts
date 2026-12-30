// Stage 1 Hardware Shopping Guide, Anti-Trap Warnings & CSV Export Catalog (#29)
// Grounded in ADR 0001, ADR 0002, ADR 0004, ADR 0007 & hardware/bom/stage1-bom-*.csv

import { ELRS_HARDWARE_MODULES } from './elrsCatalog';
import type { Locale } from './i18n';
import type { HardwarePlannerState } from './portalState';

export type ReadinessTier = 'early_dev' | 'tier2_planned';

export interface ShoppingItem {
  id: string;
  board: 'R2MOTE_LITE' | 'R2MOTE_RX';
  designator: string;
  name: Record<Locale, string>;
  partSpec: string;
  lcscOrVendor: string;
  qty: number;
  required: boolean;
  tier: ReadinessTier;
  highlight3dPart?: string;
  note: Record<Locale, string>;
}

export interface HardwareTrapWarning {
  id: string;
  bannedPart: string;
  useInstead: string;
  title: Record<Locale, string>;
  reason: Record<Locale, string>;
}

export const REPO_GITHUB_BASE = 'https://github.com/GhostAutomation/R2Mote';

export const REPO_RESOURCE_LINKS = {
  repoRoot: REPO_GITHUB_BASE,
  liteBomCsv: `${REPO_GITHUB_BASE}/blob/main/hardware/bom/stage1-bom-lite.csv`,
  rxBomCsv: `${REPO_GITHUB_BASE}/blob/main/hardware/bom/stage1-bom-rx.csv`,
  liteKicadDir: `${REPO_GITHUB_BASE}/tree/main/hardware/r2mote-lite-carrier`,
  rxKicadDir: `${REPO_GITHUB_BASE}/tree/main/hardware/r2mote-rx-carrier`,
  stlDir: `${REPO_GITHUB_BASE}/tree/main/hardware/enclosures/stl`,
  adrDir: `${REPO_GITHUB_BASE}/tree/main/docs/adr`,
} as const;

export const HARDWARE_TRAP_WARNINGS: readonly HardwareTrapWarning[] = [
  {
    id: 'no_wrover',
    bannedPart: 'ESP32-WROVER / WROVER-E / -VE',
    useInstead: 'ESP32-DevKitC-32E (4 MB WROOM-32, 38-pin)',
    title: {
      fr: 'Pas d’ESP32-WROVER (PSRAM interdite)',
      en: 'NEVER buy ESP32-WROVER (No PSRAM)',
    },
    reason: {
      fr: 'La PSRAM des modules WROVER occupe en interne GPIO16 et GPIO17, indispensables au lien série ExpressLRS à 420 000 bauds.',
      en: 'WROVER PSRAM internally occupies GPIO16 & GPIO17, which are required for the 420,000 baud ExpressLRS CRSF UART.',
    },
  },
  {
    id: 'lite_100mw_pa',
    bannedPart: 'RadioMaster RP1 / RP2 (sur R2Mote Lite)',
    useInstead: 'RadioMaster XR1 Nano ou RP3 V2 (100 mW)',
    title: {
      fr: '100 mW avec ampli PA obligatoire côté R2Mote Lite',
      en: '100 mW PA-equipped module required on R2Mote Lite',
    },
    reason: {
      fr: 'Les RP1/RP2 n’ont pas d’ampli PA (plafonnés à 10 mW / +10 dBm) : utilisables uniquement côté récepteur RX, jamais en émetteur Lite.',
      en: 'RP1/RP2 lack an RF Power Amplifier (10 mW max) — valid on R2Mote RX, strictly excluded as the R2Mote Lite transmitter.',
    },
  },
  {
    id: 'no_mini560',
    bannedPart: 'MINI560 Buck (20 V max)',
    useInstead: 'Matek Micro BEC 6-30V ou Pololu D24V22F5 (#2858)',
    title: {
      fr: 'Pas de buck MINI560 sur batterie droïde 24 V (6S)',
      en: 'NEVER use MINI560 buck on 24 V (6S) droids',
    },
    reason: {
      fr: 'Le MINI560 grille au-dessus de 20 V (une batterie 6S chargée atteint 25.2 V + pics moteurs). Prendre un buck certifié 30–36 V.',
      en: 'MINI560 is rated 20 V max and fails on 25.2 V 6S rails + motor spikes. Use a verified 30–36 V synchronous 5 V buck.',
    },
  },
  {
    id: 'no_ams1117',
    bannedPart: 'AMS1117-3.3',
    useInstead: 'XC6220B331MR-G (C86534) ou HT7833 (C50936)',
    title: {
      fr: 'Pas de régulateur linéaire AMS1117-3.3',
      en: 'NEVER substitute AMS1117-3.3 LDO',
    },
    reason: {
      fr: 'Sa chute de tension (~1.1 V) provoque des brownouts ESP32 derrière les diodes Schottky d’isolation USB. Utiliser le LDO CMOS XC6220B331MR-G.',
      en: 'Its ~1.1 V dropout causes ESP32 brownouts downstream of USB Schottky ORing diodes. Use low-dropout CMOS XC6220B331MR-G.',
    },
  },
  {
    id: 'single_battery_lite',
    bannedPart: '18650 + JST-PH soudés ensemble',
    useInstead: 'Support 18650 (BT1) OU prise JST-PH (J4) — UN SEUL !',
    title: {
      fr: 'Ne peupler qu’UN SEUL connecteur batterie sur Lite',
      en: 'POPULATE ONE BATTERY CONNECTOR ONLY on Lite',
    },
    reason: {
      fr: 'BT1 et J4 partagent le rail BAT_P/BAT_N du chargeur TP4056. Ne jamais brancher deux cellules en parallèle, et vérifier la polarité JST-PH !',
      en: 'BT1 and J4 share the TP4056 cell rail. Never connect two cells simultaneously, and always verify JST-PH +/- wire polarity!',
    },
  },
] as const;

const DISPLAY_PART_SPECS: Record<
  1 | 2 | 3 | 4,
  {
    designator: string;
    nameFr: string;
    nameEn: string;
    partSpec: string;
    connectorNoteFr: string;
    connectorNoteEn: string;
  }
> = {
  1: {
    designator: 'J2',
    nameFr: 'Écran OLED I2C 0.91" 128×32',
    nameEn: '0.91" 128×32 I2C OLED Display',
    partSpec: 'SSD1306 128x32 I2C 4-Pin (1:GND 2:3V3 3:SCL 4:SDA)',
    connectorNoteFr: 'Connecteur 4 broches 2.54 mm J2 (vérifier ordre GND/VCC du module)',
    connectorNoteEn: '4-pin 2.54 mm header J2 (verify module GND/VCC pin order)',
  },
  2: {
    designator: 'J2',
    nameFr: 'Écran OLED I2C 0.96" / 1.3" 128×64',
    nameEn: '0.96" / 1.3" 128×64 I2C OLED Display',
    partSpec: 'SSD1306 / SH1106 128x64 I2C 4-Pin (1:GND 2:3V3 3:SCL 4:SDA)',
    connectorNoteFr: 'Connecteur 4 broches 2.54 mm J2 (diagnostic net en plein salon)',
    connectorNoteEn: '4-pin 2.54 mm header J2 (crisp pit-table diagnostic telemetry)',
  },
  3: {
    designator: 'J3',
    nameFr: 'Écran couleur IPS TFT SPI 0.96" 160×80',
    nameEn: '0.96" 160×80 SPI Color IPS TFT Display',
    partSpec: 'ST7735S 160x80 SPI 8-Pin (GND,3V3,SCK,MOSI,RES,DC,CS,BLK)',
    connectorNoteFr: 'Connecteur 8 broches 2.54 mm J3 (rafraîchissement SPI rapide)',
    connectorNoteEn: '8-pin 2.54 mm header J3 (high-refresh RGB565 telemetry)',
  },
  4: {
    designator: 'J3',
    nameFr: 'Écran couleur IPS TFT SPI 1.3" / 1.54" 240×240',
    nameEn: '1.3" / 1.54" 240×240 SPI Color IPS TFT Display',
    partSpec: 'ST7789 240x240 SPI 8-Pin (GND,3V3,SCK,MOSI,RES,DC,CS,BLK)',
    connectorNoteFr: 'Connecteur 8 broches 2.54 mm J3 (haute densité d’infos droïde)',
    connectorNoteEn: '8-pin 2.54 mm header J3 (full high-density telemetry dashboard)',
  },
};

export function buildTailoredShoppingList(planner: HardwarePlannerState): ShoppingItem[] {
  const liteRadio =
    ELRS_HARDWARE_MODULES.find((m) => m.id === planner.liteElrs) ?? ELRS_HARDWARE_MODULES[0];
  const rxRadio =
    ELRS_HARDWARE_MODULES.find((m) => m.id === planner.rxElrs) ?? ELRS_HARDWARE_MODULES[1];

  const items: ShoppingItem[] = [
    // ==================== R2MOTE LITE ====================
    {
      id: 'lite_pcb',
      board: 'R2MOTE_LITE',
      designator: 'PCB + SMD',
      name: {
        fr: 'PCB R2Mote Lite Carrier (90×60 mm) + Passifs CMS LCSC',
        en: 'R2Mote Lite Carrier PCB (90×60 mm) + LCSC SMD Passives',
      },
      partSpec: '2-Layer 1.6mm FR4 + XC6220B331MR-G, LM66100, AO3401A×2, SS24×3, 750mA PPTC, Tact×2',
      lcscOrVendor: 'JLCPCB + stage1-bom-lite.csv',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'pcb',
      note: {
        fr: 'Inclut le circuit AN1149 load-sharing, le LDO XC6220 (C86534) et les sockets 2×19 broches (C49661).',
        en: 'Includes AN1149 load-sharing, XC6220 LDO (C86534), LM66100 (C2869734), and 2×19 female sockets (C49661).',
      },
    },
    {
      id: 'lite_esp32',
      board: 'R2MOTE_LITE',
      designator: 'U1',
      name: {
        fr: 'ESP32-DevKitC-32E 38 broches (4 Mo WROOM-32)',
        en: '38-Pin ESP32-DevKitC-32E (4 MB WROOM-32)',
      },
      partSpec: 'ESP32-WROOM-32 / 32E 4MB (25.40mm row spacing) — NO WROVER',
      lcscOrVendor: 'Espressif / USB-C Clone',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'esp32',
      note: {
        fr: 'Bluetooth Dual-Mode (BR/EDR + BLE) pour PS5, PS4 et Xbox. Sans PSRAM obligatoire.',
        en: 'Dual-Mode Bluetooth (BR/EDR + BLE) for PS5, PS4 & Xbox. Strictly without PSRAM.',
      },
    },
    {
      id: 'lite_elrs',
      board: 'R2MOTE_LITE',
      designator: 'J1',
      name: {
        fr: `Module Radio Émetteur : ${liteRadio.name} (100 mW)`,
        en: `Transmitter Radio Module: ${liteRadio.name} (100 mW)`,
      },
      partSpec: `${liteRadio.name} (${liteRadio.rfChip})`,
      lcscOrVendor: 'RadioMaster (2.4 GHz)',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'elrs',
      note: {
        fr: 'Converti en Internal RX_AS_TX 100 mW directement par USB via le Wizard (pas de RP1/RP2 ici).',
        en: 'Converted to 100 mW Internal RX_AS_TX over USB in Step 3 of the Wizard (never use RP1/RP2 here).',
      },
    },
    {
      id: 'lite_power_modules',
      board: 'R2MOTE_LITE',
      designator: 'U3 + U4',
      name: {
        fr: 'Chargeur 1S TP4056 (03962A) + Boost 5 V Pololu U3V40F5',
        en: 'TP4056 1S Charger (03962A) + Pololu U3V40F5 5 V Boost',
      },
      partSpec: 'TP4056 w/ DW01A + Pololu U3V40F5 (#2891 / #4012 5.0V 2A)',
      lcscOrVendor: 'Pololu #2891 / AliExpress',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'power',
      note: {
        fr: 'Charge USB sécurisée (isolation batterie complète pendant le flash) et rail 5 V 2 A stable.',
        en: 'True load-sharing USB charge termination and 5.5 V-tolerant synchronous 5 V / 2 A boost.',
      },
    },
    planner.liteBattery === '18650'
      ? {
          id: 'lite_bat_18650',
          board: 'R2MOTE_LITE',
          designator: 'BT1',
          name: {
            fr: 'Support 18650 traversant + Cellule Li-Ion 18650 1S',
            en: '18650 Through-Hole Holder + 1S 18650 Li-Ion Cell',
          },
          partSpec: 'BH-18650-1P / Keystone 1043 (LCSC C49118395) + 18650 3000–3500mAh',
          lcscOrVendor: 'LCSC C49118395 + Cell',
          qty: 1,
          required: true,
          tier: 'early_dev',
          highlight3dPart: 'battery',
          note: {
            fr: 'Soudé côté arrière B.Cu. Laisser J4 (JST-PH) vide !',
            en: 'Mounted in rear B.Cu bay. Leave J4 (JST-PH) unpopulated!',
          },
        }
      : {
          id: 'lite_bat_lipo',
          board: 'R2MOTE_LITE',
          designator: 'J4',
          name: {
            fr: 'Embase coudée JST-PH 2P + Batterie plate LiPo 1S',
            en: '2-Pin Right-Angle JST-PH Header + 1S LiPo Pouch',
          },
          partSpec: 'JST S2B-PH-K-S (LCSC C173752) + 1S 3.7V 1500–2500mAh LiPo',
          lcscOrVendor: 'LCSC C173752 + 1S LiPo',
          qty: 1,
          required: true,
          tier: 'early_dev',
          highlight3dPart: 'battery',
          note: {
            fr: 'Vérifier la polarité +/- des fils JST-PH avant branchement ! Laisser BT1 (18650) vide !',
            en: 'Verify JST-PH +/- wire polarity before plugging in! Leave BT1 (18650) unpopulated!',
          },
        },
  ];

  if (planner.gamepad === 'usb_xbox360') {
    items.push({
      id: 'lite_usb_host',
      board: 'R2MOTE_LITE',
      designator: 'U2',
      name: {
        fr: 'Mini USB Host Shield 2.0 (HW-244 / MAX3421E)',
        en: 'Mini USB Host Shield 2.0 (HW-244 / MAX3421E)',
      },
      partSpec: 'HW-244 MAX3421E Female USB-A Daughterboard',
      lcscOrVendor: 'AliExpress / Amazon',
      qty: 1,
      required: false,
      tier: 'tier2_planned',
      highlight3dPart: 'usb_host',
      note: {
        fr: 'Pour récepteur sans fil Xbox 360 (045e:0719) ou manette filaire USB. Couper le pont 3.3V VBUS d’usine et relier VBUS à RAW (Issue #18).',
        en: 'For Xbox 360 Wireless Receiver (045e:0719) or wired USB pads. Cut factory 3.3V VBUS jumper & bridge VBUS to RAW (Issue #18).',
      },
    });
  }

  if (planner.liteDisplay !== 0) {
    const spec = DISPLAY_PART_SPECS[planner.liteDisplay];
    items.push({
      id: 'lite_display',
      board: 'R2MOTE_LITE',
      designator: spec.designator,
      name: { fr: `${spec.nameFr} (Lite)`, en: `${spec.nameEn} (Lite)` },
      partSpec: spec.partSpec,
      lcscOrVendor: 'AliExpress / LCSC C124378/C124382',
      qty: 1,
      required: false,
      tier: 'early_dev',
      highlight3dPart: 'display',
      note: { fr: spec.connectorNoteFr, en: spec.connectorNoteEn },
    });
  }

  items.push({
    id: 'lite_enclosure',
    board: 'R2MOTE_LITE',
    designator: 'PETG',
    name: {
      fr: 'Boîtier imprimé 3D PETG R2Mote Lite (4 pièces + 4× vis M3)',
      en: '3D-Printed PETG R2Mote Lite Enclosure (4 parts + 4× M3 screws)',
    },
    partSpec: 'r2mote-lite-body.stl, lid.stl, battery-hatch.stl, belt-clip.stl',
    lcscOrVendor: 'Impression 3D PETG + 4× M3×12',
    qty: 1,
    required: true,
    tier: 'early_dev',
    highlight3dPart: 'enclosure',
    note: {
      fr: 'Inclut la trappe batterie encliquetable et le clip ceinture convention.',
      en: 'Includes snap-fit rear battery hatch and convention belt clip.',
    },
  });

  // ==================== R2MOTE RX ====================
  items.push(
    {
      id: 'rx_pcb',
      board: 'R2MOTE_RX',
      designator: 'PCB + CAN',
      name: {
        fr: 'PCB R2Mote RX Carrier (72×50 mm) + Transceiver CAN & Passifs LCSC',
        en: 'R2Mote RX Carrier PCB (72×50 mm) + CAN Transceiver & LCSC Passives',
      },
      partSpec: '2-Layer 1.6mm FR4 + SN65HVD230DR (C12084), PESD1CAN (C38838), SMBJ30A, DMP4025L, XC6220',
      lcscOrVendor: 'JLCPCB + stage1-bom-rx.csv',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'pcb',
      note: {
        fr: 'Intègre les 2 ports CAN en chaînage (J6/J7), le cavalier 120 Ω (JP1) et les fentes serre-câbles anti-vibrations.',
        en: 'Includes dual daisy-chain CAN headers (J6/J7), 120 Ω jumper (JP1), and zip-tie strain-relief slots.',
      },
    },
    {
      id: 'rx_esp32',
      board: 'R2MOTE_RX',
      designator: 'U1',
      name: {
        fr: 'ESP32-DevKitC-32E 38 broches (4 Mo WROOM-32, identique à Lite)',
        en: '38-Pin ESP32-DevKitC-32E (4 MB WROOM-32, identical to Lite)',
      },
      partSpec: 'ESP32-WROOM-32 / 32E 4MB (ECO V3) — NO WROVER',
      lcscOrVendor: 'Espressif / USB-C Clone',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'esp32',
      note: {
        fr: 'Même référence exacte que R2Mote Lite pour mutualiser les pièces de rechange (Bluetooth compilé OFF côté RX).',
        en: 'Exact same DevKit as R2Mote Lite for spare-part homogeneity (Bluetooth omitted at compile time on RX).',
      },
    },
    {
      id: 'rx_elrs',
      board: 'R2MOTE_RX',
      designator: 'J1',
      name: {
        fr: `Module Radio Récepteur : ${rxRadio.name}`,
        en: `Receiver Radio Module: ${rxRadio.name}`,
      },
      partSpec: `${rxRadio.name} (${rxRadio.antennaConfig})`,
      lcscOrVendor: 'RadioMaster (2.4 GHz)',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'elrs',
      note: {
        fr:
          rxRadio.id === 'radiomaster_rp3_v2'
            ? 'Double antenne Diversity recommandée pour les droïdes en aluminium (C2B5).'
            : rxRadio.recommendedUse,
        en: rxRadio.recommendedUse,
      },
    },
    {
      id: 'rx_buck',
      board: 'R2MOTE_RX',
      designator: 'U2',
      name: {
        fr: 'Régulateur Buck 7–30 V vers 5 V (Matek Micro BEC 6-30V ou Pololu D24V22F5)',
        en: '7–30 V to 5 V Synchronous Buck (Matek Micro BEC 6-30V or Pololu D24V22F5)',
      },
      partSpec: 'Matek Micro BEC 6-30V OR Pololu D24V22F5 (#2858) — NO MINI560!',
      lcscOrVendor: 'Matek / Pololu #2858',
      qty: 1,
      required: true,
      tier: 'early_dev',
      highlight3dPart: 'power',
      note: {
        fr: 'Accepte batteries droïde 12 V comme 24 V (6S LiPo/LiFePO4), isolé du port USB-C pour le diagnostic live.',
        en: 'Handles 12 V and 24 V (6S) droid rails safely, Schottky-isolated from live USB-C diagnostics.',
      },
    }
  );

  if (planner.droidBus === 'framed_uart' || planner.droidBus === 'sbus_ibus') {
    items.push({
      id: 'rx_serial_hdr',
      board: 'R2MOTE_RX',
      designator: 'J8',
      name: {
        fr: 'Connecteur Droid Serial 4 broches (UART / SBUS / IBUS / CRSF)',
        en: '4-Pin Droid Serial Header (Framed UART / SBUS / IBUS / CRSF)',
      },
      partSpec: 'PinHeader 1x04 2.54mm / JST-XH-4P (LCSC C124378) + 1N5819WS (C7202959)',
      lcscOrVendor: 'LCSC C124378',
      qty: 1,
      required: false,
      tier: 'tier2_planned',
      highlight3dPart: 'bus',
      note: {
        fr: 'Empreinte J8 déjà routée (protégée contre le TX 5 V d’un Arduino Mega). Driver firmware Tier 2 dans Issue #19.',
        en: 'J8 footprint already routed on Stage 1 PCB (5 V Mega TX blocked by Schottky D8). Tier 2 firmware in Issue #19.',
      },
    });
  } else if (planner.droidBus === 'pwm_servo') {
    items.push({
      id: 'rx_pwm_hdrs',
      board: 'R2MOTE_RX',
      designator: 'J9–J12',
      name: {
        fr: '4× Connecteurs Servo / ESC PWM 3 broches isolés (CH1–CH4)',
        en: '4× Isolated 3-Pin Servo / ESC PWM Headers (CH1–CH4)',
      },
      partSpec: '4× PinHeader 1x03 2.54mm (LCSC C124376) — Isolated V_PWM rail',
      lcscOrVendor: 'LCSC C124376',
      qty: 4,
      required: false,
      tier: 'tier2_planned',
      highlight3dPart: 'bus',
      note: {
        fr: 'Empreintes J9–J12 routées (rail central V_PWM isolé du 5 V logique). Driver firmware Tier 2 dans Issue #19.',
        en: 'J9–J12 footprints routed on Stage 1 PCB (V_PWM isolated from logic 5 V). Tier 2 firmware in Issue #19.',
      },
    });
  }

  if (planner.rxDisplay !== 0) {
    const spec = DISPLAY_PART_SPECS[planner.rxDisplay];
    items.push({
      id: 'rx_display',
      board: 'R2MOTE_RX',
      designator: spec.designator,
      name: { fr: `${spec.nameFr} (RX)`, en: `${spec.nameEn} (RX)` },
      partSpec: spec.partSpec,
      lcscOrVendor: 'AliExpress / LCSC C124378/C124382',
      qty: 1,
      required: false,
      tier: 'early_dev',
      highlight3dPart: 'display',
      note: { fr: spec.connectorNoteFr, en: spec.connectorNoteEn },
    });
  }

  items.push({
    id: 'rx_enclosure',
    board: 'R2MOTE_RX',
    designator: 'PETG',
    name: {
      fr: 'Boîtier imprimé 3D PETG R2Mote RX (embase à pattes M3 + couvercle)',
      en: '3D-Printed PETG R2Mote RX Enclosure (flanged base + lid)',
    },
    partSpec: 'r2mote-rx-base.stl, r2mote-rx-lid.stl + 4× M3×10 screws',
    lcscOrVendor: 'Impression 3D PETG + 4× M3×10',
    qty: 1,
    required: true,
    tier: 'early_dev',
    highlight3dPart: 'enclosure',
    note: {
      fr: 'Pattes de fixation châssis droïde et passages pour colliers Rilsan sur les câbles CAN.',
      en: 'Includes chassis mounting flanges and CAN harness zip-tie strain-relief cutouts.',
    },
  });

  return items;
}

export function formatShoppingListCsv(items: ShoppingItem[], locale: Locale): string {
  const esc = (v: string | number) => {
    const s = String(v);
    if (s.includes(',') || s.includes('"') || s.includes('\n')) {
      return `"${s.replace(/"/g, '""')}"`;
    }
    return s;
  };
  const header = [
    'Board',
    'Designator',
    'Qty',
    'Requirement',
    'Maturity',
    'Item',
    'Part_or_Module',
    'Source_or_LCSC',
    'Notes',
  ];
  const rows = items.map((it) => [
    it.board,
    it.designator,
    it.qty,
    it.required ? 'Required' : 'Optional',
    it.tier === 'early_dev'
      ? 'Early Development (Tier 1)'
      : 'PCB Footprint Ready - Tier 2 Firmware Planned',
    it.name[locale],
    it.partSpec,
    it.lcscOrVendor,
    it.note[locale],
  ]);
  return [header, ...rows].map((r) => r.map(esc).join(',')).join('\n') + '\n';
}
