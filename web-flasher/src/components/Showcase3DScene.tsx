import React, { useEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import type { Locale } from '../lib/i18n';
import type { HardwarePlannerState } from '../lib/portalState';

export type ShowcaseSceneMode = 'hero' | 'exploded' | 'planner';
export type InspectBoardTarget = 'lite' | 'rx' | 'both';

export interface Showcase3DSceneProps {
  mode: ShowcaseSceneMode;
  inspectTarget?: InspectBoardTarget;
  explodeAmount?: number; // 0 (assembled) .. 1 (exploded)
  planner: HardwarePlannerState;
  highlightPart?: string | null;
  locale: Locale;
  className?: string;
}

interface BoardRig {
  root: THREE.Group;
  lidGroup: THREE.Group;
  modulesGroup: THREE.Group;
  pcbGroup: THREE.Group;
  batteryGroup: THREE.Group;
  baseShellGroup: THREE.Group;
  guideLinesGroup: THREE.Group;
  partGroups: Record<string, THREE.Object3D[]>;
  antennaTipLocal: THREE.Vector3;
  ledMat: THREE.MeshStandardMaterial;
}

function createRoundedRectShape(w: number, h: number, r: number): THREE.Shape {
  const shape = new THREE.Shape();
  const hw = w / 2;
  const hh = h / 2;
  const cr = Math.min(r, hw, hh);
  shape.moveTo(-hw + cr, -hh);
  shape.lineTo(hw - cr, -hh);
  shape.quadraticCurveTo(hw, -hh, hw, -hh + cr);
  shape.lineTo(hw, hh - cr);
  shape.quadraticCurveTo(hw, hh, hw - cr, hh);
  shape.lineTo(-hw + cr, hh);
  shape.quadraticCurveTo(-hw, hh, -hw, hh - cr);
  shape.lineTo(-hw, -hh + cr);
  shape.quadraticCurveTo(-hw, -hh, -hw + cr, -hh);
  return shape;
}

function makeSilkscreenTexture(
  kind: 'lite' | 'rx',
  planner: HardwarePlannerState
): THREE.CanvasTexture {
  const canvas = document.createElement('canvas');
  canvas.width = 1024;
  canvas.height = 682;
  const ctx = canvas.getContext('2d');
  if (ctx) {
    // Solder mask base
    ctx.fillStyle = kind === 'lite' ? '#0d365e' : '#0f3d30';
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    // Subtle copper trace routing lines under solder mask
    ctx.strokeStyle = kind === 'lite' ? 'rgba(56, 189, 248, 0.16)' : 'rgba(52, 211, 153, 0.16)';
    ctx.lineWidth = 4;
    for (let i = 0; i < 14; i++) {
      const y = 70 + i * 40;
      ctx.beginPath();
      ctx.moveTo(90, y);
      ctx.lineTo(360 + (i % 4) * 55, y);
      ctx.lineTo(430 + (i % 4) * 55, y + 24);
      ctx.lineTo(920, y + 24);
      ctx.stroke();
    }

    // Silkscreen border
    ctx.strokeStyle = 'rgba(241, 245, 249, 0.65)';
    ctx.lineWidth = 3;
    ctx.strokeRect(26, 26, canvas.width - 52, canvas.height - 52);

    // Antenna copper keepout hatched box
    ctx.save();
    ctx.strokeStyle = 'rgba(251, 191, 36, 0.55)';
    ctx.setLineDash([8, 6]);
    if (kind === 'lite') {
      // Top-left ESP32 keepout & bottom-right ELRS keepout
      ctx.strokeRect(110, 32, 240, 110);
      ctx.strokeRect(840, 480, 150, 165);
    } else {
      // Top-right ELRS keepout
      ctx.strokeRect(790, 60, 195, 190);
    }
    ctx.restore();

    // Crisp silkscreen typography
    ctx.fillStyle = '#f8fafc';
    ctx.font = 'bold 26px ui-monospace, monospace';
    if (kind === 'lite') {
      ctx.fillText('R2MOTE LITE CARRIER v1.0 · 90x60mm', 64, 68);
      ctx.font = 'bold 19px ui-monospace, monospace';
      ctx.fillStyle = '#fde68a';
      ctx.fillText('4MB WROOM-32 ONLY · NO WROVER', 64, 636);
      ctx.fillStyle = '#bae6fd';
      ctx.fillText('U1 ESP32-38P', 125, 180);
      ctx.fillText('U3 TP4056', 455, 315);
      ctx.fillText('U4 U3V40F5 5V', 690, 425);
      ctx.fillText('J1 ELRS 100mW', 700, 560);
      ctx.fillText('J2 I2C / J3 SPI', 430, 108);
      ctx.fillStyle = planner.gamepad === 'usb_xbox360' ? '#7dd3fc' : 'rgba(226,232,240,0.55)';
      ctx.fillText('U2 HW-244 USB-A', 685, 145);
      ctx.fillStyle = '#86efac';
      ctx.fillText('PAIR   BIND/WIFI', 500, 604);
    } else {
      ctx.fillText('R2MOTE RX CARRIER v1.0 · 72x50mm', 64, 68);
      ctx.font = 'bold 19px ui-monospace, monospace';
      ctx.fillStyle = '#fde68a';
      ctx.fillText('7-30V BUCK ONLY · NO MINI560!', 64, 636);
      ctx.fillStyle = '#a7f3d0';
      ctx.fillText('U1 ESP32-WROOM-32', 145, 255);
      ctx.fillText('J1 ELRS 2.4G RX', 715, 210);
      ctx.fillText('U2 6-30V BEC', 705, 455);
      ctx.fillText('U5 SN65HVD230 CAN', 360, 480);
      ctx.fillText('J6 CAN_A  J7 CAN_B', 355, 598);
      ctx.fillText('J8 SERIAL / J9-12 PWM', 660, 598);
    }
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.needsUpdate = true;
  return tex;
}

function makeOsdScreenTexture(
  kind: 'lite' | 'rx',
  dispType: number
): THREE.CanvasTexture {
  const isColor = dispType >= 3;
  const canvas = document.createElement('canvas');
  canvas.width = 256;
  canvas.height = dispType === 4 ? 256 : 128;
  const ctx = canvas.getContext('2d');
  if (ctx) {
    ctx.fillStyle = isColor ? '#061326' : '#02060d';
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    ctx.strokeStyle = isColor ? '#38bdf8' : '#67e8f9';
    ctx.lineWidth = 3;
    ctx.strokeRect(4, 4, canvas.width - 8, canvas.height - 8);

    ctx.fillStyle = isColor ? '#38bdf8' : '#ecfeff';
    ctx.font = 'bold 22px ui-monospace, monospace';
    ctx.fillText(kind === 'lite' ? 'R2MOTE LITE TX' : 'R2MOTE RX CAN', 14, 32);

    ctx.fillStyle = isColor ? '#34d399' : '#cffafe';
    ctx.font = 'bold 18px ui-monospace, monospace';
    ctx.fillText('LQ 100%  -54dBm', 14, 62);
    ctx.fillText('L:94% R:93% D:89%', 14, 90);
    if (canvas.height > 140) {
      ctx.fillStyle = '#fbbf24';
      ctx.fillText('CAN: 5/5 ARMED', 14, 126);
      ctx.fillStyle = '#a78bfa';
      ctx.fillText('FX: WAVE #04', 14, 158);
      ctx.fillStyle = '#38bdf8';
      ctx.fillText('LOCK: AA:4F:19', 14, 192);
    } else {
      ctx.fillStyle = isColor ? '#fbbf24' : '#a5f3fc';
      ctx.fillText('CAN 5/5 · LOCK OK', 14, 114);
    }
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.colorSpace = THREE.SRGBColorSpace;
  tex.needsUpdate = true;
  return tex;
}

function addGuideLine(
  parent: THREE.Group,
  x: number,
  z: number,
  yStart: number,
  yEnd: number,
  color = 0x38bdf8
): void {
  const geom = new THREE.BufferGeometry().setFromPoints([
    new THREE.Vector3(x, yStart, z),
    new THREE.Vector3(x, yEnd, z),
  ]);
  const mat = new THREE.LineBasicMaterial({
    color,
    transparent: true,
    opacity: 0.42,
  });
  parent.add(new THREE.Line(geom, mat));
}

function buildAntennaAssembly(
  dualDiversity: boolean,
  ceramicTower: boolean
): { group: THREE.Group; tipLocal: THREE.Vector3 } {
  const g = new THREE.Group();
  const coaxMat = new THREE.MeshStandardMaterial({
    color: 0x1e293b,
    roughness: 0.6,
    metalness: 0.2,
  });
  const brassMat = new THREE.MeshStandardMaterial({
    color: 0xfbbf24,
    roughness: 0.25,
    metalness: 0.9,
  });
  const tipGlowMat = new THREE.MeshStandardMaterial({
    color: 0x38bdf8,
    emissive: 0x0284c7,
    emissiveIntensity: 0.65,
    roughness: 0.3,
  });

  if (ceramicTower) {
    const tower = new THREE.Mesh(
      new THREE.BoxGeometry(0.32, 0.38, 0.32),
      new THREE.MeshStandardMaterial({ color: 0xf8fafc, roughness: 0.25 })
    );
    tower.position.set(0.55, 0.24, 0);
    g.add(tower);
    return { group: g, tipLocal: new THREE.Vector3(0.55, 0.45, 0) };
  }

  const makeDipole = (zOffset: number, yaw: number) => {
    const sub = new THREE.Group();
    const ufl = new THREE.Mesh(new THREE.CylinderGeometry(0.11, 0.11, 0.08, 12), brassMat);
    ufl.position.set(0.65, 0.08, zOffset);
    sub.add(ufl);

    const curve = new THREE.CatmullRomCurve3([
      new THREE.Vector3(0.65, 0.1, zOffset),
      new THREE.Vector3(1.15, 0.28, zOffset * 1.3),
      new THREE.Vector3(1.45, 0.72, zOffset * 1.6),
    ]);
    const coax = new THREE.Mesh(new THREE.TubeGeometry(curve, 14, 0.045, 8, false), coaxMat);
    sub.add(coax);

    const tBar = new THREE.Mesh(new THREE.CylinderGeometry(0.055, 0.055, 1.9, 10), coaxMat);
    tBar.position.set(1.45, 0.74, zOffset * 1.6);
    tBar.rotation.x = Math.PI / 2;
    tBar.rotation.z = yaw;
    sub.add(tBar);

    const capA = new THREE.Mesh(new THREE.SphereGeometry(0.08, 10, 10), tipGlowMat);
    capA.position.set(1.45, 0.74, zOffset * 1.6 + 0.95);
    const capB = capA.clone();
    capB.position.set(1.45, 0.74, zOffset * 1.6 - 0.95);
    sub.add(capA, capB);
    return sub;
  };

  if (dualDiversity) {
    g.add(makeDipole(-0.28, 0.18));
    g.add(makeDipole(0.28, -0.22));
  } else {
    g.add(makeDipole(0, 0));
  }

  return { group: g, tipLocal: new THREE.Vector3(1.45, 0.78, 0) };
}

function buildDisplayModuleMesh(
  kind: 'lite' | 'rx',
  dispType: number
): THREE.Group {
  const g = new THREE.Group();
  const isSquare = dispType === 4;
  const isSmall = dispType === 1;
  const w = isSquare ? 2.4 : isSmall ? 2.5 : 2.3;
  const d = isSquare ? 2.4 : isSmall ? 1.05 : 1.55;

  const pcb = new THREE.Mesh(
    new THREE.BoxGeometry(w, 0.12, d),
    new THREE.MeshStandardMaterial({ color: 0x1e3a8a, roughness: 0.5, metalness: 0.2 })
  );
  g.add(pcb);

  const glass = new THREE.Mesh(
    new THREE.BoxGeometry(w * 0.88, 0.09, d * 0.78),
    new THREE.MeshBasicMaterial({ map: makeOsdScreenTexture(kind, dispType) })
  );
  glass.position.y = 0.11;
  // Top face uses standard UV mapping on PlaneGeometry for crisp text orientation
  const screenPlane = new THREE.Mesh(
    new THREE.PlaneGeometry(w * 0.86, d * 0.74),
    new THREE.MeshBasicMaterial({ map: makeOsdScreenTexture(kind, dispType) })
  );
  screenPlane.rotation.x = -Math.PI / 2;
  screenPlane.position.y = 0.165;
  g.add(glass, screenPlane);

  return g;
}

function buildBoardRig(
  kind: 'lite' | 'rx',
  planner: HardwarePlannerState
): BoardRig {
  // Scale: 1 Three.js unit = 10 mm -> Lite 90x60mm = 9.0 x 6.0, RX 72x50mm = 7.2 x 5.0
  const width = kind === 'lite' ? 9.0 : 7.2;
  const depth = kind === 'lite' ? 6.0 : 5.0;
  const pcbThickness = 0.16;

  const root = new THREE.Group();
  const lidGroup = new THREE.Group();
  const modulesGroup = new THREE.Group();
  const pcbGroup = new THREE.Group();
  const batteryGroup = new THREE.Group();
  const baseShellGroup = new THREE.Group();
  const guideLinesGroup = new THREE.Group();

  root.add(baseShellGroup, batteryGroup, pcbGroup, guideLinesGroup, modulesGroup, lidGroup);

  const partGroups: Record<string, THREE.Object3D[]> = {
    pcb: [],
    esp32: [],
    elrs: [],
    power: [],
    battery: [],
    usb_host: [],
    display: [],
    bus: [],
    enclosure: [],
  };

  // 1. Carrier PCB (Rounded FR4 + Silkscreen CanvasTexture + Gold M3 Mounting Rings)
  const pcbShape = createRoundedRectShape(width, depth, 0.3);
  const pcbGeom = new THREE.ExtrudeGeometry(pcbShape, {
    depth: pcbThickness,
    bevelEnabled: true,
    bevelThickness: 0.02,
    bevelSize: 0.02,
    bevelSegments: 2,
  });
  pcbGeom.rotateX(Math.PI / 2);
  pcbGeom.translate(0, pcbThickness / 2, 0);

  const pcbSideMat = new THREE.MeshStandardMaterial({
    color: kind === 'lite' ? 0x0b2d4f : 0x0d3529,
    roughness: 0.55,
    metalness: 0.15,
  });
  const pcbMesh = new THREE.Mesh(pcbGeom, pcbSideMat);
  pcbGroup.add(pcbMesh);

  const silkPlane = new THREE.Mesh(
    new THREE.PlaneGeometry(width - 0.12, depth - 0.12),
    new THREE.MeshStandardMaterial({
      map: makeSilkscreenTexture(kind, planner),
      roughness: 0.48,
      metalness: 0.12,
    })
  );
  silkPlane.rotation.x = -Math.PI / 2;
  silkPlane.position.y = pcbThickness / 2 + 0.025;
  pcbGroup.add(silkPlane);
  partGroups.pcb.push(pcbMesh, silkPlane);

  // Gold M3 Mounting Pads (3.5mm = 0.35u inset)
  const goldMat = new THREE.MeshStandardMaterial({
    color: 0xfbbf24,
    roughness: 0.25,
    metalness: 0.88,
  });
  const holeX = width / 2 - 0.35;
  const holeZ = depth / 2 - 0.35;
  for (const [hx, hz] of [
    [-holeX, -holeZ],
    [holeX, -holeZ],
    [-holeX, holeZ],
    [holeX, holeZ],
  ]) {
    const ring = new THREE.Mesh(new THREE.RingGeometry(0.16, 0.3, 20), goldMat);
    ring.rotation.x = -Math.PI / 2;
    ring.position.set(hx, pcbThickness / 2 + 0.03, hz);
    pcbGroup.add(ring);
  }

  // Tactile buttons + GPIO2 Status LED on Carrier PCB
  const ledMat = new THREE.MeshStandardMaterial({
    color: 0x34d399,
    emissive: 0x10b981,
    emissiveIntensity: 1.2,
    roughness: 0.2,
  });
  const ledMesh = new THREE.Mesh(new THREE.BoxGeometry(0.22, 0.12, 0.14), ledMat);
  ledMesh.position.set(kind === 'lite' ? -0.7 : 1.1, 0.16, depth / 2 - 0.85);
  pcbGroup.add(ledMesh);

  const makeTactSwitch = (x: number, z: number, capColor: number) => {
    const sw = new THREE.Group();
    const base = new THREE.Mesh(
      new THREE.BoxGeometry(0.6, 0.22, 0.6),
      new THREE.MeshStandardMaterial({ color: 0x334155, roughness: 0.5 })
    );
    const plunger = new THREE.Mesh(
      new THREE.CylinderGeometry(0.18, 0.18, 0.22, 14),
      new THREE.MeshStandardMaterial({ color: capColor, roughness: 0.35 })
    );
    plunger.position.y = 0.18;
    sw.add(base, plunger);
    sw.position.set(x, 0.2, z);
    pcbGroup.add(sw);
  };

  if (kind === 'lite') {
    // PAIR (sky) & BIND/WIFI (amber) + Slide Switch SW1
    makeTactSwitch(0.5, depth / 2 - 0.45, 0x38bdf8);
    makeTactSwitch(1.25, depth / 2 - 0.95, 0xf59e0b);
    const slideSw = new THREE.Mesh(
      new THREE.BoxGeometry(0.85, 0.28, 0.4),
      new THREE.MeshStandardMaterial({ color: 0x94a3b8, metalness: 0.7, roughness: 0.3 })
    );
    slideSw.position.set(-0.45, 0.22, depth / 2 - 0.35);
    pcbGroup.add(slideSw);
  } else {
    // BIND/WIFI on RX
    makeTactSwitch(1.85, -depth / 2 + 0.55, 0xf59e0b);
  }

  // 2. U1 — 38-Pin ESP32-DevKitC-32E Module
  const espGroup = new THREE.Group();
  const espBoard = new THREE.Mesh(
    new THREE.BoxGeometry(2.75, 0.16, 5.15),
    new THREE.MeshStandardMaterial({ color: 0x111827, roughness: 0.55, metalness: 0.2 })
  );
  const espShield = new THREE.Mesh(
    new THREE.BoxGeometry(1.8, 0.32, 1.95),
    new THREE.MeshStandardMaterial({ color: 0xcbd5e1, roughness: 0.25, metalness: 0.88 })
  );
  espShield.position.set(0, 0.22, -0.55);
  const pcbAnt = new THREE.Mesh(
    new THREE.BoxGeometry(1.8, 0.08, 0.65),
    new THREE.MeshStandardMaterial({ color: 0x0f172a, roughness: 0.5 })
  );
  pcbAnt.position.set(0, 0.1, -1.9);
  const usbC = new THREE.Mesh(
    new THREE.BoxGeometry(0.9, 0.32, 0.72),
    new THREE.MeshStandardMaterial({ color: 0xe2e8f0, roughness: 0.2, metalness: 0.92 })
  );
  usbC.position.set(0, 0.22, 2.35);

  // Female socket strips on Carrier PCB + Male header legs on DevKit
  const headerBlackMat = new THREE.MeshStandardMaterial({ color: 0x090d16, roughness: 0.7 });
  const pinStripL = new THREE.Mesh(new THREE.BoxGeometry(0.24, 0.55, 4.8), goldMat);
  pinStripL.position.set(-1.22, -0.28, 0.1);
  const pinStripR = pinStripL.clone();
  pinStripR.position.set(1.22, -0.28, 0.1);
  espGroup.add(espBoard, espShield, pcbAnt, usbC, pinStripL, pinStripR);

  if (kind === 'lite') {
    // Vertical on Left (KiCad x=121 -> -2.4, y=134.7 -> +0.42)
    espGroup.position.set(-2.4, 0.92, 0.35);
    const sockL = new THREE.Mesh(new THREE.BoxGeometry(0.28, 0.52, 4.85), headerBlackMat);
    sockL.position.set(-2.4 - 1.22, 0.36, 0.45);
    const sockR = sockL.clone();
    sockR.position.set(-2.4 + 1.22, 0.36, 0.45);
    pcbGroup.add(sockL, sockR);
    addGuideLine(guideLinesGroup, -2.4 - 1.22, 0.45, 0.4, 2.5);
    addGuideLine(guideLinesGroup, -2.4 + 1.22, 0.45, 0.4, 2.5);
  } else {
    // Horizontal on RX (USB-C flush left edge)
    espGroup.rotation.y = -Math.PI / 2;
    espGroup.position.set(-1.05, 0.92, -0.42);
    const sockTop = new THREE.Mesh(new THREE.BoxGeometry(4.85, 0.52, 0.28), headerBlackMat);
    sockTop.position.set(-1.15, 0.36, -0.42 - 1.22);
    const sockBot = sockTop.clone();
    sockBot.position.set(-1.15, 0.36, -0.42 + 1.22);
    pcbGroup.add(sockTop, sockBot);
    addGuideLine(guideLinesGroup, -1.15, -0.42 - 1.22, 0.4, 2.5, 0x34d399);
    addGuideLine(guideLinesGroup, -1.15, -0.42 + 1.22, 0.4, 2.5, 0x34d399);
  }
  modulesGroup.add(espGroup);
  partGroups.esp32.push(espGroup);

  // 3. J1 — RadioMaster ExpressLRS 2.4 GHz Sub-Module + Antenna
  const elrsId = kind === 'lite' ? planner.liteElrs : planner.rxElrs;
  const isDiversity = elrsId === 'radiomaster_rp3_v2';
  const isCeramic = elrsId === 'radiomaster_rp2';

  const elrsGroup = new THREE.Group();
  const elrsPcb = new THREE.Mesh(
    new THREE.BoxGeometry(2.1, 0.14, 1.35),
    new THREE.MeshStandardMaterial({ color: 0x1d4ed8, roughness: 0.4, metalness: 0.25 })
  );
  const elrsRfCan = new THREE.Mesh(
    new THREE.BoxGeometry(0.95, 0.24, 0.9),
    new THREE.MeshStandardMaterial({ color: 0xe2e8f0, roughness: 0.22, metalness: 0.9 })
  );
  elrsRfCan.position.set(-0.2, 0.18, 0);
  elrsGroup.add(elrsPcb, elrsRfCan);

  if (kind === 'lite' || elrsId === 'radiomaster_xr1' || elrsId === 'radiomaster_rp3_v2') {
    // 100 mW PA IC visual badge
    const paChip = new THREE.Mesh(
      new THREE.BoxGeometry(0.42, 0.18, 0.42),
      new THREE.MeshStandardMaterial({ color: 0x0f172a, roughness: 0.35 })
    );
    paChip.position.set(0.5, 0.15, 0);
    elrsGroup.add(paChip);
  }

  const ant = buildAntennaAssembly(isDiversity, isCeramic);
  elrsGroup.add(ant.group);

  let antennaTipLocal = new THREE.Vector3();
  if (kind === 'lite') {
    elrsGroup.position.set(2.55, 0.72, 1.95);
    antennaTipLocal = elrsGroup.position.clone().add(ant.tipLocal);
    addGuideLine(guideLinesGroup, 2.55, 1.95, 0.3, 2.2, 0x38bdf8);
  } else {
    elrsGroup.position.set(2.35, 0.72, -1.25);
    antennaTipLocal = elrsGroup.position.clone().add(ant.tipLocal);
    addGuideLine(guideLinesGroup, 2.35, -1.25, 0.3, 2.2, 0xf59e0b);
  }
  modulesGroup.add(elrsGroup);
  partGroups.elrs.push(elrsGroup);

  // 4. Power Modules (TP4056 + Pololu U3V40F5 on Lite; Matek/Pololu 30V Buck + TVS on RX)
  const powerGroup = new THREE.Group();
  if (kind === 'lite') {
    const tp4056 = new THREE.Mesh(
      new THREE.BoxGeometry(1.75, 0.16, 2.65),
      new THREE.MeshStandardMaterial({ color: 0x0369a1, roughness: 0.45 })
    );
    tp4056.position.set(0.15, 0.62, 0.05);
    const tpIc = new THREE.Mesh(
      new THREE.BoxGeometry(0.55, 0.16, 0.65),
      new THREE.MeshStandardMaterial({ color: 0x1e293b })
    );
    tpIc.position.set(0.15, 0.76, 0.05);

    const pololuBoost = new THREE.Mesh(
      new THREE.BoxGeometry(1.3, 0.22, 1.65),
      new THREE.MeshStandardMaterial({ color: 0x15803d, roughness: 0.45 })
    );
    pololuBoost.position.set(2.35, 0.64, 0.35);
    const inductor = new THREE.Mesh(
      new THREE.BoxGeometry(0.65, 0.38, 0.65),
      new THREE.MeshStandardMaterial({ color: 0x334155, metalness: 0.5, roughness: 0.4 })
    );
    inductor.position.set(2.35, 0.9, 0.35);
    powerGroup.add(tp4056, tpIc, pololuBoost, inductor);
  } else {
    const buck = new THREE.Mesh(
      new THREE.BoxGeometry(1.65, 0.2, 1.25),
      new THREE.MeshStandardMaterial({ color: 0x991b1b, roughness: 0.42 })
    );
    buck.position.set(2.35, 0.62, 0.85);
    const buckCoil = new THREE.Mesh(
      new THREE.BoxGeometry(0.68, 0.38, 0.68),
      new THREE.MeshStandardMaterial({ color: 0x334155, metalness: 0.55, roughness: 0.35 })
    );
    buckCoil.position.set(2.35, 0.88, 0.85);
    const vinTerm = new THREE.Mesh(
      new THREE.BoxGeometry(0.8, 0.65, 0.65),
      new THREE.MeshStandardMaterial({ color: 0x16a34a, roughness: 0.4 })
    );
    vinTerm.position.set(-2.55, 0.42, 2.05);
    powerGroup.add(buck, buckCoil, vinTerm);
  }
  modulesGroup.add(powerGroup);
  partGroups.power.push(powerGroup);

  // 5. Optional U2 HW-244 MAX3421E USB-A Host on Lite (Tier 2)
  if (kind === 'lite' && planner.gamepad === 'usb_xbox360') {
    const usbHostGroup = new THREE.Group();
    const hwPcb = new THREE.Mesh(
      new THREE.BoxGeometry(2.05, 0.14, 1.9),
      new THREE.MeshStandardMaterial({ color: 0x1e40af, roughness: 0.45 })
    );
    const usbAFemale = new THREE.Mesh(
      new THREE.BoxGeometry(1.35, 0.58, 1.35),
      new THREE.MeshStandardMaterial({ color: 0xe2e8f0, metalness: 0.92, roughness: 0.2 })
    );
    usbAFemale.position.set(0, 0.36, -0.45);
    usbHostGroup.add(hwPcb, usbAFemale);
    usbHostGroup.position.set(2.55, 0.75, -1.65);
    modulesGroup.add(usbHostGroup);
    partGroups.usb_host.push(usbHostGroup);
    addGuideLine(guideLinesGroup, 2.55, -1.65, 0.3, 2.3, 0xa78bfa);
  }

  // 6. Optional Display (J2 I2C OLED or J3 SPI IPS TFT)
  const dispChoice = kind === 'lite' ? planner.liteDisplay : planner.rxDisplay;
  if (dispChoice > 0) {
    const dispMesh = buildDisplayModuleMesh(kind, dispChoice);
    dispMesh.position.set(
      kind === 'lite' ? 0.35 : -0.65,
      1.28,
      kind === 'lite' ? -1.85 : -1.55
    );
    modulesGroup.add(dispMesh);
    partGroups.display.push(dispMesh);
    addGuideLine(
      guideLinesGroup,
      dispMesh.position.x,
      dispMesh.position.z,
      0.3,
      2.6,
      0x38bdf8
    );
  }

  // 7. Droid Bus Connectors on R2Mote RX (2x CAN always + optional Tier 2 Serial / 4x PWM)
  if (kind === 'rx') {
    const busGroup = new THREE.Group();
    const canMat = new THREE.MeshStandardMaterial({ color: 0xf8fafc, roughness: 0.4 });
    const canA = new THREE.Mesh(new THREE.BoxGeometry(1.05, 0.55, 0.58), canMat);
    canA.position.set(-0.7, 0.38, 2.08);
    const canB = canA.clone();
    canB.position.set(0.55, 0.38, 2.08);

    const soicCan = new THREE.Mesh(
      new THREE.BoxGeometry(0.55, 0.18, 0.65),
      new THREE.MeshStandardMaterial({ color: 0x0f172a, roughness: 0.4 })
    );
    soicCan.position.set(-0.1, 0.2, 1.25);

    const jpTerm = new THREE.Mesh(
      new THREE.BoxGeometry(0.28, 0.48, 0.52),
      new THREE.MeshStandardMaterial({ color: 0xeab308, roughness: 0.35 })
    );
    jpTerm.position.set(0.65, 0.34, 1.25);
    busGroup.add(canA, canB, soicCan, jpTerm);

    if (planner.droidBus === 'framed_uart' || planner.droidBus === 'sbus_ibus') {
      const serialHdr = new THREE.Mesh(
        new THREE.BoxGeometry(1.05, 0.58, 0.58),
        new THREE.MeshStandardMaterial({ color: 0x38bdf8, roughness: 0.35 })
      );
      serialHdr.position.set(1.85, 0.4, 2.08);
      busGroup.add(serialHdr);
    } else if (planner.droidBus === 'pwm_servo') {
      for (let ch = 0; ch < 4; ch++) {
        const pwmHdr = new THREE.Mesh(
          new THREE.BoxGeometry(0.26, 0.62, 0.78),
          new THREE.MeshStandardMaterial({ color: 0xf59e0b, roughness: 0.4 })
        );
        pwmHdr.position.set(1.55 + ch * 0.36, 0.42, 1.98);
        busGroup.add(pwmHdr);
      }
    }
    pcbGroup.add(busGroup);
    partGroups.bus.push(busGroup);
  }

  // 8. Rear Battery Bay on R2Mote Lite (B.Cu: 18650 OR 1S LiPo JST-PH — POPULATE ONE ONLY!)
  if (kind === 'lite') {
    if (planner.liteBattery === '18650') {
      const sled = new THREE.Mesh(
        new THREE.BoxGeometry(7.6, 0.45, 2.15),
        new THREE.MeshStandardMaterial({ color: 0x1e293b, roughness: 0.65 })
      );
      sled.position.set(0.3, -0.32, 0.0);
      const cell = new THREE.Mesh(
        new THREE.CylinderGeometry(0.9, 0.9, 6.5, 24),
        new THREE.MeshStandardMaterial({
          color: 0x0284c7,
          roughness: 0.28,
          metalness: 0.35,
        })
      );
      cell.rotation.z = Math.PI / 2;
      cell.position.set(0.3, -0.95, 0.0);
      const posCap = new THREE.Mesh(
        new THREE.CylinderGeometry(0.88, 0.88, 0.22, 24),
        new THREE.MeshStandardMaterial({ color: 0xe2e8f0, metalness: 0.9, roughness: 0.2 })
      );
      posCap.rotation.z = Math.PI / 2;
      posCap.position.set(3.62, -0.95, 0.0);
      batteryGroup.add(sled, cell, posCap);
      partGroups.battery.push(sled, cell, posCap);
    } else {
      const jst = new THREE.Mesh(
        new THREE.BoxGeometry(0.75, 0.5, 0.65),
        new THREE.MeshStandardMaterial({ color: 0xf8fafc, roughness: 0.4 })
      );
      jst.position.set(-2.1, -0.32, 1.35);
      const pouch = new THREE.Mesh(
        new THREE.BoxGeometry(5.6, 0.62, 3.6),
        new THREE.MeshStandardMaterial({
          color: 0xcbd5e1,
          metalness: 0.78,
          roughness: 0.28,
        })
      );
      pouch.position.set(0.55, -0.58, 0.1);
      const kapton = new THREE.Mesh(
        new THREE.BoxGeometry(0.85, 0.65, 3.64),
        new THREE.MeshStandardMaterial({
          color: 0xd97706,
          transparent: true,
          opacity: 0.82,
        })
      );
      kapton.position.set(-1.95, -0.58, 0.1);
      batteryGroup.add(jst, pouch, kapton);
      partGroups.battery.push(jst, pouch, kapton);
    }
  }

  // 9. Translucent Smoked PETG Enclosure Shells (Lid + Base + Belt Clip / Flanges)
  const petgMat = new THREE.MeshPhysicalMaterial({
    color: kind === 'lite' ? 0x1e293b : 0x172536,
    transparent: true,
    opacity: 0.2,
    roughness: 0.25,
    metalness: 0.08,
    transmission: 0.25,
    depthWrite: false,
  });
  const edgeMat = new THREE.LineBasicMaterial({
    color: kind === 'lite' ? 0x38bdf8 : 0x34d399,
    transparent: true,
    opacity: 0.35,
  });

  const lidGeo = new THREE.BoxGeometry(width + 0.55, 0.65, depth + 0.55);
  const lidMesh = new THREE.Mesh(lidGeo, petgMat);
  lidMesh.position.y = 1.65;
  const lidEdges = new THREE.LineSegments(new THREE.EdgesGeometry(lidGeo), edgeMat);
  lidEdges.position.copy(lidMesh.position);
  lidGroup.add(lidMesh, lidEdges);

  const baseHeight = kind === 'lite' ? 1.9 : 1.1;
  const baseGeo = new THREE.BoxGeometry(width + 0.55, baseHeight, depth + 0.55);
  const baseMesh = new THREE.Mesh(baseGeo, petgMat);
  baseMesh.position.y = -baseHeight / 2 - 0.08;
  const baseEdges = new THREE.LineSegments(new THREE.EdgesGeometry(baseGeo), edgeMat);
  baseEdges.position.copy(baseMesh.position);
  baseShellGroup.add(baseMesh, baseEdges);

  if (kind === 'lite') {
    const beltClip = new THREE.Mesh(
      new THREE.BoxGeometry(2.6, 0.28, 4.4),
      new THREE.MeshStandardMaterial({
        color: 0x334155,
        transparent: true,
        opacity: 0.55,
        roughness: 0.45,
      })
    );
    beltClip.position.set(-1.6, -baseHeight - 0.25, 0);
    baseShellGroup.add(beltClip);
  } else {
    // Chassis M3 mounting ears on RX PETG base
    const flangeL = new THREE.Mesh(new THREE.BoxGeometry(0.65, 0.25, 2.6), petgMat);
    flangeL.position.set(-(width + 0.55) / 2 - 0.3, -baseHeight + 0.1, 0);
    const flangeR = flangeL.clone();
    flangeR.position.x = (width + 0.55) / 2 + 0.3;
    baseShellGroup.add(flangeL, flangeR);
  }
  partGroups.enclosure.push(lidGroup, baseShellGroup);

  return {
    root,
    lidGroup,
    modulesGroup,
    pcbGroup,
    batteryGroup,
    baseShellGroup,
    guideLinesGroup,
    partGroups,
    antennaTipLocal,
    ledMat,
  };
}

function applyExplodeOffset(rig: BoardRig, explode: number): void {
  const e = Math.max(0, Math.min(1, explode));
  rig.lidGroup.position.y = e * 2.5;
  rig.modulesGroup.position.y = e * 1.35;
  rig.pcbGroup.position.y = 0;
  rig.batteryGroup.position.y = -e * 1.15;
  rig.baseShellGroup.position.y = -e * 2.25;
  rig.guideLinesGroup.visible = e > 0.08;
}

function applyHighlightPulse(
  rig: BoardRig,
  highlightPart: string | null | undefined,
  pulse: number
): void {
  Object.entries(rig.partGroups).forEach(([key, objs]) => {
    const active = highlightPart === key;
    objs.forEach((obj) => {
      obj.traverse((child) => {
        if (child instanceof THREE.Mesh) {
          const mat = child.material;
          if (mat instanceof THREE.MeshStandardMaterial && mat !== rig.ledMat) {
            if (active) {
              mat.emissive.setHex(0x0284c7);
              mat.emissiveIntensity = 0.45 + 0.35 * pulse;
            } else {
              mat.emissive.setHex(0x000000);
              mat.emissiveIntensity = 0;
            }
          }
        }
      });
    });
  });
}

export const Showcase3DScene: React.FC<Showcase3DSceneProps> = ({
  mode,
  inspectTarget = 'both',
  explodeAmount = 0,
  planner,
  highlightPart = null,
  locale,
  className = '',
}) => {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const [webglFailed, setWebglFailed] = useState(false);

  // Live refs so animation loop reads fresh props without recreating WebGL context on scroll/hover
  const explodeRef = useRef(explodeAmount);
  explodeRef.current = explodeAmount;
  const highlightRef = useRef(highlightPart);
  highlightRef.current = highlightPart;

  useEffect(() => {
    const container = containerRef.current;
    if (!container) return;

    let renderer: THREE.WebGLRenderer;
    try {
      renderer = new THREE.WebGLRenderer({
        antialias: true,
        alpha: true,
        powerPreference: 'high-performance',
      });
    } catch {
      setWebglFailed(true);
      return;
    }

    renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    renderer.toneMapping = THREE.ACESFilmicToneMapping;
    renderer.toneMappingExposure = 1.12;

    const scene = new THREE.Scene();
    const camera = new THREE.PerspectiveCamera(36, 1, 0.1, 160);

    // Studio & Astromech Accent Lighting
    scene.add(new THREE.AmbientLight(0xcbd5e1, 1.35));
    const keyLight = new THREE.DirectionalLight(0xf8fafc, 2.1);
    keyLight.position.set(10, 18, 12);
    scene.add(keyLight);

    const cyanFill = new THREE.PointLight(0x38bdf8, 2.6, 36);
    cyanFill.position.set(-9, 6, 8);
    scene.add(cyanFill);

    const amberRim = new THREE.PointLight(0xf59e0b, 1.9, 34);
    amberRim.position.set(10, 5, -8);
    scene.add(amberRim);

    // Subtle Engineering Floor Grid
    const grid = new THREE.GridHelper(32, 32, 0x1e3a5f, 0x0f172a);
    grid.position.y = -3.4;
    scene.add(grid);

    const stageGroup = new THREE.Group();
    scene.add(stageGroup);

    const showLite = mode === 'hero' || inspectTarget === 'lite' || inspectTarget === 'both';
    const showRx = mode === 'hero' || inspectTarget === 'rx' || inspectTarget === 'both';

    let liteRig: BoardRig | null = null;
    let rxRig: BoardRig | null = null;

    if (showLite) {
      liteRig = buildBoardRig('lite', planner);
      if (mode === 'hero') {
        liteRig.root.position.set(-6.1, 0.1, 0.4);
        liteRig.root.rotation.set(0.22, 0.34, -0.06);
      } else if (inspectTarget === 'both') {
        liteRig.root.position.set(-5.3, 0, 0);
      }
      stageGroup.add(liteRig.root);
    }

    if (showRx) {
      rxRig = buildBoardRig('rx', planner);
      if (mode === 'hero') {
        rxRig.root.position.set(6.1, 0.1, -0.3);
        rxRig.root.rotation.set(0.22, -0.36, 0.06);
      } else if (inspectTarget === 'both') {
        rxRig.root.position.set(5.3, 0, 0);
      }
      stageGroup.add(rxRig.root);
    }

    // Hero Act 1: Bidirectional 2.4 GHz ExpressLRS Wave & Telemetry Particles
    let uplinkCurve: THREE.CatmullRomCurve3 | null = null;
    let downlinkCurve: THREE.CatmullRomCurve3 | null = null;
    const uplinkDots: THREE.Mesh[] = [];
    const downlinkDots: THREE.Mesh[] = [];
    const pulseRings: THREE.Mesh[] = [];

    if (mode === 'hero' && liteRig && rxRig) {
      liteRig.root.updateMatrixWorld(true);
      rxRig.root.updateMatrixWorld(true);
      const pLite = liteRig.antennaTipLocal.clone().applyMatrix4(liteRig.root.matrixWorld);
      const pRx = rxRig.antennaTipLocal.clone().applyMatrix4(rxRig.root.matrixWorld);

      uplinkCurve = new THREE.CatmullRomCurve3([
        pLite,
        new THREE.Vector3((pLite.x + pRx.x) * 0.5, 3.15, 0.65),
        pRx,
      ]);
      downlinkCurve = new THREE.CatmullRomCurve3([
        pRx,
        new THREE.Vector3((pLite.x + pRx.x) * 0.5, 2.05, -0.65),
        pLite,
      ]);

      const upTube = new THREE.Mesh(
        new THREE.TubeGeometry(uplinkCurve, 44, 0.035, 8, false),
        new THREE.MeshBasicMaterial({ color: 0x38bdf8, transparent: true, opacity: 0.38 })
      );
      const downTube = new THREE.Mesh(
        new THREE.TubeGeometry(downlinkCurve, 44, 0.028, 8, false),
        new THREE.MeshBasicMaterial({ color: 0xf59e0b, transparent: true, opacity: 0.34 })
      );
      stageGroup.add(upTube, downTube);

      const upDotGeo = new THREE.SphereGeometry(0.13, 12, 12);
      const upDotMat = new THREE.MeshBasicMaterial({ color: 0x7dd3fc });
      for (let i = 0; i < 6; i++) {
        const m = new THREE.Mesh(upDotGeo, upDotMat);
        stageGroup.add(m);
        uplinkDots.push(m);
      }

      const downDotGeo = new THREE.SphereGeometry(0.11, 12, 12);
      const downDotMat = new THREE.MeshBasicMaterial({ color: 0xfbbf24 });
      for (let i = 0; i < 4; i++) {
        const m = new THREE.Mesh(downDotGeo, downDotMat);
        stageGroup.add(m);
        downlinkDots.push(m);
      }

      for (let r = 0; r < 3; r++) {
        const ring = new THREE.Mesh(
          new THREE.RingGeometry(0.25, 0.33, 28),
          new THREE.MeshBasicMaterial({
            color: 0x38bdf8,
            side: THREE.DoubleSide,
            transparent: true,
            opacity: 0.5,
          })
        );
        ring.position.copy(pLite);
        ring.lookAt(pRx);
        stageGroup.add(ring);
        pulseRings.push(ring);
      }
    }

    // Spherical Pointer Orbit + Wheel Zoom Controller (zero external subpath dependency)
    let yaw = mode === 'hero' ? 0.0 : 0.42;
    let pitch = mode === 'hero' ? 0.38 : 0.52;
    let radius =
      mode === 'hero' ? 21.5 : inspectTarget === 'both' ? 20.5 : 13.8;
    let dragging = false;
    let lastX = 0;
    let lastY = 0;

    const dom = renderer.domElement;
    dom.style.width = '100%';
    dom.style.height = '100%';
    dom.style.display = 'block';
    dom.style.cursor = 'grab';
    container.innerHTML = '';
    container.appendChild(dom);

    const onPointerDown = (e: PointerEvent) => {
      dragging = true;
      lastX = e.clientX;
      lastY = e.clientY;
      dom.style.cursor = 'grabbing';
    };
    const onPointerMove = (e: PointerEvent) => {
      if (!dragging) return;
      const dx = e.clientX - lastX;
      const dy = e.clientY - lastY;
      lastX = e.clientX;
      lastY = e.clientY;
      yaw -= dx * 0.0075;
      pitch = Math.max(0.08, Math.min(1.38, pitch + dy * 0.0065));
    };
    const onPointerUp = () => {
      dragging = false;
      dom.style.cursor = 'grab';
    };
    const onWheel = (e: WheelEvent) => {
      // Only zoom when user holds Ctrl/Alt or hovers in planner mode so page scrolling stays natural
      if (mode === 'planner' || e.ctrlKey) {
        e.preventDefault();
        radius = Math.max(8.5, Math.min(28, radius + e.deltaY * 0.012));
      }
    };

    dom.addEventListener('pointerdown', onPointerDown);
    window.addEventListener('pointermove', onPointerMove);
    window.addEventListener('pointerup', onPointerUp);
    dom.addEventListener('wheel', onWheel, { passive: false });

    const resize = () => {
      const w = Math.max(container.clientWidth, 240);
      const h = Math.max(container.clientHeight, 220);
      renderer.setSize(w, h, false);
      camera.aspect = w / h;
      camera.updateProjectionMatrix();
    };
    resize();
    const ro = typeof ResizeObserver !== 'undefined' ? new ResizeObserver(resize) : null;
    ro?.observe(container);

    let inViewport = true;
    const io =
      typeof IntersectionObserver !== 'undefined'
        ? new IntersectionObserver(
            (entries) => {
              inViewport = entries.some((en) => en.isIntersecting);
            },
            { threshold: 0.02 }
          )
        : null;
    io?.observe(container);

    let rafId = 0;
    let currentExplode = explodeRef.current;
    const startTime = performance.now();

    const animate = (now: number) => {
      rafId = requestAnimationFrame(animate);
      if (!inViewport) return;

      const t = (now - startTime) * 0.001;
      const pulse = 0.5 + 0.5 * Math.sin(t * 4.2);

      // Smoothly damp explode transitions
      const targetExplode = mode === 'hero' ? 0.14 + 0.06 * Math.sin(t * 1.1) : explodeRef.current;
      currentExplode += (targetExplode - currentExplode) * 0.12;

      if (liteRig) {
        applyExplodeOffset(liteRig, currentExplode);
        applyHighlightPulse(liteRig, highlightRef.current, pulse);
        liteRig.ledMat.emissiveIntensity = 0.6 + 0.9 * (0.5 + 0.5 * Math.sin(t * 5.0));
        if (mode === 'hero') {
          liteRig.root.position.y = 0.1 + 0.16 * Math.sin(t * 1.4);
        }
      }
      if (rxRig) {
        applyExplodeOffset(rxRig, currentExplode);
        applyHighlightPulse(rxRig, highlightRef.current, pulse);
        rxRig.ledMat.emissiveIntensity = 0.6 + 0.9 * (0.5 + 0.5 * Math.sin(t * 5.0 + 0.6));
        if (mode === 'hero') {
          rxRig.root.position.y = 0.1 + 0.16 * Math.sin(t * 1.4 + 1.2);
        }
      }

      if (!dragging && mode !== 'exploded') {
        yaw += mode === 'hero' ? Math.sin(t * 0.35) * 0.0009 : 0.0022;
      }

      if (uplinkCurve && downlinkCurve) {
        uplinkDots.forEach((dot, i) => {
          const u = (t * 0.55 + i / uplinkDots.length) % 1;
          dot.position.copy(uplinkCurve!.getPointAt(u));
        });
        downlinkDots.forEach((dot, i) => {
          const u = (t * 0.38 + i / downlinkDots.length) % 1;
          dot.position.copy(downlinkCurve!.getPointAt(u));
        });
        pulseRings.forEach((ring, i) => {
          const phase = (t * 0.65 + i / pulseRings.length) % 1;
          const sc = 0.6 + phase * 3.4;
          ring.scale.set(sc, sc, sc);
          const m = ring.material as THREE.MeshBasicMaterial;
          m.opacity = (1 - phase) * 0.52;
        });
      }

      camera.position.set(
        Math.sin(yaw) * Math.cos(pitch) * radius,
        Math.sin(pitch) * radius,
        Math.cos(yaw) * Math.cos(pitch) * radius
      );
      camera.lookAt(0, mode === 'hero' ? 0.55 : 0.15, 0);

      renderer.render(scene, camera);
    };

    rafId = requestAnimationFrame(animate);

    return () => {
      cancelAnimationFrame(rafId);
      ro?.disconnect();
      io?.disconnect();
      dom.removeEventListener('pointerdown', onPointerDown);
      window.removeEventListener('pointermove', onPointerMove);
      window.removeEventListener('pointerup', onPointerUp);
      dom.removeEventListener('wheel', onWheel);

      scene.traverse((obj) => {
        if (obj instanceof THREE.Mesh || obj instanceof THREE.Line || obj instanceof THREE.LineSegments) {
          obj.geometry.dispose();
          const mats = Array.isArray(obj.material) ? obj.material : [obj.material];
          mats.forEach((m) => {
            const maybeMap = (m as unknown as { map?: unknown } | undefined)?.map;
            if (maybeMap instanceof THREE.Texture) {
              maybeMap.dispose();
            }
            m?.dispose();
          });
        }
      });
      renderer.dispose();
    };
  }, [
    mode,
    inspectTarget,
    planner.gamepad,
    planner.liteBattery,
    planner.liteElrs,
    planner.rxElrs,
    planner.droidBus,
    planner.liteDisplay,
    planner.rxDisplay,
  ]);

  if (webglFailed) {
    return (
      <div
        className={`flex flex-col items-center justify-center rounded-2xl border border-slate-800 bg-slate-950/90 p-6 text-center text-xs text-slate-400 ${className}`}
      >
        <div className="font-mono text-sky-300 font-semibold mb-1">
          R2Mote Lite (90×60 mm) · R2Mote RX (72×50 mm)
        </div>
        <p>
          {locale === 'fr'
            ? 'Aperçu WebGL 3D indisponible sur cet appareil — tous les schémas et choix matériels restent actifs.'
            : 'WebGL 3D preview unavailable on this device — all hardware guides and configurator features remain active.'}
        </p>
      </div>
    );
  }

  return <div ref={containerRef} className={`relative select-none overflow-hidden ${className}`} />;
};

export default Showcase3DScene;
