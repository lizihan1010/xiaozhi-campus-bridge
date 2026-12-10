#pragma once

#include <string>
#include <vector>

#include "mcp_server.h"
#include "nvs.h"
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
    if (nvs_open("water798", NVS_READONLY, &handle) != ESP_OK) {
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

inline void RegisterWaterTools() {
    auto& server = McpServer::GetInstance();
    server.AddTool("campus.water.status", "查询已绑定饮水机的当前状态。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return Invoke("status"); });
    server.AddTool("campus.water.start", "用户明确要求接水时，启动已绑定的饮水机。不要重复调用。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return Invoke("start"); });
    server.AddTool("campus.water.stop", "用户明确要求停止接水时，停止已绑定的饮水机。",
        PropertyList(), [](const PropertyList&) -> ReturnValue { return Invoke("stop"); });
}

}  // namespace water798
