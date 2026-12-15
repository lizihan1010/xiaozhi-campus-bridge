#pragma once

#include <string>
#include <vector>

#include "mcp_server.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_timer.h"
#include "shower.h"
#include "water798_client.h"

namespace water798 {

inline std::string ReadCredential(nvs_handle_t handle, const char* key) {
    size_t length = 0;
    if (nvs_get_str(handle, key, nullptr, &length) != ESP_OK || length < 2) return {};
    std::vector<char> buffer(length);
    if (nvs_get_str(handle, key, buffer.data(), &length) != ESP_OK) return {};
    return std::string(buffer.data());
}

inline std::string Invoke(const char* operation) {
    nvs_handle_t handle;
    if (nvs_open_from_partition("campus", "water798", NVS_READONLY, &handle) != ESP_OK) {
        return "饮水机账号未配置。";
    }
    std::string token = ReadCredential(handle, "token");
    std::string device = ReadCredential(handle, "device");
    nvs_close(handle);
    if (token.empty() || device.empty()) return "饮水机账号或设备编号未配置。";
    Client client(token, device);
    if (std::string(operation) == "status") {
        DeviceStatus state;
        Result result = client.Status(&state);
        if (!result.ok) return "查询饮水机失败：" + result.message;
        return state.name + "：" + state.condition;
    }
    Result result = std::string(operation) == "start" ? client.Start() : client.Stop();
    return result.ok ? result.message : "操作失败：" + result.message;
}

// MCP callbacks run sequentially on the XiaoZhi application event loop.
inline std::string StartOnce(bool bath) {
    static int64_t until[2] = {};
    auto& next = until[bath ? 1 : 0];
    if (esp_timer_get_time() < next) return "刚处理过一次启动请求，未重复操作。请核对设备和订单。";
    auto result = bath ? shower::Invoke("start") : Invoke("start");
    next = esp_timer_get_time() + 30000000LL;
    return result;
}

inline void RegisterWaterTools() {
    auto& server = McpServer::GetInstance();
    nvs_handle_t handle;
    uint8_t enabled = 0;
    if (nvs_flash_init_partition("campus") == ESP_OK &&
        nvs_open_from_partition("campus", "policy", NVS_READONLY, &handle) == ESP_OK) {
        if (nvs_get_u8(handle, "control", &enabled) != ESP_OK) enabled = 0;
        nvs_close(handle);
    }
    server.AddTool("campus.water.status", "想喝水或询问饮水机时只查状态，不启动。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return Invoke("status"); });
    server.AddTool("campus.shower.status", "想洗澡或询问洗浴设备时查绑定淋浴状态和当前订单，不下单。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return shower::Invoke("status"); });
    if (enabled != 1) return;
    server.AddTool("campus.water.start", "可能扣费。仅明确要求打开饮水机接饮用水时调用一次。禁止自动重试。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return StartOnce(false); });
    server.AddTool("campus.water.stop", "用户明确要求停止接水时，停止已绑定的饮水机。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return Invoke("stop"); });
    server.AddTool("campus.shower.start", "可能预扣费。仅明确要求打开洗澡水或启动淋浴时调用一次。禁止自动重试。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return StartOnce(true); });
    server.AddTool("campus.shower.stop", "明确要求关闭洗澡水或结束淋浴时，结束本人的当前洗浴订单。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return shower::Invoke("stop"); });
}

}  // namespace water798
