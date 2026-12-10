# ESP32-C3 本地饮水机工具

此目录是供小智开源 ESP32 固件集成的 ESP-IDF 组件和板级配置。原厂“小纸壳机器人”升级助手只提供打包程序，未提供可编辑的板级源码。现有 4 MB 原固件已在电脑本地备份；备份文件不上传仓库。

## 已写好的部分

- `board_pins.h`：根据用户提供的接线图记录 ESP32-C3 SuperMini 的 OLED、红外、舵机、触摸、麦克风及功放引脚。
- `water798_client.cc`：复用电脑端已经验证的慧生活 798 设备状态、开始接水及结束接水请求。开始前检查设备是否空闲；请求结果不确定时不自动重试，避免重复扣费。
- `water798_mcp.h`：向小智开源固件注册 `campus.water.status`、`campus.water.start` 和 `campus.water.stop` 三个本地工具。工具在机器人上发起网络请求，因此运行时不用保持电脑开机。
- `board/`：为用户接线单独定义的 ESP32-C3 SuperMini 板型，先启用 OLED、INMP441、MAX98357A、BOOT 和 TTP223 触摸；GPIO 3/4 红外和 GPIO 5/6 舵机暂不驱动。
- `apply_overlay.py`：将板型和饮水组件安装到固定版本的小智开源源码。仓库的 GitHub Actions 会调用它，编译 4 MB 固件并输出构建产物。

## 集成到开源小智固件

1. 取得 `78/xiaozhi-esp32` 的 `aef367f23bea76b31ba5e95ce29efd8ed9a81a8c` 版本源码，用 `python firmware/apply_overlay.py 源码目录` 安装本板型。该版本使用 ESP-IDF release/v6.1。
2. 在 ESP-IDF 环境运行 `python scripts/build.py campus/c3-supermini --name campus-c3-supermini-4m --language zh-CN --wake-word disabled`。首次版本使用触摸开始对话，暂不启用唤醒词。GitHub Actions 可自动完成同样的编译。
3. 在设备的 NVS 命名空间 `water798` 下写入字符串键 `token` 和 `device`。`token` 是慧生活登录会话凭证，`device` 是饮水机编号。凭证不能直接从 Windows 的 `.water798.bin` 复制到 ESP32；必须由受信任的配置流程写入。不要把凭证提交到 GitHub。设备丢失时应在服务端撤销会话，并考虑启用 flash encryption。
4. 饮水机令牌过期后需要重新登录并更新设备配置。本组件不会尝试绕过图片验证码或短信验证码。

## 当前验证范围

板型已通过小智构建脚本的板型发现检查；尚待 ESP-IDF 完整编译与真机验证。替代固件尚未重现原厂表情、舵机动作和红外行为，且 OLED 控制芯片按 SSD1306 128×64、地址 0x3C 推定。住理生活洗浴涉及订单和支付流程，本目录暂未实现。不得在完成编译和分项验证前刷入正在使用的机器人。
