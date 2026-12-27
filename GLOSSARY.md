# Glossary

## Ecosystem

**R2Mote**:
The open hardware and firmware radio-control ecosystem for convention droids, comprising **R2Mote Lite**, **R2Mote Pro**, **R2Mote RX**, and **R2Mote Web Flasher**.
_Avoid_: R2-Remote (legacy repository slug), ArtooMote (deprecated mobile prototype).

**R2Mote Lite**:
Portable transmitter bridge module (worn in a pocket or clipped onto a gamepad) that captures inputs from an off-the-shelf controller and relays them over the RF link to **R2Mote RX**, while surfacing **Droid Telemetry** on an optional display or via **Controller Rumble**.
_Avoid_: Dongle, Relay.

**R2Mote Pro**:
Future full custom handheld transmitter with integrated physical controls and display that speaks the same over-the-air RF protocol to **R2Mote RX** as **R2Mote Lite**.

**R2Mote RX**:
Universal droid-side receiver board that decodes RF commands from **R2Mote Lite** or **R2Mote Pro** onto droid buses (CAN, UART, SBUS, or optional PWM) and returns **Droid Telemetry** to the operator.

**R2Mote App**:
Private mobile companion application dedicated exclusively to configuring and inspecting C2B5 over short-range Bluetooth, kept separate from the shared **R2Mote** hardware ecosystem.

**R2Mote Web Flasher**:
Browser-based flashing and configuration portal allowing builders to install and customize **R2Mote Lite** and **R2Mote RX** firmware over USB or OTA.

## Concepts

**Droid Telemetry**:
Live health and activity state originating from the droid—battery levels, bus presence, RF link quality, active sound playback (whether a sound is playing and its identifier), and active choreography/FX—sent back from **R2Mote RX** to **R2Mote Lite** or **R2Mote Pro**.

**Controller Rumble**:
Haptic vibration patterns triggered on the operator's gamepad by **R2Mote Lite** to communicate critical **Droid Telemetry** or link alerts without looking away from the crowd.

**Carrier Board**:
Stage 1 hand-solderable PCB hosting off-the-shelf microcontroller, radio, and power modules on headers to validate convention performance prior to Stage 2 custom SMD PCBA manufacturing.
