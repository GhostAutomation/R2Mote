#include "hal/hal_maintenance.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "hal/hal_adc.h"
#include "hal/hal_display.h"
#include "hal/hal_elrs_uart.h"
#include "hal/hal_gamepad_lite.h"
#include "hal/hal_gpio.h"
#include "hal/hal_nvs.h"
#include "hal/hal_ota_boot.h"
#include "hal/hal_storage.h"
#include "lwip/ip4_addr.h"
#include "mdns.h"
#include "r2mote_protocol.h"
#include "r2mote_sentinel.h"
#include "sdkconfig.h"

#if defined(R2MOTE_ROLE_LITE) && defined(CONFIG_BT_ENABLED)
#include "esp_bt.h"
#endif

namespace r2mote::hal {

namespace {

constexpr const char* kTag = "r2mote_maint";
constexpr EventBits_t kStaConnectedBit = BIT0;
constexpr EventBits_t kStaFailedBit    = BIT1;

SystemHealthState* s_live_status = nullptr;
volatile uint32_t s_last_http_activity_ms = 0;
volatile bool s_ota_in_progress = false;
httpd_handle_t s_httpd = nullptr;
EventGroupHandle_t s_wifi_ev = nullptr;
int s_sta_retries = 0;

void touchHttpActivity() {
    s_last_http_activity_ms = millis32();
}

void setCorsHeaders(httpd_req_t* req) {
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type, X-Requested-With");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Private-Network", "true");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
}

esp_err_t sendJsonResponse(httpd_req_t* req, const char* status_code, const char* json_body) {
    setCorsHeaders(req);
    httpd_resp_set_status(req, status_code);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json_body, HTTPD_RESP_USE_STRLEN);
}

void refreshLiveStatusSnapshot(SystemHealthState* st) {
    if (st == nullptr) {
        return;
    }
    AdcRailTelemetry adc{};
    if (sampleAdcPwr(&adc)) {
        st->power_rail_mv = adc.rail_mv;
        st->lite_battery_pct = adc.lite_battery_pct;
        notifyElrsPowerRail(adc.rail_mv, adc.lite_battery_pct);
    }
    st->btn_bind_wifi_pressed = readBindWifiButtonPressed();
    st->btn_pair_pressed = readPairButtonPressed();
    st->free_heap_bytes = esp_get_free_heap_size();
    st->min_free_heap_bytes = esp_get_minimum_free_heap_size();
    queryLittleFsUsage(&st->littlefs_total_bytes, &st->littlefs_used_bytes);
    const uint32_t now = millis32();
    st->uptime_ms = now;
    st->maintenance_idle_remaining_ms = getMaintenanceIdleRemainingMs(now);
#ifdef R2MOTE_ROLE_LITE
    st->gamepad = getLatestGamepadState(now, /*consume_clicks=*/false);
#endif
    syncElrsHealthSnapshot(now, st);
}

esp_err_t handleRootGet(httpd_req_t* req) {
    touchHttpActivity();
    setCorsHeaders(req);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    const char* role = roleSentinelName(activeCompiledRole());
    char html[704];
    std::snprintf(
        html, sizeof(html),
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>%s Maintenance Mode</title></head>"
        "<body style='font-family:sans-serif;max-width:600px;margin:2rem auto;padding:0 1rem'>"
        "<h1>%s — Maintenance Mode</h1>"
        "<p>Endpoints ready: <code>/api/info</code>, <code>/api/config</code>, "
        "<code>/api/status</code>, <code>/api/rumble/test</code>, <code>/api/elrs/wifi</code>, "
        "<code>/api/reboot</code>, <code>/update</code>.</p>"
        "</body></html>",
        role, role);
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

esp_err_t handleApiInfoGet(httpd_req_t* req) {
    touchHttpActivity();
    FirmwareInfoSnapshot info{};
    populateFirmwareInfo(OperatingMode::Maintenance, &info);
    char json[kProtocolJsonBufSize] = {};
    serializeInfoJson(info, json, sizeof(json));
    return sendJsonResponse(req, "200 OK", json);
}

esp_err_t handleApiConfigGet(httpd_req_t* req) {
    touchHttpActivity();
    const R2MoteConfig cfg = getActiveConfig();
    char json[kProtocolJsonBufSize] = {};
    serializeConfigEnvelopeJson(cfg, json, sizeof(json));
    return sendJsonResponse(req, "200 OK", json);
}

esp_err_t handleApiConfigPost(httpd_req_t* req) {
    touchHttpActivity();
    if (req->content_len == 0 || req->content_len >= kWebSerialMaxLineLen) {
        return sendJsonResponse(req, "400 Bad Request",
                                "{\"ok\":false,\"error\":\"invalid_body_length\"}");
    }

    char body[kWebSerialMaxLineLen] = {};
    size_t offset = 0;
    while (offset < req->content_len) {
        const int r = httpd_req_recv(req, body + offset, req->content_len - offset);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return sendJsonResponse(req, "400 Bad Request",
                                    "{\"ok\":false,\"error\":\"recv_failed\"}");
        }
        offset += static_cast<size_t>(r);
    }
    body[offset] = '\0';

    const R2MoteConfig base = getActiveConfig();
    R2MoteConfig updated{};
    const ConfigValidationResult vr = applyJsonConfigPatch(body, base, &updated);
    if (!vr.ok) {
        char err_json[256] = {};
        std::snprintf(err_json, sizeof(err_json),
                      "{\"ok\":false,\"error\":\"invalid_value\",\"field\":\"%s\",\"detail\":\"%s\"}",
                      vr.failed_field ? vr.failed_field : "json",
                      vr.detail ? vr.detail : "validation failed");
        return sendJsonResponse(req, "400 Bad Request", err_json);
    }

    if (!updateActiveConfigAndPersist(updated)) {
        return sendJsonResponse(req, "500 Internal Server Error",
                                "{\"ok\":false,\"error\":\"nvs_commit_failed\"}");
    }
    notifyElrsConfigUpdated(updated);
    notifyDisplayConfigUpdated(updated);

    char json[kProtocolJsonBufSize] = {};
    serializeConfigEnvelopeJson(updated, json, sizeof(json));
    return sendJsonResponse(req, "200 OK", json);
}

esp_err_t handleApiStatusGet(httpd_req_t* req) {
    touchHttpActivity();
    SystemHealthState snapshot{};
    if (s_live_status != nullptr) {
        refreshLiveStatusSnapshot(s_live_status);
        snapshot = *s_live_status;
    } else {
        snapshot.mode = OperatingMode::Maintenance;
        refreshLiveStatusSnapshot(&snapshot);
    }
    char json[kProtocolJsonBufSize] = {};
    serializeStatusJson(snapshot, json, sizeof(json));
    return sendJsonResponse(req, "200 OK", json);
}

esp_err_t handleApiRumbleTestPost(httpd_req_t* req) {
    touchHttpActivity();
    if (activeCompiledRole() != BoardRole::Lite) {
        return sendJsonResponse(req, "400 Bad Request",
                                "{\"ok\":false,\"error\":\"unsupported_role\","
                                "\"detail\":\"TEST_RUMBLE is only supported on R2MOTE_LITE\"}");
    }
    if (s_live_status != nullptr && s_live_status->armed) {
        return sendJsonResponse(req, "409 Conflict",
                                "{\"ok\":false,\"error\":\"cannot_rumble_while_armed\","
                                "\"detail\":\"TEST_RUMBLE is blocked while armed\"}");
    }
    if (req->content_len >= kWebSerialMaxLineLen) {
        return sendJsonResponse(req, "400 Bad Request",
                                "{\"ok\":false,\"error\":\"invalid_body_length\"}");
    }

    char body[kWebSerialMaxLineLen] = {};
    size_t offset = 0;
    while (offset < req->content_len) {
        const int r = httpd_req_recv(req, body + offset, req->content_len - offset);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return sendJsonResponse(req, "400 Bad Request",
                                    "{\"ok\":false,\"error\":\"recv_failed\"}");
        }
        offset += static_cast<size_t>(r);
    }
    body[offset] = '\0';

    uint8_t weak = 180u;
    uint8_t strong = 180u;
    uint16_t duration_ms = 200u;
    const ConfigValidationResult vr = parseTestRumbleJson(body, &weak, &strong, &duration_ms);
    if (!vr.ok) {
        char err_json[256] = {};
        std::snprintf(err_json, sizeof(err_json),
                      "{\"ok\":false,\"error\":\"invalid_value\",\"field\":\"%s\",\"detail\":\"%s\"}",
                      vr.failed_field ? vr.failed_field : "json",
                      vr.detail ? vr.detail : "validation failed");
        return sendJsonResponse(req, "400 Bad Request", err_json);
    }

    const bool triggered = triggerGamepadRumble(weak, strong, duration_ms);
    const GamepadState gp = getLatestGamepadState(millis32(), /*consume_clicks=*/false);
    char resp[256] = {};
    std::snprintf(resp, sizeof(resp),
                  "{\"ok\":true,\"weak\":%u,\"strong\":%u,\"duration_ms\":%u,"
                  "\"triggered\":%s,\"gamepad_connected\":%s,\"mode\":\"maintenance\"}",
                  static_cast<unsigned>(weak),
                  static_cast<unsigned>(strong),
                  static_cast<unsigned>(duration_ms),
                  triggered ? "true" : "false",
                  gp.connected ? "true" : "false");
    return sendJsonResponse(req, "200 OK", resp);
}

esp_err_t handleApiElrsWifiPost(httpd_req_t* req) {
    touchHttpActivity();
    const bool ok = triggerElrsTxWifiMode();
    if (!ok) {
        return sendJsonResponse(req, "500 Internal Server Error",
                                "{\"ok\":false,\"error\":\"elrs_uart_failed\"}");
    }
    return sendJsonResponse(req, "200 OK", "{\"ok\":true,\"elrs_wifi_triggered\":true}");
}

esp_err_t handleApiRebootPost(httpd_req_t* req) {
    touchHttpActivity();
    const esp_err_t res = sendJsonResponse(req, "200 OK", "{\"ok\":true,\"rebooting\":true}");
    scheduleDeferredReboot(false, MaintenanceEntryReason::None, 120);
    return res;
}

esp_err_t handleOtaUpdatePost(httpd_req_t* req) {
    touchHttpActivity();
    if (req->content_len == 0) {
        return sendJsonResponse(req, "400 Bad Request",
                                "{\"ok\":false,\"error\":\"empty_upload\"}");
    }

    const esp_partition_t* update_part = esp_ota_get_next_update_partition(nullptr);
    if (update_part == nullptr) {
        return sendJsonResponse(req, "500 Internal Server Error",
                                "{\"ok\":false,\"error\":\"no_ota_partition\"}");
    }
    if (req->content_len > update_part->size) {
        return sendJsonResponse(req, "413 Payload Too Large",
                                "{\"ok\":false,\"error\":\"image_exceeds_ota_slot\"}");
    }

    const char* expected_role = roleSentinelName(activeCompiledRole());
    OtaSentinelStreamValidator validator(expected_role);

    s_ota_in_progress = true;
    esp_ota_handle_t ota_handle = 0;
    bool ota_begun = false;
    uint8_t chunk[1024];
    size_t remaining = req->content_len;

    while (remaining > 0) {
        const size_t to_read = std::min(remaining, sizeof(chunk));
        const int r = httpd_req_recv(req, reinterpret_cast<char*>(chunk), to_read);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            if (ota_begun) {
                esp_ota_abort(ota_handle);
            }
            s_ota_in_progress = false;
            return sendJsonResponse(req, "400 Bad Request",
                                    "{\"ok\":false,\"error\":\"ota_stream_interrupted\"}");
        }

        touchHttpActivity();
        const size_t got = static_cast<size_t>(r);
        remaining -= got;

        if (!ota_begun) {
            const size_t prev_buffered = validator.headerBufferedLen();
            const OtaSentinelStatus st = validator.feed(chunk, got);
            if (st == OtaSentinelStatus::NeedMoreBytes) {
                // Chunk < 352 bytes; wait for remaining header bytes before touching Flash
                continue;
            }
            if (st != OtaSentinelStatus::Valid) {
                s_ota_in_progress = false;
                char err_json[256] = {};
                std::snprintf(err_json, sizeof(err_json),
                              "{\"ok\":false,\"error\":\"sentinel_rejected\",\"reason\":\"%s\","
                              "\"expected_role\":\"%s\",\"found_role\":\"%s\"}",
                              otaSentinelStatusString(st),
                              expected_role,
                              validator.parsedSentinel().role);
                ESP_LOGE(kTag, "Rejected OTA image before esp_ota_begin: %s", err_json);
                return sendJsonResponse(req, "400 Bad Request", err_json);
            }

            // Sentinel & exact role verified at offset 0x120! Begin OTA write now.
            const esp_err_t beg_err =
                esp_ota_begin(update_part, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle);
            if (beg_err != ESP_OK) {
                s_ota_in_progress = false;
                return sendJsonResponse(req, "500 Internal Server Error",
                                        "{\"ok\":false,\"error\":\"esp_ota_begin_failed\"}");
            }
            ota_begun = true;

            // Write buffered 352-byte validated prefix plus any trailing bytes in current chunk
            if (esp_ota_write(ota_handle, validator.headerBuffer(),
                              validator.headerBufferedLen()) != ESP_OK) {
                esp_ota_abort(ota_handle);
                s_ota_in_progress = false;
                return sendJsonResponse(req, "500 Internal Server Error",
                                        "{\"ok\":false,\"error\":\"esp_ota_write_failed\"}");
            }
            const size_t consumed_into_hdr = validator.headerBufferedLen() - prev_buffered;
            if (got > consumed_into_hdr) {
                if (esp_ota_write(ota_handle, chunk + consumed_into_hdr,
                                  got - consumed_into_hdr) != ESP_OK) {
                    esp_ota_abort(ota_handle);
                    s_ota_in_progress = false;
                    return sendJsonResponse(req, "500 Internal Server Error",
                                            "{\"ok\":false,\"error\":\"esp_ota_write_failed\"}");
                }
            }
        } else {
            if (esp_ota_write(ota_handle, chunk, got) != ESP_OK) {
                esp_ota_abort(ota_handle);
                s_ota_in_progress = false;
                return sendJsonResponse(req, "500 Internal Server Error",
                                        "{\"ok\":false,\"error\":\"esp_ota_write_failed\"}");
            }
        }
    }

    if (!ota_begun || validator.finishStream() != OtaSentinelStatus::Valid) {
        if (ota_begun) {
            esp_ota_abort(ota_handle);
        }
        s_ota_in_progress = false;
        return sendJsonResponse(req, "400 Bad Request",
                                "{\"ok\":false,\"error\":\"truncated_ota_image\"}");
    }

    if (esp_ota_end(ota_handle) != ESP_OK) {
        s_ota_in_progress = false;
        return sendJsonResponse(req, "400 Bad Request",
                                "{\"ok\":false,\"error\":\"esp_ota_end_validation_failed\"}");
    }

    if (esp_ota_set_boot_partition(update_part) != ESP_OK) {
        s_ota_in_progress = false;
        return sendJsonResponse(req, "500 Internal Server Error",
                                "{\"ok\":false,\"error\":\"esp_ota_set_boot_partition_failed\"}");
    }

    s_ota_in_progress = false;
    ESP_LOGI(kTag, "OTA update to '%s' (%s v%s) succeeded; rebooting into pending-verify slot",
             update_part->label, validator.parsedSentinel().role,
             validator.parsedSentinel().fw_version);

    const esp_err_t res = sendJsonResponse(req, "200 OK", "{\"ok\":true,\"rebooting\":true}");
    scheduleDeferredReboot(false, MaintenanceEntryReason::None, 200);
    return res;
}

esp_err_t handleCorsOptions(httpd_req_t* req) {
    touchHttpActivity();
    setCorsHeaders(req);
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, nullptr, 0);
}

void wifiEventHandler(void* /*arg*/,
                      esp_event_base_t event_base,
                      int32_t event_id,
                      void* /*event_data*/) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_sta_retries < 3) {
            ++s_sta_retries;
            esp_wifi_connect();
        } else if (s_wifi_ev != nullptr) {
            xEventGroupSetBits(s_wifi_ev, kStaFailedBit);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        s_sta_retries = 0;
        if (s_wifi_ev != nullptr) {
            xEventGroupSetBits(s_wifi_ev, kStaConnectedBit);
        }
    }
}

bool startSoftAp10_0_0_1(const R2MoteConfig& cfg) {
    esp_netif_t* ap_netif = esp_netif_create_default_wifi_ap();
    if (ap_netif == nullptr) {
        return false;
    }

    // Explicitly bind SoftAP to 10.0.0.1/24 (ADR 0003)
    esp_netif_dhcps_stop(ap_netif);
    esp_netif_ip_info_t ip_info = {};
    IP4_ADDR(&ip_info.ip, 10, 0, 0, 1);
    IP4_ADDR(&ip_info.gw, 10, 0, 0, 1);
    IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);
    esp_netif_set_ip_info(ap_netif, &ip_info);
    esp_netif_dhcps_start(ap_netif);

    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);

    wifi_config_t wifi_cfg = {};
    const int ssid_len = std::snprintf(
        reinterpret_cast<char*>(wifi_cfg.ap.ssid),
        sizeof(wifi_cfg.ap.ssid),
        "%s-%02X%02X",
        roleSoftApPrefix(activeCompiledRole()),
        static_cast<unsigned>(mac[4]),
        static_cast<unsigned>(mac[5]));
    wifi_cfg.ap.ssid_len = static_cast<uint8_t>(ssid_len);
    wifi_cfg.ap.channel = 6;
    wifi_cfg.ap.max_connection = 4;

    const char* pass = (std::strlen(cfg.wifi_pass) >= kWifiPassMinLen)
                           ? cfg.wifi_pass
                           : "r2builders";
    const size_t ap_pass_len = std::min(std::strlen(pass), sizeof(wifi_cfg.ap.password) - 1);
    std::memcpy(wifi_cfg.ap.password, pass, ap_pass_len);
    wifi_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wifi_cfg.ap.pmf_cfg.required = false;

    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_AP, &wifi_cfg));
    if (esp_wifi_start() != ESP_OK) {
        return false;
    }

    ESP_LOGI(kTag, "Maintenance SoftAP '%s' active at http://10.0.0.1",
             reinterpret_cast<const char*>(wifi_cfg.ap.ssid));
    return true;
}

bool startWifiMaintenanceNetwork(const R2MoteConfig& cfg) {
    if (esp_netif_init() != ESP_OK) {
        return false;
    }
    const esp_err_t ev_err = esp_event_loop_create_default();
    if (ev_err != ESP_OK && ev_err != ESP_ERR_INVALID_STATE) {
        return false;
    }

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init_cfg) != ESP_OK) {
        return false;
    }
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_ps(WIFI_PS_NONE);

    // Optional STA mode with automatic fallback to SoftAP (10.0.0.1) so builder is never locked out
    if (cfg.wifi_mode == static_cast<uint8_t>(WifiMaintenanceMode::StaFallback) &&
        cfg.wifi_ssid[0] != '\0') {
        static StaticEventGroup_t s_ev_buf;
        s_wifi_ev = xEventGroupCreateStatic(&s_ev_buf);
        s_sta_retries = 0;

        esp_netif_t* sta_netif = esp_netif_create_default_wifi_sta();
        esp_event_handler_instance_t h_wifi = nullptr;
        esp_event_handler_instance_t h_ip = nullptr;
        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifiEventHandler, nullptr, &h_wifi);
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifiEventHandler, nullptr, &h_ip);

        wifi_config_t sta_cfg = {};
        const size_t ssid_n = std::min(std::strlen(cfg.wifi_ssid), sizeof(sta_cfg.sta.ssid));
        const size_t pass_n = std::min(std::strlen(cfg.wifi_pass), sizeof(sta_cfg.sta.password) - 1);
        std::memcpy(sta_cfg.sta.ssid, cfg.wifi_ssid, ssid_n);
        std::memcpy(sta_cfg.sta.password, cfg.wifi_pass, pass_n);
        sta_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_set_config(WIFI_IF_STA, &sta_cfg);
        if (esp_wifi_start() == ESP_OK) {
            ESP_LOGI(kTag, "Attempting STA connection to '%s' (8s timeout)...", cfg.wifi_ssid);
            const EventBits_t bits = xEventGroupWaitBits(
                s_wifi_ev, kStaConnectedBit | kStaFailedBit, pdFALSE, pdFALSE,
                pdMS_TO_TICKS(8000));
            if ((bits & kStaConnectedBit) != 0) {
                ESP_LOGI(kTag, "Connected to STA '%s'", cfg.wifi_ssid);
                return true;
            }
        }

        ESP_LOGW(kTag, "STA connection failed; falling back to WPA2 SoftAP at 10.0.0.1");
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, h_wifi);
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, h_ip);
        esp_wifi_stop();
        if (sta_netif != nullptr) {
            esp_netif_destroy_default_wifi(sta_netif);
        }
    }

    return startSoftAp10_0_0_1(cfg);
}

bool startMdnsResponder() {
    if (mdns_init() != ESP_OK) {
        ESP_LOGW(kTag, "mdns_init failed");
        return false;
    }
    const char* host = roleMdnsHostname(activeCompiledRole());
    mdns_hostname_set(host);
    mdns_instance_name_set(roleSentinelName(activeCompiledRole()));
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
    ESP_LOGI(kTag, "mDNS responder active at http://%s.local", host);
    return true;
}

bool startHttpServer() {
    httpd_config_t http_cfg = HTTPD_DEFAULT_CONFIG();
    http_cfg.server_port = 80;
    http_cfg.stack_size = 10240;
    http_cfg.max_uri_handlers = 12;
    http_cfg.lru_purge_enable = true;
    http_cfg.uri_match_fn = httpd_uri_match_wildcard;

    if (httpd_start(&s_httpd, &http_cfg) != ESP_OK) {
        ESP_LOGE(kTag, "httpd_start failed");
        return false;
    }

    const httpd_uri_t routes[] = {
        {"/",                HTTP_GET,     &handleRootGet,          nullptr},
        {"/api/info",        HTTP_GET,     &handleApiInfoGet,       nullptr},
        {"/api/config",      HTTP_GET,     &handleApiConfigGet,     nullptr},
        {"/api/config",      HTTP_POST,    &handleApiConfigPost,    nullptr},
        {"/api/status",      HTTP_GET,     &handleApiStatusGet,     nullptr},
        {"/api/rumble/test", HTTP_POST,    &handleApiRumbleTestPost, nullptr},
        {"/api/elrs/wifi",   HTTP_POST,    &handleApiElrsWifiPost,  nullptr},
        {"/api/reboot",      HTTP_POST,    &handleApiRebootPost,    nullptr},
        {"/update",          HTTP_POST,    &handleOtaUpdatePost,    nullptr},
        {"/*",               HTTP_OPTIONS, &handleCorsOptions,      nullptr},
    };

    for (const auto& r : routes) {
        httpd_register_uri_handler(s_httpd, &r);
    }
    return true;
}

}  // namespace

bool startMaintenanceModeServices(const R2MoteConfig& cfg, SystemHealthState* status_ptr) {
    // 1. Lock RX outputs in safe Failsafe immediately
    lockRxOutputsInFailsafe();

    // 2. Skip ALL Bluetooth initialization and release static BTDM controller DRAM back to heap!
#if defined(R2MOTE_ROLE_LITE) && defined(CONFIG_BT_ENABLED)
    const esp_err_t bt_rel = esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
    ESP_LOGI(kTag, "Released BTDM controller memory for Maintenance Mode (%s), free heap=%u B",
             esp_err_to_name(bt_rel), static_cast<unsigned>(esp_get_free_heap_size()));
#endif

    s_live_status = status_ptr;
    touchHttpActivity();

    if (!startWifiMaintenanceNetwork(cfg)) {
        ESP_LOGE(kTag, "Failed starting Maintenance Wi-Fi");
        return false;
    }
    startMdnsResponder();
    if (!startHttpServer()) {
        return false;
    }
    touchHttpActivity();
    return true;
}

uint32_t getMaintenanceIdleRemainingMs(uint32_t now_ms) {
    if (s_ota_in_progress) {
        return kMaintenanceIdleTimeoutMs;
    }
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - s_last_http_activity_ms);
    if (elapsed >= kMaintenanceIdleTimeoutMs) {
        return 0u;
    }
    return kMaintenanceIdleTimeoutMs - elapsed;
}

bool shouldAutoExitMaintenanceMode(uint32_t now_ms) {
    if (s_ota_in_progress) {
        return false;
    }
    return getMaintenanceIdleRemainingMs(now_ms) == 0u;
}

}  // namespace r2mote::hal
