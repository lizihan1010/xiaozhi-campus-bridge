#include "water798_client.h"

#include <cctype>
#include <cstdio>
#include <utility>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"

namespace water798 {
namespace {

constexpr char kBase[] = "https://i.ilife798.com/api/v1/";
constexpr size_t kMaxResponse = 16384;

std::string Encode(const std::string& value) {
    std::string result;
    char escaped[4];
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            result += static_cast<char>(c);
        } else {
            std::snprintf(escaped, sizeof(escaped), "%%%02X", c);
            result += escaped;
        }
    }
    return result;
}

esp_err_t Receive(esp_http_client_event_t* event) {
    if (event->event_id != HTTP_EVENT_ON_DATA || !event->data || event->data_len <= 0) {
        return ESP_OK;
    }
    auto* body = static_cast<std::string*>(event->user_data);
    if (body->size() + static_cast<size_t>(event->data_len) > kMaxResponse) {
        return ESP_FAIL;
    }
    body->append(static_cast<const char*>(event->data), event->data_len);
    return ESP_OK;
}

std::string Text(cJSON* object, const char* key) {
    cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(item) && item->valuestring ? item->valuestring : "";
}

Result Parse(const std::string& body, cJSON** root) {
    *root = cJSON_ParseWithLength(body.data(), body.size());
    if (!cJSON_IsObject(*root)) {
        cJSON_Delete(*root);
        *root = nullptr;
        return {false, "服务返回格式异常"};
    }
    cJSON* code = cJSON_GetObjectItemCaseSensitive(*root, "code");
    if (!cJSON_IsNumber(code) || code->valueint != 0) {
        std::string message = Text(*root, "msg");
        cJSON_Delete(*root);
        *root = nullptr;
        return {false, message.empty() ? "服务拒绝请求" : message};
    }
    return {true, ""};
}

}  // namespace

Client::Client(std::string token, std::string device_id)
    : token_(std::move(token)), device_id_(std::move(device_id)) {}

Result Client::Get(const std::string& path, const std::string& query, std::string* body) const {
    if (token_.empty() || device_id_.empty()) {
        return {false, "饮水机账号或设备未配置"};
    }
    const std::string url = std::string(kBase) + path + "?" + query;
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.event_handler = Receive;
    config.user_data = body;
    config.timeout_ms = 15000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return {false, "网络连接初始化失败"};
    esp_http_client_set_header(client, "Authorization", token_.c_str());
    esp_http_client_set_header(client, "VersionCode", "3.1.8");
    esp_http_client_set_header(client, "User-Agent", "Android_ilife798_3.1.8");
    esp_err_t error = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    if (error != ESP_OK || status != 200) {
        return {false, "饮水机服务连接失败；如刚才发送的是开水或关水请求，请先检查设备状态，不要直接重复操作"};
    }
    return {true, ""};
}

Result Client::Status(DeviceStatus* out) const {
    if (!out) return {false, "缺少状态输出"};
    std::string body;
    Result request = Get("ui/app/dev/status", "did=" + Encode(device_id_) + "&more=false", &body);
    if (!request.ok) return request;
    cJSON* root = nullptr;
    Result parsed = Parse(body, &root);
    if (!parsed.ok) return parsed;
    cJSON* data = cJSON_GetObjectItemCaseSensitive(root, "data");
    cJSON* device = cJSON_IsObject(data) ? cJSON_GetObjectItemCaseSensitive(data, "device") : nullptr;
    cJSON* gene = cJSON_IsObject(device) ? cJSON_GetObjectItemCaseSensitive(device, "gene") : nullptr;
    cJSON* link = cJSON_GetObjectItemCaseSensitive(device, "status");
    cJSON* running = cJSON_GetObjectItemCaseSensitive(gene, "status");
    if (!cJSON_IsObject(device) || !cJSON_IsNumber(link) || !cJSON_IsNumber(running)) {
        cJSON_Delete(root);
        return {false, "设备状态返回不完整"};
    }
    out->name = Text(device, "name");
    if (out->name.empty()) out->name = "饮水机";
    out->condition = link->valueint == 0 ? "离线" :
        running->valueint == 99 ? "空闲" :
        running->valueint == 98 ? "停用" : "正在使用或状态未知";
    cJSON_Delete(root);
    return {true, ""};
}

Result Client::Start() const {
    DeviceStatus before;
    Result state = Status(&before);
    if (!state.ok) return state;
    if (before.condition != "空闲") return {false, "设备当前不空闲，未发送接水请求"};
    std::string body;
    Result request = Get("dev/start", "did=" + Encode(device_id_) +
        "&upgrade=true&ptype=91&args=&rcp=false&cnt=1", &body);
    if (!request.ok) return request;
    cJSON* root = nullptr;
    Result parsed = Parse(body, &root);
    cJSON_Delete(root);
    return parsed.ok ? Result{true, "接水请求已接受，请在设备旁确认出水，不要重复发起"} : parsed;
}

Result Client::Stop() const {
    std::string body;
    Result request = Get("dev/end", "did=" + Encode(device_id_) + "&rcp=false", &body);
    if (!request.ok) return request;
    cJSON* root = nullptr;
    Result parsed = Parse(body, &root);
    cJSON_Delete(root);
    return parsed.ok ? Result{true, "结束接水请求已接受，请确认设备停水并核对结算"} : parsed;
}

}  // namespace water798
