#pragma once
#include <cstdio>
#include <cstring>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <unistd.h>
#endif

namespace desk {
// No campus, NVS or direct motor commands on this port.
inline const char* execute(const char* line, cardboard::Head& head) {
    using namespace cardboard;
    if (std::strlen(line) < 16 || std::strncmp(line, "DH1 ", 4) || line[12] != ' ') return nullptr;
    if (std::strspn(line + 4, "0123456789abcdef") != 8) return nullptr;
    const char* cmd = line + 13;
#ifdef ESP_PLATFORM
    if (!std::strcmp(cmd, "ip")) {
        static char ip[20];
        esp_netif_ip_info_t info{};
        if (!desk_wifi::station(info)) return "offline";
        std::snprintf(ip,sizeof(ip),IPSTR,IP2STR(&info.ip));
        return ip;
    }
#endif
    if (!std::strcmp(cmd, "lamp")) return lamp::toggle();
    if (!std::strcmp(cmd, "hello")) return "C3";
    if (!std::strcmp(cmd, "happy")) head.face = Mood::Happy;
    else if (!std::strcmp(cmd, "wink")) head.face = Mood::Wink;
    else if (!std::strcmp(cmd, "nod") || !std::strcmp(cmd, "shake")) {
        if (head.paused.load()) return "paused";
        head.command = cmd[0] == 'n' ? Gesture::Nod : Gesture::Shake;
    } else return nullptr;
    return "ok";
}

struct Reader {
    char line[40]{};
    unsigned used = 0;
    bool reject = false;
    const char* feed(char c, cardboard::Head& head) {
        if (c == '\r' || c == '\n') {
            line[used] = 0;
            const char* reply = reject ? nullptr : execute(line, head);
            used = 0;
            reject = false;
            return reply;
        }
        if (c < 32 || c > 126 || used >= sizeof(line) - 1) reject = true;
        else line[used++] = c;
        return nullptr;
    }
};
#ifdef ESP_PLATFORM
inline void listen_task(void* arg) {
    auto& head = *static_cast<cardboard::Head*>(arg);
    Reader rx;
    char data[64];
    for (;;) {
        const auto n = ::read(STDIN_FILENO, data, sizeof(data));
        for (int i = 0; i < n; ++i) {
            if (auto response = rx.feed(data[i], head)) {
                std::printf("\nDH1! %.8s %s\n", rx.line + 4, response);
                std::fflush(stdout);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20) + 1);
    }
}
inline void begin(cardboard::Head* head) {
    if (xTaskCreate(listen_task, "desk_usb", 3072, head, 2, nullptr) != pdPASS)
        std::puts("DeskHub USB unavailable");
}
#endif
}  // namespace desk
