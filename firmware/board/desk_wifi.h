#pragma once
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "psa/crypto.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <unistd.h>

namespace desk_wifi {
// Replace only in the local application image, never provision via the network.
inline const char slot[] __attribute__((used)) = "C3-WIFI1[????????????????????????????????????????????????????????????????]";
inline constexpr uint16_t port = 42832;
inline constexpr auto alg = PSA_ALG_HMAC(PSA_ALG_SHA_256);
inline std::atomic<bool> started{false};

struct Frame {
    uint8_t magic[4], type, op, status;
    uint8_t nonce[16], challenge[16], mac[32];
};
static_assert(sizeof(Frame)==71);

inline int nibble(char x) {
    return x >= '0' && x <= '9' ? x-'0' : x >= 'a' && x <= 'f' ? x-'a'+10 : -1;
}
inline bool load_key(psa_key_id_t* key) {
    const volatile char* p=slot+9;
    uint8_t raw[32];
    for (int i=0; i<32; ++i) {
        int a=nibble(p[2*i]), b=nibble(p[2*i+1]);
        if (a<0 || b<0) return false;
        raw[i]=static_cast<uint8_t>((a<<4)|b);
    }
    if (psa_crypto_init()!=PSA_SUCCESS) return false;
    psa_key_attributes_t at=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&at,PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&at,256);
    psa_set_key_usage_flags(&at,PSA_KEY_USAGE_SIGN_MESSAGE|PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&at,alg);
    auto result=psa_import_key(&at,raw,sizeof(raw),key);
    psa_reset_key_attributes(&at);
    return result==PSA_SUCCESS;
}
inline bool station(esp_netif_ip_info_t& info) {
    auto* n=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!n) n=esp_netif_get_default_netif();
    return n && esp_netif_is_netif_up(n) && esp_netif_get_ip_info(n,&info)==ESP_OK &&
           info.ip.addr && info.netmask.addr;
}
inline uint8_t apply(uint8_t op,cardboard::Head& head) {
    using namespace cardboard;
    if (op==1) head.face=Mood::Happy;
    else if (op==2) head.face=Mood::Wink;
    else if (op==3 || op==4) {
        if (head.paused.load()) return 3;
        head.command=op==3?Gesture::Nod:Gesture::Shake;
    } else if (op==5) {
        const char* s=lamp::toggle();
        if (!std::strcmp(s,"queued")) return 1;
        if (!std::strcmp(s,"busy")) return 2;
        if (!std::strcmp(s,"unavailable")) return 4;
        return 5;
    } else return 5;
    return 0;
}

struct Session {
    Frame last{};
    uint32_t ip=0;
    uint16_t src=0;
    int64_t expires=0;
    bool handle(Frame& f, const sockaddr_in& peer, cardboard::Head& head, psa_key_id_t key) {
        constexpr size_t len=sizeof(Frame)-32;
        auto* bytes=reinterpret_cast<uint8_t*>(&f);
        if (std::memcmp(f.magic,"DHW1",4) || f.status || f.op>5 ||
            (f.type!='Q' && f.type!='C') ||
            psa_mac_verify(key,alg,bytes,len,f.mac,32)!=PSA_SUCCESS) return false;
        const auto now=esp_timer_get_time();
        if (f.type=='Q') {
            f.type='H';
            esp_fill_random(f.challenge,16);
            if (f.op) {
                last=f; ip=peer.sin_addr.s_addr; src=peer.sin_port;
                expires=now+4000000;
            }
        } else {
            if (!f.op || now>=expires || ip!=peer.sin_addr.s_addr || src!=peer.sin_port ||
                f.op!=last.op || std::memcmp(last.nonce,f.nonce,16) ||
                std::memcmp(last.challenge,f.challenge,16)) return false;
            expires=0;
            f.type='A';
            f.status=apply(f.op,head);
        }
        size_t n=0;
        return psa_mac_compute(key,alg,bytes,len,f.mac,sizeof(f.mac),&n)==PSA_SUCCESS && n==32;
    }
};
inline void serve(cardboard::Head& head, psa_key_id_t key) {
    int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if (fd<0) return;
    sockaddr_in addr{};
    addr.sin_family=AF_INET;
    addr.sin_port=htons(port);
    timeval tv{2,0};
    if (setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv))<0 ||
        bind(fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))<0) {
        close(fd);
        return;
    }
    Session session;
    for (;;) {
        sockaddr_in from{};
        socklen_t n=sizeof(from);
        uint8_t data[sizeof(Frame)+1];
        int sz=recvfrom(fd,data,sizeof(data),0,reinterpret_cast<sockaddr*>(&from),&n);
        if (sz<0 && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=ETIMEDOUT) break;
        esp_netif_ip_info_t info{};
        if (!station(info)) break;
        if (sz!=static_cast<int>(sizeof(Frame)) ||
            ((from.sin_addr.s_addr^info.ip.addr)&info.netmask.addr)) continue;
        Frame f;
        std::memcpy(&f,data,sizeof(f));
        if (session.handle(f,from,head,key)) {
            sendto(fd,&f,sizeof(f),0,reinterpret_cast<sockaddr*>(&from),n);
            // Duplicate only the signed receipt, never the physical action.
            if (f.type=='A') {
                vTaskDelay(pdMS_TO_TICKS(80));
                sendto(fd,&f,sizeof(f),0,reinterpret_cast<sockaddr*>(&from),n);
            }
        }
        vTaskDelay(1);
    }
    close(fd);
}
inline void task(void* arg) {
    psa_key_id_t key=PSA_KEY_ID_NULL;
    if (!load_key(&key)) {
        started=false;
        vTaskDelete(nullptr);
        return;
    }
    for (;;) {
        esp_netif_ip_info_t info{};
        if (station(info)) serve(*static_cast<cardboard::Head*>(arg),key);
        vTaskDelay(pdMS_TO_TICKS(2500));
    }
}
inline void begin(cardboard::Head* head) {
    if (!started.exchange(true) &&
        xTaskCreate(task,"desk_wifi",5120,head,2,nullptr)!=pdPASS) started=false;
}
} // namespace desk_wifi
