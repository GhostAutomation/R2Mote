# R2Mote Portal — Showcase, 3D Hardware Planner & Web Flasher (`web-flasher/`)

Bilingual (`FR` / `EN`) zero-backend static Progressive Web App (PWA) for **R2Mote Lite** (portable gamepad-to-RF bridge TX) and **R2Mote RX** (droid-side ELRS-to-CAN receiver), implementing **GitHub Issues #17, #28, #29, and #30** alongside **[ADR 0003](../docs/adr/0003-static-web-flasher-nvs-split-and-button-ota-workflow.md)**.

---

## Key Capabilities

1. **Bilingual (`FR` / `EN`) Project Showcase & Procedural Three.js 3D PCB Visualizer (`#/` default)**:
   - Explains how **R2Mote** eliminates convention Bluetooth dropouts across a compact two-board `2.4 GHz` ExpressLRS bridge (`333 Hz Full Res 12ch Mixed`, `< 250 ms` **End-to-End Failsafe**, **Convention Lock**, and **Controller Rumble**).
   - **Lazy-Loaded 3-Act Three.js Scene (`src/components/Showcase3DScene.tsx`)**: True-scale Stage 1 **Carrier Board** models (**R2Mote Lite** `90 × 60 mm` & **R2Mote RX** `72 × 50 mm`) with **Hero 2.4 GHz RF Bridge animation**, **scroll-driven Exploded View** (PETG lid, pluggable `ESP32-DevKitC-32E`, `RadioMaster` ELRS, `TP4056`/`Pololu`/`Matek BEC`, `18650` vs `1S LiPo`, optional `HW-244` & displays), and **live 360° orbit preview** synchronized with hardware selections.
2. **Interactive, Non-Blocking Hardware Planner (`src/lib/hardwareCatalog.ts`)**:
   - Generates a tailored shopping list (with `.csv` download and direct LCSC/KiCad/STL links), labels Tier 1 items as **`Early Development`** and Tier 2 footprints (`HW-244`, `Serial`, `4× PWM`) as **`PCB Footprint Ready · Tier 2 Firmware Planned`**, and highlights all 5 critical hardware traps (no `ESP32-WROVER`, `100 mW` `XR1`/`RP3 V2` mandatory on Lite, no `MINI560` on `24 V`, no `AMS1117-3.3`, populate **ONE** battery connector only).
   - **100% Non-Blocking Configure Handoff**: Selections pre-fill `#/configure` for convenience while leaving every board, module, and parameter freely editable (clicking **Configure** without selecting anything exposes 100% of options).
3. **Dual-Mode `#/configure` Workspace with Shareable URL Hash-Query Persistence (`src/lib/portalState.ts`)**:
   - **Wizard Mode (`mode=wizard`, default)**: Guided 5-step flow showing strictly one focused step at a time (*1. Hardware -> 2. ESP32 USB Flash -> 3. ExpressLRS Sub-Module -> 4. Physical RF & Convention Lock Pairing -> 5. Live Readiness Check*), with all selected parameters persisted in the URL hash query string across `F5` refreshes.
   - **Advanced Mode (`mode=advanced`)**: Full 3-tab expert suite (**Install & Update** multi-offset `esptool-js` + `20 KB` `nvs.bin` synthesizer, **Radio Sub-Module Wizard**, and **Live Configure & Diagnostics** with all 26 NVS keys, dual 2D stick visualizers, rumble tester, and raw WebSerial/Wi-Fi console).
   - **Convention Hall Offline PWA (`public/manifest.webmanifest` + `public/sw.js`)**: Installed PWAs open straight into `./#/configure` without loading 3D showcase assets into memory.

---

## Local Development, Testing, & Building

```bash
cd web-flasher
npm install

# Run automated unit, URL router, Hardware Planner, i18n, & SSR tests
npm run test

# Start local Vite development server
npm run dev

# Build production code-split bundle into web-flasher/dist/
npm run build
```

For offline / pre-provisioned container environments without npm registry access, `npm run build:standalone` (`node scripts/build-standalone.mjs`) builds the code-split minified production bundle using `esbuild --splitting` and Tailwind CSS v4's programmatic compiler.
