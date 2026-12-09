# 小智 × 江财生活台

独立于 `campus` 的桥接项目，目标是在小智官方平台通过语音查询饮水机和洗浴设备状态，并在本人明确要求后控制设备。

## 当前状态

**开发验证版：小智能查询已绑定的慧生活798饮水机和住理生活洗浴设备状态，并已接入开水、关水请求。** 本人明确要求开始接水或洗澡后会直接提交请求，不再弹出电脑确认窗口。真实设备、扣费及结算仍需在设备旁验收；接口接受请求不等于设备已出水或结算完成。

课表可以从江财生活台现有的 JSON 备份导入电脑，小智随后可回答今天、指定日期和下一节课的问题。导入只保存课程和学期开始时间；备份里的待办、笔记与学习通绑定不会保存到桥接项目。

## 运行第一阶段

在 Windows 电脑安装 Python 3.10 或更新版本，然后在本目录执行：

```powershell
py -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\start.cmd
```

在 [xiaozhi.me](https://xiaozhi.me/) 的“配置角色 → MCP 接入点”取得地址。首次运行 `start.cmd` 时粘贴完整的 `wss://` 地址；输入不会显示在屏幕上。之后可双击 `start.cmd` 或在项目目录执行 `.\start.cmd` 重新连接，不必再输入地址。地址会经 Windows 当前用户加密后存到被 Git 忽略的 `.xiaozhi-endpoint.txt`。换地址时运行 `.\start.cmd -Reset`。**不要把地址发到聊天或提交到 GitHub**；之前在截图中露出的地址应在平台停用。

`start.cmd` 只为这次启动放行项目脚本，不修改系统的 PowerShell 执行策略。连接成功后保持窗口开启。如果你已经打开 PowerShell，也可直接运行 `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\start.ps1`。

## 怎样向小智提问

`start.cmd` 只让小智官方平台发现这台电脑上的课程、饮水机和洗浴工具；它本身不是聊天窗口。要对话，先用绑定到**同一个智能体**的小智设备或电脑端语音客户端（例如 [py-xiaozhi](https://github.com/huangjunsen0406/py-xiaozhi/blob/main/README.zh.md)）。在客户端激活并绑定设备后，说“今天有什么课？”或“下一节课几点？”。如果控制台显示 MCP 在线但没有对话客户端，仍然无法在控制台的 MCP 页面输入问题。

没有对话客户端时，可先在项目目录用 `.\.venv\Scripts\python.exe schedule.py today` 验证本机课表。语音调用是否成功还需在绑定的客户端实际测试。

首次查询或控制设备前，先在这台电脑双击 `bind-devices.cmd`。它从本机相邻的 `chaoxing-integration/CampusLife` 源文件读取公开签名常量；登录时只在本机输入手机号、验证码及住理生活密码，随后输入江财生活台中显示的设备编号。成功绑定后会立即查询一次状态。源文件不在相邻目录时，请用下方手动命令。

可分别运行 `bind-devices.cmd water` 或 `bind-devices.cmd shower`。电脑端登录与 iPhone App 的登录相互独立，凭证使用当前 Windows 用户加密保存，已被 Git 忽略。不要将账号、验证码或密码发到聊天。

手动登录慧生活798：

```powershell
$env:WATER798_LOGIN_SALT = "从你本机江财生活台 Water798.swift 的 loginSalt 读取"
.\.venv\Scripts\python.exe water_client.py login
.\.venv\Scripts\python.exe water_client.py bind 你的饮水机编号
.\.venv\Scripts\python.exe water_client.py status
```

登录会打开图形验证码，并在终端让你输入手机号、验证码和短信验证码。会话保存在本机 `.water798.bin`。饮水机编号要从你自己的设备标签或现有 App 读取。运行桥接程序后，可问小智“饮水机现在是什么状态”。

住理生活的电脑端独立登录与查询：

```powershell
$env:SHOWER_PLATFORM_KEY = "从你本机江财生活台 ShowerService.swift 的 platformKey 读取"
.\.venv\Scripts\python.exe shower_client.py login
.\.venv\Scripts\python.exe shower_client.py bind 你的洗浴设备编号
.\.venv\Scripts\python.exe shower_client.py status
```

登录仅在终端输入密码；会话、登录信息和已绑定设备保存在本机 `.shower.bin`，由当前 Windows 用户加密，Git 不会上传该文件。登录过期时，桥接程序会自动重新登录，并保留同一账号的设备绑定；首次启用此功能，需要再运行一次 `.\bind-devices.cmd shower` 输入密码，此后同一账号无需重复输入设备编号。查询会在重新登录后重试一次；为避免重复下单或扣费，开水和关水请求不会自动重发。若服务要求图形验证码，当前电脑端流程会报错，此时仍需在 iPhone App 操作。

如果手机端可以云端开水、小智却提示余额不足，可在项目目录运行 `.\.venv\Scripts\python.exe shower_control.py diagnose`。这只读取设备状态、账户余额和学校最低余额规则，不会下单，也不会打印登录凭证。请比较手机端同一设备的检查结果；不要仅为尝试其他支付方式而跳过余额规则。

当账户余额和学校最低余额都为 0 时，桥接程序不会仅因余额为零拒绝开水；小智在本人明确要求时应调用 `campus_shower_start`，由住理生活服务端决定是否接受订单。实际扣费渠道以订单账单为准，桥接程序没有独立的微信或支付宝支付接口。

## 用机器人控制接水和洗澡

确认机器人与 MCP 工具属于同一小智智能体，电脑保持运行 `start.cmd`。先询问“饮水机状态”或“检查洗浴设备是否可开水”。在设备旁明确提出“开始接水”或“开始洗澡”后，程序检查设备状态并直接提交开水请求，不再弹出电脑确认窗口。可随时说“结束接水”或“关闭洗澡水”。询问“今天有什么课”仍只读取课表。

控制请求目前只通过模拟响应验证，尚无本机账号或真机验收记录。首次测试时请守在设备旁，准备好在江财生活台或官方 App 内立即关水；开始后确认实际出水，结束后确认设备停止并核对账单。若开始请求超时或结果不确定，不要重复说“开始”，先检查设备及订单。

## 多人账号与声纹

目前只保存一组喝水账号和一组洗浴账号，不会按说话人切换。要评估官方小智是否能向这个 MCP 接入点传递说话人身份，重启 `start.cmd` 后让机器人查询一次饮水机状态，观察窗口是否显示“说话人身份字段：已提供”。日志只显示字段是否存在，不打印说话人编号或姓名。若显示“未提供”，桥接程序无法可靠地按声纹自动选账号。即使字段存在，声纹也可能认错，不能单独用作他人付费账号的授权；每位室友应亲自同意并在本机登录自己的账号。

## 把江财生活台课表交给小智

在 iPhone App 的“我的 → 数据与备份”点“生成 JSON 备份”，再点“分享或保存备份”，把 `江财生活台备份.json` 保存到这台电脑。不要将完整备份上传到公开 GitHub 仓库，因为它还含有待办和笔记。

在电脑的项目目录运行：

```powershell
.\.venv\Scripts\python.exe schedule.py import "C:\备份文件实际所在路径\江财生活台备份.json"
.\.venv\Scripts\python.exe schedule.py today
.\.venv\Scripts\python.exe schedule.py next
```

导入后只在本机留下被 Git 忽略的 `.schedule.json`。课表在 iPhone 上有修改时，重新导出并执行一次导入命令；当前不是手机到电脑的自动同步。重启 `start.cmd` 后，小智能发现 `campus_today_classes`、`campus_classes_on` 和 `campus_next_class`。

## 接入方式

```text
小智设备 → xiaozhi.me 官方平台 → 专属 MCP 接入点
                                  ↓
                       本机运行的桥接程序
                                  ↓
                      慧生活798 / 住理生活接口
```

官方 MCP 接入点由用户在小智控制台取得。接入点地址包含访问凭证，不应提交到 GitHub。桥接程序运行时需要电脑保持开机并联网。iPhone App 里的钥匙串登录状态不能直接被电脑读取，因此桥接项目需要独立、由用户本人授权的登录流程。

## 分阶段验收

1. 只读：小智查询已绑定饮水机和洗浴设备的状态；无法登录、设备离线等情况明确报错。**已完成代码，尚需真实账号验证。**
2. 写操作：明确发出开水指令后直接请求；关水保持可调用。**已完成代码与模拟测试，尚需真实设备验证。**
3. 操作后核对设备状态与实际订单，不能把接口“接受请求”当成设备已执行或扣费已完成。

喝水接入点参考现有江财生活台的 `Water798.swift`：`ui/app/dev/status`、`dev/start`、`dev/end`。洗澡接入点参考 `ShowerService.swift` 的 `prepareCloud`、`startCloud`、`endCloud`。这些接口和登录状态需在真实设备上复核。若洗浴设备只支持蓝牙控制，电脑上的桥接程序无法代替手机近场控制。

## 安全约束

- 密码、会话令牌、MCP 接入点和设备编号不得写进代码、日志或公开仓库。
- 开水请求需由本人明确提出；程序在发送前检查设备状态，洗澡还检查余额、订单和费用条件。电脑不再弹出二次确认。
- 不公开监听控制端口；默认只在本机使用。
- 使用真实设备前，先验证结束和结算操作能可靠完成。

## 待确认

- 用户能否在小智控制台看到“配置角色 → MCP 接入点”。
- 慧生活798和住理生活能否在桥接程序中独立登录；不导出 iPhone 钥匙串。
- 洗浴设备的云端开关水是否已在真机上验证。

参考：[小智 MCP 示例](https://github.com/78/mcp-calculator)、[小智官方项目](https://github.com/78/xiaozhi-esp32)。

