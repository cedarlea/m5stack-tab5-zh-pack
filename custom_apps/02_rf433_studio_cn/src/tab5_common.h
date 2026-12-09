#pragma once

#include <Arduino.h>
#include <FS.h>
#include <SD_MMC.h>
#include <WiFi.h>
#include <ArduinoJson.h>
#include <vector>

// M5Stack Tab5 SDMMC Slot 0 pins (ESP32-P4)
static constexpr int TAB5_SD_CLK = 43;
static constexpr int TAB5_SD_CMD = 44;
static constexpr int TAB5_SD_D0  = 39;
static constexpr int TAB5_SD_D1  = 40;
static constexpr int TAB5_SD_D2  = 41;
static constexpr int TAB5_SD_D3  = 42;

struct WifiCred {
    String ssid;
    String pass;
};

struct Tab5AppConfig {
    String wifi_ssid = "";
    String wifi_pass = "";
    std::vector<WifiCred> wifi_list;
    String bridge_url = "";
    String api_key = "";
    String device_name = "tab5-desk";
    uint32_t poll_interval_sec = 30;
    bool forward_all_rf_rx = false;
    bool alert_sound_enabled = true;
    uint32_t alert_rf433_code = 0;  // Optional EV1527 24-bit code to transmit on critical alert
    uint16_t alert_rf433_pulse = 350;
};

namespace tab5_common {

inline bool mountSdCard() {
    SD_MMC.setPins(TAB5_SD_CLK, TAB5_SD_CMD, TAB5_SD_D0, TAB5_SD_D1, TAB5_SD_D2, TAB5_SD_D3);
    if (SD_MMC.begin("/sdcard", false, false, SDMMC_FREQ_DEFAULT)) {
        Serial.println("[SD_MMC] Mounted in 4-bit mode.");
        return true;
    }
    Serial.println("[SD_MMC] 4-bit mount failed, retrying 1-bit mode...");
    if (SD_MMC.begin("/sdcard", true, false, SDMMC_FREQ_PROBING)) {
        Serial.println("[SD_MMC] Mounted in 1-bit fallback mode.");
        return true;
    }
    Serial.println("[SD_MMC] Mount FAILED (insert FAT32 microSD).");
    return false;
}

inline bool loadConfigFromSd(Tab5AppConfig& cfg, const char* path = "/tab5_config.json") {
    if (!SD_MMC.exists(path)) {
        Serial.printf("[CFG] %s not found on SD card; using defaults.\n", path);
        return false;
    }
    File f = SD_MMC.open(path, FILE_READ);
    if (!f) return false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) {
        Serial.printf("[CFG] JSON parse error: %s\n", err.c_str());
        return false;
    }

    if (doc["wifi_ssid"].is<const char*>()) cfg.wifi_ssid = doc["wifi_ssid"].as<const char*>();
    if (doc["wifi_pass"].is<const char*>()) cfg.wifi_pass = doc["wifi_pass"].as<const char*>();

    cfg.wifi_list.clear();
    if (doc["wifi_list"].is<JsonArray>()) {
        for (JsonObject w : doc["wifi_list"].as<JsonArray>()) {
            const char* s = w["ssid"] | "";
            const char* p = w["pass"] | "";
            if (s[0] != '\0') {
                cfg.wifi_list.push_back({String(s), String(p)});
            }
        }
    }
    if (cfg.wifi_list.empty() && !cfg.wifi_ssid.isEmpty()) {
        cfg.wifi_list.push_back({cfg.wifi_ssid, cfg.wifi_pass});
    } else if (!cfg.wifi_ssid.isEmpty()) {
        // Ensure primary wifi_ssid is in list if not already present
        bool exists = false;
        for (const auto& c : cfg.wifi_list) {
            if (c.ssid == cfg.wifi_ssid) { exists = true; break; }
        }
        if (!exists) cfg.wifi_list.insert(cfg.wifi_list.begin(), {cfg.wifi_ssid, cfg.wifi_pass});
    }

    if (doc["bridge_url"].is<const char*>()) cfg.bridge_url = doc["bridge_url"].as<const char*>();
    if (doc["api_key"].is<const char*>()) cfg.api_key = doc["api_key"].as<const char*>();
    if (doc["device_name"].is<const char*>()) cfg.device_name = doc["device_name"].as<const char*>();
    if (doc["poll_interval_sec"].is<uint32_t>()) cfg.poll_interval_sec = max<uint32_t>(5, doc["poll_interval_sec"].as<uint32_t>());
    if (doc["forward_all_rf_rx"].is<bool>()) cfg.forward_all_rf_rx = doc["forward_all_rf_rx"].as<bool>();
    if (doc["alert_sound_enabled"].is<bool>()) cfg.alert_sound_enabled = doc["alert_sound_enabled"].as<bool>();
    if (doc["alert_rf433_code"].is<const char*>()) {
        cfg.alert_rf433_code = strtoul(doc["alert_rf433_code"].as<const char*>(), nullptr, 0);
    } else if (doc["alert_rf433_code"].is<uint32_t>()) {
        cfg.alert_rf433_code = doc["alert_rf433_code"].as<uint32_t>();
    }
    if (doc["alert_rf433_pulse"].is<uint16_t>()) cfg.alert_rf433_pulse = doc["alert_rf433_pulse"].as<uint16_t>();

    while (cfg.bridge_url.endsWith("/")) {
        cfg.bridge_url.remove(cfg.bridge_url.length() - 1);
    }

    Serial.printf("[CFG] Loaded: %u Wi-Fi profiles, bridge='%s'\n",
                  (unsigned)cfg.wifi_list.size(), cfg.bridge_url.c_str());
    return true;
}

inline void initTab5WiFiPins() {
#if defined(BOARD_HAS_SDIO_ESP_HOSTED)
    WiFi.setPins(BOARD_SDIO_ESP_HOSTED_CLK, BOARD_SDIO_ESP_HOSTED_CMD,
                 BOARD_SDIO_ESP_HOSTED_D0, BOARD_SDIO_ESP_HOSTED_D1,
                 BOARD_SDIO_ESP_HOSTED_D2, BOARD_SDIO_ESP_HOSTED_D3,
                 BOARD_SDIO_ESP_HOSTED_RESET);
#else
    WiFi.setPins(12, 13, 11, 10, 9, 8, 15);
#endif
}

// Smart multi-Wi-Fi connector: scans nearby 2.4GHz SSIDs and connects in priority order (Home -> Phone Hotspots)
inline bool connectWiFi(Tab5AppConfig& cfg, uint32_t timeoutPerApMs = 9000) {
    if (cfg.wifi_list.empty()) {
        Serial.println("[WiFi] No SSID configured in /tab5_config.json.");
        return false;
    }
    initTab5WiFiPins();
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);

    // Quick scan to find which configured networks are actually visible right now
    std::vector<WifiCred> candidates;
    int n = WiFi.scanNetworks(false, false, false, 200);
    if (n > 0) {
        for (const auto& cred : cfg.wifi_list) {
            for (int i = 0; i < n; ++i) {
                if (WiFi.SSID(i) == cred.ssid) {
                    candidates.push_back(cred);
                    break;
                }
            }
        }
        WiFi.scanDelete();
    }
    // Fallback: if hidden SSID or scan returned none, try configured list directly
    if (candidates.empty()) {
        candidates = cfg.wifi_list;
    }

    for (const auto& cred : candidates) {
        Serial.printf("[WiFi] Trying SSID '%s'...\n", cred.ssid.c_str());
        WiFi.disconnect(false);
        delay(100);
        WiFi.begin(cred.ssid.c_str(), cred.pass.c_str());
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutPerApMs) {
            delay(200);
        }
        if (WiFi.status() == WL_CONNECTED) {
            cfg.wifi_ssid = cred.ssid;
            Serial.printf("[WiFi] Connected to '%s'! IP=%s RSSI=%d\n",
                          cred.ssid.c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
            return true;
        }
    }
    Serial.println("[WiFi] All configured SSIDs failed/timed out.");
    return false;
}

}  // namespace tab5_common
