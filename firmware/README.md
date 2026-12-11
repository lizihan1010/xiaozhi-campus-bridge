# ESP32-C3 本地饮水机工具

此目录是供小智开源 ESP32 固件集成的 ESP-IDF 组件和板级配置。原厂“小纸壳机器人”升级助手只提供打包程序，未提供可编辑的板级源码。现有 4 MB 原固件已在电脑本地备份；备份文件不上传仓库。

## 已写好的部分

- `board_pins.h`：根据用户提供的接线图记录 ESP32-C3 SuperMini 的 OLED、红外、舵机、触摸、麦克风及功放引脚。
- `water798_client.cc`：复用电脑端已经验证的慧生活 798 设备状态、开始接水及结束接水请求。开始前检查设备是否空闲；请求结果不确定时不自动重试，避免重复扣费。
- `water798_mcp.h`：向小智开源固件注册 `campus.water.status`、`campus.water.start` 和 `campus.water.stop` 三个本地工具。工具在机器人上发起网络请求，因此运行时不用保持电脑开机。
- `board/`：为用户接线单独定义的 ESP32-C3 SuperMini 板型，先启用 OLED、INMP441、MAX98357A、BOOT 和 TTP223 触摸；GPIO 3/4 红外和 GPIO 5/6 舵机暂不驱动。
- `apply_overlay.py`：将板型和饮水组件安装到固定版本的小智开源源码。仓库的 GitHub Actions 会调用它，编译 4 MB 固件并输出构建产物。
- `provision_water_nvs.py`：在本机解密已保存的慧生活登录状态，临时生成新固件所需的 NVS 分区，并经 USB 串口写入设备；账号不会进入 GitHub 构建。

## 集成到开源小智固件

### 蓝牙配网试验版

`campus-c3-supermini-blufi-4m` 是基于同一版开源小智源码的独立构建，保留现有板级接线和饮水机工具，改用上游的 ESP-BluFi 配网。手机需要在 **EspBlufi 应用的蓝牙设备列表**中寻找 `Xiaozhi-Blufi`；手机系统的 Wi-Fi 列表不会出现 `Xiaozhi-61A1`。iPhone 版 EspBlufi 默认只显示名称以 `BLUFI` 开头的设备：先点首页右上角的菜单图标，打开“设置”，把“设备过滤/筛选”改为 `Xiaozhi`，再返回首页下拉刷新。在设备没有已保存的 Wi-Fi，或连接失败约 60 秒进入配网流程后再搜索。此版本进入蓝牙配网时 OLED 可能仍显示“正在初始化”；串口出现 `BLUFI init finish` 才能确认蓝牙配网已启动。Espressif IDF 6 的 BluFi 安全协议与旧版客户端可能不兼容，实际手机配网效果须经真机验证。

GitHub Actions 会同时生成原热点版和蓝牙试验版两个产物。使用蓝牙版 ZIP 可在项目根目录执行 `.\.venv\Scripts\python.exe flash-app-update.py --image .\campus-c3-supermini-blufi-4m.zip --port COM3`，只替换程序分区，保留已保存的 Wi-Fi 与饮水机配置。运行前关闭串口监视器，确认 ZIP 是本板型的构建产物。蓝牙配网改变的是凭据录入方式；若设备仍报 `WiFi disconnected, reason: 2`，还须检查路由器认证或密码，不能靠换配网方式消除。

1. 取得 `78/xiaozhi-esp32` 的 `aef367f23bea76b31ba5e95ce29efd8ed9a81a8c` 版本源码，用 `python firmware/apply_overlay.py 源码目录` 安装本板型。该版本使用 ESP-IDF release/v6.1。
2. 在 ESP-IDF 环境运行 `python scripts/build.py campus/c3-supermini --name campus-c3-supermini-4m --language zh-CN --wake-word disabled`。首次版本使用触摸开始对话，暂不启用唤醒词。GitHub Actions 可自动完成同样的编译。
3. 编译完成后，先下载并核对 `campus-c3-supermini-4m` 构建产物。电脑本机的编译文件位于 `firmware/out/campus-c3-supermini-4m.bin`。原固件备份是项目根目录的 `esp32c3-original-4mb.bin`，切勿删除。
4. 刷入并验证新固件能正常启动后，在**项目根目录**执行 `.\.venv\Scripts\python.exe firmware\provision_water_nvs.py --port COM3`。请按实际端口替换 `COM3`。这会用电脑端已登录并绑定的 `.water798.bin` 临时生成 0x4000 字节 NVS 镜像，写入新固件 0x9000 分区并校验，然后删除临时文件。写入 NVS 会清掉该分区原有 Wi-Fi 设置，之后需要重新配网。运行前确保已关闭串口监视器。
5. `water798` NVS 下的字符串键 `token` 和 `device` 分别保存会话凭证与饮水机编号。请勿把凭证、临时镜像或串口日志上传到 GitHub。未启用 flash encryption 时，设备 flash 中的凭证可被有物理访问权的人读取；设备丢失时应在服务端撤销会话。
6. 饮水机令牌过期后需在电脑端重新登录，再运行配置脚本更新设备；本组件不会尝试绕过图片验证码或短信验证码。

## 当前验证范围

板型已通过 ESP-IDF 6.1 GitHub Actions 编译，合并固件为 3,415,609 字节，尚待真机验证。替代固件尚未重现原厂表情、舵机动作和红外行为，且 OLED 控制芯片按 SSD1306 128×64、地址 0x3C 推定。住理生活洗浴涉及订单和支付流程，本目录暂未实现。刷入前请确认原固件备份可用，并接受当前功能差异。
