#!/usr/bin/env python3
"""Deterministic Bluepad32 + BTstack vendor fetcher and source patcher for R2Mote Lite.

Implements Issue #14 & ADR 0002:
  1. Clones/fetches pinned upstream revisions of `ricardoquesada/bluepad32` and
     `bluekitchen/btstack` into `firmware/components/vendor/` (strictly isolated to
     `lite-4mb` and `lite-8mb` via `firmware/CMakeLists.txt` so `rx-*` links 0 BT symbols).
  2. Applies mandatory idempotent source-level patches cleanly:
     a. BLE GATT Battery Service (`0x180F` / `0x2A19`) client + tight low-latency
        BLE connection parameters (`conn_interval_min = 6` [7.5 ms],
        `conn_interval_max = 9` [11.25 ms], `latency = 0`,
        `supervision_timeout = 20` [200 ms]) in `uni_bt_le.c` and `btstack_config.h`.
     b. Legacy `BR/EDR` & `BLE` Xbox One/Series battery retention across per-frame
        `uni_hid_parser_xboxone_init_report()` resets in `uni_hid_parser_xboxone.c`.
     c. Upstream Bluepad32 L2CAP incoming GAP security compatibility fix in `l2cap.c`.
  3. Provides `--self-test` to verify deterministic patching and idempotency offline
     against representative upstream `uni_bt_le.c`, `btstack_config.h`, and
     `uni_hid_parser_xboxone.c` sources without network access.
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

BLUEPAD32_REPO_URL = "https://github.com/ricardoquesada/bluepad32.git"
BLUEPAD32_COMMIT = "d49ff7afb30ea29317d913b1fdea4434515cfe6e"

BTSTACK_REPO_URL = "https://github.com/bluekitchen/btstack.git"
BTSTACK_COMMIT = "9edb5d82ea6ec4466a393415d65030929330acdf"

PATCH_MARKER = "R2MOTE_BLUEPAD32_PATCH_V1"


def patch_btstack_config_text(src: str) -> str:
    """Enables GATT client pairing & static Battery Service Client pool in btstack_config.h."""
    if PATCH_MARKER in src:
        return src

    anchor = "#define ENABLE_LE_CENTRAL"
    if anchor not in src:
        raise RuntimeError("btstack_config.h patch anchor '#define ENABLE_LE_CENTRAL' not found")

    injection = (
        "#define ENABLE_LE_CENTRAL\n"
        f"// {PATCH_MARKER}: BLE GATT Battery Service (0x180F/0x2A19) client support\n"
        "#ifndef ENABLE_GATT_CLIENT_PAIRING\n"
        "#define ENABLE_GATT_CLIENT_PAIRING\n"
        "#endif\n"
        "#ifndef MAX_NR_BATTERY_SERVICE_CLIENTS\n"
        "#define MAX_NR_BATTERY_SERVICE_CLIENTS 2\n"
        "#endif"
    )
    return src.replace(anchor, injection, 1)


UNI_BT_LE_HELPERS_BLOCK = f"""// {PATCH_MARKER}: BLE GATT Battery Service (0x180F / 0x2A19) client & 200 ms supervision timeout
#define R2MOTE_BLE_CONN_INTERVAL_MIN   6u     // 6 * 1.25 ms = 7.5 ms
#define R2MOTE_BLE_CONN_INTERVAL_MAX   9u     // 9 * 1.25 ms = 11.25 ms
#define R2MOTE_BLE_CONN_LATENCY        0u
#define R2MOTE_BLE_SUPERVISION_TO_10MS 20u    // 20 * 10 ms = 200 ms (< 250 ms Hop-1 failsafe)
#define R2MOTE_BLE_BAS_POLL_MS         30000u

#ifndef GATT_EVENT_BATTERY_VALUE
#define GATT_EVENT_BATTERY_VALUE GATTSERVICE_SUBEVENT_BATTERY_SERVICE_LEVEL
#endif

typedef struct {{
    hci_con_handle_t con_handle;
    uint16_t bas_cid;
}} r2mote_ble_bas_slot_t;

static r2mote_ble_bas_slot_t s_r2mote_bas_slots[CONFIG_BLUEPAD32_MAX_DEVICES];

static uint8_t r2mote_scale_ble_battery_to_bp32(uint8_t pct) {{
    if (pct > 100u) {{
        pct = 100u;
    }}
    return (uint8_t)(((uint16_t)pct * 254u + 50u) / 100u);
}}

static void r2mote_bas_reset_slots(void) {{
    for (int i = 0; i < CONFIG_BLUEPAD32_MAX_DEVICES; i++) {{
        s_r2mote_bas_slots[i].con_handle = UNI_BT_CONN_HANDLE_INVALID;
        s_r2mote_bas_slots[i].bas_cid = 0xffffu;
    }}
}}

static void r2mote_bas_cleanup_handle(hci_con_handle_t con_handle) {{
    if (con_handle == UNI_BT_CONN_HANDLE_INVALID) {{
        return;
    }}
    for (int i = 0; i < CONFIG_BLUEPAD32_MAX_DEVICES; i++) {{
        if (s_r2mote_bas_slots[i].con_handle == con_handle) {{
            if (s_r2mote_bas_slots[i].bas_cid != 0xffffu) {{
                (void)battery_service_client_disconnect(s_r2mote_bas_slots[i].bas_cid);
            }}
            s_r2mote_bas_slots[i].con_handle = UNI_BT_CONN_HANDLE_INVALID;
            s_r2mote_bas_slots[i].bas_cid = 0xffffu;
        }}
    }}
}}

static hci_con_handle_t r2mote_bas_find_handle(uint16_t bas_cid) {{
    for (int i = 0; i < CONFIG_BLUEPAD32_MAX_DEVICES; i++) {{
        if (s_r2mote_bas_slots[i].bas_cid == bas_cid) {{
            return s_r2mote_bas_slots[i].con_handle;
        }}
    }}
    return UNI_BT_CONN_HANDLE_INVALID;
}}

static void uni_battery_service_packet_handler(uint8_t packet_type,
                                               uint16_t channel,
                                               uint8_t* packet,
                                               uint16_t size) {{
    ARG_UNUSED(channel);
    ARG_UNUSED(size);

    if (packet_type != HCI_EVENT_PACKET && packet_type != HCI_EVENT_GATTSERVICE_META) {{
        return;
    }}
    if (hci_event_packet_get_type(packet) != HCI_EVENT_GATTSERVICE_META) {{
        return;
    }}

    switch (hci_event_gattservice_meta_get_subevent_code(packet)) {{
        case GATTSERVICE_SUBEVENT_BATTERY_SERVICE_CONNECTED: {{
            uint16_t bas_cid = gattservice_subevent_battery_service_connected_get_bas_cid(packet);
            uint8_t status = gattservice_subevent_battery_service_connected_get_status(packet);
            uint8_t instances = gattservice_subevent_battery_service_connected_get_num_instances(packet);
            if (status == ERROR_CODE_SUCCESS && instances > 0u) {{
                // Trigger immediate 0x2A19 read so battery_pct is populated right after connect
                // without waiting for the first 1% discharge notification.
                (void)battery_service_client_read_battery_level(bas_cid, 0u);
            }} else {{
                hci_con_handle_t h = r2mote_bas_find_handle(bas_cid);
                if (h != UNI_BT_CONN_HANDLE_INVALID) {{
                    for (int i = 0; i < CONFIG_BLUEPAD32_MAX_DEVICES; i++) {{
                        if (s_r2mote_bas_slots[i].bas_cid == bas_cid) {{
                            s_r2mote_bas_slots[i].con_handle = UNI_BT_CONN_HANDLE_INVALID;
                            s_r2mote_bas_slots[i].bas_cid = 0xffffu;
                        }}
                    }}
                }}
            }}
            break;
        }}

        case GATT_EVENT_BATTERY_VALUE: {{
            uint16_t bas_cid = gattservice_subevent_battery_service_level_get_bas_cid(packet);
            uint8_t att_status = gattservice_subevent_battery_service_level_get_att_status(packet);
            uint8_t level_pct = gattservice_subevent_battery_service_level_get_level(packet);
            if (att_status == ATT_ERROR_SUCCESS) {{
                hci_con_handle_t h = r2mote_bas_find_handle(bas_cid);
                uni_hid_device_t* dev = uni_hid_device_get_instance_for_connection_handle(h);
                if (dev != NULL) {{
                    dev->controller.battery = r2mote_scale_ble_battery_to_bp32(level_pct);
                    logi("BLE Battery Service (0x180F): %u%% -> raw=%u\\n",
                         (unsigned)level_pct, (unsigned)dev->controller.battery);
                }}
            }}
            break;
        }}

        default:
            break;
    }}
}}

static void r2mote_bas_connect_for_device(uni_hid_device_t* device) {{
    if (device == NULL || device->conn.handle == UNI_BT_CONN_HANDLE_INVALID) {{
        return;
    }}
    if (device->controller.battery == 0u) {{
        device->controller.battery = 255u;  // 255 = unknown until first 0x180F report
    }}
    r2mote_bas_cleanup_handle(device->conn.handle);

    int free_slot = -1;
    for (int i = 0; i < CONFIG_BLUEPAD32_MAX_DEVICES; i++) {{
        if (s_r2mote_bas_slots[i].con_handle == UNI_BT_CONN_HANDLE_INVALID) {{
            free_slot = i;
            break;
        }}
    }}
    if (free_slot < 0) {{
        return;
    }}

    uint16_t bas_cid = 0xffffu;
    uint8_t status = battery_service_client_connect(
        device->conn.handle, uni_battery_service_packet_handler, R2MOTE_BLE_BAS_POLL_MS, &bas_cid);
    if (status == ERROR_CODE_SUCCESS) {{
        s_r2mote_bas_slots[free_slot].con_handle = device->conn.handle;
        s_r2mote_bas_slots[free_slot].bas_cid = bas_cid;
        logi("Connected BLE Battery Service client (0x180F), bas_cid=%u\\n", (unsigned)bas_cid);
    }} else {{
        logi("BLE Battery Service client skipped/unavailable, status=0x%02x\\n", status);
    }}
}}
"""


def patch_uni_bt_le_text(src: str) -> str:
    """Patches Bluepad32 uni_bt_le.c with GATT 0x180F BAS client & 200 ms BLE supervision timeout."""
    if PATCH_MARKER in src:
        return src

    # 1. Include battery_service_client.h
    inc_anchor = "#include <btstack_config.h>"
    if inc_anchor not in src:
        raise RuntimeError("uni_bt_le.c missing '#include <btstack_config.h>'")
    src = src.replace(
        inc_anchor,
        inc_anchor + '\n#include "ble/gatt-service/battery_service_client.h"',
        1,
    )

    # 2. Insert BAS slot helpers after sm_event_callback_registration
    reg_anchor = "static btstack_packet_callback_registration_t sm_event_callback_registration;"
    if reg_anchor not in src:
        raise RuntimeError("uni_bt_le.c missing sm_event_callback_registration")
    src = src.replace(reg_anchor, reg_anchor + "\n\n" + UNI_BT_LE_HELPERS_BLOCK, 1)

    # 3. Clean up BAS client inside hog_disconnect()
    disc_anchor = "    device = uni_hid_device_get_instance_for_connection_handle(con_handle);"
    if disc_anchor not in src:
        raise RuntimeError("uni_bt_le.c missing hog_disconnect device lookup")
    src = src.replace(
        disc_anchor,
        "    r2mote_bas_cleanup_handle(con_handle);\n" + disc_anchor,
        1,
    )

    # 4. Connect BAS client & enforce tight BLE conn params once HIDS connects
    hids_ready_anchor = "                    uni_hid_device_guess_controller_type_from_pid_vid(device);"
    if hids_ready_anchor not in src:
        raise RuntimeError("uni_bt_le.c missing GATTSERVICE_SUBEVENT_HID_SERVICE_CONNECTED ready anchor")
    hids_hook = (
        "                    r2mote_bas_connect_for_device(device);\n"
        "                    gap_update_connection_parameters(\n"
        "                        device->conn.handle,\n"
        "                        R2MOTE_BLE_CONN_INTERVAL_MIN,\n"
        "                        R2MOTE_BLE_CONN_INTERVAL_MAX,\n"
        "                        R2MOTE_BLE_CONN_LATENCY,\n"
        "                        R2MOTE_BLE_SUPERVISION_TO_10MS);\n"
        + hids_ready_anchor
    )
    src = src.replace(hids_ready_anchor, hids_hook, 1)

    # 5. Request tight BLE conn params at LE_CONNECTION_COMPLETE
    le_conn_anchor = "            uni_hid_device_set_connection_handle(device, con_handle);"
    if le_conn_anchor not in src:
        raise RuntimeError("uni_bt_le.c missing uni_hid_device_set_connection_handle anchor")
    src = src.replace(
        le_conn_anchor,
        le_conn_anchor
        + "\n            gap_update_connection_parameters(con_handle, R2MOTE_BLE_CONN_INTERVAL_MIN, "
        "R2MOTE_BLE_CONN_INTERVAL_MAX, R2MOTE_BLE_CONN_LATENCY, R2MOTE_BLE_SUPERVISION_TO_10MS);",
        1,
    )

    # 6. Clean up BAS client on HCI disconnection complete
    hci_disc_anchor = "    just_works_fallback_con_handle = UNI_BT_CONN_HANDLE_INVALID;"
    if hci_disc_anchor in src:
        src = src.replace(
            hci_disc_anchor,
            "    r2mote_bas_cleanup_handle(hci_event_disconnection_complete_get_connection_handle(packet));\n"
            + hci_disc_anchor,
            1,
        )

    # 7. Initialize battery_service_client_init() + tight 200 ms supervision timeout in uni_bt_le_setup()
    setup_anchor = "    device_information_service_client_init();"
    if setup_anchor not in src:
        raise RuntimeError("uni_bt_le.c missing device_information_service_client_init()")
    setup_injection = (
        setup_anchor
        + "\n    r2mote_bas_reset_slots();"
        + "\n    battery_service_client_init();"
        + "\n    gap_set_connection_parameters(48, 48, R2MOTE_BLE_CONN_INTERVAL_MIN, R2MOTE_BLE_CONN_INTERVAL_MAX,"
        + "\n                                  R2MOTE_BLE_CONN_LATENCY, R2MOTE_BLE_SUPERVISION_TO_10MS, 12, 18);"
        + "\n    {"
        + "\n        le_connection_parameter_range_t r2mote_range = {"
        + "\n            .le_conn_interval_min = R2MOTE_BLE_CONN_INTERVAL_MIN,"
        + "\n            .le_conn_interval_max = R2MOTE_BLE_CONN_INTERVAL_MAX,"
        + "\n            .le_conn_latency_min = R2MOTE_BLE_CONN_LATENCY,"
        + "\n            .le_conn_latency_max = R2MOTE_BLE_CONN_LATENCY,"
        + "\n            .le_supervision_timeout_min = 10u,"
        + "\n            .le_supervision_timeout_max = R2MOTE_BLE_SUPERVISION_TO_10MS,"
        + "\n        };"
        + "\n        gap_set_connection_parameter_range(&r2mote_range);"
        + "\n    }"
    )
    src = src.replace(setup_anchor, setup_injection, 1)
    return src


def patch_xboxone_parser_text(src: str) -> str:
    """Patches uni_hid_parser_xboxone.c to retain asynchronous BR/EDR & BLE battery reports."""
    if PATCH_MARKER in src:
        return src

    # 1. Extend xboxone_instance_t with cached_battery & has_battery
    inst_old = (
        "typedef struct xboxone_instance_s {\n"
        "    enum xboxone_firmware version;\n"
        "} xboxone_instance_t;"
    )
    if inst_old not in src:
        raise RuntimeError("uni_hid_parser_xboxone.c missing xboxone_instance_t definition")
    inst_new = (
        f"// {PATCH_MARKER}: Retain asynchronous 0x03/0x04 BR/EDR and 0x180F BLE battery level\n"
        "typedef struct xboxone_instance_s {\n"
        "    enum xboxone_firmware version;\n"
        "    uint8_t cached_battery;\n"
        "    bool has_battery;\n"
        "} xboxone_instance_t;"
    )
    src = src.replace(inst_old, inst_new, 1)

    # 2. Add helper right after get_xboxone_instance
    getter_old = (
        "static xboxone_instance_t* get_xboxone_instance(uni_hid_device_t* d) {\n"
        "    return (xboxone_instance_t*)&d->parser_data[0];\n"
        "}"
    )
    if getter_old not in src:
        raise RuntimeError("uni_hid_parser_xboxone.c missing get_xboxone_instance()")
    getter_new = (
        getter_old
        + "\n\n"
        "static void r2mote_xboxone_record_battery(uni_hid_device_t* d, int32_t value) {\n"
        "    xboxone_instance_t* ins = get_xboxone_instance(d);\n"
        "    uint8_t scaled = 255u;\n"
        "    if ((value & 0xF0) == 0x80) {\n"
        "        // Xbox One BR/EDR battery status bitfield (bit7=online, bits[3:2]=mode, bits[1:0]=bars)\n"
        "        uint8_t mode = (uint8_t)((value >> 2) & 0x03);\n"
        "        uint8_t bars = (uint8_t)(value & 0x03);\n"
        "        if (mode == 0u) {\n"
        "            scaled = 254u;\n"
        "        } else {\n"
        "            static const uint8_t kBarMap[4] = {13u, 84u, 168u, 254u};\n"
        "            scaled = kBarMap[bars];\n"
        "        }\n"
        "    } else if (value >= 0 && value <= 254) {\n"
        "        scaled = (uint8_t)value;\n"
        "    }\n"
        "    if (scaled != 255u) {\n"
        "        ins->cached_battery = scaled;\n"
        "        ins->has_battery = true;\n"
        "        d->controller.battery = scaled;\n"
        "    }\n"
        "}"
    )
    src = src.replace(getter_old, getter_new, 1)

    # 3. Route HID_USAGE_BATTERY_STRENGTH in both v3.1 and v4/v5 parsers through r2mote_xboxone_record_battery
    bat_case_old = (
        "                case HID_USAGE_BATTERY_STRENGTH:\n"
        "                    ctl->battery = value;\n"
        "                    break;"
    )
    if src.count(bat_case_old) < 1:
        raise RuntimeError("uni_hid_parser_xboxone.c missing HID_USAGE_BATTERY_STRENGTH case")
    bat_case_new = (
        "                case HID_USAGE_BATTERY_STRENGTH:\n"
        "                    r2mote_xboxone_record_battery(d, value);\n"
        "                    break;"
    )
    src = src.replace(bat_case_old, bat_case_new)

    # 4. Initialize unknown battery sentinel (255) in setup()
    setup_old = (
        "void uni_hid_parser_xboxone_setup(uni_hid_device_t* d) {\n"
        "    xboxone_instance_t* ins = get_xboxone_instance(d);\n"
        "    memset(ins, 0, sizeof(*ins));"
    )
    if setup_old in src:
        setup_new = (
            setup_old
            + "\n    ins->cached_battery = 255u;\n"
            + "    ins->has_battery = false;\n"
            + "    if (d->controller.battery == 0u) {\n"
            + "        d->controller.battery = 255u;\n"
            + "    }"
        )
        src = src.replace(setup_old, setup_new, 1)

    # 5. Preserve ctl->battery across uni_hid_parser_xboxone_init_report()
    init_rep_old = (
        "void uni_hid_parser_xboxone_init_report(uni_hid_device_t* d) {\n"
        "    // Reset old state. Each report contains a full-state.\n"
        "    uni_controller_t* ctl = &d->controller;\n"
        "    memset(ctl, 0, sizeof(*ctl));\n"
        "\n"
        "    ctl->klass = UNI_CONTROLLER_CLASS_GAMEPAD;\n"
        "}"
    )
    if init_rep_old not in src:
        raise RuntimeError("uni_hid_parser_xboxone.c missing uni_hid_parser_xboxone_init_report()")
    init_rep_new = (
        "void uni_hid_parser_xboxone_init_report(uni_hid_device_t* d) {\n"
        "    // Reset old state while preserving asynchronous BR/EDR 0x03/0x04 & BLE 0x180F battery.\n"
        "    xboxone_instance_t* ins = get_xboxone_instance(d);\n"
        "    uni_controller_t* ctl = &d->controller;\n"
        "    uint8_t prev_battery = ctl->battery;\n"
        "    if (prev_battery == 0u) {\n"
        "        prev_battery = ins->has_battery ? ins->cached_battery : 255u;\n"
        "    }\n"
        "    memset(ctl, 0, sizeof(*ctl));\n"
        "    ctl->battery = prev_battery;\n"
        "\n"
        "    ctl->klass = UNI_CONTROLLER_CLASS_GAMEPAD;\n"
        "}"
    )
    src = src.replace(init_rep_old, init_rep_new, 1)
    return src


def patch_btstack_l2cap_text(src: str) -> str:
    """Applies upstream Bluepad32's incoming L2CAP security fix if present."""
    if PATCH_MARKER in src or "if (security_sufficient || true)" in src:
        return src
    target = (
        "        // incoming: assert security requirements\n"
        "        channel->state = L2CAP_STATE_WAIT_INCOMING_SECURITY_LEVEL_UPDATE;\n"
        "        if (security_sufficient){"
    )
    if target not in src:
        return src
    replacement = (
        f"        // {PATCH_MARKER}: Bluepad32 incoming L2CAP GAP compatibility\n"
        "        channel->state = L2CAP_STATE_WAIT_INCOMING_SECURITY_LEVEL_UPDATE;\n"
        "        if (security_sufficient || true){"
    )
    return src.replace(target, replacement, 1)




def patch_bluepad32_idf_manifest_text(src: str) -> str:
    """Relaxes bluepad32 idf_component.yml >=5.5.0 floor to >=5.1.0 for PlatformIO ESP-IDF 5.3."""
    if PATCH_MARKER in src:
        return src
    return (
        f"# {PATCH_MARKER}: Compatible with PlatformIO espressif32@6.9.0 (ESP-IDF 5.3.x)\n"
        + src.replace('version: ">=5.5.0"', 'version: ">=5.1.0"')
    )


def patch_cmd_system_common_text(src: str) -> str:
    """Omits ESP-IDF 5.4+/5.5+ CHIP_ESP32C5/P4 enum cases so cmd_system_common.c compiles on IDF 5.3."""
    if PATCH_MARKER in src:
        return src
    for chip_case in (
        '        case CHIP_ESP32P4:\n            model = "ESP32-P4";\n            break;\n',
        '        case CHIP_ESP32C5:\n            model = "ESP32-C5";\n            break;\n',
    ):
        src = src.replace(chip_case, "")
    return f"// {PATCH_MARKER}: ESP-IDF 5.3 chip_info compatibility\n" + src


def patch_btstack_kconfig_text(src: str) -> str:
    """Replaces 'visible if' inside config BTSTACK_INTERNAL_BT with 'depends on' for ESP-IDF 5.3 kconfiglib."""
    if PATCH_MARKER in src:
        return src
    return (
        f"# {PATCH_MARKER}: ESP-IDF 5.3 kconfiglib compatibility (config uses 'depends on', not menu-only 'visible if')\n"
        + src.replace("    visible if BT_CONTROLLER_ONLY", "    depends on BT_CONTROLLER_ONLY")
    )


def apply_patches_to_trees(bp32_dir: Path, btstack_dir: Path) -> None:
    btstack_cfg = btstack_dir / "port" / "esp32" / "components" / "btstack_config" / "include" / "btstack_config.h"
    btstack_kconfig = btstack_dir / "port" / "esp32" / "components" / "btstack" / "Kconfig"
    uni_bt_le = bp32_dir / "src" / "components" / "bluepad32" / "bt" / "uni_bt_le.c"
    xboxone_c = bp32_dir / "src" / "components" / "bluepad32" / "parser" / "uni_hid_parser_xboxone.c"
    l2cap_c = btstack_dir / "src" / "l2cap.c"

    for req in (btstack_cfg, uni_bt_le, xboxone_c):
        if not req.is_file():
            raise FileNotFoundError(f"Expected upstream file missing: {req}")

    btstack_cfg.write_text(
        patch_btstack_config_text(btstack_cfg.read_text(encoding="utf-8")),
        encoding="utf-8",
    )
    if btstack_kconfig.is_file():
        btstack_kconfig.write_text(
            patch_btstack_kconfig_text(btstack_kconfig.read_text(encoding="utf-8")),
            encoding="utf-8",
        )
    uni_bt_le.write_text(
        patch_uni_bt_le_text(uni_bt_le.read_text(encoding="utf-8")),
        encoding="utf-8",
    )
    xboxone_c.write_text(
        patch_xboxone_parser_text(xboxone_c.read_text(encoding="utf-8")),
        encoding="utf-8",
    )
    if l2cap_c.is_file():
        l2cap_c.write_text(
            patch_btstack_l2cap_text(l2cap_c.read_text(encoding="utf-8")),
            encoding="utf-8",
        )

    idf_yml = bp32_dir / "src" / "components" / "bluepad32" / "idf_component.yml"
    if idf_yml.is_file():
        idf_yml.write_text(
            patch_bluepad32_idf_manifest_text(idf_yml.read_text(encoding="utf-8")),
            encoding="utf-8",
        )

    cmd_sys_c = bp32_dir / "src" / "components" / "cmd_system" / "cmd_system_common.c"
    if cmd_sys_c.is_file():
        cmd_sys_c.write_text(
            patch_cmd_system_common_text(cmd_sys_c.read_text(encoding="utf-8")),
            encoding="utf-8",
        )


def checkout_pinned_git_repo(url: str, commit: str, dest: Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not (dest / ".git").exists():
        if dest.exists():
            shutil.rmtree(dest)
        subprocess.run(["git", "init", str(dest)], check=True)
        subprocess.run(["git", "-C", str(dest), "remote", "add", "origin", url], check=True)

    head = subprocess.run(
        ["git", "-C", str(dest), "rev-parse", "--verify", "HEAD"],
        capture_output=True,
        text=True,
    )
    if head.returncode != 0 or head.stdout.strip() != commit:
        subprocess.run(
            ["git", "-C", str(dest), "fetch", "--depth", "1", "origin", commit],
            check=True,
        )
        subprocess.run(["git", "-C", str(dest), "checkout", "--force", "FETCH_HEAD"], check=True)


def run_self_test() -> int:
    """Offline dry-run verification against representative upstream Bluepad32 & BTstack snippets."""
    sample_btstack_cfg = (
        "#ifndef BTSTACK_CONFIG_H\n"
        "#define BTSTACK_CONFIG_H\n"
        "#ifdef ENABLE_BLE\n"
        "#define ENABLE_LE_CENTRAL\n"
        "#define ENABLE_LE_SECURE_CONNECTIONS\n"
        "#endif\n"
        "#endif\n"
    )
    sample_uni_bt_le = (
        '#include "bt/uni_bt_le.h"\n'
        "#include <btstack.h>\n"
        "#include <btstack_config.h>\n"
        "static btstack_packet_callback_registration_t sm_event_callback_registration;\n"
        "static void hog_disconnect(hci_con_handle_t con_handle) {\n"
        "    uni_hid_device_t* device;\n"
        "    device = uni_hid_device_get_instance_for_connection_handle(con_handle);\n"
        "}\n"
        "static void uni_hids_client_packet_handler(void) {\n"
        "                    uni_hid_device_guess_controller_type_from_pid_vid(device);\n"
        "}\n"
        "void uni_bt_le_on_hci_event_le_meta(void) {\n"
        "            uni_hid_device_set_connection_handle(device, con_handle);\n"
        "}\n"
        "void uni_bt_le_on_hci_disconnection_complete(uint16_t channel, const uint8_t* packet, uint16_t size) {\n"
        "    just_works_fallback_con_handle = UNI_BT_CONN_HANDLE_INVALID;\n"
        "}\n"
        "void uni_bt_le_setup(void) {\n"
        "    device_information_service_client_init();\n"
        "}\n"
    )
    sample_xboxone = (
        "typedef struct xboxone_instance_s {\n"
        "    enum xboxone_firmware version;\n"
        "} xboxone_instance_t;\n"
        "static xboxone_instance_t* get_xboxone_instance(uni_hid_device_t* d) {\n"
        "    return (xboxone_instance_t*)&d->parser_data[0];\n"
        "}\n"
        "static void parse_usage_firmware_v3_1(uni_hid_device_t* d, int32_t value) {\n"
        "                case HID_USAGE_BATTERY_STRENGTH:\n"
        "                    ctl->battery = value;\n"
        "                    break;\n"
        "}\n"
        "static void parse_usage_firmware_v4_v5(uni_hid_device_t* d, int32_t value) {\n"
        "                case HID_USAGE_BATTERY_STRENGTH:\n"
        "                    ctl->battery = value;\n"
        "                    break;\n"
        "}\n"
        "void uni_hid_parser_xboxone_setup(uni_hid_device_t* d) {\n"
        "    xboxone_instance_t* ins = get_xboxone_instance(d);\n"
        "    memset(ins, 0, sizeof(*ins));\n"
        "}\n"
        "void uni_hid_parser_xboxone_init_report(uni_hid_device_t* d) {\n"
        "    // Reset old state. Each report contains a full-state.\n"
        "    uni_controller_t* ctl = &d->controller;\n"
        "    memset(ctl, 0, sizeof(*ctl));\n"
        "\n"
        "    ctl->klass = UNI_CONTROLLER_CLASS_GAMEPAD;\n"
        "}\n"
    )

    sample_btstack_kconfig = (
        'menu "BTstack Configuration"\n'
        "config BTSTACK_INTERNAL_BT\n"
        "    visible if BT_CONTROLLER_ONLY\n"
        '    bool "Support for SoC Bluetooth"\n'
        "endmenu\n"
    )

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        bp32 = root / "bluepad32"
        bts = root / "btstack"
        cfg_p = bts / "port" / "esp32" / "components" / "btstack_config" / "include" / "btstack_config.h"
        kcfg_p = bts / "port" / "esp32" / "components" / "btstack" / "Kconfig"
        le_p = bp32 / "src" / "components" / "bluepad32" / "bt" / "uni_bt_le.c"
        xb_p = bp32 / "src" / "components" / "bluepad32" / "parser" / "uni_hid_parser_xboxone.c"

        cfg_p.parent.mkdir(parents=True, exist_ok=True)
        kcfg_p.parent.mkdir(parents=True, exist_ok=True)
        le_p.parent.mkdir(parents=True, exist_ok=True)
        xb_p.parent.mkdir(parents=True, exist_ok=True)

        cfg_p.write_text(sample_btstack_cfg, encoding="utf-8")
        kcfg_p.write_text(sample_btstack_kconfig, encoding="utf-8")
        le_p.write_text(sample_uni_bt_le, encoding="utf-8")
        xb_p.write_text(sample_xboxone, encoding="utf-8")

        # First pass
        apply_patches_to_trees(bp32, bts)
        cfg_after_1 = cfg_p.read_text(encoding="utf-8")
        kcfg_after_1 = kcfg_p.read_text(encoding="utf-8")
        le_after_1 = le_p.read_text(encoding="utf-8")
        xb_after_1 = xb_p.read_text(encoding="utf-8")

        # Second pass (verify strict idempotency)
        apply_patches_to_trees(bp32, bts)
        assert cfg_p.read_text(encoding="utf-8") == cfg_after_1, "btstack_config.h patch not idempotent"
        assert kcfg_p.read_text(encoding="utf-8") == kcfg_after_1, "btstack Kconfig patch not idempotent"
        assert le_p.read_text(encoding="utf-8") == le_after_1, "uni_bt_le.c patch not idempotent"
        assert xb_p.read_text(encoding="utf-8") == xb_after_1, "uni_hid_parser_xboxone.c patch not idempotent"

        # Verify mandatory symbols and BLE parameters
        assert "MAX_NR_BATTERY_SERVICE_CLIENTS" in cfg_after_1
        assert "ENABLE_GATT_CLIENT_PAIRING" in cfg_after_1
        assert "    depends on BT_CONTROLLER_ONLY" in kcfg_after_1
        assert "    visible if BT_CONTROLLER_ONLY" not in kcfg_after_1
        assert '#include "ble/gatt-service/battery_service_client.h"' in le_after_1
        assert "battery_service_client_init();" in le_after_1
        assert "battery_service_client_connect(" in le_after_1
        assert "GATT_EVENT_BATTERY_VALUE" in le_after_1
        assert "R2MOTE_BLE_CONN_INTERVAL_MIN   6u" in le_after_1
        assert "R2MOTE_BLE_CONN_INTERVAL_MAX   9u" in le_after_1
        assert "R2MOTE_BLE_CONN_LATENCY        0u" in le_after_1
        assert "R2MOTE_BLE_SUPERVISION_TO_10MS 20u" in le_after_1
        assert "ctl->battery = prev_battery;" in xb_after_1
        assert "r2mote_xboxone_record_battery(d, value);" in xb_after_1

    print("[PASS] setup_bluepad32.py --self-test verified BLE 0x180F BAS, 200ms supervision timeout, Xbox battery retention, Kconfiglib v1 compat, and idempotency.")
    return 0


def main() -> int:
    fw_dir = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="Fetch and patch Bluepad32 + BTstack for R2Mote Lite.")
    parser.add_argument(
        "--dest-root",
        type=Path,
        default=fw_dir / "components" / "vendor",
        help="Destination directory for cloned bluepad32 & btstack trees (default: firmware/components/vendor).",
    )
    parser.add_argument(
        "--patch-only",
        action="store_true",
        help="Apply patches to existing trees under --dest-root without running git fetch.",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="Run offline patcher unit & idempotency self-test and exit.",
    )
    args = parser.parse_args()

    if args.self_test:
        return run_self_test()

    bp32_dir = args.dest_root / "bluepad32"
    btstack_dir = args.dest_root / "btstack"

    if not args.patch_only:
        print(f"Fetching Bluepad32 @ {BLUEPAD32_COMMIT[:12]} -> {bp32_dir}")
        checkout_pinned_git_repo(BLUEPAD32_REPO_URL, BLUEPAD32_COMMIT, bp32_dir)
        print(f"Fetching BTstack   @ {BTSTACK_COMMIT[:12]} -> {btstack_dir}")
        checkout_pinned_git_repo(BTSTACK_REPO_URL, BTSTACK_COMMIT, btstack_dir)

    apply_patches_to_trees(bp32_dir, btstack_dir)
    print(f"[OK] Bluepad32 + BTstack patched cleanly at {args.dest_root}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
