#pragma once
#include "config.h"
#include <atomic>
#include <cstdint>
#include <driver/gpio.h>
#include <driver/rmt_tx.h>
#include <driver/rmt_encoder.h>
#include <esp_timer.h>

namespace lamp {
// Personalize the 24 bits and 3 decimal microseconds locally, never in CI.
// Volatile reads ensure the compiler does not fold the unconfigured defaults.
inline const char slot[] __attribute__((used)) = "C3-RF2[????????????????????????:000]";
inline rmt_symbol_word_t wave[151]{};
inline rmt_channel_handle_t tx = nullptr;
inline rmt_encoder_handle_t encoder = nullptr;
inline bool ready = false;
inline std::atomic_flag busy = ATOMIC_FLAG_INIT;

inline bool build(const volatile char* data) {
    for (int i = 0; i < 24; ++i)
        if (data[i] != '0' && data[i] != '1') return false;
    if (data[24] != ':' || data[28] != ']') return false;
    int u = 0;
    for (int i = 25; i < 28; ++i) {
        if (data[i] < '0' || data[i] > '9') return false;
        u = u * 10 + data[i] - '0';
    }
    if (u < 300 || u > 500) return false;
    int n = 0;
    auto add = [&](int a, int b) {
        auto& s = wave[n++];
        s.level0 = 1;
        s.duration0 = a*u;
        s.level1 = 0;
        s.duration1 = b*u;
    };
    for (int f = 0; f < 6; ++f) {
        add(1,31);
        for (int i = 0; i < 24; ++i) {
            bool one = data[i] == '1';
            add(one ? 3 : 1, one ? 1 : 3);
        }
    }
    add(1,31);
    return n == 151;
}

inline void begin() {
    constexpr gpio_num_t pin = LAMP_TX_GPIO;
    if (gpio_set_level(pin, 0) != ESP_OK ||
        gpio_set_direction(pin, GPIO_MODE_OUTPUT) != ESP_OK ||
        !build(slot + 7)) return;
    rmt_tx_channel_config_t cfg{};
    cfg.gpio_num = pin;
    cfg.clk_src = RMT_CLK_SRC_DEFAULT;
    cfg.resolution_hz = 1000000;
    cfg.mem_block_symbols = 48;
    cfg.trans_queue_depth = 1;
    rmt_copy_encoder_config_t cp{};
    if (rmt_new_tx_channel(&cfg, &tx) == ESP_OK &&
        rmt_new_copy_encoder(&cp, &encoder) == ESP_OK &&
        rmt_enable(tx) == ESP_OK) {
        ready = true;
        return;
    }
    if (encoder) rmt_del_encoder(encoder);
    if (tx) rmt_del_channel(tx);
    gpio_set_level(pin, 0);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
}

// Both voice and local USB requests share one rate limit. Never auto-retry.
inline const char* toggle() {
    if (!ready) return "unavailable";
    if (busy.test_and_set()) return "busy";
    static int64_t next = 0;
    auto now = esp_timer_get_time();
    const char* reply = "busy";
    if (now >= next && rmt_tx_wait_all_done(tx, 0) == ESP_OK) {
        rmt_transmit_config_t cfg{};
        cfg.flags.eot_level = 0;
        next = now + 3000000;
        reply = rmt_transmit(tx, encoder, wave, sizeof(wave), &cfg) == ESP_OK
            ? "queued" : "failed";
    }
    busy.clear();
    return reply;
}
}  // namespace lamp
