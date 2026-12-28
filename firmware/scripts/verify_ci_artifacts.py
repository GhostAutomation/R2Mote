#!/usr/bin/env python3
"""Post-build CI verification for R2Mote Tier 1 Firmware (Issues #13 & #14).

Verifies across all 4 PlatformIO ESP-IDF targets (lite-4mb, lite-8mb, rx-4mb, rx-8mb):
  1. Generated sdkconfig.<env> enforces CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y,
     CONFIG_UART_ISR_IN_IRAM=y, Dual-Mode BTDM + Bluepad32 (MAX_DEVICES=1, MODEM_SLEEP=n,
     USB_CONSOLE=n, BLE_SERVICE=n) on Lite, and complete Bluetooth omission on RX.
  2. bootloader.bin, partitions.bin, and firmware.bin exist and fit strictly inside
     each target's dual-OTA slot limit (< 1,966,080 B on 4MB; < 3,342,336 B on 8MB).
  3. 0xBEEFCAFE + exact role sentinel ("R2MOTE_LITE" / "R2MOTE_RX") is present at
     fixed offset 0x120 inside firmware.bin (not stripped by --gc-sections).
  4. xtensa-esp32-elf-nm confirms rx-4mb/firmware.elf and rx-8mb/firmware.elf link
     ZERO Bluetooth or Bluepad32 symbols (btdm_, esp_bt_, btstack_, uni_, hids_host_,
     battery_service_client_).
"""

from __future__ import annotations

import glob
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

SENTINEL_OFFSET = 0x120
SENTINEL_SIZE = 64
SENTINEL_MAGIC = 0xBEEFCAFE
ESP_IMAGE_MAGIC = 0xE9
ESP_APP_DESC_MAGIC = 0xABCD5432

MAX_SIZE_4MB = 1_966_080  # 0x1E0000 (1,920 KB min_spiffs_4mb.csv slot)
MAX_SIZE_8MB = 3_342_336  # 0x330000 (3,264 KB default_8mb.csv slot)

TARGETS = [
    ("lite-4mb", "R2MOTE_LITE", 4, MAX_SIZE_4MB, True),
    ("lite-8mb", "R2MOTE_LITE", 8, MAX_SIZE_8MB, True),
    ("rx-4mb",   "R2MOTE_RX",   4, MAX_SIZE_4MB, False),
    ("rx-8mb",   "R2MOTE_RX",   8, MAX_SIZE_8MB, False),
]

FORBIDDEN_RX_SYMBOL_PREFIXES = (
    "btdm_",
    "esp_bt_",
    "esp_ble_",
    "esp_bredr_",
    "btstack_",
    "uni_",
    "hids_host_",
    "battery_service_client_",
)


def find_xtensa_nm() -> str:
    nm_in_path = shutil.which("xtensa-esp32-elf-nm")
    if nm_in_path:
        return nm_in_path
    pio_home = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
    matches = sorted(glob.glob(str(pio_home / "packages" / "toolchain-xtensa-esp*" / "bin" / "xtensa-esp32-elf-nm*")))
    if matches:
        return matches[0]
    raise RuntimeError("Could not locate xtensa-esp32-elf-nm in PATH or ~/.platformio/packages")


def verify_sdkconfig(fw_dir: Path, env_name: str, expect_bt: bool) -> None:
    sdk_path = fw_dir / f"sdkconfig.{env_name}"
    if not sdk_path.is_file():
        raise AssertionError(f"[{env_name}] Missing generated {sdk_path}")
    text = sdk_path.read_text(encoding="utf-8", errors="replace")

    required_lines = [
        "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y",
        "CONFIG_UART_ISR_IN_IRAM=y",
    ]
    if expect_bt:
        required_lines.extend([
            "CONFIG_BT_ENABLED=y",
            "CONFIG_BTDM_CTRL_MODE_BTDM=y",
            "# CONFIG_BTDM_CTRL_MODEM_SLEEP is not set",
            "CONFIG_BLUEPAD32_PLATFORM_CUSTOM=y",
            "CONFIG_BLUEPAD32_MAX_DEVICES=1",
            "# CONFIG_BLUEPAD32_USB_CONSOLE_ENABLE is not set",
            "# CONFIG_BLUEPAD32_BLE_SERVICE_ENABLED is not set",
        ])
    else:
        required_lines.append("# CONFIG_BT_ENABLED is not set")

    for req in required_lines:
        if req not in text:
            raise AssertionError(f"[{env_name}] Expected '{req}' in {sdk_path.name}")


def verify_sentinel_in_bin(bin_path: Path, env_name: str, expected_role: str, expected_flash_mb: int) -> str:
    data = bin_path.read_bytes()
    if len(data) < SENTINEL_OFFSET + SENTINEL_SIZE:
        raise AssertionError(f"[{env_name}] firmware.bin too small ({len(data)} B)")

    if data[0] != ESP_IMAGE_MAGIC:
        raise AssertionError(f"[{env_name}] Bad ESP image magic at 0x000: 0x{data[0]:02X}")

    (app_desc_magic,) = struct.unpack_from("<I", data, 0x20)
    if app_desc_magic != ESP_APP_DESC_MAGIC:
        raise AssertionError(
            f"[{env_name}] Bad esp_app_desc magic at 0x020: 0x{app_desc_magic:08X}"
        )

    magic, ver, hdr_size, role_raw, fw_ver_raw, flash_mb, flags = struct.unpack_from(
        "<IHH16s16sBB", data, SENTINEL_OFFSET
    )
    if magic != SENTINEL_MAGIC:
        raise AssertionError(
            f"[{env_name}] Missing 0xBEEFCAFE sentinel at 0x{SENTINEL_OFFSET:X}: got 0x{magic:08X}"
        )
    if ver != 1 or hdr_size != SENTINEL_SIZE:
        raise AssertionError(
            f"[{env_name}] Unexpected sentinel header ver={ver}, size={hdr_size}"
        )

    role_str = role_raw.split(b"\x00", 1)[0].decode("ascii", errors="replace")
    fw_ver_str = fw_ver_raw.split(b"\x00", 1)[0].decode("ascii", errors="replace")

    if role_str != expected_role:
        raise AssertionError(
            f"[{env_name}] Sentinel role mismatch at 0x128: expected '{expected_role}', got '{role_str}'"
        )
    if flash_mb != expected_flash_mb:
        raise AssertionError(
            f"[{env_name}] Sentinel flash_mb mismatch: expected {expected_flash_mb}, got {flash_mb}"
        )
    _ = flags
    return fw_ver_str


def verify_zero_bt_symbols(nm_bin: str, elf_path: Path, env_name: str) -> int:
    proc = subprocess.run(
        [nm_bin, "--defined-only", str(elf_path)],
        check=True,
        capture_output=True,
        text=True,
    )
    leaked: list[str] = []
    total_syms = 0
    for line in proc.stdout.splitlines():
        parts = line.strip().split()
        if not parts:
            continue
        total_syms += 1
        sym = parts[-1]
        if sym.startswith(FORBIDDEN_RX_SYMBOL_PREFIXES):
            leaked.append(sym)

    if leaked:
        preview = ", ".join(leaked[:15])
        raise AssertionError(
            f"[{env_name}] Found {len(leaked)} forbidden Bluetooth/Bluepad32 symbols in RX ELF: {preview}"
        )
    return total_syms


def main() -> int:
    fw_dir = Path(__file__).resolve().parent.parent
    build_root = fw_dir / ".pio" / "build"
    stage_root = fw_dir / ".pio" / "release_artifacts"
    if stage_root.exists():
        shutil.rmtree(stage_root)
    stage_root.mkdir(parents=True, exist_ok=True)

    nm_bin = find_xtensa_nm()
    print(f"Using nm binary: {nm_bin}")

    summary_rows: list[str] = [
        "### R2Mote Firmware Build & Verification Summary",
        "",
        "| Target | Role Sentinel (`0x120`) | `bootloader.bin` | `partitions.bin` | `firmware.bin` | Slot Limit | Usage | BT Symbols |",
        "| :--- | :--- | ---: | ---: | ---: | ---: | ---: | :--- |",
    ]

    for env_name, expected_role, flash_mb, slot_limit, expect_bt in TARGETS:
        verify_sdkconfig(fw_dir, env_name, expect_bt)

        env_dir = build_root / env_name
        bootloader_bin = env_dir / "bootloader.bin"
        partitions_bin = env_dir / "partitions.bin"
        firmware_bin = env_dir / "firmware.bin"
        firmware_elf = env_dir / "firmware.elf"

        for p in (bootloader_bin, partitions_bin, firmware_bin, firmware_elf):
            if not p.is_file():
                raise AssertionError(f"[{env_name}] Missing build artifact: {p}")

        fw_size = firmware_bin.stat().st_size
        bl_size = bootloader_bin.stat().st_size
        pt_size = partitions_bin.stat().st_size

        if fw_size >= slot_limit:
            raise AssertionError(
                f"[{env_name}] firmware.bin ({fw_size:,} B) exceeds slot limit ({slot_limit:,} B)!"
            )

        fw_ver = verify_sentinel_in_bin(firmware_bin, env_name, expected_role, flash_mb)

        if not expect_bt:
            total_syms = verify_zero_bt_symbols(nm_bin, firmware_elf, env_name)
            bt_note = f"0 BT/Bluepad32 syms ({total_syms:,} total checked)"
        else:
            bt_note = "BTDM + Bluepad32 (MAX_DEVICES=1)"

        pct = (fw_size * 100.0) / slot_limit
        print(
            f"[OK] {env_name:10s} | sentinel=0xBEEFCAFE:{expected_role} v{fw_ver} "
            f"| bootloader={bl_size:,} B | firmware={fw_size:,} / {slot_limit:,} B ({pct:.1f}%) | {bt_note}"
        )

        summary_rows.append(
            f"| `{env_name}` | `0xBEEFCAFE` / `{expected_role}` (`v{fw_ver}`) "
            f"| `{bl_size:,} B` | `{pt_size:,} B` | **`{fw_size:,} B`** "
            f"| `{slot_limit:,} B` | `{pct:.1f}%` | {bt_note} |"
        )

        out_dir = stage_root / env_name
        out_dir.mkdir(parents=True, exist_ok=True)
        shutil.copy2(bootloader_bin, out_dir / "bootloader.bin")
        shutil.copy2(partitions_bin, out_dir / "partitions.bin")
        shutil.copy2(firmware_bin, out_dir / "firmware.bin")

    step_summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if step_summary:
        with open(step_summary, "a", encoding="utf-8") as fh:
            fh.write("\n".join(summary_rows) + "\n")

    print("\nAll 4 ESP32 targets passed size, sentinel, sdkconfig, and Bluetooth/Bluepad32 symbol checks!")
    return 0


if __name__ == "__main__":
    sys.exit(main())
