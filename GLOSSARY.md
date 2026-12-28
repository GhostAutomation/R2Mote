# Glossary

## Ecosystem

**R2Mote**:
The open hardware and firmware radio-control ecosystem for convention droids, comprising **R2Mote Lite**, **R2Mote Pro**, **R2Mote RX**, **R2MoteDroid**, and **R2Mote Web Flasher**.
_Avoid_: R2-Remote (legacy repository slug), ArtooMote (deprecated mobile prototype).

**R2Mote Lite**:
Portable transmitter bridge module (worn in a pocket or clipped to a belt, with optional gamepad mount) that captures inputs from an off-the-shelf controller under **Convention Lock** and relays them over the RF link to **R2Mote RX**, surfacing **Droid Telemetry** on an optional display or via **Controller Rumble** with zero onboard audio alarms.
_Avoid_: Dongle, Relay.

**R2Mote Pro**:
Future full custom handheld transmitter with integrated physical controls and display that speaks the same over-the-air RF protocol to **R2Mote RX** as **R2Mote Lite**.

**R2Mote RX**:
Universal droid-side receiver board that decodes RF commands from **R2Mote Lite** or **R2Mote Pro** onto droid buses (CAN, **R2Mote Framed UART**, SBUS, IBUS, or optional PWM), enforces **End-to-End Failsafe**, and returns **Droid Telemetry** to the operator.

**R2MoteDroid**:
Portable C++ client library for Arduino and PlatformIO droid brains (AVR Mega, ESP32, ARM) that consumes **R2Mote RX** frames over **R2Mote Framed UART** or CAN, offering both classic polling (`XBOXRECV` / `PS3BT` / SHADOW style) and declarative button/chord callbacks alongside **Droid Telemetry** and explicit **Controller Rumble** notification helpers.

**R2Mote App**:
Private mobile companion application dedicated exclusively to configuring and inspecting C2B5 over short-range Bluetooth, kept separate from the shared **R2Mote** hardware ecosystem.

**R2Mote Web Flasher**:
Zero-backend browser portal allowing builders to install **R2Mote Lite** and **R2Mote RX** firmware over USB, provision attached radio sub-modules (via guided presets or custom binary upload), customize runtime settings, per-category **Controller Rumble** toggles, **Droid Telemetry** lookup tables, and multi-page **OSD Layout** screens, or test live inputs over USB and **Maintenance Mode** Wi-Fi.

## Concepts

**Droid Telemetry**:
Live health and activity state originating from the droid—battery levels, bus presence, RF link quality, active sound playback (whether a sound is playing and its identifier), active choreography/FX, and custom community values—sent back from **R2Mote RX** to **R2Mote Lite** or **R2Mote Pro**.

**OSD Layout**:
User-defined multi-page screen configuration created via drag-and-drop in **R2Mote Web Flasher** (inspired by Betaflight OSD) that places **Droid Telemetry** and link widgets onto the optional display of **R2Mote Lite** or **R2Mote RX**.

**R2Mote Framed UART**:
Clean bidirectional serial protocol between **R2Mote RX** and a droid brain that exposes pre-decoded controller axes, buttons, failsafe state, and **Droid Telemetry** while encapsulating all internal ExpressLRS/CRSF framing inside **R2Mote**.

**End-to-End Failsafe**:
Two-hop safety cutoff across **R2Mote Lite** and **R2Mote RX** that halts droid motion within milliseconds if either the operator's controller link or the RF link drops, preventing frozen last-stick runaways and requiring neutral stick return before re-arming.

**Controller Rumble**:
Individually configurable haptic vibration signatures on the operator's gamepad—covering **R2Mote Lite** system and safety alerts (every category, including vital alerts, independently toggleable in **R2Mote Web Flasher**) and explicit droid-initiated notifications via **R2MoteDroid**, while keeping sound and FX state changes strictly visual on the display.

**Convention Lock**:
Single-controller wireless allowlist mode on **R2Mote Lite** that rejects stray controller connections while driving in a crowded hall, opening pairing only on explicit physical button action while disarmed (with automatic wired override when a USB controller is plugged in).

**Maintenance Mode**:
Explicit button-triggered configuration and over-the-air update state on **R2Mote Lite** or **R2Mote RX** (`5 s` physical hold while disarmed) that locks droid outputs in failsafe, suspends active driving links, and opens a local Wi-Fi portal with zero automatic convention Wi-Fi timers.

**Carrier Board**:
Stage 1 hand-solderable PCB hosting off-the-shelf microcontroller, radio, and optional add-on modules on headers to validate convention performance prior to Stage 2 custom SMD PCBA manufacturing.
