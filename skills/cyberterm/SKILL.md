---
name: cyberterm
description: 用于 CyberTerm 的 Vi 交互设计与评审、Buffer 按键和命令命名、Windows 初始化、微雪 ESP32-S3-RLCD-4.2 与 ESP32-S3-Touch-RLCD-4.2C 双目标固件开发与发布、跨版本资源统计、K99/通用 BLE 蓝牙输入、Wi-Fi 与独立 SSH 终端、RDK X5 串口登录及 MIPI 实屏验证。普通微雪示例用 waveshare-rlcd。
---

# CyberTerm 工程技能（按任务加载路由）

> **工作区发现原则**：始终从包含 `cyberterm.ps1` 的当前检出工作区根目录执行，**禁止硬编码任何本机盘符（如 `E:` / `D:`）**，不要从技能安装目录推导工作区位置。本技能是面向 AI 智能体的**任务式操作路由**，而非唯一知识源；所有长期规范均由仓库公开文档维护，本文件只引用不复制。

## 核心权威入口（先读再做）

| 任务类别 | 必读权威文档 |
|---|---|
| DSL 审查与代码/命令改动 | 根目录 `AGENTS.md`、`docs/功能设计模板.md`、`CyberTerm/firmware/CyberTerm/src/modules/Modules.h` |
| 文件新增、归档与目录检查 | `docs/REPOSITORY_STRUCTURE.md`（唯一权威目录与归属规范） |
| 架构、存储、安全、Feature 与三层工程知识 | `docs/architecture/系统架构与工程契约.md` |
| Vi 交互、对象模型、静默成功与缩写 | [交互设计原则](references/interaction.md)、`docs/V1.9.5交互审计.md`、`docs/V1.9.5命令兼容矩阵.md` |
| 证据分级、未测项与待修缺陷 | `docs/quality/测试验收与证据分级.md`、`docs/governance/v1.9.6/00-precheck-review.md` |
| Windows x64 环境初始化与故障恢复 | [Windows 初始化指南](references/windows-setup.md) |
| 固件发布、资源统计与口径 | [发布流程和计算规则](references/releases.md)、`build/README.md` |
| 日常开发、烧录与 X5/摄像头工具 | `CyberTerm/tools/README.md`、`CONTRIBUTING.md` |

---

## 一、本地交互、DSL 与架构要点

- **DSL 优先**：任何功能增改前先核对 `AGENTS.md` 九问与 `Modules.h`。菜单直接提交结构化 `Request` / `LocalOp`（严禁拼命令字符串再解析），保留 `Origin`/`Context`/`Result` 隔离与脚本白名单。纯显示、算法或驱动适配不增加 DSL。
- 当前为 [V3.0](../../docs/V3.0/README.md)，`Version.h` 标识为 V3.0，双板均已正式发布。正式双板应用见[发布表](../../build/README.md)。切换与路径以[用户指南](../../docs/独立联网终端.md)为准。
- **源码核对要点**
  - 四级静态 Feature 框架（L0/L1/L2 `ping=1`/L3 `scp=1`），默认源在 `src/config/Features.h.example`，本地 `Features.h` 与 `FeatureResolved.h` 由 Git 忽略，官方默认构建用 `.\cyberterm.ps1 Build -DefaultFeatures`；
  - 统一 VFS 命名空间（`/`、`/home`、`/connections`、`/mnt/sd`、`/dev`、`/proc`），`ct`/`sd`/`sdrm` 均已 `LegacyBlocked` 封禁；文件与对象操作（`ls`/`cd`/`pwd`/`tree`/`mkdir`/`touch`/`cat`/`less`/`head`/`tail`/`cp`/`ed`/`mv`/`rm`/`sha256sum`）与会话/系统/网络操作（`ps`/`fg`/`kill`/`uname`/`df`/`free`/`uptime`/`date`/`ip`/`ssh-keygen`/`ssh-copy-id`/`ping`/`scp`/`exit`/`clear`/`passwd`）归属 Local Shell；V3.0 `cd` 无参及 `cd ~` 指向 `/home`，连接树仍在 `/connections`，保留 `cd -` 每会话独立交换（逻辑 Home 映射到 `/mnt/sd/cyberterm`，`:view`/`:source`/`:load` 拒 `~`）；远端 SSH 与本地 TTY 保持纯字节透传；同域连接 `cp` 保留受保护完整复制，跨域 `cp`（连接/`dev`/`proc`↔SD）与 `cat` 连接输出使用 `CT-CONNECTION 1` 脱敏公开文本（绝不泄露凭据/信任）；Local Shell 支持 16 个 `Redirectable` 纯数据命令的单尾部 `>`/`>>` 重定向（64 KiB 单次 / 1 MiB 追加，覆盖统一确认，拒绝同路径截断与受保护路径）；`ed` 与 `passwd` 独占输入不入历史，SD `cp`/`sha256sum` 为 1 MiB，默认 SCP 为 100 MiB，回环夹具限制为 1 MiB；
  - Vi 与 Local Shell 严格入口分离：仅 Vi 支持 ≥2 字符唯一前缀；Shell 禁用前缀缩写与前导 `:` 且不继承 Vi 别名，Shell `man`/`less` 走双端同步终端分页器，Shell `help` 按 4 类分组；
  - Vi 与 Shell 共享 100 条环形存储并按模式标签逻辑隔离（优先 PSRAM，SD 空闲合批至 `/cyberterm/.history` 采用 `CTH2` 格式，遇旧 `CTH1` 重置不猜测，`history` 无参列当前模式历史，`history -c` 按当前模式确认清除）；
  - 在首页（或教程/PIN 解锁页，USB 处于默认非 PC 传输态且无活动 SSH）按住 `KEY` 1–3 s 进入 PC 人工键盘（与 BLE 共享静默成功规则），按满 3 s 进入 `PC API / COM`（保留旧机器协议，拒绝 `man`/`passwd`/重定向）；检查静默成功时必须分别断言屏幕、人工串口原文与协议串口；
  - F12 后用 `:b` 查 B1～B8，`:b#` 与 `:b #` 均切回上次对象。Shell `ps`、`fg` 和 `kill` 使用 SSH SID。外接节点仅在桌面夹具可用。命令、手册和字形计数以当前自动校验为准。
- **历史键位隔离**：`docs/history/` 与 `docs/verification/` 中的旧版键位（如 V1.1 两入口首页、V1.9.1 单字符前缀或 V1.9.5 CT/SD 双域）仅用于复现对应历史版本，严禁当作当前规范。

---

## 二、构建、测试、发布与烧录纪律

- **双远端推送**：每次获准推送 CyberTerm 时，将同一组获准的分支和标签同时推送到 GitHub 与 CNB，逐端核验对象 ID。按[双远端操作规则](references/releases.md#双远端推送)检查配置与处理单端失败。仅本地提交不触发推送。

- **平台限制**：仅支持 Windows x64 + PowerShell 7 + Python 3.12 x64。本机依赖与产物统一隔离于 `.cyberterm/`；正式镜像与唯一资源表在根目录 `build/`。清理缓存只清 `.cyberterm/build/`，勿删 `.cyberterm/`。
- **日常 Dev 极速模式（默认）与正式发布 `-Strict` 门禁分离**：
  - **日常开发/调 bug**：默认走 Dev 快车道——`.\cyberterm.ps1 Test`（默认单板 Mono + `standard` 变体，增量多线程编译与并发运行；加 `-Case xxx` 极速直跑目标用例）、`.\cyberterm.ps1 SshTest`（默认单板独立增量运行）、`.\cyberterm.ps1 Build`（单板增量，或 `-Board Mono,4.2C` 并行双板）、`.\cyberterm.ps1 FlashDirect -Board <Mono|4.2C> -Port COMx`（允许脏工作区直接写入 `0x10000`，仍核对 USB 序列号防混刷与 MD5 校验），或直接用 `.\cyberterm.ps1 Dev -Board <Mono|4.2C> [-Port COMx] [-WithTest]` 一键完成“编+刷”。
  - **正式发版前验证**：加 `-Strict` 跑完整门禁——`.\cyberterm.ps1 Test -Strict`（双板 × 5 变体）、`.\cyberterm.ps1 SshTest -Strict`（含全量 `Test` 与双板回环）、`.\cyberterm.ps1 Build -Board Mono,4.2C -DefaultFeatures`、`.\cyberterm.ps1 FlashDirect -Strict`（或 `-Candidate -Version $v`）。板型仅在 Board.h、显示边界及驱动选择，禁止作为 Feature 或在应用中判断。切勿以 `Flash` 或 `Install` 验证新检出。
- **发布纪律**：按 [releases.md](references/releases.md) 复核两板 Plan，每版用 `Release -Candidate -Board Mono,4.2C -Version $v` 归档同一干净提交的默认配置。保留原构建，双板分别验收后用 `Release -Board Mono,4.2C -Version $v` 正式登记并逐板复核资源，两个阶段均执行 `CheckReleases`。严禁以重编镜像冒充历史实测版本；严禁将离线通过或烧写校验宣称为实机交互验收通过。
- **烧录与安全授权**：
  - 仅在用户**明确要求更新板端**并确认退出活动终端/编辑会话后才执行 `Flash -Board Mono`（经 X5）或逐板 `FlashDirect -Board <Mono|4.2C> -Port COMx`（须按[工具说明](../../CyberTerm/tools/README.md)私下登记并复核身份）；
  - 分版本核对[工具规则](../../CyberTerm/tools/README.md)。V2.6 起双板核对 `ct_16m_ota4m_v1` 与 `otadata` 选中 4 MiB `app0`。仅 V2.5 及以前区分 Mono 3 MiB `app0` 与 4.2C 原厂 8 MiB `factory`。板型仍独立核验，布局不匹配即停止，不自动迁移。X5 仅绑定黑白板。
  - 禁止自动接受陌生 SSH 主机密钥；禁止把密码、PIN、私钥或未脱敏私有日志写入仓库或照片；禁止用清空整个 NVS 代替删除单条记录。

---

## 三、X5 联调、实拍验收与调试分界

- **经 X5 联调**：先 `Doctor` 再 `Status`。闪连电脑 `192.168.128.100`，X5 `usb0` 为 `192.168.128.10`，仅使用 `.cyberterm/RDK-X5-RLCD-Terminal/known_hosts` 中已信任的主机公钥。若 RNDIS 出现 `169.254` 地址先查网卡与路由，回环 ping 成功不代表设备在线。`Install` 仅用于配置 X5 串口登录，目标须已运行正式终端固件。
- **屏幕抓拍**：仅在用户确认画面适合拍摄后用 `Capture`；验证 `top` 刷新用 `PairShots` 并实际打开两张图对比时钟、任务数、反白、列对齐与底栏覆盖。**禁止拍摄密码、PIN 或配对码**。不能用服务状态代替实屏画面。带电池主机重启未覆盖屏端断电。
- **硬件与协议调试分界**：
  - 数据链路：通用 BLE HID 键盘 → BLE HOGP → ESP32-S3 `libvterm 0.3.3` → TinyUSB CDC / Wi-Fi SSH；50 列 × 18 行，8×16 字格，顶栏 12 px（`y=0..11`，正文 `y=12..299`）；ESP32-S3 仅支持 BLE 4.0/5.0，不支持经典蓝牙 3.0（`BTHENUM`）。
  - X5 无自研常驻桥接；`ttyS0` 是内核控制台，`ttyACM` 编号可变，不能据此承诺早期启动日志。USB 正式端口只能承载用户输入与终端应答，禁用调试打印、按键记录和本地回显。不要同时启动 `X5Mini`、串口监视或 `K99Probe`。
  - **BLE 历史排障经验（K99）**：Link code `534`（`0x200+0x16`）为本地主动断开，须先查此前最早失败阶段；`Pairing 8` 曾由配对空间 `3/3` 且缺少 `FULL` 回调触发，保留已有 NVS、满额时允许临时加密连接（`ready (session)` 不保证断电自动重连）；多路通知未解析数不等于丢键数。实验诊断详见 `CyberTerm/experiments/K99Probe/README.md`。
