#include <Arduino.h>
#include <Wire.h>
#include <M5Unified.h>
#include "m5_tab5_keyboard.h"
#include "rf433_rmt.h"

// ============================================================================
// M5Stack Tab5 Bring-up & Hardware Verification Firmware
// Tests simultaneously:
//   1. 5" 1280x720 IPS Display + Capacitive Touch
//   2. Battery / INA226 Power + BMI270 IMU + Speaker
//   3. Tab5 70-Key Physical Keyboard on Ext.Port1 (Wire1: GPIO0/1, INT 50, 0x6D)
//   4. Unit RF433T (TX GPIO53 Yellow) & Unit RF433R (RX GPIO54 White) via RMT v2
// ============================================================================

// Keep LOADOUT OTA rollback active: pressing Reset returns cleanly to LOADOUT.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

m5::M5Tab5Keyboard g_kb;
Rf433Rmt g_rf;

bool g_kbOnline = false;
uint8_t g_kbVersion = 0;
uint8_t g_rgbStep = 0;

QueueHandle_t g_kbQueue = nullptr;

// Latest RF433 capture state
Rf433Capture g_lastRx;
bool g_hasRx = false;
uint32_t g_rxFrameCount = 0;
uint32_t g_txFrameCount = 0;
uint32_t g_testCodeCounter = 0xA55A01;

// Keyboard text log buffer
String g_kbTypedLine = "";
String g_kbLastEventInfo = "按下 Tab5 键盘任意键...";

// Status toast message
String g_toast = "就绪. 将 RF433R/T 接 Grove Port A, 键盘接 Ext.Port1.";
uint32_t g_lastTelemetryMs = 0;

// Layout constants (1280 x 720 landscape)
constexpr int SCREEN_W = 1280;
constexpr int SCREEN_H = 720;
constexpr int TOP_H = 64;
constexpr int BOT_H = 88;
constexpr int PAD = 16;

constexpr int LEFT_X = PAD;
constexpr int LEFT_Y = TOP_H + PAD;
constexpr int LEFT_W = 760;
constexpr int LEFT_H = SCREEN_H - TOP_H - BOT_H - PAD * 2;

constexpr int RIGHT_X = LEFT_X + LEFT_W + PAD;
constexpr int RIGHT_Y = LEFT_Y;
constexpr int RIGHT_W = SCREEN_W - RIGHT_X - PAD;
constexpr int RIGHT_H = LEFT_H;

// ---- zh-CN localization helpers (M5GFX built-in efontCN fonts) ----
// fontL replaces the original Font0 x2 (16px), fontM replaces Font0 x1.5 (12px).
inline void fontL(M5GFX& d) { d.setFont(&fonts::efontCN_16); d.setTextSize(1); }
inline void fontM(M5GFX& d) { d.setFont(&fonts::efontCN_12); d.setTextSize(1); }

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

struct TouchButton {
    int x, y, w, h;
    const char* label;
    uint16_t color;
};

constexpr int NUM_BUTTONS = 6;
TouchButton g_buttons[NUM_BUTTONS] = {
    {16,   SCREEN_H - BOT_H + 12, 200, 64, "发射 EV1527",  0x03EF},
    {228,  SCREEN_H - BOT_H + 12, 200, 64, "回放接收",  0x05E0},
    {440,  SCREEN_H - BOT_H + 12, 180, 64, "清除接收",   0x7BEF},
    {632,  SCREEN_H - BOT_H + 12, 200, 64, "键盘 RGB LED", 0xD81F},
    {844,  SCREEN_H - BOT_H + 12, 190, 64, "蜂鸣测试",  0xFD20},
    {1046, SCREEN_H - BOT_H + 12, 218, 64, "重扫键盘",  0x4A69},
};

// Called from M5Tab5Keyboard background polling task -> ONLY push into queue!
void onKeyboardEvent(m5_tab5_key_event_t ev, void*) {
    if (g_kbQueue) {
        xQueueSend(g_kbQueue, &ev, 0);
    }
}

void initKeyboard() {
    g_kbOnline = false;
    g_kb.end();
    // Ext.Port1 uses GPIO0 (SDA), GPIO1 (SCL), GPIO50 (INT) on Wire1 (I2C_NUM_1)
    auto err = g_kb.begin(&Wire1, M5_TAB5_KB_DEFAULT_ADDR, M5_TAB5_KB_DEFAULT_SDA, M5_TAB5_KB_DEFAULT_SCL,
                          M5_TAB5_KB_I2C_FREQ_100K, M5_TAB5_KB_DEFAULT_INT, M5_TAB5_KB_INT_MODE_POLLING);
    if (err == M5_TAB5_KB_OK) {
        g_kbOnline = true;
        g_kb.getVersion(&g_kbVersion);
        g_kb.setBrightness(35);
        g_kb.setRGBMode(M5_TAB5_KB_RGB_MODE_CUSTOM);
        g_kb.setBothRGB(0, 120, 60);  // Dim green = ready
        g_kb.enableStringMode(onKeyboardEvent, nullptr);
        g_toast = "Tab5 键盘已在线, 地址 0x6D (Wire1 GPIO0/1).";
    } else {
        g_toast = "未在 0x6D 检测到 Tab5 键盘 (请扣紧 Ext.Port1 后点击[重扫键盘]).";
    }
}

void drawTopBar() {
    auto& d = M5.Display;
    d.fillRect(0, 0, SCREEN_W, TOP_H, 0x10A2);
    d.drawFastHLine(0, TOP_H - 1, SCREEN_W, 0x39E7);

    d.setTextColor(TFT_WHITE, 0x10A2);
    fontL(d);
    d.setCursor(18, 12);
    d.print("M5Stack Tab5 开箱自检与 RF433 测试台");

    // Telemetry line
    int32_t batMv = M5.Power.getBatteryVoltage();
    int32_t batMa = M5.Power.getBatteryCurrent();
    int32_t batPct = M5.Power.getBatteryLevel();
    float ax = 0, ay = 0, az = 0;
    M5.Imu.getAccel(&ax, &ay, &az);

    fontM(d);
    d.setCursor(18, 40);
    d.setTextColor(0xAD55, 0x10A2);
    d.printf("电量: %ld%% (%ldmV %ldmA)   IMU: %.2f, %.2f, %.2f   RF TX:G%d RX:G%d   ",
             (long)batPct, (long)batMv, (long)batMa, ax, ay, az, (int)g_rf.txPin(), (int)g_rf.rxPin());

    // Keyboard pill on top-right
    uint16_t kbBg = g_kbOnline ? 0x04A0 : 0xA000;
    d.fillRoundRect(SCREEN_W - 250, 14, 232, 36, 8, kbBg);
    d.setTextColor(TFT_WHITE, kbBg);
    fontL(d);
    d.setCursor(SCREEN_W - 236, 24);
    if (g_kbOnline) {
        d.printf("键盘 OK v%u", g_kbVersion);
    } else {
        d.print("键盘离线");
    }
}

void drawRfPanel() {
    auto& d = M5.Display;
    d.fillRoundRect(LEFT_X, LEFT_Y, LEFT_W, LEFT_H, 12, 0x0841);
    d.drawRoundRect(LEFT_X, LEFT_Y, LEFT_W, LEFT_H, 12, 0x39E7);

    d.setTextColor(0x07FF, 0x0841);
    fontL(d);
    d.setCursor(LEFT_X + 16, LEFT_Y + 14);
    d.printf("433.92MHz RMT 示波器  |  接收:%lu  发射:%lu",
             (unsigned long)g_rxFrameCount, (unsigned long)g_txFrameCount);

    // Waveform box
    int wx = LEFT_X + 16;
    int wy = LEFT_Y + 54;
    int ww = LEFT_W - 32;
    int wh = 260;
    d.fillRect(wx, wy, ww, wh, TFT_BLACK);
    d.drawRect(wx, wy, ww, wh, 0x2965);

    // Subtle oscilloscope grid
    for (int gx = wx + 64; gx < wx + ww; gx += 64) {
        d.drawFastVLine(gx, wy + 1, wh - 2, 0x18E3);
    }
    for (int gy = wy + 52; gy < wy + wh; gy += 52) {
        d.drawFastHLine(wx + 1, gy, ww - 2, 0x18E3);
    }

    if (g_hasRx && g_lastRx.symbol_count > 0) {
        // Compute total duration (cap visualization window to <= 45 ms)
        uint32_t totalUs = 0;
        for (size_t i = 0; i < g_lastRx.symbol_count; ++i) {
            totalUs += g_lastRx.symbols[i].duration0 + g_lastRx.symbols[i].duration1;
        }
        if (totalUs < 1000) totalUs = 1000;
        if (totalUs > 45000) totalUs = 45000;

        int yHigh = wy + 44;
        int yLow = wy + wh - 44;
        uint32_t accUs = 0;
        int prevX = wx + 2;
        int prevY = yLow;

        for (size_t i = 0; i < g_lastRx.symbol_count && accUs < totalUs; ++i) {
            const auto& s = g_lastRx.symbols[i];

            auto drawHalf = [&](uint16_t lvl, uint16_t dur) {
                if (dur == 0) return;
                int y = lvl ? yHigh : yLow;
                int nextX = wx + 2 + (int)((uint64_t)(accUs + dur) * (ww - 4) / totalUs);
                if (nextX > wx + ww - 2) nextX = wx + ww - 2;
                d.drawFastVLine(prevX, min(prevY, y), abs(y - prevY) + 1, 0x07E0);
                if (nextX > prevX) {
                    d.drawFastHLine(prevX, y, nextX - prevX, 0x07E0);
                }
                prevX = nextX;
                prevY = y;
                accUs += dur;
            };

            drawHalf(s.level0, s.duration0);
            drawHalf(s.level1, s.duration1);
        }
    } else {
        d.setTextColor(0x7BEF, TFT_BLACK);
        fontL(d);
        d.setCursor(wx + 140, wy + wh / 2 - 10);
        d.print("等待 433MHz OOK/ASK 信号...");
    }

    // Decoded summary box
    int dy = wy + wh + 18;
    fontL(d);
    if (g_hasRx) {
        if (g_lastRx.decoded.valid) {
            d.setTextColor(0x07E0, 0x0841);
            d.setCursor(LEFT_X + 18, dy);
            d.printf("已解码: %s  (%u位)", g_lastRx.decoded.protocol, g_lastRx.decoded.bit_count);
            d.setTextColor(TFT_YELLOW, 0x0841);
            d.setCursor(LEFT_X + 18, dy + 34);
            d.printf("编码: 0x%06lX   基础 T: ~%lu us   符号数: %u",
                     (unsigned long)g_lastRx.decoded.code,
                     (unsigned long)g_lastRx.decoded.pulse_us,
                     (unsigned)g_lastRx.symbol_count);
        } else {
            d.setTextColor(TFT_ORANGE, 0x0841);
            d.setCursor(LEFT_X + 18, dy);
            d.printf("原始捕获: %u 个 RMT 符号 (非 EV1527 或不完整)", (unsigned)g_lastRx.symbol_count);
            d.setTextColor(0xCE79, 0x0841);
            d.setCursor(LEFT_X + 18, dy + 34);
            d.print("提示: 点击[回放接收]可通过 RF433T 重发原始脉冲.");
        }
    } else {
        d.setTextColor(0xAD55, 0x0841);
        d.setCursor(LEFT_X + 18, dy);
        d.print("1) 将任意 433MHz 遥控器对准 RF433R (GPIO54 白色)");
        d.setCursor(LEFT_X + 18, dy + 34);
        d.print("2) 或点击[发射 EV1527]配合 Grove Hub 做 TX->RX 环回!");
    }

    // Toast status bar at bottom of RF panel
    d.fillRoundRect(LEFT_X + 16, LEFT_Y + LEFT_H - 54, LEFT_W - 32, 40, 8, 0x18E3);
    d.setTextColor(TFT_WHITE, 0x18E3);
    fontM(d);
    d.setCursor(LEFT_X + 26, LEFT_Y + LEFT_H - 40);
    d.print(fitText(d, g_toast, LEFT_W - 52));
}

void drawKeyboardPanel() {
    auto& d = M5.Display;
    d.fillRoundRect(RIGHT_X, RIGHT_Y, RIGHT_W, RIGHT_H, 12, 0x0841);
    d.drawRoundRect(RIGHT_X, RIGHT_Y, RIGHT_W, RIGHT_H, 12, 0x39E7);

    d.setTextColor(0xF81F, 0x0841);
    fontL(d);
    d.setCursor(RIGHT_X + 16, RIGHT_Y + 14);
    d.print("Tab5 70键键盘");

    d.setTextColor(0xAD55, 0x0841);
    fontM(d);
    d.setCursor(RIGHT_X + 16, RIGHT_Y + 46);
    d.print("总线: Ext.Port1 (GPIO0/1, INT 50, 0x6D)");

    // Typed buffer box
    int bx = RIGHT_X + 16;
    int by = RIGHT_Y + 80;
    int bw = RIGHT_W - 32;
    int bh = 250;
    d.fillRect(bx, by, bw, bh, TFT_BLACK);
    d.drawRect(bx, by, bw, bh, 0x4A69);

    d.setTextColor(0x07E0, TFT_BLACK);
    fontL(d);
    d.setCursor(bx + 10, by + 12);
    d.setTextWrap(true, false);
    String displayStr = g_kbTypedLine.length() > 140
                            ? g_kbTypedLine.substring(g_kbTypedLine.length() - 140)
                            : g_kbTypedLine;
    d.print(displayStr + "_");

    // Last key event info
    d.setTextColor(TFT_CYAN, 0x0841);
    fontM(d);
    d.setCursor(RIGHT_X + 16, by + bh + 18);
    d.print("最近事件:");
    d.setTextColor(TFT_WHITE, 0x0841);
    d.setCursor(RIGHT_X + 16, by + bh + 44);
    d.print(fitText(d, g_kbLastEventInfo, RIGHT_W - 32));

    // Hardware checklist reminder
    d.setTextColor(0xAD55, 0x0841);
    d.setCursor(RIGHT_X + 16, RIGHT_Y + RIGHT_H - 96);
    d.print("快捷操作 (键盘在线时):");
    d.setCursor(RIGHT_X + 16, RIGHT_Y + RIGHT_H - 70);
    d.print("  输入任意内容 -> 上方回显");
    d.setCursor(RIGHT_X + 16, RIGHT_Y + RIGHT_H - 46);
    d.print("  Backspace / Enter -> 编辑/清除");
}

void drawButtons() {
    auto& d = M5.Display;
    d.fillRect(0, SCREEN_H - BOT_H, SCREEN_W, BOT_H, 0x10A2);
    d.drawFastHLine(0, SCREEN_H - BOT_H, SCREEN_W, 0x39E7);

    fontL(d);
    for (int i = 0; i < NUM_BUTTONS; ++i) {
        const auto& b = g_buttons[i];
        d.fillRoundRect(b.x, b.y, b.w, b.h, 10, b.color);
        d.drawRoundRect(b.x, b.y, b.w, b.h, 10, TFT_WHITE);
        d.setTextColor(TFT_BLACK, b.color);
        int textW = d.textWidth(b.label);
        d.setCursor(b.x + (b.w - textW) / 2, b.y + (b.h - 16) / 2);
        d.print(b.label);
    }
}

void handleButtonPress(int idx) {
    switch (idx) {
        case 0: {  // TX EV1527
            uint32_t code = g_testCodeCounter++;
            if (g_rf.sendEv1527(code, 350, 4)) {
                g_txFrameCount++;
                char msg[96];
                snprintf(msg, sizeof(msg), "已发射 EV1527 测试码 0x%06lX (GPIO%d).",
                         (unsigned long)code, (int)g_rf.txPin());
                g_toast = msg;
                M5.Speaker.tone(1800, 60);
            } else {
                g_toast = "RF433T 发射失败!";
            }
            drawRfPanel();
            break;
        }
        case 1: {  // REPLAY RX
            if (g_hasRx && g_lastRx.symbol_count > 0) {
                if (g_rf.sendRaw(g_lastRx.symbols, g_lastRx.symbol_count, 3)) {
                    g_txFrameCount++;
                    g_toast = "已回放上次捕获的原始 RF433 帧 (x3)!";
                    M5.Speaker.tone(2200, 80);
                } else {
                    g_toast = "原始回放失败!";
                }
            } else {
                g_toast = "尚未捕获 RF 帧. 请先接收信号.";
            }
            drawRfPanel();
            break;
        }
        case 2: {  // CLEAR RX
            g_hasRx = false;
            g_lastRx.symbol_count = 0;
            g_toast = "已清除 RX 示波器缓冲区.";
            drawRfPanel();
            break;
        }
        case 3: {  // KB RGB LED
            if (!g_kbOnline) {
                g_toast = "键盘离线, 请先点击[重扫键盘].";
            } else {
                static const uint8_t colors[5][3] = {
                    {180, 0, 0}, {0, 180, 0}, {0, 80, 220}, {180, 0, 180}, {0, 0, 0}
                };
                static const char* names[5] = {"红", "绿", "蓝", "品红", "关"};
                g_rgbStep = (g_rgbStep + 1) % 5;
                g_kb.setRGBMode(M5_TAB5_KB_RGB_MODE_CUSTOM);
                g_kb.setBothRGB(colors[g_rgbStep][0], colors[g_rgbStep][1], colors[g_rgbStep][2]);
                g_toast = String("键盘 RGB LED -> ") + names[g_rgbStep];
            }
            drawRfPanel();
            break;
        }
        case 4: {  // BEEP TEST
            M5.Speaker.setVolume(160);
            M5.Speaker.tone(1046, 100);
            delay(110);
            M5.Speaker.tone(1568, 140);
            g_toast = "扬声器蜂鸣测试 OK (1046Hz -> 1568Hz).";
            drawRfPanel();
            break;
        }
        case 5: {  // RESCAN KB
            initKeyboard();
            drawTopBar();
            drawRfPanel();
            drawKeyboardPanel();
            break;
        }
    }
}

void processKeyboardEvents() {
    m5_tab5_key_event_t ev;
    bool updated = false;
    while (g_kbQueue && xQueueReceive(g_kbQueue, &ev, 0) == pdTRUE) {
        updated = true;
        if (ev.type == M5_TAB5_KB_MODE_STRING && ev.str_len > 0) {
            char info[96];
            snprintf(info, sizeof(info), "STR mod=0x%02X len=%u data='%s'",
                     ev.str_modifier, ev.str_len, ev.str_data);
            g_kbLastEventInfo = info;

            if (strcasecmp(ev.str_data, "backspace") == 0 || strcasecmp(ev.str_data, "del") == 0 ||
                strcmp(ev.str_data, "\b") == 0 || ev.str_data[0] == 0x08 || ev.str_data[0] == 0x7F) {
                if (g_kbTypedLine.length() > 0) {
                    g_kbTypedLine.remove(g_kbTypedLine.length() - 1);
                }
            } else if (strcasecmp(ev.str_data, "enter") == 0 || strcasecmp(ev.str_data, "esc") == 0 ||
                       ev.str_data[0] == '\r' || ev.str_data[0] == '\n' || ev.str_data[0] == 0x1B) {
                g_kbTypedLine = "";
            } else if (ev.str_len == 1 && ev.str_data[0] >= 32 && ev.str_data[0] <= 126) {
                g_kbTypedLine += String(ev.str_data);
            } else {
                g_kbTypedLine += String("[") + String(ev.str_data) + "]";
            }
        } else {
            char info[96];
            snprintf(info, sizeof(info), "MODE=%d raw=0x%02X key=0x%02X",
                     (int)ev.type, ev.raw_data, ev.hid_key_code);
            g_kbLastEventInfo = info;
        }
    }
    if (updated) {
        drawKeyboardPanel();
    }
}

}  // namespace

void setup() {
    auto cfg = M5.config();
    cfg.serial_baudrate = 115200;
    M5.begin(cfg);

    M5.Display.setRotation(3);  // 1280 x 720 landscape (adjust 1 or 3 to match keyboard dock orientation)
    M5.Display.setBrightness(200);
    M5.Display.fillScreen(TFT_BLACK);
    M5.Speaker.setVolume(150);

    g_kbQueue = xQueueCreate(16, sizeof(m5_tab5_key_event_t));

    // Initialize RF433 RMT TX (GPIO53 Yellow) & RX (GPIO54 White)
    if (!g_rf.begin(TAB5_RF433_TX_PIN, TAB5_RF433_RX_PIN)) {
        g_toast = "警告: RF433 RMT 初始化失败! 请检查 GPIO53/54.";
    }

    // Initialize Tab5 Keyboard on independent Wire1 (GPIO0/1, INT 50, 0x6D)
    initKeyboard();

    drawTopBar();
    drawRfPanel();
    drawKeyboardPanel();
    drawButtons();

    Serial.println("[Tab5 Bring-up] Initialization complete.");
}

void loop() {
    M5.update();

    // 1. Poll 433MHz RMT RX
    Rf433Capture cap;
    if (g_rf.pollReceive(cap)) {
        g_lastRx = cap;
        g_hasRx = true;
        g_rxFrameCount++;
        if (cap.decoded.valid) {
            Serial.printf("[RF433 RX] %s code=0x%06lX T=%luus syms=%u\n",
                          cap.decoded.protocol, (unsigned long)cap.decoded.code,
                          (unsigned long)cap.decoded.pulse_us, (unsigned)cap.symbol_count);
            g_toast = "已捕获并解码 433MHz 帧!";
        } else {
            Serial.printf("[RF433 RX] RAW syms=%u\n", (unsigned)cap.symbol_count);
            g_toast = "已捕获原始 433MHz 脉冲序列.";
        }
        drawRfPanel();
    }

    // 2. Poll & process queued Tab5 Keyboard events
    if (g_kbOnline) g_kb.poll();
    processKeyboardEvents();

    // 3. Handle touch buttons
    auto t = M5.Touch.getDetail();
    if (t.wasPressed()) {
        for (int i = 0; i < NUM_BUTTONS; ++i) {
            const auto& b = g_buttons[i];
            if (t.x >= b.x && t.x <= b.x + b.w && t.y >= b.y && t.y <= b.y + b.h) {
                handleButtonPress(i);
                break;
            }
        }
    }

    // 4. Periodic top-bar telemetry refresh
    if (millis() - g_lastTelemetryMs >= 1000) {
        g_lastTelemetryMs = millis();
        drawTopBar();
    }

    delay(10);
}
