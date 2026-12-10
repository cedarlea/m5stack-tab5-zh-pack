#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <M5Unified.h>
#include <vector>

#include "m5_tab5_keyboard.h"
#include "rf433_rmt.h"
#include "tab5_common.h"

// ============================================================================
// M5Stack Tab5 — Project 2A: 433MHz RF Studio & Wi-Fi Bidirectional Gateway
//   - RMT v2 1us capture/oscilloscope (RF433R on GPIO54 White)
//   - RMT v2 EV1527 & RAW exact replay (RF433T on GPIO53 Yellow)
//   - Tab5 70-Key Physical Keyboard naming & MicroSD JSON library (/rf433_signals.json)
//   - Wi-Fi 6 Web UI & REST API (/api/tx, /api/signals, /api/status)
//   - Physical 433 hotkey -> Bridge Webhook (/api/rf_event -> Feishu/NAS)
// ============================================================================

// Keep LOADOUT OTA rollback active: pressing Reset returns cleanly to LOADOUT.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

static constexpr const char* SIGNALS_PATH = "/rf433_signals.json";
static constexpr size_t MAX_SIGNALS = 32;
static constexpr int CARDS_PER_PAGE = 8;

struct SavedSignal {
    String name;
    String protocol;       // "EV1527" or "RAW"
    uint32_t code = 0;     // 24-bit EV1527 code
    uint16_t pulse_us = 350;
    uint8_t repeats = 4;
    String webhook_event;  // Optional: when received on RX, trigger bridge /api/rf_event
    std::vector<uint32_t> raw_vals;
};

m5::M5Tab5Keyboard g_kb;
Rf433Rmt g_rf;
WebServer g_server(80);
Tab5AppConfig g_cfg;

bool g_sdOk = false;
bool g_wifiOk = false;
bool g_kbOnline = false;
QueueHandle_t g_kbQueue = nullptr;

std::vector<SavedSignal> g_signals;
int g_selectedIdx = -1;
int g_page = 0;

Rf433Capture g_lastRx;
bool g_hasRx = false;
uint32_t g_rxCount = 0;
uint32_t g_txCount = 0;
uint32_t g_lastWebhookCode = 0;
uint32_t g_lastWebhookMs = 0;

String g_nameInput = "";
String g_toast = "就绪: 捕获一个 433MHz 信号, 在键盘上输入名称, 按 Enter 或保存.";
uint32_t g_lastTelemetryMs = 0;

// Layout (1280 x 720 landscape)
constexpr int SCREEN_W = 1280;
constexpr int SCREEN_H = 720;
constexpr int TOP_H = 56;
constexpr int BOT_H = 76;
constexpr int PAD = 14;

constexpr int LEFT_X = PAD;
constexpr int LEFT_Y = TOP_H + PAD;
constexpr int LEFT_W = 636;
constexpr int LEFT_H = SCREEN_H - TOP_H - BOT_H - PAD * 2;

constexpr int RIGHT_X = LEFT_X + LEFT_W + PAD;
constexpr int RIGHT_Y = LEFT_Y;
constexpr int RIGHT_W = SCREEN_W - RIGHT_X - PAD;
constexpr int RIGHT_H = LEFT_H;

// ---- zh-CN localization helpers (M5GFX built-in efontCN fonts) ----
// UTF-8 safe, pixel-width based truncation (String::substring would cut CJK bytes in half).
String fitText(M5GFX& d, const String& s, int maxW) {
    if (d.textWidth(s.c_str()) <= maxW) return s;
    String out = s;
    while (out.length() > 0 && d.textWidth((out + "...").c_str()) > maxW) {
        int i = out.length() - 1;
        while (i > 0 && (((uint8_t)out[i]) & 0xC0) == 0x80) --i;  // back to UTF-8 lead byte
        out.remove(i);
    }
    return out + "...";
}

struct TouchBtn {
    int x, y, w, h;
    const char* label;
    uint16_t bg;
};

constexpr int NUM_BTNS = 6;
TouchBtn g_btns[NUM_BTNS] = {
    {14,   SCREEN_H - BOT_H + 10, 200, 56, "保存到SD", 0x05E0},
    {226,  SCREEN_H - BOT_H + 10, 196, 56, "回放原始", 0x03EF},
    {434,  SCREEN_H - BOT_H + 10, 196, 56, "发射测试",    0xFD20},
    {642,  SCREEN_H - BOT_H + 10, 196, 56, "删除所选", 0xF800},
    {850,  SCREEN_H - BOT_H + 10, 200, 56, "< 上一页",  0x4A69},
    {1062, SCREEN_H - BOT_H + 10, 204, 56, "下页 >",  0x4A69},
};

void onKeyCallback(m5_tab5_key_event_t ev, void*) {
    if (g_kbQueue) {
        xQueueSend(g_kbQueue, &ev, 0);
    }
}

void drawAll();
void drawTopBar();
void drawLeftPanel();
void drawRightPanel();
void drawBottomBar();

bool loadSignalsFromSd() {
    g_signals.clear();
    if (!g_sdOk || !SD_MMC.exists(SIGNALS_PATH)) {
        return false;
    }
    File f = SD_MMC.open(SIGNALS_PATH, FILE_READ);
    if (!f) return false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err || !doc["signals"].is<JsonArray>()) {
        return false;
    }

    for (JsonObject obj : doc["signals"].as<JsonArray>()) {
        if (g_signals.size() >= MAX_SIGNALS) break;
        SavedSignal s;
        s.name = obj["name"] | "unnamed";
        s.protocol = obj["protocol"] | "EV1527";
        if (obj["code"].is<const char*>()) {
            s.code = strtoul(obj["code"].as<const char*>(), nullptr, 0);
        } else {
            s.code = obj["code"] | 0u;
        }
        s.pulse_us = obj["pulse_us"] | 350;
        s.repeats = obj["repeats"] | 4;
        s.webhook_event = obj["webhook_event"] | "";
        if (obj["raw"].is<JsonArray>()) {
            for (uint32_t v : obj["raw"].as<JsonArray>()) {
                if (s.raw_vals.size() < RF433_MAX_SYMBOLS) s.raw_vals.push_back(v);
            }
        }
        g_signals.push_back(s);
    }
    return true;
}

bool saveSignalsToSd() {
    if (!g_sdOk) return false;
    JsonDocument doc;
    JsonArray arr = doc["signals"].to<JsonArray>();
    for (const auto& s : g_signals) {
        JsonObject obj = arr.add<JsonObject>();
        obj["name"] = s.name;
        obj["protocol"] = s.protocol;
        char hexBuf[16];
        snprintf(hexBuf, sizeof(hexBuf), "0x%06lX", (unsigned long)s.code);
        obj["code"] = hexBuf;
        obj["pulse_us"] = s.pulse_us;
        obj["repeats"] = s.repeats;
        if (!s.webhook_event.isEmpty()) {
            obj["webhook_event"] = s.webhook_event;
        }
        if (s.protocol == "RAW" && !s.raw_vals.empty()) {
            JsonArray rawArr = obj["raw"].to<JsonArray>();
            for (uint32_t v : s.raw_vals) {
                rawArr.add(v);
            }
        }
    }

    File f = SD_MMC.open(SIGNALS_PATH, FILE_WRITE);
    if (!f) return false;
    serializeJsonPretty(doc, f);
    f.close();
    return true;
}

bool transmitSavedSignal(const SavedSignal& s) {
    bool ok = false;
    if (s.protocol == "EV1527" || s.raw_vals.empty()) {
        ok = g_rf.sendEv1527(s.code, s.pulse_us ? s.pulse_us : 350, s.repeats ? s.repeats : 4);
    } else {
        std::vector<rmt_symbol_word_t> syms(s.raw_vals.size());
        for (size_t i = 0; i < s.raw_vals.size(); ++i) {
            syms[i].val = s.raw_vals[i];
        }
        ok = g_rf.sendRaw(syms.data(), syms.size(), s.repeats ? s.repeats : 2);
    }
    if (ok) {
        g_txCount++;
        M5.Speaker.tone(1850, 55);
    }
    return ok;
}

void saveCurrentCapture() {
    if (!g_hasRx || g_lastRx.symbol_count == 0) {
        g_toast = "尚未捕获到可保存的 433MHz 信号.";
        drawLeftPanel();
        return;
    }
    if (g_signals.size() >= MAX_SIGNALS) {
        g_toast = "信号库已满 (最多 32). 请先删除一项.";
        drawLeftPanel();
        return;
    }

    SavedSignal s;
    String nm = g_nameInput;
    nm.trim();
    if (nm.isEmpty()) {
        char autoName[32];
        if (g_lastRx.decoded.valid) {
            snprintf(autoName, sizeof(autoName), "RF_%06lX", (unsigned long)g_lastRx.decoded.code);
        } else {
            snprintf(autoName, sizeof(autoName), "RAW_%lu", (unsigned long)(g_signals.size() + 1));
        }
        nm = autoName;
    }
    s.name = nm;
    if (g_lastRx.decoded.valid) {
        s.protocol = "EV1527";
        s.code = g_lastRx.decoded.code;
        s.pulse_us = g_lastRx.decoded.pulse_us ? (uint16_t)g_lastRx.decoded.pulse_us : 350;
        s.repeats = 4;
    } else {
        s.protocol = "RAW";
        s.repeats = 2;
        s.raw_vals.reserve(g_lastRx.symbol_count);
        for (size_t i = 0; i < g_lastRx.symbol_count; ++i) {
            s.raw_vals.push_back(g_lastRx.symbols[i].val);
        }
    }

    // Update if same name exists, else append
    int existing = -1;
    for (size_t i = 0; i < g_signals.size(); ++i) {
        if (g_signals[i].name == s.name) {
            existing = (int)i;
            break;
        }
    }
    if (existing >= 0) {
        s.webhook_event = g_signals[existing].webhook_event;
        g_signals[existing] = s;
        g_selectedIdx = existing;
    } else {
        g_signals.push_back(s);
        g_selectedIdx = (int)g_signals.size() - 1;
        g_page = g_selectedIdx / CARDS_PER_PAGE;
    }

    g_nameInput = "";
    bool saved = saveSignalsToSd();
    g_toast = saved ? (String("已保存 '") + s.name + "' 至 /rf433_signals.json")
                    : (String("已存入 '") + s.name + "' 至 RAM (SD 离线)");
    M5.Speaker.tone(1320, 70);
    drawLeftPanel();
    drawRightPanel();
}

void triggerBridgeWebhookIfMatched(const Rf433Capture& cap) {
    if (!g_wifiOk || g_cfg.bridge_url.isEmpty() || !cap.decoded.valid) return;

    uint32_t now = millis();
    if (cap.decoded.code == g_lastWebhookCode && (now - g_lastWebhookMs) < 1500) {
        return;  // 1.5s debounce for multi-repeat RF remotes
    }

    String matchedName = "";
    String matchedEvent = "";
    for (const auto& s : g_signals) {
        if (s.protocol == "EV1527" && s.code == cap.decoded.code) {
            matchedName = s.name;
            matchedEvent = s.webhook_event;
            break;
        }
    }

    if (matchedEvent.isEmpty() && !g_cfg.forward_all_rf_rx) {
        return;
    }

    g_lastWebhookCode = cap.decoded.code;
    g_lastWebhookMs = now;

    HTTPClient http;
    String url = g_cfg.bridge_url + "/api/rf_event";
    http.setTimeout(2000);
    if (!http.begin(url)) return;
    http.addHeader("Content-Type", "application/json");
    if (!g_cfg.api_key.isEmpty()) {
        http.addHeader("X-Api-Key", g_cfg.api_key);
    }

    JsonDocument payload;
    payload["device"] = g_cfg.device_name;
    payload["signal"] = matchedName.isEmpty() ? "unknown" : matchedName;
    payload["event"] = matchedEvent.isEmpty() ? "rf_raw_code" : matchedEvent;
    char hexBuf[16];
    snprintf(hexBuf, sizeof(hexBuf), "0x%06lX", (unsigned long)cap.decoded.code);
    payload["code"] = hexBuf;
    payload["pulse_us"] = cap.decoded.pulse_us;

    String body;
    serializeJson(payload, body);
    int httpCode = http.POST(body);
    http.end();

    if (httpCode >= 200 && httpCode < 300) {
        g_toast = String("Webhook -> ") + (matchedEvent.isEmpty() ? String(hexBuf) : matchedEvent) + " (HTTP " + httpCode + ")";
    } else {
        g_toast = String("Webhook 失败 (HTTP ") + httpCode + ")";
    }
}

bool checkApiAuth() {
    if (g_cfg.api_key.isEmpty()) return true;
    if (g_server.hasHeader("X-Api-Key") && g_server.header("X-Api-Key") == g_cfg.api_key) return true;
    if (g_server.hasArg("key") && g_server.arg("key") == g_cfg.api_key) return true;
    g_server.send(401, "application/json", "{\"ok\":false,\"error\":\"unauthorized\"}");
    return false;
}

void setupWebServer() {
    const char* headerKeys[] = {"X-Api-Key"};
    g_server.collectHeaders(headerKeys, 1);

    g_server.on("/", HTTP_GET, []() {
        String html = F(
            "<!doctype html><html lang='zh-CN'><head><meta charset='utf-8'>"
            "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<title>Tab5 RF433 网关</title>"
            "<style>body{font-family:system-ui,sans-serif;background:#0f172a;color:#e2e8f0;margin:20px;}"
            ".grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(180px,1fr));gap:12px;margin-top:16px;}"
            "button{background:#0284c7;color:#fff;border:0;border-radius:10px;padding:14px;font-size:15px;cursor:pointer;}"
            "button:hover{background:#0369a1;} .meta{font-size:12px;color:#94a3b8;margin-top:4px;}</style></head><body>"
            "<h2>M5Stack Tab5 — 433MHz 网关</h2><div id='st'>加载中...</div><div class='grid' id='g'></div>"
            "<script>"
            "async function load(){const r=await fetch('/api/signals');const d=await r.json();"
            "document.getElementById('st').textContent='信号数: '+d.signals.length+' | 电量: '+d.battery_pct+'% | IP: '+d.ip;"
            "const g=document.getElementById('g');g.innerHTML='';"
            "d.signals.forEach(s=>{const b=document.createElement('button');"
            "b.innerHTML='<div><b>'+s.name+'</b></div><div class=\"meta\">'+s.protocol+' '+s.code+'</div>';"
            "b.onclick=async()=>{await fetch('/api/tx?name='+encodeURIComponent(s.name),{method:'POST'});};"
            "g.appendChild(b);});} load();"
            "</script></body></html>");
        g_server.send(200, "text/html; charset=utf-8", html);
    });

    g_server.on("/api/status", HTTP_GET, []() {
        JsonDocument doc;
        doc["ok"] = true;
        doc["device"] = g_cfg.device_name;
        doc["ip"] = WiFi.localIP().toString();
        doc["rssi"] = WiFi.RSSI();
        doc["battery_pct"] = M5.Power.getBatteryLevel();
        doc["battery_mv"] = M5.Power.getBatteryVoltage();
        doc["sd_ok"] = g_sdOk;
        doc["kb_online"] = g_kbOnline;
        doc["signal_count"] = g_signals.size();
        doc["rx_count"] = g_rxCount;
        doc["tx_count"] = g_txCount;
        String out;
        serializeJson(doc, out);
        g_server.send(200, "application/json", out);
    });

    g_server.on("/api/signals", HTTP_GET, []() {
        JsonDocument doc;
        doc["ok"] = true;
        doc["ip"] = WiFi.localIP().toString();
        doc["battery_pct"] = M5.Power.getBatteryLevel();
        JsonArray arr = doc["signals"].to<JsonArray>();
        for (const auto& s : g_signals) {
            JsonObject o = arr.add<JsonObject>();
            o["name"] = s.name;
            o["protocol"] = s.protocol;
            char hexBuf[16];
            snprintf(hexBuf, sizeof(hexBuf), "0x%06lX", (unsigned long)s.code);
            o["code"] = hexBuf;
            o["pulse_us"] = s.pulse_us;
            o["webhook_event"] = s.webhook_event;
        }
        String out;
        serializeJson(doc, out);
        g_server.send(200, "application/json", out);
    });

    auto handleTx = []() {
        if (!checkApiAuth()) return;
        if (g_server.hasArg("name")) {
            String target = g_server.arg("name");
            for (const auto& s : g_signals) {
                if (s.name == target) {
                    bool ok = transmitSavedSignal(s);
                    g_toast = String("API 发射 '") + s.name + (ok ? "' 成功" : "' 失败");
                    drawLeftPanel();
                    g_server.send(ok ? 200 : 500, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
                    return;
                }
            }
            g_server.send(404, "application/json", "{\"ok\":false,\"error\":\"signal not found\"}");
            return;
        }
        if (g_server.hasArg("code")) {
            uint32_t code = strtoul(g_server.arg("code").c_str(), nullptr, 0);
            uint16_t pulse = g_server.hasArg("pulse") ? (uint16_t)g_server.arg("pulse").toInt() : 350;
            uint8_t reps = g_server.hasArg("repeats") ? (uint8_t)g_server.arg("repeats").toInt() : 4;
            bool ok = g_rf.sendEv1527(code, pulse, reps);
            if (ok) {
                g_txCount++;
                M5.Speaker.tone(1850, 55);
            }
            char msg[80];
            snprintf(msg, sizeof(msg), "API 发射 EV1527 0x%06lX %s", (unsigned long)code, ok ? "成功" : "失败");
            g_toast = msg;
            drawLeftPanel();
            g_server.send(ok ? 200 : 500, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
            return;
        }
        g_server.send(400, "application/json", "{\"ok\":false,\"error\":\"pass ?name= or ?code=\"}");
    };

    g_server.on("/api/tx", HTTP_POST, handleTx);
    g_server.on("/api/tx", HTTP_GET, handleTx);
    g_server.begin();
}

void drawTopBar() {
    auto& d = M5.Display;
    d.fillRect(0, 0, SCREEN_W, TOP_H, 0x0842);
    d.drawFastHLine(0, TOP_H - 1, SCREEN_W, 0x39E7);

    d.setFont(&fonts::efontCN_16);
    d.setTextSize(1.5f);
    d.setTextColor(0x07FF, 0x0842);
    d.setCursor(16, 14);
    d.print("Tab5 433MHz 射频工作台 & Wi-Fi 网关");

    d.setTextSize(1.2f);
    d.setTextColor(0xCE79, 0x0842);
    d.setCursor(520, 18);
    if (g_wifiOk) {
        d.printf("IP: %s  ", WiFi.localIP().toString().c_str());
    } else {
        d.print("WiFi: 离线  ");
    }
    d.printf("SD:%s  键盘:%s  电量:%ld%%",
             g_sdOk ? "正常" : "无", g_kbOnline ? "在线" : "离线", (long)M5.Power.getBatteryLevel());
}

void drawLeftPanel() {
    auto& d = M5.Display;
    d.fillRoundRect(LEFT_X, LEFT_Y, LEFT_W, LEFT_H, 10, 0x0841);
    d.drawRoundRect(LEFT_X, LEFT_Y, LEFT_W, LEFT_H, 10, 0x39E7);

    d.setFont(&fonts::efontCN_16);
    d.setTextSize(1.3f);
    d.setTextColor(0x07E0, 0x0841);
    d.setCursor(LEFT_X + 14, LEFT_Y + 12);
    d.printf("实时示波器 (RX:G%d TX:G%d)  RX:%lu TX:%lu",
             (int)g_rf.rxPin(), (int)g_rf.txPin(), (unsigned long)g_rxCount, (unsigned long)g_txCount);

    int wx = LEFT_X + 14;
    int wy = LEFT_Y + 42;
    int ww = LEFT_W - 28;
    int wh = 220;
    d.fillRect(wx, wy, ww, wh, TFT_BLACK);
    d.drawRect(wx, wy, ww, wh, 0x2965);

    for (int gx = wx + 60; gx < wx + ww; gx += 60) d.drawFastVLine(gx, wy + 1, wh - 2, 0x18E3);
    for (int gy = wy + 44; gy < wy + wh; gy += 44) d.drawFastHLine(wx + 1, gy, ww - 2, 0x18E3);

    if (g_hasRx && g_lastRx.symbol_count > 0) {
        uint32_t totalUs = 0;
        for (size_t i = 0; i < g_lastRx.symbol_count; ++i) {
            totalUs += g_lastRx.symbols[i].duration0 + g_lastRx.symbols[i].duration1;
        }
        totalUs = constrain(totalUs, 1000u, 45000u);
        int yHi = wy + 34, yLo = wy + wh - 34;
        uint32_t acc = 0;
        int px = wx + 2, py = yLo;

        for (size_t i = 0; i < g_lastRx.symbol_count && acc < totalUs; ++i) {
            const auto& s = g_lastRx.symbols[i];
            auto seg = [&](uint16_t lvl, uint16_t dur) {
                if (!dur) return;
                int y = lvl ? yHi : yLo;
                int nx = wx + 2 + (int)((uint64_t)(acc + dur) * (ww - 4) / totalUs);
                if (nx > wx + ww - 2) nx = wx + ww - 2;
                d.drawFastVLine(px, min(py, y), abs(y - py) + 1, 0x07E0);
                if (nx > px) d.drawFastHLine(px, y, nx - px, 0x07E0);
                px = nx;
                py = y;
                acc += dur;
            };
            seg(s.level0, s.duration0);
            seg(s.level1, s.duration1);
        }
    } else {
        d.setTextColor(0x7BEF, TFT_BLACK);
        d.setTextSize(1.4f);
        d.setCursor(wx + 100, wy + wh / 2 - 12);
        d.print("按下任意 433MHz 遥控器按键...");
    }

    // Decoded details
    int dy = wy + wh + 14;
    d.setTextSize(1.35f);
    if (g_hasRx) {
        if (g_lastRx.decoded.valid) {
            d.setTextColor(TFT_YELLOW, 0x0841);
            d.setCursor(LEFT_X + 16, dy);
            d.printf("EV1527/PT2262  编码: 0x%06lX", (unsigned long)g_lastRx.decoded.code);
            d.setTextColor(0xAD55, 0x0841);
            d.setCursor(LEFT_X + 16, dy + 28);
            d.printf("脉宽: ~%lu us  |  RMT 符号数: %u",
                     (unsigned long)g_lastRx.decoded.pulse_us, (unsigned)g_lastRx.symbol_count);
        } else {
            d.setTextColor(TFT_ORANGE, 0x0841);
            d.setCursor(LEFT_X + 16, dy);
            d.printf("原始捕获 (%u 个 RMT 符号)", (unsigned)g_lastRx.symbol_count);
            d.setTextColor(0xAD55, 0x0841);
            d.setCursor(LEFT_X + 16, dy + 28);
            d.print("可保存为 RAW, 或点按[回放原始].");
        }
    } else {
        d.setTextColor(0xAD55, 0x0841);
        d.setCursor(LEFT_X + 16, dy);
        d.print("捕获 433MHz -> 用键盘命名 -> 保存到 SD");
    }

    // Keyboard Name Input Box
    int iy = LEFT_Y + LEFT_H - 134;
    d.setTextColor(0xF81F, 0x0841);
    d.setTextSize(1.2f);
    d.setCursor(LEFT_X + 16, iy);
    d.print("信号名称 (在 70 键键盘输入, Enter = 保存):");

    d.fillRoundRect(LEFT_X + 14, iy + 24, LEFT_W - 28, 44, 8, TFT_BLACK);
    d.drawRoundRect(LEFT_X + 14, iy + 24, LEFT_W - 28, 44, 8, 0xF81F);
    d.setTextColor(0x07E0, TFT_BLACK);
    d.setTextSize(1.5f);
    d.setCursor(LEFT_X + 24, iy + 34);
    d.print(g_nameInput + "_");

    // Toast Bar
    d.fillRoundRect(LEFT_X + 14, LEFT_Y + LEFT_H - 48, LEFT_W - 28, 36, 8, 0x18E3);
    d.setTextColor(TFT_WHITE, 0x18E3);
    d.setTextSize(1.1f);
    d.setCursor(LEFT_X + 22, LEFT_Y + LEFT_H - 38);
    d.print(fitText(d, g_toast, LEFT_W - 44));
}

void drawRightPanel() {
    auto& d = M5.Display;
    d.fillRoundRect(RIGHT_X, RIGHT_Y, RIGHT_W, RIGHT_H, 10, 0x0841);
    d.drawRoundRect(RIGHT_X, RIGHT_Y, RIGHT_W, RIGHT_H, 10, 0x39E7);

    int totalPages = max(1, (int)((g_signals.size() + CARDS_PER_PAGE - 1) / CARDS_PER_PAGE));
    if (g_page >= totalPages) g_page = totalPages - 1;

    d.setFont(&fonts::efontCN_16);
    d.setTextSize(1.3f);
    d.setTextColor(0x07FF, 0x0841);
    d.setCursor(RIGHT_X + 14, RIGHT_Y + 12);
    d.printf("已存信号库 (%u/%u)  第 %d/%d 页  [点按发射]",
             (unsigned)g_signals.size(), (unsigned)MAX_SIGNALS, g_page + 1, totalPages);

    if (g_signals.empty()) {
        d.setTextColor(0x7BEF, 0x0841);
        d.setTextSize(1.3f);
        d.setCursor(RIGHT_X + 40, RIGHT_Y + 220);
        d.print("暂无信号. 请捕获一个或加载 /rf433_signals.json");
        return;
    }

    int startIdx = g_page * CARDS_PER_PAGE;
    int colW = (RIGHT_W - 42) / 2;
    int cardH = 108;

    for (int slot = 0; slot < CARDS_PER_PAGE; ++slot) {
        int idx = startIdx + slot;
        if (idx >= (int)g_signals.size()) break;

        int col = slot % 2;
        int row = slot / 2;
        int cx = RIGHT_X + 14 + col * (colW + 14);
        int cy = RIGHT_Y + 46 + row * (cardH + 14);

        const auto& s = g_signals[idx];
        bool sel = (idx == g_selectedIdx);
        uint16_t bg = sel ? 0x1249 : 0x18E3;
        uint16_t border = sel ? 0x07FF : 0x4A69;

        d.fillRoundRect(cx, cy, colW, cardH, 10, bg);
        d.drawRoundRect(cx, cy, colW, cardH, 10, border);

        d.setTextColor(TFT_WHITE, bg);
        d.setTextSize(1.5f);
        d.setCursor(cx + 12, cy + 12);
        d.print(fitText(d, s.name, colW - 24));

        d.setTextColor(TFT_YELLOW, bg);
        d.setTextSize(1.2f);
        d.setCursor(cx + 12, cy + 48);
        if (s.protocol == "EV1527") {
            d.printf("EV1527  0x%06lX (%uus)", (unsigned long)s.code, (unsigned)s.pulse_us);
        } else {
            d.printf("RAW  %u 个符号", (unsigned)s.raw_vals.size());
        }

        if (!s.webhook_event.isEmpty()) {
            d.fillRoundRect(cx + 12, cy + 76, colW - 24, 22, 4, 0x04A0);
            d.setTextColor(TFT_WHITE, 0x04A0);
            d.setTextSize(1.0f);
            d.setCursor(cx + 18, cy + 79);
            d.printf("联动: %s", fitText(d, s.webhook_event, colW - 90).c_str());
        } else {
            d.setTextColor(0x9CF3, bg);
            d.setTextSize(1.0f);
            d.setCursor(cx + 12, cy + 79);
            d.print("点按卡片 -> 用 RF433T 发射");
        }
    }
}

void drawBottomBar() {
    auto& d = M5.Display;
    d.fillRect(0, SCREEN_H - BOT_H, SCREEN_W, BOT_H, 0x0842);
    d.drawFastHLine(0, SCREEN_H - BOT_H, SCREEN_W, 0x39E7);
    d.setFont(&fonts::efontCN_16);
    d.setTextSize(1.35f);
    for (int i = 0; i < NUM_BTNS; ++i) {
        const auto& b = g_btns[i];
        d.fillRoundRect(b.x, b.y, b.w, b.h, 8, b.bg);
        d.drawRoundRect(b.x, b.y, b.w, b.h, 8, TFT_WHITE);
        uint16_t fg = (b.bg == 0xF800 || b.bg == 0x4A69) ? TFT_WHITE : TFT_BLACK;
        d.setTextColor(fg, b.bg);
        int tw = d.textWidth(b.label);
        d.setCursor(b.x + (b.w - tw) / 2, b.y + 18);
        d.print(b.label);
    }
}

void drawAll() {
    drawTopBar();
    drawLeftPanel();
    drawRightPanel();
    drawBottomBar();
}

void handleTouch(int tx, int ty) {
    // 1. Bottom buttons
    for (int i = 0; i < NUM_BTNS; ++i) {
        const auto& b = g_btns[i];
        if (tx >= b.x && tx <= b.x + b.w && ty >= b.y && ty <= b.y + b.h) {
            switch (i) {
                case 0: saveCurrentCapture(); return;
                case 1:
                    if (g_hasRx && g_lastRx.symbol_count > 0) {
                        bool ok = g_rf.sendRaw(g_lastRx.symbols, g_lastRx.symbol_count, 3);
                        if (ok) { g_txCount++; M5.Speaker.tone(2100, 60); }
                        g_toast = ok ? "已回放捕获的 RAW 帧 (x3)." : "RAW 回放失败.";
                    } else {
                        g_toast = "没有可回放的已捕获信号.";
                    }
                    drawLeftPanel();
                    return;
                case 2:
                    if (g_rf.sendEv1527(0xA55A01, 350, 4)) {
                        g_txCount++;
                        M5.Speaker.tone(1700, 60);
                        g_toast = "已在 GPIO53 发送测试 EV1527 0xA55A01.";
                    }
                    drawLeftPanel();
                    return;
                case 3:
                    if (g_selectedIdx >= 0 && g_selectedIdx < (int)g_signals.size()) {
                        String removed = g_signals[g_selectedIdx].name;
                        g_signals.erase(g_signals.begin() + g_selectedIdx);
                        g_selectedIdx = -1;
                        saveSignalsToSd();
                        g_toast = "已删除 '" + removed + "'.";
                        drawLeftPanel();
                        drawRightPanel();
                    } else {
                        g_toast = "请先点按一张已保存的卡片以选中.";
                        drawLeftPanel();
                    }
                    return;
                case 4:
                    if (g_page > 0) { g_page--; drawRightPanel(); }
                    return;
                case 5: {
                    int totalPages = max(1, (int)((g_signals.size() + CARDS_PER_PAGE - 1) / CARDS_PER_PAGE));
                    if (g_page + 1 < totalPages) { g_page++; drawRightPanel(); }
                    return;
                }
            }
        }
    }

    // 2. Saved signal cards in right panel
    int startIdx = g_page * CARDS_PER_PAGE;
    int colW = (RIGHT_W - 42) / 2;
    int cardH = 108;
    for (int slot = 0; slot < CARDS_PER_PAGE; ++slot) {
        int idx = startIdx + slot;
        if (idx >= (int)g_signals.size()) break;
        int col = slot % 2;
        int row = slot / 2;
        int cx = RIGHT_X + 14 + col * (colW + 14);
        int cy = RIGHT_Y + 46 + row * (cardH + 14);
        if (tx >= cx && tx <= cx + colW && ty >= cy && ty <= cy + cardH) {
            g_selectedIdx = idx;
            bool ok = transmitSavedSignal(g_signals[idx]);
            g_toast = String("发射 '") + g_signals[idx].name + (ok ? "' 成功!" : "' 失败!");
            drawLeftPanel();
            drawRightPanel();
            return;
        }
    }
}

void processKeyboard() {
    m5_tab5_key_event_t ev;
    bool redraw = false;
    while (g_kbQueue && xQueueReceive(g_kbQueue, &ev, 0) == pdTRUE) {
        if (ev.type != M5_TAB5_KB_MODE_STRING || ev.str_len == 0) continue;
        char c0 = ev.str_data[0];
        if (strcasecmp(ev.str_data, "enter") == 0 || c0 == '\r' || c0 == '\n') {
            saveCurrentCapture();
            return;
        } else if (strcasecmp(ev.str_data, "esc") == 0 || c0 == 0x1B) {
            g_nameInput = "";
            redraw = true;
        } else if (strcasecmp(ev.str_data, "backspace") == 0 || strcasecmp(ev.str_data, "del") == 0 ||
                   c0 == 0x08 || c0 == 0x7F) {
            if (!g_nameInput.isEmpty()) {
                g_nameInput.remove(g_nameInput.length() - 1);
                redraw = true;
            }
        } else if (ev.str_len == 1 && c0 >= 32 && c0 <= 126 && g_nameInput.length() < 24) {
            g_nameInput += String(ev.str_data);
            redraw = true;
        }
    }
    if (redraw) drawLeftPanel();
}

}  // namespace

void setup() {
    auto cfg = M5.config();
    cfg.serial_baudrate = 115200;
    M5.begin(cfg);
    M5.Display.setRotation(3);
    M5.Display.setBrightness(210);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Speaker.setVolume(150);

    g_kbQueue = xQueueCreate(16, sizeof(m5_tab5_key_event_t));

    // Mount SD & load config + signal library
    g_sdOk = tab5_common::mountSdCard();
    if (g_sdOk) {
        tab5_common::loadConfigFromSd(g_cfg);
        loadSignalsFromSd();
    }

    // Init RF433 RMT TX/RX
    g_rf.begin(TAB5_RF433_TX_PIN, TAB5_RF433_RX_PIN);

    // Init Tab5 Keyboard on independent Wire1
    if (g_kb.begin(&Wire1, M5_TAB5_KB_DEFAULT_ADDR, M5_TAB5_KB_DEFAULT_SDA, M5_TAB5_KB_DEFAULT_SCL,
                   M5_TAB5_KB_I2C_FREQ_100K, M5_TAB5_KB_DEFAULT_INT, M5_TAB5_KB_INT_MODE_POLLING) == M5_TAB5_KB_OK) {
        g_kbOnline = true;
        g_kb.setBrightness(30);
        g_kb.setRGBMode(M5_TAB5_KB_RGB_MODE_CUSTOM);
        g_kb.setBothRGB(0, 100, 140);
        g_kb.enableStringMode(onKeyCallback, nullptr);
    }

    drawAll();

    // Connect Wi-Fi (ESP32-C6 via SDIO) with multi-SSID auto-failover (Home -> Phone Hotspots)
    if (!g_cfg.wifi_list.empty()) {
        g_toast = "正在扫描 Wi-Fi (" + String((unsigned)g_cfg.wifi_list.size()) + " 个配置)...";
        drawLeftPanel();
        g_wifiOk = tab5_common::connectWiFi(g_cfg, 9000);
        if (g_wifiOk) {
            setupWebServer();
            g_toast = "Wi-Fi [" + g_cfg.wifi_ssid + "] http://" + WiFi.localIP().toString() + "/";
        } else {
            g_toast = "Wi-Fi 离线 (本地 433 + SD 信号库仍可正常使用).";
        }
        drawTopBar();
        drawLeftPanel();
    }
}

void loop() {
    M5.update();
    if (g_wifiOk) {
        g_server.handleClient();
    }

    Rf433Capture cap;
    if (g_rf.pollReceive(cap)) {
        g_lastRx = cap;
        g_hasRx = true;
        g_rxCount++;
        if (cap.decoded.valid) {
            g_toast = "已捕获 EV1527 信号! 输入名称并按 Enter 保存.";
            triggerBridgeWebhookIfMatched(cap);
        } else {
            g_toast = "已捕获 RAW 433MHz 脉冲串.";
        }
        drawLeftPanel();
    }

    if (g_kbOnline) g_kb.poll();
    processKeyboard();

    auto t = M5.Touch.getDetail();
    if (t.wasPressed()) {
        handleTouch(t.x, t.y);
    }

    if (millis() - g_lastTelemetryMs >= 2000) {
        g_lastTelemetryMs = millis();
        drawTopBar();
    }
    delay(8);
}
