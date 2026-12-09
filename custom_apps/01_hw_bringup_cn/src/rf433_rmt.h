#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include "driver/rmt_rx.h"
#include "driver/rmt_tx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

// M5Stack Tab5 Grove Port A default pin mapping:
//   Yellow wire = GPIO53 -> Unit RF433T (SYN115 TX, White=NC)
//   White  wire = GPIO54 -> Unit RF433R (SYN531R RX, Yellow=NC)
static constexpr gpio_num_t TAB5_RF433_TX_PIN = GPIO_NUM_53;
static constexpr gpio_num_t TAB5_RF433_RX_PIN = GPIO_NUM_54;

static constexpr size_t RF433_MAX_SYMBOLS = 256;

struct Rf433DecodedFrame {
    bool valid = false;
    char protocol[24] = "RAW";
    uint32_t code = 0;
    uint8_t bit_count = 0;
    uint32_t pulse_us = 0;  // Estimated short-pulse width T (us)
};

struct Rf433Capture {
    size_t symbol_count = 0;
    rmt_symbol_word_t symbols[RF433_MAX_SYMBOLS];
    uint32_t timestamp_ms = 0;
    Rf433DecodedFrame decoded;
};

class Rf433Rmt {
public:
    bool begin(gpio_num_t txPin = TAB5_RF433_TX_PIN, gpio_num_t rxPin = TAB5_RF433_RX_PIN) {
        _txPin = txPin;
        _rxPin = rxPin;

        _rxQueue = xQueueCreate(2, sizeof(size_t));
        if (!_rxQueue) return false;

        // 1. Configure RMT TX channel (1 MHz -> 1 us per tick)
        rmt_tx_channel_config_t txCfg = {};
        txCfg.gpio_num = _txPin;
        txCfg.clk_src = RMT_CLK_SRC_DEFAULT;
        txCfg.resolution_hz = 1000000;
        txCfg.mem_block_symbols = 96;
        txCfg.trans_queue_depth = 4;
        txCfg.flags.invert_out = false;
        txCfg.flags.with_dma = false;

        if (rmt_new_tx_channel(&txCfg, &_txChan) != ESP_OK) return false;

        rmt_copy_encoder_config_t encCfg = {};
        if (rmt_new_copy_encoder(&encCfg, &_copyEnc) != ESP_OK) return false;
        if (rmt_enable(_txChan) != ESP_OK) return false;

        // 2. Configure RMT RX channel (1 MHz -> 1 us per tick)
        rmt_rx_channel_config_t rxCfg = {};
        rxCfg.gpio_num = _rxPin;
        rxCfg.clk_src = RMT_CLK_SRC_DEFAULT;
        rxCfg.resolution_hz = 1000000;
        rxCfg.mem_block_symbols = 96;
        rxCfg.flags.invert_in = false;
        rxCfg.flags.with_dma = false;

        if (rmt_new_rx_channel(&rxCfg, &_rxChan) != ESP_OK) return false;

        rmt_rx_event_callbacks_t cbs = {};
        cbs.on_recv_done = &Rf433Rmt::onRxDoneISR;
        if (rmt_rx_register_event_callbacks(_rxChan, &cbs, this) != ESP_OK) return false;
        if (rmt_enable(_rxChan) != ESP_OK) return false;

        _initialized = true;
        return armReceive();
    }

    bool armReceive() {
        if (!_initialized || !_rxChan) return false;
        rmt_receive_config_t recvCfg = {};
        // Keep hardware min glitch <= 3 us (safe for ESP32-P4 8-bit filter register)
        recvCfg.signal_range_min_ns = 3000;
        // 15 ms idle marks end of a 433 OOK frame
        recvCfg.signal_range_max_ns = 15000000;
        return rmt_receive(_rxChan, _dmaBuf, sizeof(_dmaBuf), &recvCfg) == ESP_OK;
    }

    // Non-blocking poll from loop(); returns true if a meaningful RF frame arrived
    bool pollReceive(Rf433Capture& out) {
        if (!_initialized || !_rxQueue) return false;
        size_t numSymbols = 0;
        if (xQueueReceive(_rxQueue, &numSymbols, 0) != pdTRUE) {
            return false;
        }

        // Copy out before re-arming receiver
        size_t copyCount = numSymbols > RF433_MAX_SYMBOLS ? RF433_MAX_SYMBOLS : numSymbols;
        memcpy(out.symbols, _dmaBuf, copyCount * sizeof(rmt_symbol_word_t));
        out.symbol_count = copyCount;
        out.timestamp_ms = millis();

        // Immediately re-arm RX
        armReceive();

        // Filter out pure RF background static bursts (short noise < 16 symbols)
        if (copyCount < 16) {
            return false;
        }

        // Reject frames where average pulse is tiny noise (< 120 us)
        uint32_t validPulses = 0;
        for (size_t i = 0; i < copyCount; ++i) {
            if (out.symbols[i].duration0 >= 120 && out.symbols[i].duration1 >= 120) {
                validPulses++;
            }
        }
        if (validPulses < 12) {
            return false;
        }

        out.decoded = tryDecodeEv1527(out.symbols, copyCount);
        return true;
    }

    // Transmit a standard 24-bit EV1527 / PT2262 OOK test packet
    bool sendEv1527(uint32_t code24, uint16_t pulseUs = 350, uint8_t repeats = 4) {
        if (!_initialized || !_txChan || !_copyEnc) return false;

        // 24 data bits + 1 sync symbol = 25 symbols per frame
        static rmt_symbol_word_t txBuf[25];
        for (int i = 0; i < 24; ++i) {
            bool bit = (code24 >> (23 - i)) & 0x01;
            if (bit) {
                txBuf[i].level0 = 1;
                txBuf[i].duration0 = pulseUs * 3;
                txBuf[i].level1 = 0;
                txBuf[i].duration1 = pulseUs;
            } else {
                txBuf[i].level0 = 1;
                txBuf[i].duration0 = pulseUs;
                txBuf[i].level1 = 0;
                txBuf[i].duration1 = pulseUs * 3;
            }
        }
        // Sync pulse: 1T HIGH + 31T LOW
        txBuf[24].level0 = 1;
        txBuf[24].duration0 = pulseUs;
        txBuf[24].level1 = 0;
        txBuf[24].duration1 = pulseUs * 31;

        rmt_transmit_config_t txCfg = {};
        txCfg.loop_count = 0;
        txCfg.flags.eot_level = 0;

        for (uint8_t r = 0; r < repeats; ++r) {
            if (rmt_transmit(_txChan, _copyEnc, txBuf, sizeof(txBuf), &txCfg) != ESP_OK) {
                return false;
            }
            rmt_tx_wait_all_done(_txChan, 200);
        }
        return true;
    }

    // Replay raw captured RMT symbols verbatim
    bool sendRaw(const rmt_symbol_word_t* symbols, size_t count, uint8_t repeats = 2) {
        if (!_initialized || !_txChan || !_copyEnc || !symbols || count == 0) return false;
        rmt_transmit_config_t txCfg = {};
        txCfg.loop_count = 0;
        txCfg.flags.eot_level = 0;

        for (uint8_t r = 0; r < repeats; ++r) {
            if (rmt_transmit(_txChan, _copyEnc, symbols, count * sizeof(rmt_symbol_word_t), &txCfg) != ESP_OK) {
                return false;
            }
            rmt_tx_wait_all_done(_txChan, 500);
            delay(10);
        }
        return true;
    }

    bool isInitialized() const { return _initialized; }
    gpio_num_t txPin() const { return _txPin; }
    gpio_num_t rxPin() const { return _rxPin; }

private:
    static bool IRAM_ATTR onRxDoneISR(rmt_channel_handle_t, const rmt_rx_done_event_data_t* edata, void* user_data) {
        auto* self = static_cast<Rf433Rmt*>(user_data);
        BaseType_t highTaskWakeup = pdFALSE;
        size_t count = edata->num_symbols;
        xQueueSendFromISR(self->_rxQueue, &count, &highTaskWakeup);
        return highTaskWakeup == pdTRUE;
    }

    // Heuristic decoder for 24-bit EV1527 / PT2262 OOK (1:3 vs 3:1 duty ratio)
    static Rf433DecodedFrame tryDecodeEv1527(const rmt_symbol_word_t* syms, size_t n) {
        Rf433DecodedFrame res;
        if (n < 24) return res;

        // Try scanning for 24 consecutive valid OOK bit symbols
        for (size_t start = 0; start + 24 <= n; ++start) {
            uint32_t code = 0;
            uint32_t shortSum = 0;
            bool ok = true;

            for (size_t i = 0; i < 24; ++i) {
                const auto& s = syms[start + i];
                uint32_t hi = (s.level0 == 1) ? s.duration0 : s.duration1;
                uint32_t lo = (s.level0 == 1) ? s.duration1 : s.duration0;

                if (hi < 120 || lo < 120 || hi > 3000 || lo > 3000) {
                    ok = false;
                    break;
                }

                // Bit '1': hi ~= 3 * lo ; Bit '0': lo ~= 3 * hi
                if (hi >= lo * 2 && hi <= lo * 5) {
                    code = (code << 1) | 1u;
                    shortSum += lo;
                } else if (lo >= hi * 2 && lo <= hi * 5) {
                    code = (code << 1);
                    shortSum += hi;
                } else {
                    ok = false;
                    break;
                }
            }

            if (ok) {
                res.valid = true;
                strncpy(res.protocol, "EV1527/PT2262", sizeof(res.protocol) - 1);
                res.code = code;
                res.bit_count = 24;
                res.pulse_us = shortSum / 24;
                return res;
            }
        }
        return res;
    }

    bool _initialized = false;
    gpio_num_t _txPin = TAB5_RF433_TX_PIN;
    gpio_num_t _rxPin = TAB5_RF433_RX_PIN;
    rmt_channel_handle_t _txChan = nullptr;
    rmt_channel_handle_t _rxChan = nullptr;
    rmt_encoder_handle_t _copyEnc = nullptr;
    QueueHandle_t _rxQueue = nullptr;
    rmt_symbol_word_t _dmaBuf[RF433_MAX_SYMBOLS] = {};
};
