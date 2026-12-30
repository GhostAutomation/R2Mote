// Bilingual (FR / EN) Localization Dictionary & Browser Locale Detection (#28)

export type Locale = 'fr' | 'en';

export const LOCALE_STORAGE_KEY = 'r2mote.locale';

export function isLocale(val: unknown): val is Locale {
  return val === 'fr' || val === 'en';
}

export function detectInitialLocale(opts?: {
  urlLang?: string | null;
  storedLang?: string | null;
  navigatorLang?: string | null;
}): Locale {
  const urlCandidate = opts?.urlLang?.toLowerCase().trim();
  if (isLocale(urlCandidate)) {
    return urlCandidate;
  }

  let stored = opts?.storedLang;
  if (stored === undefined && typeof window !== 'undefined') {
    try {
      stored = window.localStorage.getItem(LOCALE_STORAGE_KEY);
    } catch {
      stored = null;
    }
  }
  const storedCandidate = stored?.toLowerCase().trim();
  if (isLocale(storedCandidate)) {
    return storedCandidate;
  }

  let nav = opts?.navigatorLang;
  if (nav === undefined && typeof navigator !== 'undefined') {
    nav = navigator.language || (navigator.languages && navigator.languages[0]) || 'en';
  }
  if (typeof nav === 'string' && nav.toLowerCase().startsWith('fr')) {
    return 'fr';
  }
  return 'en';
}

export function persistLocale(locale: Locale): void {
  if (typeof window === 'undefined') return;
  try {
    window.localStorage.setItem(LOCALE_STORAGE_KEY, locale);
  } catch {
    // Ignore storage quota / private mode errors
  }
}

export interface TranslationDictionary {
  nav: {
    brandSubtitle: string;
    earlyDevBadge: string;
    showcaseBtn: string;
    hardwareNavBtn: string;
    configureCta: string;
    activeRole: string;
    noBoardAttached: string;
    offlinePitMode: string;
    pwaCache: string;
    wizardModeLabel: string;
    wizardModeSub: string;
    advancedModeLabel: string;
    advancedModeSub: string;
    tabInstallLabel: string;
    tabInstallSub: string;
    tabRadioLabel: string;
    tabRadioSub: string;
    tabConfigureLabel: string;
    tabConfigureSub: string;
  };
  hero: {
    eyebrow: string;
    titleStart: string;
    titleHighlight: string;
    titleEnd: string;
    subtitle: string;
    configureBtn: string;
    whatToBuyBtn: string;
    metricRateTitle: string;
    metricRateSub: string;
    metricFailsafeTitle: string;
    metricFailsafeSub: string;
    metricLockTitle: string;
    metricLockSub: string;
    metricRumbleTitle: string;
    metricRumbleSub: string;
    sceneCaption: string;
    dragHint: string;
  };
  story: {
    whyTitle: string;
    whySubtitle: string;
    cardProblemTitle: string;
    cardProblemBody: string;
    cardBridgeTitle: string;
    cardBridgeBody: string;
    cardSafetyTitle: string;
    cardSafetyBody: string;
    explodedTitle: string;
    explodedSubtitle: string;
    explodeSliderLabel: string;
    assembledLabel: string;
    explodedLabel: string;
    boardLiteTab: string;
    boardRxTab: string;
    boardBothTab: string;
    layerLid: string;
    layerModules: string;
    layerPcb: string;
    layerBattery: string;
    layerEnclosure: string;
  };
  planner: {
    eyebrow: string;
    title: string;
    subtitle: string;
    nonBlockingNotice: string;
    presetsLabel: string;
    presetC2b5Title: string;
    presetC2b5Desc: string;
    presetShadowTitle: string;
    presetShadowDesc: string;
    presetOledTitle: string;
    presetOledDesc: string;
    presetReset: string;
    gamepadLabel: string;
    gamepadBle: string;
    gamepadBleSub: string;
    gamepadUsb360: string;
    gamepadUsb360Sub: string;
    liteBatLabel: string;
    liteBat18650: string;
    liteBat18650Sub: string;
    liteBatLipo: string;
    liteBatLipoSub: string;
    liteRadioLabel: string;
    rxRadioLabel: string;
    droidBusLabel: string;
    busCan: string;
    busCanSub: string;
    busUart: string;
    busUartSub: string;
    busSbus: string;
    busSbusSub: string;
    busPwm: string;
    busPwmSub: string;
    liteDispLabel: string;
    rxDispLabel: string;
    previewBoardLabel: string;
    badgeEarlyDev: string;
    badgeTier2Planned: string;
    badgeRequired: string;
    badgeOptional: string;
    trapsTitle: string;
    trapsSubtitle: string;
    shoppingListTitle: string;
    shoppingListSubtitle: string;
    liteListHeader: string;
    rxListHeader: string;
    downloadCsvBtn: string;
    openConfigureWithChoicesBtn: string;
    openConfigureBlankNote: string;
    cadLinksTitle: string;
    linkLiteBom: string;
    linkRxBom: string;
    linkLiteKicad: string;
    linkRxKicad: string;
    linkStlFolder: string;
    linkAdrDocs: string;
  };
  wizard: {
    modeBannerTitle: string;
    modeBannerSub: string;
    switchToAdvancedBtn: string;
    switchToWizardBtn: string;
    prefilledNotice: string;
    urlSavedBadge: string;
    alreadyFlashedJumpBtn: string;
    step1Short: string;
    step2Short: string;
    step3Short: string;
    step4Short: string;
    step5Short: string;
    backBtn: string;
    nextBtn: string;
    skipStepBtn: string;
    tier2SelectionNoticeTitle: string;
    tier2SelectionNoticeBody: string;
    step1Title: string;
    step1Subtitle: string;
    chooseBoardLabel: string;
    liteCardTitle: string;
    liteCardDesc: string;
    rxCardTitle: string;
    rxCardDesc: string;
    flashSizeLabel: string;
    flash4MbDesc: string;
    flash8MbDesc: string;
    radioModuleLabel: string;
    displayOptionLabel: string;
    canSpeedLabel: string;
    step2Title: string;
    step2Subtitle: string;
    cleanInstallTitle: string;
    cleanInstallDesc: string;
    updateOnlyTitle: string;
    updateOnlyDesc: string;
    flashUsbBtn: string;
    flashingUsbBusy: string;
    localOverrideToggle: string;
    step3Title: string;
    step3Subtitle: string;
    elrsUsbCardTitle: string;
    elrsUsbCardDesc: string;
    elrsWifiCardTitle: string;
    elrsWifiCardDesc: string;
    flashElrsUsbBtn: string;
    triggerElrsWifiBtn: string;
    step4Title: string;
    step4Subtitle: string;
    bindRfTitle: string;
    bindRfStep1: string;
    bindRfStep2: string;
    bindRfStep3: string;
    pairPadTitle: string;
    pairPadStep1: string;
    pairPadStep2: string;
    pairPadStep3: string;
    rxPairPadNote: string;
    step5Title: string;
    step5Subtitle: string;
    connectUsbBtn: string;
    connectWifiBtn: string;
    connectDemoBtn: string;
    disconnectBtn: string;
    applyStep1ToBoardBtn: string;
    checkFirmware: string;
    checkGamepad: string;
    checkRfLink: string;
    checkDroidBus: string;
    testRumbleBtn: string;
    statusReady: string;
    statusWaiting: string;
    openAdvancedFullBtn: string;
  };
  footer: {
    tagline: string;
    repoLinkLabel: string;
  };
}

export const TRANSLATIONS: Record<Locale, TranslationDictionary> = {
  fr: {
    nav: {
      brandSubtitle: 'Pont radio 2.4 GHz ExpressLRS pour manette de droïde astromech',
      earlyDevBadge: 'Early Development',
      showcaseBtn: 'Présentation',
      hardwareNavBtn: 'Choix matériel',
      configureCta: 'Configure',
      activeRole: 'Carte :',
      noBoardAttached: 'Aucune carte connectée',
      offlinePitMode: 'Mode Stand Hors-Ligne',
      pwaCache: 'Cache PWA',
      wizardModeLabel: 'Mode Wizard',
      wizardModeSub: 'Guidé étape par étape (par défaut)',
      advancedModeLabel: 'Mode Advanced',
      advancedModeSub: 'Vue complète 3 onglets & 26 clés NVS',
      tabInstallLabel: 'Installation & Mise à jour',
      tabInstallSub: 'USB esptool-js + synthèse nvs.bin 20 Ko',
      tabRadioLabel: 'Sous-module Radio ELRS',
      tabRadioSub: 'Stock ExpressLRS v4 (2.4 GHz)',
      tabConfigureLabel: 'Configuration Live & Diagnostic',
      tabConfigureSub: 'USB WebSerial & Wi-Fi Maintenance',
    },
    hero: {
      eyebrow: 'Open Hardware & Firmware · R2 Builders',
      titleStart: 'Pilote ton droïde à la manette,',
      titleHighlight: 'sans aucune coupure Bluetooth',
      titleEnd: 'en convention.',
      subtitle:
        'R2Mote associe l’ergonomie d’une manette PS5, PS4 ou Xbox avec un lien radio 2.4 GHz ExpressLRS 100 mW éprouvé en drone FPV : verrouillage anti-interférences Convention Lock, Failsafe < 250 ms et retours de télémétrie par vibrations.',
      configureBtn: 'Configurer / Flasher une carte',
      whatToBuyBtn: 'Voir quoi acheter (BOM)',
      metricRateTitle: '333 Hz · 12 voies Full Res',
      metricRateSub: '4 sticks + 2 gâchettes + 16 boutons simultanés sans latence',
      metricFailsafeTitle: '< 250 ms Failsafe',
      metricFailsafeSub: 'Coupure moteurs double-saut + anti-accoup 200 ms au retour',
      metricLockTitle: 'Convention Lock',
      metricLockSub: 'Allowlist MAC stricte : aucune manette voisine ne peut s’y connecter',
      metricRumbleTitle: 'Télémétrie & Rumble',
      metricRumbleSub: 'Batteries droïde, noeuds CAN, sons/FX sur écran & alertes vibrantes',
      sceneCaption: 'Modèles 3D à l’échelle réelle KiCad : R2Mote Lite (90×60 mm) ↔ R2Mote RX (72×50 mm)',
      dragHint: 'Glisser pour tourner en 3D · Molette pour zoomer',
    },
    story: {
      whyTitle: 'Pourquoi R2Mote ?',
      whySubtitle:
        'En salon saturé par des milliers de téléphones et bornes Wi-Fi, le Bluetooth direct entre une manette et un ESP32 dans un corps métallique décroche ou fige la dernière commande. R2Mote sépare le problème en deux cartes compactes.',
      cardProblemTitle: '1. Ta manette habituelle à 30 cm',
      cardProblemBody:
        'Porté à la ceinture ou dans la poche, R2Mote Lite capte ta manette PS5, PS4 ou Xbox à très courte portée sous Convention Lock (et en USB/dongle Xbox 360 en Tier 2).',
      cardBridgeTitle: '2. Lien radio LoRa / ExpressLRS 2.4 GHz',
      cardBridgeBody:
        'Un module RadioMaster 100 mW (EU_CE_2400 LBT) traverse les foules et les dômes aluminium sur 80 canaux FHSS pendant plus de 8 h d’exposition continue.',
      cardSafetyTitle: '3. Récepteur droïde universel & sûr',
      cardSafetyBody:
        'Dans le droïde, R2Mote RX alimente directement le bus CAN (C2B5, et bientôt UART/SBUS/PWM pour SHADOW & MarcDuino) et renvoie les tensions batteries vers ta manette.',
      explodedTitle: 'Architecture matérielle Stage 1 en vue éclatée 3D',
      explodedSubtitle:
        'Fais défiler la page ou utilise le curseur pour inspecter l’empilement des Carrier Boards soudables à la main, des modules enfichables et des boîtiers PETG imprimables en 3D.',
      explodeSliderLabel: 'Ouverture de la vue éclatée',
      assembledLabel: 'Assemblé',
      explodedLabel: 'Éclaté',
      boardLiteTab: 'R2Mote Lite · Émetteur (90×60 mm)',
      boardRxTab: 'R2Mote RX · Récepteur (72×50 mm)',
      boardBothTab: 'Les 2 cartes côte à côte',
      layerLid: 'Couvercle PETG (fenêtre écran & boutons)',
      layerModules: 'Modules enfichables (ESP32, RadioMaster ELRS, Alim, Écran)',
      layerPcb: 'Carrier Board PCB 2 couches FR4 1.6 mm',
      layerBattery: 'Baie batterie arrière isolée (18650 OU LiPo 1S)',
      layerEnclosure: 'Coque inférieure PETG, trappe batterie & clip ceinture',
    },
    planner: {
      eyebrow: 'Guide d’achat collègues · Stage 1 Carrier Boards',
      title: 'Quoi acheter pour assembler ton kit R2Mote ?',
      subtitle:
        'Sélectionne ta configuration ci-dessous pour mettre à jour l’aperçu 3D et générer ta liste de courses exacte (modules + passifs LCSC + boîtiers STL).',
      nonBlockingNotice:
        '100 % indicatif et non-bloquant : ces choix pré-remplissent simplement le configurateur pour te faire gagner du temps, mais tu pourras tout modifier librement (ou cliquer sur Configure directement sans rien cocher).',
      presetsLabel: 'Profils rapides :',
      presetC2b5Title: 'Droïde C2B5 / Bus CAN',
      presetC2b5Desc: 'Manette sans fil BLE/BT + Lite XR1 18650 + RX RP3 V2 Diversity + CAN',
      presetShadowTitle: 'Droïde Classique (SHADOW / Mega)',
      presetShadowDesc: 'Prépare déjà les empreintes PCB Serial / PWM / Xbox 360 (Tier 2)',
      presetOledTitle: 'Pack avec écrans OLED diagnostic',
      presetOledDesc: 'Ajoute un écran OLED I2C 128×64 sur R2Mote Lite et R2Mote RX',
      presetReset: 'Réinitialiser',
      gamepadLabel: '1. Manette opérateur (côté R2Mote Lite)',
      gamepadBle: 'Sans fil Bluetooth (PS5, PS4, Xbox Series / One BLE)',
      gamepadBleSub: 'Inclus nativement via ESP32 Bluepad32 + Convention Lock',
      gamepadUsb360: 'Filaire USB-A ou Récepteur sans fil Xbox 360',
      gamepadUsb360Sub: 'Ajoute le mini shield HW-244 (MAX3421E) sur l’empreinte U2',
      liteBatLabel: '2. Batterie R2Mote Lite (ne souder qu’UN SEUL connecteur !)',
      liteBat18650: 'Cellule Li-Ion 18650 sur support arrière (BT1)',
      liteBat18650Sub: 'Recommandé : remplaçable en 10 s en convention via la trappe arrière',
      liteBatLipo: 'Batterie plate LiPo 1S sur prise JST-PH 2P (J4)',
      liteBatLipoSub: 'Compact : vérifier impérativement la polarité +/- du câble JST-PH !',
      liteRadioLabel: '3. Module radio émetteur R2Mote Lite (100 mW PA obligatoire)',
      rxRadioLabel: '4. Module radio récepteur R2Mote RX (côté droïde)',
      droidBusLabel: '5. Électronique du droïde (sortie R2Mote RX)',
      busCan: 'Bus CAN différentiel (C2B5 Kernel / TWAI 125k–1M)',
      busCanSub: 'Transceiver SN65HVD230DR + protection ESD PESD1CAN intégrés au PCB',
      busUart: 'Série UART encadré (Arduino Mega, SHADOW, MarcDuino, ESP32)',
      busUartSub: 'Port 4 broches J8 protégé 5V par diode Schottky BAT54/1N5819WS',
      busSbus: 'SBUS inversé matériel / IBUS / CRSF Passthrough',
      busSbusSub: 'Pour contrôleurs RC existants, VESC UART ou ArduPilot',
      busPwm: '4× sorties Servos / Variateurs PWM isolées (Sabertooth, SyRen)',
      busPwmSub: '4 connecteurs 3 broches J9–J12 avec rail V_PWM isolé du 5V logique',
      liteDispLabel: '6. Écran optionnel sur R2Mote Lite',
      rxDispLabel: '7. Écran diagnostic optionnel sur R2Mote RX',
      previewBoardLabel: 'Carte inspectée en 3D :',
      badgeEarlyDev: 'Early Development',
      badgeTier2Planned: 'Empreinte PCB prête · Firmware Tier 2 prévu',
      badgeRequired: 'Obligatoire',
      badgeOptional: 'Optionnel',
      trapsTitle: '5 pièges matériels à éviter absolument à la commande',
      trapsSubtitle:
        'Vérifie ces références avant de valider ton panier AliExpress / LCSC / Pololu :',
      shoppingListTitle: 'Ta liste d’achat générée (1 kit Lite + 1 kit RX)',
      shoppingListSubtitle:
        'Les composants CMS 0805/SOT-23 des Carrier Boards sont listés avec leurs références LCSC exactes dans les fichiers CSV ci-dessous.',
      liteListHeader: 'Carte Émetteur — R2Mote Lite (90 × 60 mm)',
      rxListHeader: 'Carte Récepteur — R2Mote RX (72 × 50 mm)',
      downloadCsvBtn: 'Télécharger ma liste (.csv)',
      openConfigureWithChoicesBtn: 'Ouvrir Configure avec cette sélection',
      openConfigureBlankNote:
        'Tu pourras changer de carte, de module radio ou d’écran à tout moment dans le configurateur.',
      cadLinksTitle: 'Fichiers de fabrication & CAO du dépôt GitHub',
      linkLiteBom: 'BOM CSV LCSC — R2Mote Lite',
      linkRxBom: 'BOM CSV LCSC — R2Mote RX',
      linkLiteKicad: 'Projet KiCad / EasyEDA — Lite Carrier',
      linkRxKicad: 'Projet KiCad / EasyEDA — RX Carrier',
      linkStlFolder: 'Boîtiers imprimables 3D PETG (.stl)',
      linkAdrDocs: 'Décisions d’architecture (ADR 0001–0007)',
    },
    wizard: {
      modeBannerTitle: 'Espace de Configuration & Flash R2Mote',
      modeBannerSub:
        'Choisis le mode Wizard guidé étape par étape ou bascule sur le mode Advanced complet.',
      switchToAdvancedBtn: 'Passer en mode Advanced',
      switchToWizardBtn: 'Revenir au mode Wizard guidé',
      prefilledNotice:
        'Sélection initialisée depuis tes paramètres — tous les champs restent modifiables librement.',
      urlSavedBadge: 'Sélection sauvegardée dans l’URL (F5 conserve tes choix)',
      alreadyFlashedJumpBtn: 'Carte déjà flashée ? Aller au contrôle live (Étape 5)',
      step1Short: 'Matériel',
      step2Short: 'Firmware ESP32',
      step3Short: 'Radio ELRS',
      step4Short: 'Appairage',
      step5Short: 'Vérification',
      backBtn: 'Étape précédente',
      nextBtn: 'Étape suivante',
      skipStepBtn: 'Déjà fait · Passer cette étape',
      tier2SelectionNoticeTitle: 'Option matérielle Tier 2 détectée',
      tier2SelectionNoticeBody:
        'Ton PCB Stage 1 possède déjà l’empreinte matérielle correspondante, mais le firmware actuel (Early Development Tier 1) pilote pour l’instant le Bluetooth sans fil, le bus CAN et l’écran OSD. Tu peux déjà flasher et tester la carte en Tier 1 !',
      step1Title: 'Étape 1 sur 5 — Quelle carte prépares-tu sur l’établi ?',
      step1Subtitle:
        'Choisis la carte branchée (ou à brancher) en USB et ses composants montés. Un rafraîchissement de la page conserve tous tes choix.',
      chooseBoardLabel: 'Rôle de la carte à configurer',
      liteCardTitle: 'R2Mote Lite (Émetteur manette)',
      liteCardDesc: 'Pont portable côté opérateur : manette Bluetooth + ExpressLRS 100 mW + Rumble',
      rxCardTitle: 'R2Mote RX (Récepteur droïde)',
      rxCardDesc: 'Carte dans le droïde : ExpressLRS RX + bus CAN + Failsafe < 250 ms + télémétrie',
      flashSizeLabel: 'Taille mémoire Flash de l’ESP32',
      flash4MbDesc: 'Stage 1 Carrier Board (DevKitC 38 broches standard 4 Mo)',
      flash8MbDesc: 'Stage 2 PCBA CMS (ESP32-WROOM-32E-N8 8 Mo)',
      radioModuleLabel: 'Module radio ExpressLRS 2.4 GHz soudé sur J1',
      displayOptionLabel: 'Écran branché sur J2 (I2C) ou J3 (SPI)',
      canSpeedLabel: 'Vitesse du bus CAN du droïde',
      step2Title: 'Étape 2 sur 5 — Installer le firmware R2Mote sur l’ESP32',
      step2Subtitle:
        'Branche la carte en USB sur ton ordinateur (Chrome ou Edge). Le mode Première installation génère automatiquement la partition NVS 20 Ko avec tes choix de l’étape 1.',
      cleanInstallTitle: 'Première installation (Clean Install)',
      cleanInstallDesc: 'Écrit le bootloader, les partitions, tes réglages NVS (0x9000) et le firmware.',
      updateOnlyTitle: 'Mise à jour uniquement (conserve tes réglages)',
      updateOnlyDesc: 'Met à jour le firmware sans toucher à tes réglages ni à ta manette appairée.',
      flashUsbBtn: 'Connecter en USB & Flasher l’ESP32',
      flashingUsbBusy: 'Flash USB en cours…',
      localOverrideToggle: 'Mode hors-ligne avancé : charger des fichiers .bin locaux',
      step3Title: 'Étape 3 sur 5 — Préparer le sous-module radio ExpressLRS',
      step3Subtitle:
        'Pas besoin de souder un adaptateur FTDI : l’ESP32 sert de pont USB transparent vers le module RadioMaster (configuré en EU_CE_2400 et sans Wi-Fi automatique en salon).',
      elrsUsbCardTitle: 'Premier flash (module neuf) ou mise à jour RX par câble USB',
      elrsUsbCardDesc:
        'Envoie la commande bootloader CRSF puis flashe le binaire ExpressLRS v4 correspondant à ton module.',
      elrsWifiCardTitle: 'Module R2Mote Lite déjà converti en émetteur TX ?',
      elrsWifiCardDesc:
        'Un module déjà passé en Internal RX_AS_TX se met à jour en 1 clic via son portail Wi-Fi ExpressLRS TX (10.0.0.1).',
      flashElrsUsbBtn: 'Flasher le module ExpressLRS via USB',
      triggerElrsWifiBtn: 'Activer le Wi-Fi de mise à jour ELRS TX',
      step4Title: 'Étape 4 sur 5 — Appairer le lien radio & ta manette',
      step4Subtitle:
        'Aucune phrase de bind compliquée à taper : tout se fait avec les deux boutons physiques sur les cartes (droïde à l’arrêt / désarmé).',
      bindRfTitle: 'A. Lier R2Mote Lite et R2Mote RX (2.4 GHz)',
      bindRfStep1: 'Alimente R2Mote Lite et R2Mote RX (sans conduire).',
      bindRfStep2: 'Fais un appui court (< 1 s) sur le bouton BIND / WIFI de R2Mote RX, puis un appui court (< 1 s) sur BIND / WIFI de R2Mote Lite.',
      bindRfStep3: 'Les LED des modules radio passent au fixe : les deux cartes sont mariées !',
      pairPadTitle: 'B. Appairer ta manette en Convention Lock (sur R2Mote Lite)',
      pairPadStep1: 'Maintiens le bouton PAIR enfoncé pendant 3 secondes sur R2Mote Lite (fenêtre d’appairage exclusive de 30 s).',
      pairPadStep2: 'Mets ta manette PS5 (Create + PS), PS4 (Share + PS) ou Xbox (bouton Pair) en mode synchronisation.',
      pairPadStep3: 'La manette vibre un coup court : son adresse MAC est enregistrée et toutes les autres manettes du salon sont bloquées.',
      rxPairPadNote:
        'Tu configures actuellement R2Mote RX : l’appairage Bluetooth de la manette se fera sur ta carte R2Mote Lite.',
      step5Title: 'Étape 5 sur 5 — Vérification finale en direct',
      step5Subtitle:
        'Connecte ta carte en USB WebSerial (ou en Wi-Fi Maintenance / Simulation Démo) pour vérifier d’un coup d’œil que tout est au vert.',
      connectUsbBtn: 'Connecter en USB',
      connectWifiBtn: 'Connecter en Wi-Fi (10.0.0.1)',
      connectDemoBtn: 'Tester en Simulation Démo',
      disconnectBtn: 'Déconnecter',
      applyStep1ToBoardBtn: 'Envoyer mes réglages Étape 1 dans la carte (< 100 ms)',
      checkFirmware: 'Carte & Auto-test NVS',
      checkGamepad: 'Manette & Convention Lock',
      checkRfLink: 'Lien Radio 2.4 GHz ELRS',
      checkDroidBus: 'Bus Droïde & Sécurité Failsafe',
      testRumbleBtn: 'Tester la vibration manette',
      statusReady: 'OK',
      statusWaiting: 'En attente de connexion',
      openAdvancedFullBtn: 'Ouvrir le mode Advanced complet (26 clés NVS, jauges sticks & console)',
    },
    footer: {
      tagline: 'PWA statique zéro-backend · Stock ExpressLRS v4 (2.4 GHz EU_CE_2400) · ESP-IDF NVS v2 (0x9000)',
      repoLinkLabel: 'Dépôt GitHub GhostAutomation/R2Mote',
    },
  },
  en: {
    nav: {
      brandSubtitle: '2.4 GHz ExpressLRS Astromech Gamepad Radio Bridge',
      earlyDevBadge: 'Early Development',
      showcaseBtn: 'Overview',
      hardwareNavBtn: 'Hardware Guide',
      configureCta: 'Configure',
      activeRole: 'Board:',
      noBoardAttached: 'No Board Attached',
      offlinePitMode: 'Offline Pit Mode',
      pwaCache: 'PWA Cache',
      wizardModeLabel: 'Wizard Mode',
      wizardModeSub: 'Step-by-step guided setup (default)',
      advancedModeLabel: 'Advanced Mode',
      advancedModeSub: 'Full 3-tab flasher & 26-key NVS suite',
      tabInstallLabel: 'Install & Update',
      tabInstallSub: 'USB esptool-js + 20 KB nvs.bin',
      tabRadioLabel: 'Radio Sub-Module Wizard',
      tabRadioSub: 'Stock ExpressLRS v4 (2.4 GHz)',
      tabConfigureLabel: 'Live Configure & Diagnostics',
      tabConfigureSub: 'WebSerial USB & Maintenance Wi-Fi',
    },
    hero: {
      eyebrow: 'Open Hardware & Firmware · R2 Builders',
      titleStart: 'Drive your droid with a console gamepad,',
      titleHighlight: 'zero convention Bluetooth dropouts',
      titleEnd: 'all day long.',
      subtitle:
        'R2Mote pairs standard PS5, PS4, or Xbox gamepad ergonomics with a proven 100 mW 2.4 GHz ExpressLRS FPV radio link: strict MAC Convention Lock, < 250 ms End-to-End Failsafe, and haptic Droid Telemetry.',
      configureBtn: 'Configure / Flash a Board',
      whatToBuyBtn: 'See What to Buy (BOM)',
      metricRateTitle: '333 Hz · Full Res 12ch',
      metricRateSub: '4 sticks + 2 analog triggers + lossless 16-button chords',
      metricFailsafeTitle: '< 250 ms Failsafe',
      metricFailsafeSub: 'Two-hop safety cutoff + 200 ms neutral anti-lurch recovery',
      metricLockTitle: 'Convention Lock',
      metricLockSub: 'Strict single-MAC allowlist blocks stray hall controllers',
      metricRumbleTitle: 'Telemetry & Rumble',
      metricRumbleSub: 'Droid batteries, CAN nodes, FX/sound OSD & haptic alerts',
      sceneCaption: 'True-scale KiCad 3D models: R2Mote Lite (90×60 mm) ↔ R2Mote RX (72×50 mm)',
      dragHint: 'Drag to orbit in 3D · Scroll wheel to zoom',
    },
    story: {
      whyTitle: 'Why R2Mote?',
      whySubtitle:
        'Inside crowded convention halls packed with thousands of phones and Wi-Fi APs, direct Bluetooth into an aluminum droid chassis drops out or freezes the last stick input. R2Mote splits the link across two compact boards.',
      cardProblemTitle: '1. Keep your gamepad 30 cm away',
      cardProblemBody:
        'Clipped to your belt or slipped in a pocket, R2Mote Lite talks to your PS5, PS4, or Xbox controller at point-blank range under Convention Lock (plus wired USB / Xbox 360 dongle in Tier 2).',
      cardBridgeTitle: '2. 2.4 GHz LoRa / ExpressLRS Link',
      cardBridgeBody:
        'A 100 mW RadioMaster sub-module (EU_CE_2400 LBT) hops across 80 FHSS channels to punch cleanly through crowds and metal domes for 8+ hours of continuous driving.',
      cardSafetyTitle: '3. Safe Universal Droid Receiver',
      cardSafetyBody:
        'Inside the droid, R2Mote RX feeds your CAN bus (C2B5, expanding to UART/SBUS/PWM for SHADOW & MarcDuino) and streams battery & health telemetry back to your hands.',
      explodedTitle: 'Interactive 3D Exploded Hardware Architecture',
      explodedSubtitle:
        'Scroll through the section or drag the slider to inspect how the hand-solderable Stage 1 Carrier Boards, plug-in modules, and 3D-printed PETG enclosures fit together.',
      explodeSliderLabel: 'Exploded view separation',
      assembledLabel: 'Assembled',
      explodedLabel: 'Exploded',
      boardLiteTab: 'R2Mote Lite · Transmitter (90×60 mm)',
      boardRxTab: 'R2Mote RX · Receiver (72×50 mm)',
      boardBothTab: 'Both Boards Side-by-Side',
      layerLid: 'PETG Top Lid (display viewport & button plungers)',
      layerModules: 'Plug-in Modules (ESP32, RadioMaster ELRS, Power, Display)',
      layerPcb: 'Stage 1 2-Layer 1.6 mm FR4 Carrier PCB',
      layerBattery: 'Isolated Rear Battery Bay (18650 OR 1S LiPo)',
      layerEnclosure: 'PETG Base Shell, Snap Battery Hatch & Belt Clip',
    },
    planner: {
      eyebrow: 'Builder Shopping Guide · Stage 1 Carrier Boards',
      title: 'What to Buy for Your R2Mote Build',
      subtitle:
        'Pick your droid setup below to preview the exact mounted modules in 3D and generate your tailored shopping list (off-the-shelf modules + LCSC passives + PETG STLs).',
      nonBlockingNotice:
        '100% optional & non-blocking: your picks pre-fill the configurator for convenience, and you can freely change every option later (or jump straight to Configure without selecting anything).',
      presetsLabel: 'Quick Presets:',
      presetC2b5Title: 'C2B5 / CAN Bus Droid',
      presetC2b5Desc: 'Wireless BLE/BT gamepad + Lite XR1 18650 + RX RP3 V2 Diversity + CAN',
      presetShadowTitle: 'Classic Droid (SHADOW / Mega)',
      presetShadowDesc: 'Includes PCB headers for Serial / PWM / Xbox 360 USB Host (Tier 2)',
      presetOledTitle: 'Dual Diagnostic OLED Setup',
      presetOledDesc: 'Adds 128×64 I2C OLED displays on both R2Mote Lite and R2Mote RX',
      presetReset: 'Reset Defaults',
      gamepadLabel: '1. Operator Controller (R2Mote Lite side)',
      gamepadBle: 'Wireless Bluetooth (PS5, PS4, Xbox Series / One BLE)',
      gamepadBleSub: 'Built-in via ESP32 Bluepad32 + Convention Lock',
      gamepadUsb360: 'Wired USB-A or Xbox 360 Wireless Receiver',
      gamepadUsb360Sub: 'Adds the optional HW-244 (MAX3421E) mini USB Host shield on U2',
      liteBatLabel: '2. R2Mote Lite Battery (POPULATE ONE CONNECTOR ONLY!)',
      liteBat18650: 'Rear 18650 Li-Ion Cell Holder (BT1)',
      liteBat18650Sub: 'Recommended: 10-second convention swap via rear snap hatch',
      liteBatLipo: 'Flat 1S LiPo Pouch via 2-Pin JST-PH (J4)',
      liteBatLipoSub: 'Compact: always verify +/- JST-PH wire polarity before plugging in!',
      liteRadioLabel: '3. R2Mote Lite Transmitter Radio (100 mW PA mandatory)',
      rxRadioLabel: '4. R2Mote RX Receiver Radio (inside droid)',
      droidBusLabel: '5. Droid Brain Interface (R2Mote RX output)',
      busCan: 'Differential CAN Bus (C2B5 Kernel / TWAI 125k–1M)',
      busCanSub: 'Onboard SN65HVD230DR transceiver + PESD1CAN automotive ESD protection',
      busUart: 'R2Mote Framed UART (Arduino Mega, SHADOW, MarcDuino, ESP32)',
      busUartSub: '4-pin J8 port with 5V reverse-blocking BAT54/1N5819WS Schottky',
      busSbus: 'Hardware-Inverted SBUS / IBUS / CRSF Passthrough',
      busSbusSub: 'For RC receivers, VESC UART, or ArduPilot brains',
      busPwm: '4× Isolated Servo / ESC PWM Channels (Sabertooth, SyRen)',
      busPwmSub: '4× 3-pin headers J9–J12 with V_PWM isolated from 5V logic rail',
      liteDispLabel: '6. Optional Display on R2Mote Lite',
      rxDispLabel: '7. Optional Diagnostic Display on R2Mote RX',
      previewBoardLabel: '3D Inspected Board:',
      badgeEarlyDev: 'Early Development',
      badgeTier2Planned: 'PCB Footprint Ready · Tier 2 Firmware Planned',
      badgeRequired: 'Required',
      badgeOptional: 'Optional',
      trapsTitle: '5 Critical Hardware Traps to Avoid Before Ordering',
      trapsSubtitle:
        'Double-check these part rules before placing your AliExpress / LCSC / Pololu order:',
      shoppingListTitle: 'Your Tailored Shopping List (1× Lite + 1× RX)',
      shoppingListSubtitle:
        'All 0805/SOT-23 Carrier Board SMD passives include exact LCSC Cxxxxxx part numbers in the CSV BOM files below.',
      liteListHeader: 'Transmitter Board — R2Mote Lite (90 × 60 mm)',
      rxListHeader: 'Receiver Board — R2Mote RX (72 × 50 mm)',
      downloadCsvBtn: 'Download My Shopping List (.csv)',
      openConfigureWithChoicesBtn: 'Open Configure with These Choices',
      openConfigureBlankNote:
        'Nothing is locked: you can switch boards, radios, or displays at any step inside Configure.',
      cadLinksTitle: 'GitHub Repository Manufacturing & CAD Files',
      linkLiteBom: 'LCSC BOM CSV — R2Mote Lite',
      linkRxBom: 'LCSC BOM CSV — R2Mote RX',
      linkLiteKicad: 'KiCad / EasyEDA Starter — Lite Carrier',
      linkRxKicad: 'KiCad / EasyEDA Starter — RX Carrier',
      linkStlFolder: 'Printable PETG Enclosures (.stl)',
      linkAdrDocs: 'Architecture Decision Records (ADR 0001–0007)',
    },
    wizard: {
      modeBannerTitle: 'R2Mote Configuration & Flashing Workspace',
      modeBannerSub:
        'Follow the default step-by-step Guided Wizard or switch to Advanced Mode anytime.',
      switchToAdvancedBtn: 'Switch to Advanced Mode',
      switchToWizardBtn: 'Back to Guided Wizard',
      prefilledNotice:
        'Initialized from your parameters — every option remains freely editable.',
      urlSavedBadge: 'Selections synced in URL (browser refresh keeps your setup)',
      alreadyFlashedJumpBtn: 'Board already flashed? Jump to Live Check (Step 5)',
      step1Short: 'Hardware',
      step2Short: 'ESP32 Firmware',
      step3Short: 'ELRS Radio',
      step4Short: 'Pairing',
      step5Short: 'Live Check',
      backBtn: 'Previous Step',
      nextBtn: 'Next Step',
      skipStepBtn: 'Already Done · Skip Step',
      tier2SelectionNoticeTitle: 'Tier 2 Hardware Option Selected',
      tier2SelectionNoticeBody:
        'Your Stage 1 Carrier PCB already includes this footprint, while current Early Development (Tier 1) firmware drives wireless Bluetooth gamepads, CAN bus, and diagnostic OSD screens. You can still flash and test your board today!',
      step1Title: 'Step 1 of 5 — Which Board Are You Setting Up?',
      step1Subtitle:
        'Select the board on your bench and its mounted hardware. Refreshing the page preserves all selected options in the URL.',
      chooseBoardLabel: 'Target Board Role',
      liteCardTitle: 'R2Mote Lite (Gamepad Transmitter)',
      liteCardDesc: 'Operator-side bridge: wireless Bluetooth pad + 100 mW ExpressLRS + Rumble',
      rxCardTitle: 'R2Mote RX (Droid Receiver)',
      rxCardDesc: 'Droid-side board: ExpressLRS RX + CAN bus + < 250 ms Failsafe + telemetry',
      flashSizeLabel: 'ESP32 Flash Capacity',
      flash4MbDesc: 'Stage 1 Carrier Board (Standard 4 MB 38-pin DevKitC)',
      flash8MbDesc: 'Stage 2 SMD PCBA (8 MB ESP32-WROOM-32E-N8)',
      radioModuleLabel: 'ExpressLRS 2.4 GHz Radio Module on J1',
      displayOptionLabel: 'Optional Display on J2 (I2C) or J3 (SPI)',
      canSpeedLabel: 'Droid CAN Bus Bitrate',
      step2Title: 'Step 2 of 5 — Flash R2Mote Firmware to the ESP32',
      step2Subtitle:
        'Plug your board into USB (Chrome or Edge). Clean Install automatically synthesizes the 20 KB NVS partition with your Step 1 choices.',
      cleanInstallTitle: 'First-Time Clean Install',
      cleanInstallDesc: 'Flashes bootloader, partitions, your Step 1 NVS config (0x9000), and firmware.',
      updateOnlyTitle: 'Update Firmware Only (Keep Settings)',
      updateOnlyDesc: 'Updates firmware while preserving existing NVS settings and paired controller MAC.',
      flashUsbBtn: 'Connect USB & Flash ESP32',
      flashingUsbBusy: 'Flashing over USB…',
      localOverrideToggle: 'Offline developer option: use local .bin files',
      step3Title: 'Step 3 of 5 — Provision the ExpressLRS Radio Sub-Module',
      step3Subtitle:
        'No external FTDI dongle needed: the ESP32 bridges USB straight to the RadioMaster module (pre-set to EU_CE_2400 with convention auto-Wi-Fi disabled).',
      elrsUsbCardTitle: 'Initial Conversion (Factory Module) or RX Update via USB',
      elrsUsbCardDesc:
        'Sends the CRSF bootloader trigger and flashes the matching Stock ExpressLRS v4 image over USB.',
      elrsWifiCardTitle: 'Updating an Already-Converted R2Mote Lite TX Module?',
      elrsWifiCardDesc:
        'Modules already running Internal RX_AS_TX enter ExpressLRS TX Wi-Fi update mode (10.0.0.1) in one click.',
      flashElrsUsbBtn: 'Flash ExpressLRS Radio via USB',
      triggerElrsWifiBtn: 'Start ELRS TX Wi-Fi Update',
      step4Title: 'Step 4 of 5 — Bind the Radio Link & Pair Your Controller',
      step4Subtitle:
        'Zero binding phrases to type: physical buttons handle both radio binding and Convention Lock controller pairing while disarmed.',
      bindRfTitle: 'A. Bind R2Mote Lite & R2Mote RX (2.4 GHz)',
      bindRfStep1: 'Power both R2Mote Lite and R2Mote RX while disarmed.',
      bindRfStep2: 'Short-press (< 1 s) BIND / WIFI on R2Mote RX, then short-press (< 1 s) BIND / WIFI on R2Mote Lite.',
      bindRfStep3: 'Both radio LEDs turn solid: your 333 Hz link is bound!',
      pairPadTitle: 'B. Pair Your Gamepad Under Convention Lock (R2Mote Lite)',
      pairPadStep1: 'Hold PAIR for 3 seconds on R2Mote Lite to open a 30-second exclusive pairing window.',
      pairPadStep2: 'Put your PS5 (Create + PS), PS4 (Share + PS), or Xbox (Pair button) controller into pairing mode.',
      pairPadStep3: 'Your controller vibrates once: its MAC address is locked in NVS and stray hall controllers are rejected.',
      rxPairPadNote:
        'You are currently setting up R2Mote RX: controller Bluetooth pairing is performed on your R2Mote Lite transmitter.',
      step5Title: 'Step 5 of 5 — Live Readiness Check',
      step5Subtitle:
        'Connect over USB WebSerial (or Maintenance Wi-Fi / Offline Demo Simulation) to verify every subsystem at a glance.',
      connectUsbBtn: 'Connect USB',
      connectWifiBtn: 'Connect Wi-Fi (10.0.0.1)',
      connectDemoBtn: 'Run Demo Simulation',
      disconnectBtn: 'Disconnect',
      applyStep1ToBoardBtn: 'Save Step 1 Choices to Connected Board (< 100 ms)',
      checkFirmware: 'Board & NVS Self-Test',
      checkGamepad: 'Gamepad & Convention Lock',
      checkRfLink: '2.4 GHz ELRS Radio Link',
      checkDroidBus: 'Droid Bus & Failsafe Safety',
      testRumbleBtn: 'Test Controller Rumble',
      statusReady: 'Ready',
      statusWaiting: 'Awaiting connection',
      openAdvancedFullBtn: 'Open Full Advanced Mode (All 26 NVS Keys, Stick Pads & Raw Console)',
    },
    footer: {
      tagline: 'Zero-Backend Static PWA · Stock ExpressLRS v4 (2.4 GHz EU_CE_2400) · ESP-IDF NVS v2 (0x9000)',
      repoLinkLabel: 'GitHub Repository GhostAutomation/R2Mote',
    },
  },
};
