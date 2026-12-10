# ESP32-C3 本地饮水机工具

此目录是供小智开源 ESP32 固件集成的 ESP-IDF 组件，不是可直接烧录的完整固件。原厂“小纸壳机器人”升级助手只提供打包程序，未提供可编辑的板级源码，因此尚不能保留其表情、舵机和触摸行为并生成可靠的固件包。

## 已写好的部分

- `board_pins.h`：根据用户提供的接线图记录 ESP32-C3 SuperMini 的 OLED、红外、舵机、触摸、麦克风及功放引脚。
- `water798_client.cc`：复用电脑端已经验证的慧生活 798 设备状态、开始接水及结束接水请求。开始前检查设备是否空闲；请求结果不确定时不自动重试，避免重复扣费。
- `water798_mcp.h`：向小智开源固件注册 `campus.water.status`、`campus.water.start` 和 `campus.water.stop` 三个本地工具。工具在机器人上发起网络请求，因此运行时不用保持电脑开机。

## 集成到开源小智固件

1. 将本目录复制到小智固件工程的 `components/water798`，确保 ESP-IDF 启用证书包（`CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y`）。
2. 在该固件的 ESP32-C3 板级文件中引用 `water798_mcp.h`，在板级 `InitializeTools()` 里调用 `water798::RegisterWaterTools()`。该板级文件还需按 `board_pins.h` 实现屏幕、音频、红外、舵机和触摸驱动。确认这些驱动后才能替换原厂固件。
3. 在设备的 NVS 命名空间 `water798` 下写入字符串键 `token` 和 `device`。`token` 是慧生活登录会话凭证，`device` 是饮水机编号。凭证不能直接从 Windows 的 `.water798.bin` 复制到 ESP32；必须由受信任的配置流程写入。不要把凭证提交到 GitHub。设备丢失时应在服务端撤销会话，并考虑启用 flash encryption。
4. 饮水机令牌过期后需要重新登录并更新设备配置。本组件不会尝试绕过图片验证码或短信验证码。

## 当前验证范围

代码尚未在 ESP-IDF 工具链中编译，也没有在设备上验证网络请求或实际出水。住理生活洗浴涉及订单和支付流程，本目录暂未实现，不应把饮水机接口当成洗浴接口调用。
