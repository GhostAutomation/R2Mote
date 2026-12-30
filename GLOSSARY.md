# Glossary

## Ecosystem

**R2Mote**:
The open hardware and firmware radio-control ecosystem for convention droids, comprising **R2Mote Lite**, **R2Mote Pro**, **R2Mote RX**, **R2MoteDroid**, and **R2Mote Web Flasher**.
_Avoid_: R2-Remote (legacy repository slug), ArtooMote (deprecated mobile prototype).

**R2Mote Lite**:
Portable transmitter bridge module (worn in a pocket or clipped to a belt, with optional gamepad mount) that captures inputs from an off-the-shelf controller under **Convention Lock** and relays them over the 2.4 GHz RF link to **R2Mote RX**, surfacing **Droid Telemetry** on an optional display or via **Controller Rumble** with zero onboard audio alarms.
_Avoid_: Dongle, Relay.

**R2Mote Pro**:
Future full custom handheld transmitter with integrated physical controls and display that speaks the same over-the-air RF protocol to **R2Mote RX** as **R2Mote Lite**.

**R2Mote RX**:
Universal droid-side receiver board that decodes RF commands from **R2Mote Lite** or **R2Mote Pro** onto droid buses (CAN in Tier 1, expanding to **R2Mote Framed UART**, SBUS, IBUS, CRSF Passthrough, and optional PWM in Tier 2), enforces **End-to-End Failsafe**, and returns **Droid Telemetry** to the operator.

**R2MoteDroid**:
Portable C++ client library for Arduino and PlatformIO droid brains (AVR Mega, ESP32, RP2040, ARM; delivered in Tier 2 following C2B5's Tier 1 native CAN integration) that consumes **R2Mote RX** frames over **R2Mote Framed UART** or CAN, offering both classic polling (`XBOXRECV` / `PS3BT` / SHADOW style) and declarative button/chord callbacks alongside **Droid Telemetry** and explicit **Controller Rumble** notification helpers.

**R2Mote App**:
Private mobile companion application dedicated exclusively to configuring and inspecting C2B5 over short-range Bluetooth, kept separate from the shared **R2Mote** hardware ecosystem.

**R2Mote Web Flasher**:
Bilingual (`FR` / `EN`) zero-backend browser portal combining the **R2Mote** project showcase and **Hardware Planner** with a dual-mode **Configure** workspace (**Wizard Mode** by default and **Advanced Mode**) for installing firmware, provisioning ExpressLRS v4 radio sub-modules, customizing runtime settings and **Controller Rumble**, testing live inputs, and (in Tier 2) editing **Droid Telemetry** lookup tables and multi-page **OSD Layout** screens.

## Concepts

**Hardware Planner**:
Interactive, non-blocking bill-of-materials advisor on the **R2Mote** showcase page that helps builders identify required and optional **Carrier Board** components for their gamepad and droid setup while optionally pre-filling **R2Mote Web Flasher** without restricting later changes.

**Wizard Mode**:
Default step-by-step guided workflow inside **R2Mote Web Flasher** that walks builders one action at a time through board selection, USB firmware installation, ExpressLRS sub-module provisioning, physical RF and gamepad binding, and live readiness verification.

**Advanced Mode**:
Expert multi-tab workspace inside **R2Mote Web Flasher** providing direct access to multi-offset flashing, custom radio binaries, full runtime parameter editing, and live protocol diagnostics.

**Droid Telemetry**:
Live health and activity state originating from the droid—battery levels, bus presence, RF link quality, active sound playback (whether a sound is playing and its identifier), active choreography/FX, and custom community values—sent back from **R2Mote RX** to **R2Mote Lite** or **R2Mote Pro**.

**OSD Layout**:
Screen widget arrangement rendered on the optional `I2C` or `SPI` display of **R2Mote Lite** or **R2Mote RX**—shipping with a deterministic built-in diagnostic layout in Tier 1 and expanding in Tier 2 to a user-defined multi-page tile-grid configuration (`display_layout.json`) edited via drag-and-drop in **R2Mote Web Flasher** (inspired by Betaflight OSD).

**R2Mote Framed UART**:
Clean bidirectional serial protocol between **R2Mote RX** and a droid brain that exposes pre-decoded controller axes, buttons, failsafe state, and **Droid Telemetry** while encapsulating all internal ExpressLRS/CRSF framing inside **R2Mote**.

**End-to-End Failsafe**:
Two-hop safety cutoff across **R2Mote Lite** and **R2Mote RX** (`< 250 ms`) that halts droid motion within milliseconds if either the operator's controller link or the RF link drops, preventing frozen last-stick runaways and requiring `200 ms` continuous neutral stick return before re-arming.

**Controller Rumble**:
Individually configurable haptic vibration signatures on the operator's gamepad—covering **R2Mote Lite** system and safety alerts (every category, including vital alerts, independently toggleable in **R2Mote Web Flasher**) and explicit droid-initiated notifications (`rx.notify(...)`), while keeping sound and FX state changes strictly visual on the display.

**Convention Lock**:
Single-controller wireless allowlist mode on **R2Mote Lite** (`uni_bt_allowlist`) that rejects stray controller MACs in crowded halls while keeping BLE/BT scanning active only when disconnected (so paired Xbox BLE and PlayStation controllers reconnect seamlessly, halting scan once connected), opening new-device pairing solely on a `3 s` physical `PAIR` hold while disarmed (with automatic wired override when a USB controller is plugged in).

**Maintenance Mode**:
Explicit button-triggered configuration and over-the-air update state on **R2Mote Lite** or **R2Mote RX** (`5 s` physical hold on `BIND / WIFI` while disarmed) that locks droid outputs in failsafe and performs a `< 300 ms` `RTC_NOINIT_ATTR` warm reboot into a dedicated Wi-Fi-only boot path (so Classic `ESP32` DRAM never loads Bluetooth and Wi-Fi simultaneously), with zero automatic convention Wi-Fi timers.

**Carrier Board**:
Stage 1 hand-solderable 2-layer PCB hosting off-the-shelf microcontroller, radio, power, and optional add-on modules on headers to validate convention performance prior to Stage 2 custom SMD JLCPCB PCBA manufacturing.
