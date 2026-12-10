#pragma once

#include <string>

namespace water798 {

struct DeviceStatus {
    std::string name;
    std::string condition;
};

struct Result {
    bool ok;
    std::string message;
};

class Client {
public:
    Client(std::string token, std::string device_id);
    Result Status(DeviceStatus* out) const;
    Result Start() const;
    Result Stop() const;

private:
    Result Get(const std::string& path, const std::string& query, std::string* body) const;
    std::string token_;
    std::string device_id_;
};

}  // namespace water798
