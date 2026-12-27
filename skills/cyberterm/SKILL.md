---
name: cyberterm
description: 用于 CyberTerm 的 Vi 交互设计与评审、Buffer 按键和命令命名、Windows 初始化、微雪 ESP32-S3-RLCD-4.2 固件开发与发布、跨版本资源统计、K99 蓝牙输入、Wi-Fi 与独立 SSH 终端、RDK X5 串口登录及 MIPI 实屏验证。普通微雪示例用 waveshare-rlcd。
---

# CyberTerm

从含 `cyberterm.ps1` 的工作区根目录执行，当前为 `E:\微雪屏幕`。正式源码在 `CyberTerm/firmware/CyberTerm`，登录配置在 `CyberTerm/host/x5`，项目策划、路线图、开发环境和 PDF 生成脚本放在根目录 `docs/`，现场证据在 `docs/verification/README.md`。 `CyberTerm/` 仅保留固件及相关测试、配置和工具。按任务读取 `CyberTerm/tools/README.md` 中相应操作。不要从技能安装目录推导工作区位置。

## DSL 优先审查

新增功能、调整能力或重构前，先读工作区根目录的 `AGENTS.md`，核对现有命令、缩写和脚本，记录 DSL 决策及理由。功能设计使用工作区的 `docs/功能设计模板.md`，保留 DSL 影响分析。菜单和命令共享结构化操作及权限检查。仅改变显示、算法或驱动时不增加命令。

## 本地交互设计与评审

开发版从具体操作链验证意图连续性和信息最小充分性。参照工作区 `docs/V1.9.5交互审计.md` 与 `docs/V1.9.5命令兼容矩阵.md`。CT 与 SD 共用 touch/cat/cp/ed，touch 在 CT 只创建草稿。检查复制凭据、主机信任、备份往返、ed 独占输入和静默成功。修改 SCP 时用 SshTest 同时验证模拟和真实回环，双向单文件上限 1 MiB，默认关闭。

**One Window. Everything is a Buffer. Think in Vim.** 设计或修改本地界面、键位、命令、帮助和教程前，先读[交互设计原则](references/interaction.md)。先确定输入归属和当前对象，再选用 Vi 语义。单个 `d` 或 `g` 不执行动作，`dd` 删除记录须确认。保护实时 TTY 和 SSH 输入。

规划与已发布行为分开说明。按检出版本核对 `LauncherState.h`、`Launcher.cpp`、`src/modules/Modules.h` 及对应测试。下文带版本号的旧键位只用于复现该版。

V1.9.3 的目录、定位、配置和备份契约见工作区 `docs/V1.9.3.md`。变更命令时同步运行前缀对照并更新矩阵。涉及树和恢复时检查 `tree.power`、`backup.compat`、`backup.power`，分别覆盖单条变更和备用命名空间切换。升级实机前先保留旧版可读的 v1 备份。

V1.9.4 引入四级静态 Feature 框架（L0 Core / L1 Built-in / L2 Standard / L3 Optional），配置位于 `CyberTerm/firmware/CyberTerm/src/config/Features.h.example`（受 Git 管理）与本地 `Features.h`（Git 忽略，由 `CyberTerm/tools/features.py` 严格解析生成 `FeatureResolved.h`）。`version` 展示 Vim 风格 `+/-` 特性，新增 `ssh-keygen`、`ssh-copy-id`、SSH 失败阶段诊断、L2 `ping`（默认启用）与 L3 `scp`（SFTP v3 单文件流式传输，默认关闭）。官方默认构建用 `.\cyberterm.ps1 Build -DefaultFeatures`。

## Windows 首次检出与更新

下载、依赖、缓存、编译中间文件和本机私有记录统一放入 Git 忽略的 `.cyberterm/`。本机编译写 `.cyberterm/build/`。根目录 `build/` 专供 Git 跟踪的正式固件和唯一的跨版本对照表。清理缓存时保留发布目录、私有实拍、SSH 记录和历史固件。工具源码留在 `CyberTerm/tools/`。

遇到新电脑、Git clone、pull 后缺少目录、下载或解压失败时，先读 [Windows 初始化指南](references/windows-setup.md)。只支持 Windows x64 和 PowerShell 7。以检出的工作区脚本和版本为准，避免硬编码原电脑路径。仅编译用 `.\cyberterm.ps1 Init -BuildOnly`，一般开发用 `.\cyberterm.ps1 Init`，需要下载本地 X5 工具副本时用 `.\cyberterm.ps1 Init -WithX5`。然后 Doctor、Build，已装 MinGW 时再 Test。初始化不操作实物，SSH 主机记录和历史镜像缺失不阻止本地构建。切勿以 Flash 或 Install 验证新检出。三色板需重新核对驱动和板型。

## 固件发布和资源统计

准备发布新版本、核验固件、计算资源占比或比较版本时，先读[发布流程和计算规则](references/releases.md)。每版只增加 `build/CyberTerm-V版本号.bin` 和 `build/README.md` 中的一行。选定镜像后使用 Release，核验使用 CheckReleases。禁止以重新编译的不同镜像冒充实测版本。发布、烧写和远程推送分别处理。

## 选择路径

- V1.1 笔记本键盘模式见 `docs/独立联网终端.md`。V1.1 固件改用 TinyUSB CDC（`USBMode=default`），关闭 PuTTY 不会触发 ESP32-S3 硬件重启，且约 250 ms 后自动退出 PC 键盘模式。电脑直连黑白屏时在首页长按 KEY 约 1 秒，底栏确认 PC keys / COM 后才在 PuTTY 输入。115200、8N1、无流控，关闭本地回显、行编辑和日志。USB 默认用于 Local TTY，不能根据主机发来的字节自动切换模式。连接 X5 时不要启用 PC 键盘。PC 直连更新固件可使用 `.\cyberterm.ps1 FlashDirect -Port COMx`（自动 1200 bps 切下载模式、校验分区表、仅写 `0x10000` 保留 NVS）。修改 SerialKeys.h、Console.cpp 或 Launcher.cpp 后跑 SshTest。

- V1.1 直连 Wi-Fi、SSH 与扩展特性：
  - 首页 1 为本地 TTY，2 为远程 SSH。F12 菜单：1 首页/SSH 延迟诊断、2 Wi-Fi、3 通用蓝牙键盘、4 机器信息、5 操作提示音开关（`Sound: Off / On`，ES8311 DAC 仅输出，独立 NVS 键 `snd1`，默认静音不初始化硬件，TTY/SSH 正文与密码输入静音）。
  - 通用 BLE HID 键盘：`Keyboard.cpp` 匹配标准 HID Service UUID `0x1812` / Keyboard Appearance `0x03C1`（含 `SCAN_RSP`）并兼容 Passkey / Numeric Comparison / Just Works 配对，`F12 → 3 → F` 忘记旧键盘并扫描新键盘。ESP32-S3 硬件仅支持 BLE 4.0/5.0，不支持经典蓝牙 3.0（`BTHENUM`）。
  - NTP 顶部时钟：`Clock.h` 联网异步 SNTP（UTC+8 `HH:mm`，未同步 `--:--`），TTY/SSH 状态栏位于顶部 `y=0..11`，正文 `y=12..299`（按 8 px tile 对齐）。
  - SSH Ed25519 公钥登录：`Accounts → K` 生成/查看板端密钥（AES-256-GCM 存 NVS 键 `k10`）并以 `QrCode.h` 渲染公钥二维码；SSH 会话内按 `F12 → K` 一键幂等部署公钥到 `~/.ssh/authorized_keys` 并自动切换该账号为免密登录。
  - 禁止自动接受陌生主机密钥，禁止把密码或私钥明文写入日志、文档和仓库。更新应用保留 NVS，禁止用清空整个 NVS 代替删除单条记录。执行 SshTest 后另验冷启动、已存网络切换、账号登录和删除。

- 改固件先检查 `Terminal.h`、`Console.cpp`、`Keyboard.cpp` 中相关模块。用 `.\cyberterm.ps1 Test` 和 `.\cyberterm.ps1 Build` 验证。需要真实 top 数据时用 Replay。离线回放与实机结论分别说明。保留 X5Mini 和 K99Probe 实验供对照。
- 板子经 X5 连接时，先 Doctor 再 Status。闪连电脑 192.168.128.100，X5 的 usb0 为 192.168.128.10。仅使用已信任的 known_hosts，优先 SSH 密钥或进程内凭据，不写密码到项目。若 RNDIS 为 169.254 地址，先查网卡和路由，隧道或回环 ping 成功不能证明设备在线。仅在获准修复闪连时调整已核对的接口。
- 只有用户要求更新板端时才 Flash；此动作重编并仅写匹配的黑白屏应用分区。先确认用户已退出终端，不能终止登录或编辑会话。只编译或 Plan 时不连板。Install 仅用于请求配置 X5 登录时，目标需已运行正式终端固件。若屏幕直连电脑，按 waveshare-rlcd 方法复核序列号和端口，明确指定正式 sketch，勿套用 X5 路径。
- 要求查看屏幕时，在用户已准备好且画面适合拍摄后用 Capture。验证 top 刷新用 PairShots；实际打开两张图对比时钟、任务数、反白、列对齐和底栏覆盖。禁止拍摄密码或配对码。失败时说明能确认的范围，不能用服务状态代替画面。重启验证记录启动时延、tty、行列、会话、键盘是否需要重配。带电池重启主机未覆盖屏端断电。

- V1.9.5 开发版从 TTY 进入 PC 时按住 KEY 满 1 秒、未满 3 秒松开为人工键盘。按满 3 秒为 PC API / COM，保留原自动化协议。两种模式均长按 1 秒退出。检查本地静默成功时分别观察 BLE、人工串口原文和协议串口，不以屏幕截图替代串口断言。

## 调试分界

通用 BLE HID 键盘 → BLE HOGP → ESP32-S3 上的 libvterm → USB CDC（TinyUSB）/ Wi-Fi SSH。50 列 18 行，8×16 字格，顶栏 12 像素（`y=0..11`，正文 `y=12..299`）。X5 无自研常驻桥接。ttyS0 是内核控制台，ttyACM 编号会变化，不能据此承诺早期启动日志。USB 正式端口只能承载用户输入和终端应答，禁用调试打印、按键记录和本地回显。不要同时启动 X5Mini、串口监视或 K99Probe。

K99 的 534 是本地主动断开，先查之前的失败；Pairing 8 曾由配对空间 3/3 且缺少 FULL 回调触发。保留已有 NVS，容量不足允许临时加密连接。K99 ready (session) 不保证断电恢复。多路报告逐来源跟踪，未解析数不等于丢键数。需要实验日志时参见 `CyberTerm/experiments/K99Probe/README.md`，只有板上明确运行该探针并已直连电脑时才能使用对应监听脚本。
