#include "shower.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <vector>
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_random.h"
#include "esp_rom_md5.h"
#include "esp_timer.h"
#include "nvs.h"

namespace shower {
namespace {
using S = std::string;
using Values = std::map<S, S>;
using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
std::atomic<int> offset{9999};
using std::to_string;

cJSON* get(cJSON* o, const char* k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
S value(cJSON* o, const char* k) {
    auto* x = get(o, k);
    if (cJSON_IsString(x) && x->valuestring) return x->valuestring;
    if (cJSON_IsNumber(x)) {
        char b[40];
        snprintf(b, sizeof(b), "%.15g", x->valuedouble);
        return b;
    }
    return {};
}
bool digits(const S& s) { return !s.empty() && s.find_first_not_of("0123456789") == S::npos; }
int num(const S& s) { return digits(s) && s.size() < 9 ? atoi(s.c_str()) : -1; }
bool money(const S& s, double& result) {
    if (s.empty() || s.size() > 20 || s.find_first_not_of("0123456789.") != S::npos) return false;
    char* end = nullptr;
    result = strtod(s.c_str(), &end);
    return end == s.c_str() + s.size() && std::isfinite(result);
}
S read(nvs_handle_t h, const char* k) {
    size_t len = 0;
    if (nvs_get_str(h, k, nullptr, &len) != ESP_OK || len < 2 || len > 1024) return {};
    S s(len, '\0');
    if (nvs_get_str(h, k, s.data(), &len) != ESP_OK) return {};
    s.resize(len - 1);
    return s;
}
S encode(const S& s) {
    S out;
    for (unsigned char c : s) {
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
            || c == '-' || c == '.' || c == '_' || c == '~') out += char(c);
        else {
            const char hex[] = "0123456789ABCDEF";
            out += '%'; out += hex[c >> 4]; out += hex[c & 15];
        }
    }
    return out;
}
S sign(const Values& fields, const S& key) {
    S data;
    for (const auto& [name, v] : fields) {
        if (v.empty()) continue;
        if (!data.empty()) data += '&';
        data += name + "=";
        for (char c : v) if (c != ' ' && c != '"') data += c;
    }
    data += "&key=" + key;
    md5_context_t md5{};
    uint8_t bytes[16];
    esp_rom_md5_init(&md5);
    esp_rom_md5_update(&md5, data.data(), data.size());
    esp_rom_md5_final(bytes, &md5);
    S out;
    for (uint8_t b : bytes) {
        const char hex[] = "0123456789ABCDEF";
        out += hex[b >> 4]; out += hex[b & 15];
    }
    return out;
}

// Reuse the envelope buffer for the URL-safe base64 payload.
bool decode(char* p) {
    const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned acc = 0, bits = 0;
    char* dst = p;
    for (; *p && *p != '='; ++p) {
        const char* pos = strchr(table, *p == '-' ? '+' : *p == '_' ? '/' : *p);
        if (!pos) return false;
        acc = (acc << 6) | unsigned(pos - table);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            *dst++ = char(acc >> bits);
        }
    }
    *dst = 0;
    return bits < 6;
}

// get_config can exceed 27 KB before decoding. Stream the data string and
// retain only the four top-level fields needed for admission checks.
struct ConfigStream {
    S member, selected = "{";
    size_t received = 0;
    int depth = 0;
    unsigned acc = 0, bits = 0, seen = 0;
    bool quoted = false, escape = false, closed = false, padding = false;
    bool in_data = false, complete = false;

    bool take_member() {
        const char* keys[] = {"network_selection", "bath_enable", "minimum_consume_balance",
                              "continue_use_on_min_consume_balance_enabled"};
        auto colon = member.find(':');
        if (colon == S::npos) return false;
        for (unsigned i = 0; i < 4; ++i) {
            if (member.substr(0, colon) != S("\"") + keys[i] + "\"") continue;
            if (member.size() >= 112 || (seen & (1u << i))) return false;
            if (seen) selected += ',';
            selected += member;
            seen |= 1u << i;
        }
        member.clear();
        return true;
    }
    bool json_byte(char c) {
        if (!quoted && (c == ' ' || c == '\n' || c == '\r' || c == '\t')) return true;
        if (closed || !c) return false;
        if (!depth) {
            if (c != '{') return false;
            depth = 1;
            return true;
        }
        if (quoted) {
            if (escape) escape = false;
            else if (c == '\\') escape = true;
            else if (c == '"') quoted = false;
        } else if (depth == 1 && (c == ',' || c == '}')) {
            if (!take_member()) return false;
            if (c == '}') { closed = true; selected += '}'; }
            return true;
        } else if (c == '"') quoted = true;
        else if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') {
            if (depth <= 1) return false;
            --depth;
        }
        if (member.size() < 112) member += c;
        return true;
    }
    bool feed(S& envelope, const char* bytes, int n) {
        received += n;
        if (received > 98304) return false;
        static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < n; ++i) {
            char c = bytes[i];
            if (!in_data) {
                if (envelope.size() >= 2048) return false;
                envelope += c;
                if (!complete && c == '"' && envelope.size() >= 8) {
                    auto end = envelope.find_last_not_of(" \t\r\n", envelope.size()-2);
                    if (end != S::npos && end && envelope[end] == ':') {
                        end = envelope.find_last_not_of(" \t\r\n", end-1);
                        if (end != S::npos && end >= 5 && envelope.compare(end-5,6,"\"data\"")==0)
                            in_data = true;
                    }
                }
            } else if (c == '"') {
                envelope += c;
                in_data = false;
                complete = true;
            } else if (c == '=') padding = true;
            else {
                if (!c || padding) return false;
                const char* pos = strchr(alphabet, c == '-' ? '+' : c == '_' ? '/' : c);
                if (!pos) return false;
                acc = (acc << 6) | unsigned(pos - alphabet);
                bits += 6;
                if (bits >= 8) {
                    bits -= 8;
                    if (!json_byte(char(acc >> bits))) return false;
                }
            }
        }
        return true;
    }
    bool valid() const { return complete && closed && seen == 15 && bits < 6; }
};

struct Reply {
    S body;
    bool overflow = false;
    std::unique_ptr<ConfigStream> config;
};
esp_err_t receive(esp_http_client_event_t* e) {
    if (e->event_id != HTTP_EVENT_ON_DATA || !e->data || e->data_len <= 0) return ESP_OK;
    auto& r = *static_cast<Reply*>(e->user_data);
    if (r.config) {
        if (!r.overflow && r.config->feed(r.body, static_cast<const char*>(e->data), e->data_len)) return ESP_OK;
        r.overflow = true;
        return ESP_FAIL;
    }
    if (r.overflow || r.body.size() + e->data_len > 16384) {
        r.overflow = true;
        return ESP_FAIL;
    }
    r.body.append(static_cast<const char*>(e->data), e->data_len);
    return ESP_OK;
}

struct Client {
    S base, key, device, user;
    Values common;
    S error = "洗浴查询失败，请在住理生活核对登录和设备。";
    Reply response;
    esp_http_client_handle_t http = nullptr;
    int64_t deadline = esp_timer_get_time() + 16000000LL;
    ~Client() { if (http) esp_http_client_cleanup(http); }

    bool load() {
        nvs_handle_t h;
        if (nvs_open_from_partition("campus", "shower", NVS_READONLY, &h) != ESP_OK) return false;
        base = read(h, "base");
        key = read(h, "key");
        device = read(h, "device");
        for (auto k : {"user_id", "identitycode", "pid", "appid"}) common[k] = read(h, k);
        nvs_close(h);
        user = common["user_id"];
        for (const auto& kv : common) if (kv.second.empty()) return false;
        if (base.rfind("https://", 0) || key.empty() || !digits(device)) return false;
        S host = base.substr(8, base.find('/', 8) - 8);
        S suffix = ".whxinna.com";
        if (host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != S::npos) return false;
        if (host != "whxinna.com" && !(host.size() > suffix.size() &&
            host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0)) return false;
        if (base.back() != '/') base += '/';
        return true;
    }

    Json query(const char* path, Values fields, bool allow_absent = false) {
        Json empty(nullptr, cJSON_Delete);
        time_t utc = time(nullptr) - offset.load() * 60;
        if (utc < 1700000000 || offset.load() == 9999) {
            error = "小智时间未同步，请先联网重启。";
            return empty;
        }
        fields.insert(common.begin(), common.end());
        fields["timestamp"] = to_string(utc);
        S nonce;
        for (int i = 0; i < 32; ++i)
            nonce += "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"[esp_random() % 62];
        fields["noncestr"] = nonce;
        fields["sign"] = sign(fields, key);
        S url = base + "webapi/v1/" + path + "?";
        for (const auto& [k, v] : fields) url += k + "=" + encode(v) + "&";
        url.pop_back();
        response.body.clear();
        response.overflow = false;
        const bool settings = strcmp(path, "app_setting/get_config") == 0;
        response.config.reset(settings ? new ConfigStream() : nullptr);
        int remain = int((deadline - esp_timer_get_time()) / 1000);
        if (remain < 1000) return empty;
        if (!http) {
            esp_http_client_config_t cfg{};
            cfg.url = url.c_str();
            cfg.crt_bundle_attach = esp_crt_bundle_attach;
            cfg.timeout_ms = std::min(5000, remain);
            cfg.event_handler = receive;
            cfg.user_data = &response;
            cfg.disable_auto_redirect = true;
            http = esp_http_client_init(&cfg);
            if (!http) return empty;
            esp_http_client_set_header(http, "Content-Type", "application/json");
        } else if (esp_http_client_set_url(http, url.c_str()) != ESP_OK) return empty;
        esp_http_client_set_timeout_ms(http, std::min(5000, remain));
        auto rc = esp_http_client_perform(http);
        if (rc != ESP_OK || response.overflow || esp_http_client_get_status_code(http) != 200) {
            if (settings) error = "学校洗浴配置读取失败，未创建订单。";
            return empty;
        }
        Json envelope(cJSON_Parse(response.body.c_str()), cJSON_Delete);
        S().swap(response.body);
        if (!cJSON_IsTrue(get(envelope.get(), "result"))) {
            auto msg = value(envelope.get(), "err_msg");
            if (msg.empty()) msg = value(envelope.get(), "msg");
            if (allow_absent && msg == "error_record_not_exist") return Json(cJSON_CreateNull(), cJSON_Delete);
            if (msg == "login_timeout" || value(envelope.get(), "msg") == "login_timeout")
                error = "住理生活登录已过期，请用电脑更新洗浴账号。";
            return empty;
        }
        if (settings) {
            auto stream = std::move(response.config);
            if (!stream->valid()) {
                error = "学校洗浴配置不完整，未创建订单。";
                return empty;
            }
            return Json(cJSON_Parse(stream->selected.c_str()), cJSON_Delete);
        }
        // These calls only acknowledge a request. The data field may be absent.
        if (strcmp(path, "device/collect_gprs_device_status") == 0 ||
            strcmp(path, "consume/remote_end_order") == 0)
            return Json(cJSON_CreateTrue(), cJSON_Delete);
        Json data(cJSON_DetachItemFromObjectCaseSensitive(envelope.get(), "data"), cJSON_Delete);
        if (cJSON_IsString(data.get())) {
            if (!decode(data->valuestring)) return empty;
            return Json(cJSON_Parse(data->valuestring), cJSON_Delete);
        }
        return data;
    }
};

int minute(const S& s) {
    auto i = s.find('T');
    if (i == S::npos || s.size() < i + 6 || s[i + 3] != ':') return -1;
    int h = num(s.substr(i + 1, 2)), m = num(s.substr(i + 4, 2));
    return h >= 0 && h < 24 && m >= 0 && m < 60 ? h * 60 + m : -1;
}
bool supplied(const S& raw) {
    if (raw.empty() || raw == "[]") return true;
    Json windows(cJSON_Parse(raw.c_str()), cJSON_Delete);
    if (!cJSON_IsArray(windows.get())) return false;
    int now = int(((time(nullptr) - offset.load() * 60 + 28800) / 60) % 1440);
    for (auto w = windows->child; w; w = w->next) {
        int start = minute(value(w, "start_time")), end = minute(value(w, "end_time"));
        if (start < 0 || end < 0) return false;
        if (start <= end ? now >= start && now <= end : now >= start || now <= end) return true;
    }
    return false;
}
int channel(cJSON* dev, int selection) {
    if (!value(dev, "change_network").empty()) return -1;
    auto preferred = value(dev, "primary_consume_net_type");
    int net = num(preferred.empty() ? value(dev, "net_type") : preferred);
    if (net > 0 && net != 4) return net;
    auto list = value(dev, "net_module");
    if (list.empty()) list = value(dev, "net_type");
    int first = -1;
    for (size_t i = 0; i < list.size();) {
        auto j = list.find(',', i);
        int item = num(list.substr(i, j - i));
        if (item == 7) return selection == 2 ? 7 : 1;
        if (item > 0 && item != 4 && first < 0) first = item;
        if (j == S::npos) break;
        i = j + 1;
    }
    return first;
}
} // namespace

void SetClockOffset(int minutes) { offset.store(minutes); }

std::string Invoke(const char* op) {
    Client api;
    if (!api.load()) return "请配置住理生活会话和淋浴设备。";
    auto last = api.query("consume/get_staff_last_record", {{"staff_id", api.user}}, true);
    if (!last) return api.error;
    auto status = value(last.get(), "status");
    bool active = status == "created" || status == "consuming";
    if (active && value(last.get(), "device_id") != api.device)
        return "有其他洗浴设备的进行中订单，请通过住理生活处理。";
    if (strcmp(op, "stop") == 0) {
        auto order = value(last.get(), "order_id");
        if (!active || order.empty()) return "未找到本机进行中的订单，请在住理生活核对并确认停水。";
        last.reset();
        auto result = api.query("consume/remote_end_order", {{"order_id", order}, {"device_id", api.device}});
        return result ? "已提交洗浴关水请求，请现场确认停水并核对结算。" :
                        "关水结果不明，请立刻使用住理生活核对并关水。";
    }
    if (active) return "已绑定淋浴有进行中的订单，未重复开水。";
    if (!cJSON_IsNull(last.get()) && status != "finished" && status != "refund")
        return "上次洗浴订单状态不明，请在住理生活确认。";
    last.reset();
    auto dev = api.query("device/get_by_id", {{"id", api.device}});
    if (!dev) return api.error;
    auto d = dev.get();
    if (value(d, "device_id") != api.device || value(d, "device_type") != "0")
        return "洗浴设备编号或类型不匹配。";
    S name = value(d, "device_name");
    if (name.empty()) name = "已绑定淋浴";
    if (value(d, "status") != "0" || value(d, "consume_status") != "1")
        return name + "维护、使用中或状态不明。";
    if (channel(d, 0) <= 0) return name + "无可确认的云端通道，请使用手机。";
    if (strcmp(op, "status") == 0) return name + "空闲，没有运行中订单。";
    if (strcmp(op, "start") != 0) return "无效操作。";
    auto group = value(d, "group_id");
    if (!digits(group) || !supplied(value(d, "water_supply_time")))
        return "设备分组或供水时间无法确认，未下单。";
    auto config = api.query("app_setting/get_config", {});
    if (!config) return api.error;
    int net = channel(d, num(value(config.get(), "network_selection")));
    dev.reset();
    double minimum = 0;
    if (net <= 0 || value(config.get(), "bath_enable") != "1" ||
        !money(value(config.get(), "minimum_consume_balance"), minimum))
        return "学校洗浴配置未通过检查，未开水。";
    bool allow_low = value(config.get(), "continue_use_on_min_consume_balance_enabled") == "1";
    config.reset();
    auto profile = api.query("staff/get_user_detail_by_id", {{"id", api.user}});
    if (!profile) return api.error;
    double balance = 0;
    if (!money(value(profile.get(), "balance"), balance) || (balance < minimum && !allow_low))
        return "余额不明或低于学校要求。";
    auto rules = get(profile.get(), "ChargeRules");
    bool matched = false;
    if (cJSON_IsArray(rules)) {
        for (auto rule = rules->child; rule; rule = rule->next) {
            if (value(rule, "device_type") == "0" && value(rule, "device_group_id") == group) {
                double fee = 0;
                matched = money(value(rule, "charge_money"), fee);
                break;
            }
        }
    }
    if (!matched) return "未找到这台淋浴的有效计费规则。";
    profile.reset();
    auto pending = api.query("staff/query_pending_order", {{"order_status", "need_pay"}});
    if (!pending) return api.error;
    if (!cJSON_IsArray(pending.get()) || cJSON_GetArraySize(pending.get()) != 0)
        return "待支付订单检查未通过，未开水。";
    pending.reset();
    Values args{{"device_id", api.device}, {"staff_id", api.user}, {"net_type", to_string(net)},
                {"send_to_device","1"}, {"act","consume"}, {"port_name","0"}};
    if (!api.query("device/collect_gprs_device_status", args))
        return "设备联机检查未完成，未创建订单。";
    auto order = api.query("consume/create_order", args);
    if (!order || value(order.get(), "order_id").empty())
        return "洗浴开水结果不明，请检查现场和住理生活，勿重复下单。";
    return "洗浴订单已受理，请现场确认出水和费用。";
}
} // namespace shower
