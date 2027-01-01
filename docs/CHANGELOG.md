# CyberTerm 版本演进记录（Changelog）

> **[V3.0（当前版本）](V3.0/V3.0-M6-候选与综合验收记录.md)**　双板首页支持 4×2 图标和 Vi 翻页，4.2C 增加菜单触控。单窗口切换支持 B1～B8，Shell 的 `~` 改指 `/home`，旧连接分组请使用 `/connections/work`。外接设备仅有桌面夹具。

> **[V2.7](V2.7详细设计.md)**　完成 V2.6 双板统一 4 MiB OTA Flash 分区架构（`ct_16m_ota4m_v1`）合入，并落地 UX-01 ~ UX-07 使用体验精炼：精简 Shell 提示符（取消 `ct:`、路径 ≤ 14 列 / 总计 ≤ 16 列）并与 50 列多行自动换行跨行编辑统一设计；改进错误命令历史记录（已知安全命令失败也入史，未知命令仅本次会话内存回忆且锁屏清除）；新增 Local Shell 专属 `ll`（等价 `ls -l`）；优化 SCP 目录目标（`.` 与末尾 `/`）、SSH 别名补全与速度/ETA 进度显示；统一命令、`/connections`、`/mnt/sd`（FAT32 精确匹配 + 两步安全仅改大小写重命名）及 Tab 补全的大小写敏感语义；同步 `100 MiB` 等帮助/手册/文档并加入 `check_i18n.py` 防漂移门禁。已完成 Mono/4.2C 双板 880/880 离线回归、真实 SSH/SFTP 回环及双板统一分区实机验收，成对发布至[资源表](../build/README.md)。

> **[V2.5](#v252026-12-30--x5-双板-local-tty-兼容与-tinyusb-串口稳定性修复)**　修复 V2.4 切换 TinyUSB CDC+MSC 后 X5 直连 Local TTY 失效与误触发问题：X5 端 `udev`/`systemd` 改为按 Espressif `303a:1001` `ttyACM*` 通用匹配（同时兼容任意黑白屏 Mono 与三色屏 4.2C、保留 V2.4 USB MSC 交换盘且不放开 X5 烧录绑定）；固件侧取消空闲首页自动切入 PC 键盘模式（改为仅长按板载 `KEY` 1 秒手动进入），避免 X5 `agetty` 登录提示被误解析为 UI 快捷键；同步修复 `Console.cpp` 在 TinyUSB 64 字节 TX 缓冲下 `transmit()` 大于 64 字节时的发送死锁。

> **[V2.4](governance/idea11/研究与性能测试报告.md)**　完成 IDEA-11 专项研发并合入正式版：默认启用 `+scp` 并将单文件 SFTP 传输上限从 1 MiB 提升至 **100 MiB**（8 KiB 流式读写、2 路流水线、优先 `aes128-ctr` 加密与预检剩余空间）；新增 **USB CDC+MSC 隔离 U 盘交换区**（160 MiB 独立 FAT32 镜像 `CYBERTERM`、64 位 LBA 边界拦截、PIN 锁屏/忙碌态自动交接、运行时后台自动初始化及活动传输保活）；同时纳入 `loopTask` 16 KiB 栈修复与待机锁屏中文垂直居中优化。已完成 Mono/4.2C 双板回归与本机真实 SSH/SFTP 回环测试，并成对发布双板镜像至[资源表](../build/README.md)。

> 从 V1.9.5 升级请先读 [用户操作指南](独立联网终端.md)。V2.1 纳入了 [V1.9.7](V1.9.7.md) 的统一 VFS 目录、温湿度/系统节点、Tab 补全、双语手册与待机切源/重启复核修复；V2.2 完成 Vi/Shell 交互体系精炼；V2.3 在此基础上构建对象双向语义与重定向闭环。

V0.5 至 V1.9.5 的历史固件仅用于黑白板。[历史版本详细设计与计划](history/README.md)按当时的硬件和配置阅读。

## 版本总览

| 版本 | 日期 | 状态 | 镜像大小 | 静态 RAM | 核心主题 |
|---|---|---|---:|---:|---|
| [V0.5](../build/CyberTerm-V0.5.bin) | 2026-12-25 | 已发布 | 942,528 B (`29.96%`) | 34,860 B | 独立 USB 串口终端与 K99 蓝牙键盘首版基线 |
| [V1.0](../build/CyberTerm-V1.0.bin) | 2026-12-25 | 已发布 | 1,665,552 B (`52.95%`) | 57,824 B | 独立 Wi-Fi + SSH 客户端、加密存储与笔记本键盘模式 |
| [V1.1](../build/CyberTerm-V1.1.bin) | 2026-12-26 | 已发布 | 1,891,872 B (`60.14%`) | 87,584 B | NTP 顶栏时钟、操作提示音、通用 BLE 键盘、TinyUSB 与 Ed25519 公钥登录 |
| [V1.2](history/releases/V1.2.md) | 2026-12-26 | 开发基线 | 1,912,416 B (`60.79%`) | 88,712 B | 全页面 Vi Mode 与 `:` 命令模式、1000 行回看、SSH 保活重连与电量监控 |
| [V1.3](../build/CyberTerm-V1.3.bin) | 2026-12-26 | 已发布 | 1,935,360 B (`61.52%`) | 89,368 B | 16 槽位主机别名与无损迁移、桌面时钟待机、PIN 锁屏与可交互 Vi 教程 |
| [V1.4](../build/CyberTerm-V1.4.bin) | 2026-12-26 | 已发布 | 1,941,984 B (`61.73%`) | 89,544 B | 统一命令引擎、编译期模块清单与命令自动化回归测试 |
| [V1.5](../build/CyberTerm-V1.5.bin) | 2026-12-26 | 已发布 | 2,010,864 B (`63.92%`) | 109,752 B | SD 卡浏览/脚本执行/`:mkdir`/`:touch`、PC 键盘回显与反馈、`:version` 构建信息 |
| [V1.6](../build/CyberTerm-V1.6.bin) | 2026-12-26 | 已发布 | 2,019,840 B (`64.21%`) | 113,520 B | 本地持续命令模式（`:shell` REPL）、主界面 4 入口、PC 终端 PIN 登录门禁、SD 删除/重命名/搜索与运行期监控 |
| [V1.7](../build/CyberTerm-V1.7.bin) | 2026-12-26 | 已发布 | 2,020,592 B (`64.23%`) | 113,632 B | 新建 SSH 表单重排（`Alias` / `IP + Port` / `Username`）、无歧义命令缩写系统与 `uname` 彩蛋 |
| [V1.8](../build/CyberTerm-V1.8.bin) | 2026-12-26 | 已发布 | 2,033,664 B (`64.65%`) | 118,144 B | 4 路并发多 SSH 会话管理（`ps`/`fg`/`bg`/`kill`、`:b`/`:bn`/`:bp`/`:b#`）、精简 `F12` 菜单与锁屏后台校时 |
| [V1.9.1](../build/CyberTerm-V1.9.1.bin) | 2026-12-26 | 已发布 | 2,043,696 B (`64.97%`) | 119,184 B | SD 卡加密版本化一键备份与跨板恢复（`:save`/`:backup`、`:load`/`:restore`，记录来源固件版本） |
| [V1.9.2](../build/CyberTerm-V1.9.2.bin) | 2026-12-27 | 已发布 | 2,084,128 B (`66.25%`) | 119,680 B | 统一 Vi 交互、三层设备标识、中英文界面、`:set` 设置命令 |
| [V1.9.3](../build/CyberTerm-V1.9.3.bin) | 2026-12-27 | 已发布 | 2,103,296 B (`66.86%`) | 120,776 B | CT/SD 显式域与连接分组树、统一 `:set` 配置、有界 Vi 计数定位与 v2 原子备份恢复 |
| [V1.9.4](../build/CyberTerm-V1.9.4.bin) | 2026-12-27 | 已发布 | 2,116,480 B (`67.28%`)（最小 2,108,176 B / 最大 2,127,248 B） | 121,232 B（最小 120,792 B / 最大 123,512 B） | 静态 Feature 裁剪框架、Vim 风格 `:version`、`ssh-keygen`/`ssh-copy-id`、SSH 阶段诊断、L2 `ping` 与 L3 `scp`（SFTP v3） |
| [V1.9.5](../build/CyberTerm-V1.9.5.bin) | 2026-12-27 | 已发布 | 2,138,304 B (`67.97%`)（最小 2,129,952 B / 最大 2,151,392 B） | 121,008 B（最小 120,568 B / 最大 123,488 B） | CT/SD 对象操作闭环（`touch`/`cat`/`cp`/`ed`）、带点别名、临时 SSH、静默反馈与 PC 人工模式、SCP 1 MiB 边界、100 条 PSRAM/SD 命令历史与 `history -c` |
| [V1.9.6](V1.9.6详细设计.md) | 2026-12-27 | 知识治理里程碑 | 同 V1.9.5（零代码/镜像变动） | 同 V1.9.5 | 全仓库非代码资产盘点与知识精炼、仓库结构与文件归属规范、中期路线图（止于 V3.0）与独立创意池、三层工程知识与跨智能体验证 |
| [V2.1](V2.1.md) | 2026-12-29 | 已归档正式版 | [双板镜像与 APP](../build/README.md) | [逐板静态 RAM](../build/README.md) | 同源双目标（Mono + 4.2C），独立驱动、构建与直连校验，纳入 V1.9.7 统一 VFS、Tab 与 `man` |
| [V2.2](V2.2详细设计.md) | 2026-12-29 | 标签 `V2.2`（已验证） | 仅源码与标签 | — | Vi/Shell 严格入口分离、Shell 双端同步与终端 `man` 分页器、`passwd`、`clear`/`cls`、`exit`、`ls [path]`、`CTH2` 模式隔离历史与 `ct`/`sd`/`sdrm` 封禁 |
| [V2.3](V2.3详细设计.md) | 2026-12-29 | 已归档正式版 | [双板镜像与 APP](../build/README.md) | [逐板静态 RAM](../build/README.md) | Semantic Exploration：对象跨域 `cp`、`CT-CONNECTION 1` 公开编解码、单尾部 `>`/`>>` 重定向、18 项已有命令增强与 10 个新增 Shell 命令 |
| [V2.4](governance/idea11/研究与性能测试报告.md) | 2026-12-29 | 已归档正式版（Mono + 4.2C） | [双板镜像与 APP](../build/README.md) | [逐板静态 RAM](../build/README.md) | IDEA-11 落地：100 MiB 流式 SFTP（默认 `+scp`）、160 MiB USB CDC+MSC 隔离 U 盘交换区（含运行时自动建盘与 PIN 门禁）、`ls` 16 KiB 栈修复与锁屏徽章居中 |
| [V2.5](#v252026-12-30--x5-双板-local-tty-兼容与-tinyusb-串口稳定性修复) | 2026-12-30 | 已归档正式版（Mono + 4.2C） | [双板镜像与 APP](../build/README.md) | [逐板静态 RAM](../build/README.md) | X5 通用双板（Mono/4.2C）Local TTY 支持、取消首页自动切入 PC 键盘模式防 `agetty` 串扰、修复 TinyUSB 64 B TX 分片发送死锁 |
| [V2.6](V2.6详细设计.md) | 2026-12-30 | 已合入 `main` | 随 V2.7 成对发布 | — | 双板统一 16 MiB 双 4 MiB OTA Flash 分区（`ct_16m_ota4m_v1`）、一次性迁移/恢复工具与 Website 同步门禁 |
| [V2.7](V2.7详细设计.md) | 2026-12-31 | 已归档正式版（Mono + 4.2C） | [双板镜像与 APP](../build/README.md) | [逐板静态 RAM](../build/README.md) | 使用体验精炼（UX-01~07）：提示符精简与长命令换行、错误命令历史、`ll`、SCP 目录目标与进度、文档防漂移与统一大小写敏感语义 |
| [V3.0](V3.0/README.md) | 2027-01-01 | **当前正式版（Mono + 4.2C）** | [双板镜像与 APP](../build/README.md) | [逐板静态 RAM](../build/README.md) | 基础架构重构、Buffer 切换、逻辑目录、图标分页与三色板菜单触控 |

---

## V2.5（2026-12-30 · X5 双板 Local TTY 兼容与 TinyUSB 串口稳定性修复）

- **X5 端通用双板 Local TTY 支持**：更新 `CyberTerm/host/x5/90-cyberterm.rules` 与 `cyberterm-getty@.service`，按 Espressif ESP32-S3 USB CDC（`idVendor=303a`、`idProduct=1001` 的 `ttyACM*`）通用匹配，同时支持任意 Mono 与 4.2C 在 V2.4 TinyUSB（CDC+MSC）及旧 HWCDC 模式下自动拉起 `18×50` 登录终端；不触碰 USB MSC 块设备（`sda`），工作站 X5 烧录链路仍严格锁定 Mono。
- **消除 X5 `agetty` 误触 PC 键盘模式隐患**：取消 `Console.cpp` 在空闲首页检测到 USB 连接且无蓝牙键盘时自动切入 `PC keys` 模式的逻辑，保留长按板载 `KEY` 1 秒手动进入 `PC keys`（3 秒进入 `PC API`）、长按 1 秒或拔线退出的显式切换，避免 X5 串口登录提示被误解析为 UI 快捷键。
- **修复 V2.4 TinyUSB 64 字节 TX 发送死锁**：`Console.cpp` 的 `transmit()` 改为按 `min(Serial.availableForWrite(), used - sent)` 分片发送，解决 TinyUSB `CONFIG_TINYUSB_CDC_TX_BUFSIZE=64` 下 `tx[128]` 超过 64 字节时 Local TTY 发送永久阻塞的问题。
- **DSL 影响**：无新增或变更 DSL 命令、参数、别名或协议。

---

## V2.4（2026-12-29 · 100 MiB SCP 与 USB MSC 隔离文件交换）

- **100 MiB 流式 SFTP（默认启用 `+scp`）**：将 `CT_FEATURE_SCP` 纳入官方默认配置（`+ping +scp`）；`Scp::Limit` 提升至 `100 MiB`（`104,857,600 B`），采用 `8 KiB` 连续流式读写（`Storage::ReadStream`）、`2` 路流水线（16 KiB 在途窗口）与 `aes128-ctr` 优先加密；下载前预检 SD 剩余空间，后台 `ct-scp` 任务栈提升至 `20 KiB`（Core 1）。详见 [IDEA-11 研究与性能测试报告](governance/idea11/研究与性能测试报告.md)。
- **USB CDC+MSC 隔离 U 盘交换区（`UsbExchange`）**：在 TinyUSB 上实现 CDC 串口与 MSC 大容量存储复合设备，将 SD 卡隐藏文件 `/sd/cyberterm/.usb_exchange.img`（160 MiB 独立 FAT32，卷标 `CYBERTERM`）映射为隔离 U 盘，严格隔离 CyberTerm 私有配置与系统文件；内置 64 位 LBA/偏移/长度越界拦截、PIN 锁屏/前景忙碌态自动卸盘与回交、无盘运行时后台 `ct-usb-init` 原子建盘初始化，以及活动 MSC I/O 期间待机保活；`info` 命令新增 `USB MSC` 状态与 `usbd` 栈高水位输出。
- **稳定性与细节修复**：纳入 `loopTask` 16 KiB 栈扩容与 `CT_NOINLINE` 拆分（修复 Shell `ls` 栈溢出重启）及待机页中文 `锁定` 徽章垂直居中修复；保留 `CyberTerm/experiments/Idea11Bench/` 独立硬件基准探针。
- **验证与回归**：通过 `test_tools.py`（23/23）、Mono/4.2C 双板 5 变体命令回归（862/862）及双板本机真实 `libssh`/SFTP 回环测试（SHA-256 核验），并成对发布 Mono 与 4.2C 正式固件至 [build/README.md](../build/README.md)。

---

## V2.3（2026-12-29 · Semantic Exploration）

- **对象跨域 `cp` 与 `CT-CONNECTION 1` 编解码**：`/connections`、`/dev`、`/proc`、`/mnt/sd` 支持统一只读浏览与合法跨域导出/导入；同域 `cp` 保留密码与指纹信任，跨域导出仅写公开配置文本，跨域导入严格校验版本/字段/端口（含拒绝前导零）并清零密码与指纹。
- **Local Shell 单尾部输出重定向（`>` / `>>`）**：在本地 Shell 层独立解析，不影响远端 SSH/TTY；支持 64 KiB 输出限额、1 MiB 追加限额、跨缓冲区 CRLF/UTF-8 规范化、临时文件写入与统一覆盖确认（含换卡/拔卡/树变更/PIN 锁/待机自动取消与原文件完整保留）。
- **命令增强与 10 个新 Shell 命令**：增强 `ls -l/-a/-la`、`mkdir -p`、`cd`（无参与 `~` 统一至 `/connections`，保留 `cd -`）、`cat -n` 多文件、`fg` 记忆与 `history` 编号等 18 项交互；新增 `tree`、`less`、`head`、`tail`、`df`、`free`、`uptime`、`date`、`sha256sum`、`ip`（68 活跃主名、255×4 兼容矩阵、826 双语文案、529 非 ASCII 字形）。
- **两轮工程验证**：L1 静态检查与 `release.py` 校验通过；Linux 主机 Mono 与 4.2C 5 变体命令回归均通过 **862/862**（含 `v23.edge` 溢出/故障/TOCTOU/PSRAM 泄漏测试与 `v23.pc` 双端一致测试）；ESP32-S3 四种 Feature 组合编译与 `nm` 符号裁剪审计通过；按维护者授权直接归档正式双板镜像，L3 Windows `SshTest` 与 L4/L5 真机验收继续在[证据分级表](quality/测试验收与证据分级.md)如实追踪。

---

## V2.2（2026-12-29 · Interaction Refinement）

- **Vi 与 Local Shell 严格入口分离（标签 `V2.2` · `8d88610`）**：在 `CT::Registry` 引入 `ViEntry`/`ShellEntry`/`BothEntries`/`LegacyBlocked` 策略，禁止跨模式隐式执行；仅 Vi 保留 ≥2 字符唯一前缀与 Vi 别名，Local Shell 取消自动前缀缩写与前导冒号并依赖按模式过滤的 Tab 补全。
- **Shell 专属命令与双端同步体验**：正式注册 `exit`、`clear`（别名 `cls`）与本机解锁 PIN 交互命令 `passwd`（4–6 位数字、无参、双端掩码、不入历史）；支持 `ls [path]`；Shell `man <name>` 改为设备与 PC 人工终端同步的终端分页器，彻底解决 PC 端无输出问题。
- **遗留双域退场与 `CTH2` 模式隔离历史**：将 `ct`/`sd`/`sdrm` 统一封禁并给出 VFS 迁移提示（`cd /`、`cd /mnt/sd`、`rm /mnt/sd/路径`）；本地 100 条环形历史升级为 `CTH2` 格式按模式标签逻辑隔离（遇旧 `CTH1` 重置不猜测，`history -c` 按当前模式清除）。
- **验证与回归**：58 个活跃主名（+3 封禁占位）、58 份双语离线手册、794 条双语文案 / 523 个非 ASCII 字形、224 项×4 变体兼容矩阵、`test_v22.h` 回归及维护者双板实机测试均已验证。

---

## V2.1（2026-12-29 · 同源双板统一正式版）

- **同源双目标与显示边界抽离**：Mono（ST7305）与 4.2C（ST7306，无触控）共用一套应用源码，通过 `Board.h`/`Display.h`/`TerminalColor.h` 隔离硬件与渲染差异，消除应用层 17 处板型条件编译块，分别以 `-Board Mono` 与 `-Board 4.2C` 独立构建并核验。
- **纳入 V1.9.7 统一 VFS、Tab 与 `man`**：引入统一虚拟文件系统（`/`、`/connections`、`/mnt/sd`、`/dev`、`/proc`）、本地 Tab 补全与内置双语 `man` 手册，同时修复待机自动切源与 `reboot` 忙碌复核缺陷。
- **双板成对发布与验证**：完成 Mono（`app0`）与 4.2C（原厂 `factory`）直连写入校验与维护者双板实机验收，正式成对归档至 [build/README.md](../build/README.md)（源码提交 `9931ec6`，详见 [V2.1 验收报告](V2.1.md)）。

---

## V1.9.6（2026-12-27 · Knowledge Refinement）

- **纯知识治理里程碑（正式固件仍为 V1.9.5）**：不修改任何固件源码、版本号、测试、构建脚本或 `build/` 发布镜像（全部代码与镜像 blob 与基线一致）。
- **体系化重构与长期规则**：建立唯一权威《[仓库结构与文件归属规范](REPOSITORY_STRUCTURE.md)》、[系统架构与工程契约](architecture/系统架构与工程契约.md)（含通用/嵌入式终端/CyberTerm 三层工程知识）、[测试验收与证据分级](quality/测试验收与证据分级.md) 与 [历史归档索引](history/README.md)；更新正式中期 [技术开发路线图](技术开发路线图.md) 并独立设立 [探索与创意](探索与创意.md)；逐页核验并退出两份冗余历史 PDF（原文完整归档）。
- **三基线透明化与增量审计**：完成对 V1.9.5 发布后增量提交 `e0a8d9c` 的实施前检查（见 [实施前检查报告](governance/v1.9.6/00-precheck-review.md)），明确区分已发布固件基线（`2c3ad45`）、最新源码基线（`e0a8d9c`）与知识治理基线，并将发现的自动切换与 `reboot` 复核问题单列待 V1.9.5 收尾处理。

---

## V1.9.5（2026-12-27 · Semantic Refinement & Command History）

> **基线注记**：以下构建数据与镜像对应正式提交 `2c3ad45`（`build/CyberTerm-V1.9.5.bin`）。其后 `main` 的增量提交 `e0a8d9c` 在源码层新增了 `reboot`（57 主名/210 矩阵/752 双语/704 用例）、BLE/PC 自动切换及中文 `无线网络` 统一，尚未重编更新发布镜像；其静态审查发现的待修问题见 [实施前检查报告](governance/v1.9.6/00-precheck-review.md)。

- **CT/SD 对象操作闭环**：新增 `cat`、`cp`、`ed`，将 `touch` 扩展至当前域；CT 草稿与完整连接可自由组织、脱敏查看、含口令与指纹独立复制及有界行编辑（`passwd` 独立掩码暂存、`w` 统一提交）；支持带点连接名与 `ssh [-k] [-p port] user@host` 临时连接（不写入 NVS）。
- **静默成功与 PC 人工/协议双模式**：全量审计 56 个主命令输出；在首页（或教程/PIN 解锁页，USB 默认非 PC 态）按住 `KEY` 满 1 秒未满 3 秒松开进入 PC 人工键盘（与 BLE 统一静默成功规则），按满 3 秒进入 `PC API / COM` 保留原机器协议。
- **SCP 1 MiB 硬边界与完整性整改**：双向单文件限制 1 MiB，完善未知长度、提前 EOF、零/超长 DATA、CLOSE 校验、目标复核及失败密钥清零。
- **本地命令历史与可选 SD 持久化**：Vi 与 Local Shell 共享最近 100 条本地命令历史（PSRAM 优先，移除旧 520 B 静态 `cmdHist`），SD 可用时空闲合批持久化至 `/cyberterm/.history`（`CTH1` 校验、`.tmp`/`.old` 替换、换卡隔离、无卡/故障静默降级），排除敏感入口/临时地址/未知输入/脚本/远端输入；新增 `history -c` 显式确认清除并在无卡或删卡失败时明确提示。
- **资源区间与回归**：最小配置（`-ping -scp`）镜像 `2,129,952 B` / 静态 RAM `120,568 B`；官方默认（`+ping -scp`）`2,138,304 B` / `121,008 B`（静态 RAM 低于 V1.9.4 基线 224 B）；最大配置（`+ping +scp`）`2,151,392 B` / `123,488 B`。离线回归覆盖 4 种特性组合、206 × 4 解析矩阵、749 条双语文案、695 项命令用例与真实 SSH/SFTP 回环。

## V1.9.4（2026-12-27 · Connectivity Refinement）

- **四级静态 Feature 框架与真编译裁剪**：`Features.h.example`（受 Git 管理）与本地 `Features.h`（Git 忽略）支持编译期裁剪 L2/L3 扩展；关闭扩展时通过 `nm` 实测零代码、零静态缓冲、零 SDK 依赖链接，仅保留极小 `NotBuilt` 元数据维持前缀歧义安全。
- **Vim 风格 `:version` 特性展示**：固定 3 列展示 `+tty`/`+ssh`/`+multissh`/`+ed25519`/`+/-ping`/`+/-scp` 等编译特性，`:help` 仅列已编译可执行命令。
- **已有能力命令化**：新增 `:ssh-keygen`（共享 `createDeviceKey` 与 `RegenKey` 确认）与 `:ssh-copy-id <别名|路径>`（复用已保存连接、活动会话与幂等 `authorized_keys` 部署）。
- **连接诊断与 L2 `ping`**：增强 SSH 连接失败阶段诊断（DNS / TCP / 握手 / 主机验证 / 认证 / 会话）；复用 ESP-IDF `esp_ping` 实现有界 `ping [-c 1-100] <host>`，支持丢包/RTT 统计与 Ctrl+C/Esc 取消。
- **L3 可选 `scp`（默认关闭）**：基于 `LibSSH_ESP32` 内置 `ssh_channel_request_sftp` 实现零新依赖的 SFTP v3 单文件双向流式传输（PSRAM 4 KiB 缓冲、固定指纹校验、临时文件提交、覆盖确认与内存门禁），已通过真实 Paramiko SFTP 回环与实机验证。
- **资源区间与回归**：最小配置（`-ping -scp`）镜像 `2,108,176 B` / 静态 RAM `120,792 B`；官方默认（`+ping -scp`）`2,116,480 B` / `121,232 B`；最大配置（`+ping +scp`）`2,127,248 B` / `123,512 B`。离线回归覆盖 4 种特性组合、195 × 4 解析矩阵、186 项命令用例与真实 SFTP 回环，顺带修复待机页顶栏 `LOCKED` 徽标垂直居中。

## V1.9.3（2026-12-27 · 对象目录、计数定位与原子备份）

- [CT/SD 显式域与连接分组](history/releases/V1.9.3.md)：默认进入 CT 域，支持最多 16 个分组、4 层深度与 16 条连接；每屏浏览当前目录，使用 `ct`/`sd` 切换域，并分别记忆各自当前目录。
- 统一对象操作与安全边界：`ls`、`cd`、`pwd`、`mkdir`、`mv`、`rm` 作用于当前域，删除复核域、类型、完整路径、挂载代次与身份；`accounts`/`del`/`alias` 保持全局 CT 入口，`view`/`source`/`touch`/`sdrm` 固定 SD 域。
- 统一 `:set` 配置与有界 Vi 定位：支持 `set language`、`set hostname`、`set sound`、`set idle`、`set standby` 查询与单项修改；列表、会话、查看器与回看支持 `10j`、`10k`、`10G`、`50%` 等计数定位。
- 认证连接树与 `.ctbak` v2 原子恢复：采用独立认证树与双 NVS 命名空间原子切换，兼容读取 v1 备份。离线回归覆盖 48 个主命令、29 种 V1.3 兼容写法、179 × 4 解析矩阵与 171 项命令用例（实机验收待补测）。

## V1.9.2（2026-12-27 · Vi 交互与设备设置）

- [统一 Vi 交互](history/releases/V1.9.2.md)，增加 `:intro`。仅显式登记的单字符命令生效，唯一前缀匹配从两个字符开始。
- [三层设备标识](设备标识.md)将设备名、节点 ID 和硬件 ID 分开。可在设置第一项修改名称，或使用 `:hostname`。
- [英文和简体中文](国际化.md)可在更多设置或通过 `:language` 切换。
- [`:set`](history/V1.9.2-DSL能力审查.md) 支持待机、提示音和 SSH 诊断策略。通过 `:source .ctrc` 确认执行的偏好只在本次运行生效。

## V1.9.1（2026-12-26 · SD 卡加密版本化配置备份与跨板恢复）

- **一键加密快照备份与跨板恢复（`:save` / `:backup`、`:load` / `:restore`）**
  - 新增 `Backup` 加密快照服务（`.ctbak` 格式 `v1`，存放于 `/cyberterm/backups/`），64 字节明文认证头记录 `magic`、`formatVer`、**来源固件版本号（`V1.9.1`）**、备份时间戳、Wi-Fi/SSH 数量、密钥/PIN 标记、随机盐与 Nonce，并作为 AES-256-GCM 的 AAD 防篡改。
  - 使用用户备份口令（4–64 字符，掩码输入且 PC 零明文回显）经 4096 轮加盐 SHA-256 派生 256-bit 密钥，完整加密保存 Wi-Fi（6 条）、SSH 账号（16 条）、设备 Ed25519 密钥对、PIN 记录及声音/待机/教程偏好，换任意新微雪屏插卡输入口令即可无损迁移（仅 BLE 绑定需重配）。
  - 支持 `:save [name]` 自定义标签与无参自动时间戳/递增编号命名（不覆盖历史快照）；`:load` 无参打开历史版本列表（支持 `x` 删除），恢复页显示 `From FW: V1.9.1` 与配置明细，错口令或任意 1 比特篡改均拒绝且不改动现有 NVS。
  - 复用现有 `sdEntries` 缓冲回收 13.8 KiB 静态 SRAM，静态 RAM 较 V1.8 仅 `+1,040 B`；自动化测试扩展至 **39/39 主命令、29/29 V1.3 兼容写法与 121/121 用例**。

---

## V1.8（2026-12-26 · 多 SSH 会话管理、精简 `F12` 菜单与锁屏后台校时）

- **4 路并发多 SSH 会话管理（单共享 `select()` I/O 泵架构）**
  - 将 `Remote` 改造为 4 槽位（SID `1..4`）多实例上下文，采用 **单共享 `sshWorker` 线程（`24 KiB` 栈）** 统一处理握手与 `select()` 非阻塞多路 I/O，彻底消除多栈峰值并保护 ESP32-S3 片内 SRAM；使用互斥锁与引用计数管理 `ssh_init()` / `ssh_finalize()` 生命周期。
  - 引入 `SessionManager`（`sshSlots[4]`）：每槽位独立维护 `CT::Session` 与 PSRAM `Terminal`（含主/备用屏与 1000 行回看）；切回后 `vim`/`top` 画面完整无损；后台会话输出限流（每轮最多 `512 B` 且不触发前台刷屏）；单会话断线隔离；PIN 锁屏期间严格隔离并拦截全部会话命令。
  - 新增 **Local Shell** 指令 `ps`、`fg [1-4]`、`bg`、`kill [1-4|all]` 与 **Vi Mode** 快捷指令 `:b [1-4|#]`、`:bn`、`:bp`、`:b#`，顶栏多会话时自动显示 `SSH1/4 50x18` 标识。
- **界面精简与启动体验优化**
  - 精简 `F12` 设置页为 4 项高频入口（`1 Wi-Fi` / `2 Bluetooth keyboard` / `3 System information` / `4 More settings >`），将声音、电源、PIN 锁屏、Vi 教程与 SSH 诊断收纳进二级 `MORE` 菜单；SSH 中按 `F12` 提供 `B Bg` 一键保持在线转后台与 `(X/4)` 计数。
  - 顶栏移除版本号显示（开机 Splash 保留），视觉更简洁。
  - 锁屏态放行被动 `Local::AutoNetwork` 后台任务：开机进入 PIN 锁屏界面时即在后台自动连网并同步 NTP 时钟与电量，解锁后可立即连接 SSH。
  - 自动化测试扩展至 **37/37 主命令、29/29 V1.3 兼容写法与 115/115 用例**，全部 `SshTest` 真实 `libssh` 回环通过。

---

## V1.7（2026-12-26 · SSH 表单重排、命令缩写系统与 `uname` 彩蛋）

- **新建 SSH 连接页（`Address`）排版与焦点重构**
  - 按 `Alias → Server / IP + Port（同行）→ Username → Auth` 重排界面与 `Tab` / `Shift+Tab` / `Enter` 顺序，表单错误校验同步跳转至对应字段，并支持窄输入框独立滚动窗口。
- **无歧义前缀命令缩写系统**
  - 在统一命令引擎 `CT::Registry::submit()` 中支持交互模式（`:`、`:shell`、PC 键盘）唯一前缀自动解析（如 `ve` / `ver` → `version`、`ho` → `home`），精确匹配始终优先；命中多条时列出候选（如 `Ambiguous: sound, source`），不做参数推断；SD 卡脚本保持严格精确匹配。
- **`uname` / `uname -a` 彩蛋指令**
  - 新增 `:uname [-a]` 指令，在 `Local Shell` 中执行 `uname -a`（或缩写 `un -a`）输出 `CyberTerm <ver>.0 xtensa` 及时间旅行者彩蛋文案；自动化测试扩展至 **29/29 主命令、29/29 V1.3 兼容写法与 100/100 用例**。

---

## V1.6（2026-12-26 · 本地持续命令模式、PC 终端 PIN 登录与功能收口）

- **本地持续命令模式（`:shell` / `:sh` 轻量级 REPL）与主界面 4 入口**
  - 复用 `Terminal`（`libvterm` 50×18 网格、1000 行 PSRAM 回看与 `/` 搜索）与 `CT::commands` 统一命令引擎，新增 `View::LocalShell` 与 `Origin::Shell`，与单行 `:` 模式并存。
  - 支持 `ct> ` 持续交互、`help`/`version`/`info`/`ls`/`sd`/`view`/`wifi`/`bt`/`sound`/`mkdir`/`touch`/`sdrm`/`mv`/`source` 内联多行输出、行内编辑与 `↑`/`↓` 历史、`Ctrl+C` 中断、`clear`/`Ctrl+L` 清屏、`exit`/`quit`/`Ctrl+D` 退出，以及 `PC keys / COM` 模式同步使用。
  - 主界面新增 `3   Local Shell` 与 `4   Settings` 菜单入口（支持 `1-4` 数字直达与 `j/k` 导航），`Settings` 页 `[` 回看同步支持 `Local Shell`。
- **PC 终端（`PC keys / COM`）PIN 密码登录安全门禁**
  - 设备启用 PIN 时，切入 `PC keys / COM` 统一进入 PIN 登录门禁（未设 PIN 保持零门槛）。
  - PIN 输入期间串口零明文回显，仅返回脱敏提示与状态（`PIN: `、`OK Unlocked`、`ERROR Wrong PIN`、`ERROR Locked, retry in <N>s`）；与本机共享 `Profiles::verifyPin()` 及 3 次失败递增冷却，切换模式或重连不可绕过，退出/拔线立即清零缓冲。
- **SD 卡管理收口与 `:info` 运行期健康监控**
  - 新增 `:sdrm <path>` 与 `:sd` 浏览页 `x`/`d`/`Del` 二次确认删除（仅允许删除文件或空目录，拒绝非空目录）及 `:mv <old> <new>` 重命名（拒绝覆盖与自嵌套移动）。
  - 新增 `:view` 长文本查看器内 `/` 关键字搜索与 `n`/`N` 跳转。
  - 增强 `:info` 与 Shell `info`：补充 `loopTask` 与 SSH 任务栈高水位（Stack HWM）、最低可用堆、最大连续堆块、PSRAM 占用及格式化运行时长（Uptime）。
  - 自动化回归覆盖 28 个主命令、29 种 V1.3 兼容写法与 97 项用例。

---

## V1.5（2026-12-26 · SD 卡管理、脚本执行与 PC 键盘反馈）

- **SD 卡按需挂载与全盘浏览（`:sd` / `:view` / `:mkdir` / `:touch`）**
  - 接入 ESP32-S3 SDMMC 1-bit（`CLK=38`、`CMD=21`、`D0=39`）按需挂载 FAT32，自动初始化 `/cyberterm/` 目录，支持浏览整个 SD 卡根目录 `/` 与 `~` 快捷进入 `/cyberterm/`。
  - 新增 `:view <path>` 4 KiB 分段读取长文本查看器，以及 `:mkdir <path>`、`:touch <path>` 写操作命令，浏览页实时刷新。
  - 消除 `loopTask` 8 KiB 栈上的大缓冲区分配，保障 SDMMC/FATFS 读写稳定运行。
- **确认式脚本执行（`:source <path|%>`）**
  - 支持手动加载 `ctrc` 个人偏好（仅本次开机生效，重启恢复本机设置）与 `.ct` 快捷脚本（偏好 + 已保存别名的单次 SSH 连接），整份预检、确认页展示后才执行，`%` 仅在预览页有效，脚本正文不进入命令历史。
- **PC 键盘本地命令回显与状态反馈**
  - 在 `PC keys / COM` 模式的本地 `:` 命令行提供非阻塞编辑回显与结果反馈（`OK`、`CONFIRM on device`、`PENDING`、`ERROR <原因>`），密码/PIN/锁屏与远端 SSH 会话保持静默，退出或锁屏清空缓冲。
- **构建版本信息查询（`:version`）**
  - 编译期自动注入 Git 短 hash、脏工作区标记与编译时间戳，屏端与 PuTTY 均可一键查询。

---

## V1.4（2026-12-26 · 统一命令引擎与自动化测试）

- 抽离统一命令引擎与编译期模块注册表，Vi 命令与菜单共用同一处理路径，建立 61 项命令自动化回归基线。

---

## V1.3（2026-12-26 · 便携日用闭环与交互式入门）

- **主机别名（Alias）与 16 槽位 SSH 账号无损升级**
  - SSH 账号存储上限从 `5` 条扩容至 **`16` 条**（NVS 键位升级为 `s20`–`s2f`），开机自动将 V1.0–V1.2 的 `s10`–`s14` 旧记录无损迁移至新版加密槽位。
  - 账号支持可选短别名（最多 24 字符，大小写无关唯一），支持 `:ssh <alias>` 一键直连、`:add [-k] [-a <alias>] ...` 建号绑定别名、`:alias <1-16|alias|user@host> [new]` 维护别名。
  - SSH 账号页支持翻页滚动显示与 `/` 实时关键字过滤（按别名、主机名或用户名筛选）。
- **智能省电与待机息屏 / 桌面时钟模式**
  - 新增 **桌面时钟（Desk Clock，默认）** 与 **极简息屏（Blank Standby）** 双待机样式；大号清晰数字时钟使用几何像素绘制（零额外字库体积），仅在分钟或电量变化时刷新，其余时间零刷屏。
  - 支持配置空闲自动待机超时（`Off / 3m / 5m / 10m / 15m`），进入待机自动启用 Wi-Fi Modem Sleep 与 `25 ms` FreeRTOS WFI 空闲休眠；任意按键或短按板上 `KEY` 即时唤醒，SSH 待机不断连。
  - 新增 `:clock` / `:sleep` 快捷命令与 `F12 → 6` 电源设置页。
- **可选设备锁屏（PIN 码保护）**
  - 默认关闭，可通过 `F12 → 7` 或 `:pin` 启用/修改/关闭 4–6 位数字 PIN 码。
  - 支持开机自锁、待机唤醒自锁与 `:lock` 手动锁屏，锁定瞬间清屏遮蔽底层终端画面；锁屏页支持长按 `KEY` 1 秒切换 PC 键盘模式输入 PIN（严格保持锁定不绕过）。
  - NVS 仅保存随机 `16 B` 盐 + 迭代 SHA-256 摘要（外层 AES-256-GCM 封装）；连续输错 3 次触发递增冷却（`5s → 15s → 30s → 60s`）；遗忘 PIN 可通过 `Shift+F` 二次确认擦除全部 NVS 凭据与 PIN 安全恢复。
- **首次运行可交互 Vi Mode 教程（`:tutor` / `:vimtutor`）**
  - 首次开机自动引导进入 6 关沙盒实战任务（`j/k/g/G` 导航、`l/h/q` 进退、`:open` 命令栏、`Ctrl+W` 精准删词、`/ALERT` 回看搜索与结业速查），全程在内存沙盒运行不污染真实配置，随时可 `q`/`Esc` 跳过。
  - 支持随时通过 `:tutor` / `:vimtutor`、`?` 帮助页按 `t` 或 `F12 → 8` 重新激活，并统一修正了 PC 键盘模式下大写 `G`/`N` 快捷键识别。

---

## V1.2（2026-12-26 · 全页面 Vi Mode、回看与可靠性）

- **全页面 Vi Mode 与按键连发**
  - 整机所有本机菜单统一支持 Normal 模式键位：`j`/`k` 上下移动、`g`/`G` 跳首尾、`l`/`Enter` 确认/详情、`h`/`q`/`Esc` 返回、`x`/`d` 删除（二次确认）、`?` 上下文帮助页。
  - 表单文本输入补齐 Readline/Vim 编辑快捷键：`Ctrl+A`（行首）、`Ctrl+E`（行尾）、`Ctrl+W`（删前词）、`Ctrl+K`（删至行尾）、`Ctrl+H`（退格）、`Ctrl+U`（清空）。
  - 新增 BLE 键盘非阻塞长按连发（首延 `400 ms`、间隔 `45 ms`），切页或断连自动清零防粘键。
- **全局 `:` 命令模式（Command-line Mode）**
  - 任意本机页按 `:`（TTY/SSH 会话内通过 `F12 → :`）呼出底栏命令条，支持 `↑`/`↓` 翻看最近 8 条命令历史（不保存任何密码凭据）。
  - 内置 `:help`、`:ssh`、`:add`、`:del`、`:accounts`/`:ls`、`:tty`、`:home`、`:wifi`、`:bt`、`:key`、`:sound`、`:info`、`:scroll`、`:q` 等全套命令。
- **1000 行 PSRAM 本地回看与 Vim 风格搜索**
  - 在 PSRAM 分配 `1000 × 50` 环形回看缓冲，主屏滚出自动记录，备用屏全屏程序（`vim`、`top`、`htop`）自动屏蔽，断线/注销立即清零。
  - 通过 `Shift+PgUp`、`F12 → [` 或 `:scroll` 进入回看，支持 `j`/`k`、`Ctrl+U`/`Ctrl+D`、`Ctrl+B`/`Ctrl+F`、`g`/`G`、`/<关键词>` 搜索与 `n`/`N` 高亮跳转；后台新输出不打断当前阅读位置。
- **SSH 保活重连与顶栏电量监控**
  - 新增 SSH TCP keepalive 与空闲保活探测，异常断开后清理旧画面并进入断线重连页（按 `r`/`Enter` 一键重连并复核指纹）。
  - 新增 `Battery.h` 电池 ADC 采样（12-bit 曲线校准 + 8 点滑动平均），在顶栏时钟旁与机器信息页显示电量/电压，低于 `15%` 反白并播放低电告警音；同时修复 ES8311 功放唤醒吞音问题。

---

## V1.1（2026-12-26 · 时钟、提示音、通用蓝牙与密钥登录）

- **性能与局部刷新优化**
  - 按实际变化区域局部刷新屏幕，降低空闲与滚屏刷屏开销，优化片内内存占用与异常恢复回归覆盖。
- **NTP 顶部时钟与顶栏布局**
  - 联网后异步启动 SNTP（UTC+8，24 小时制 `HH:mm`），未同步前显示 `--:--`，短时断网持续走时；TTY/SSH 状态栏移至顶部 `y=0..11`，正文保持 `50×18`。
- **ES8311 可静音操作提示音**
  - 在 `F12 → 5` 新增 `Sound: Off / On` 开关（默认静音、NVS 持久化），为菜单移动、确认、返回、错误提供非阻塞短提示音，TTY/SSH 正文与密码输入静默，闲置自动关闭功放。
- **通用 BLE HID 蓝牙键盘支持**
  - 从仅绑定 MCHOSE K99 扩展为支持通用 BLE HID 蓝牙键盘自动扫描与配对，支持忘记旧键盘重新配对。
- **TinyUSB CDC 稳定串口**
  - 切换至 TinyUSB CDC，关闭电脑端 PuTTY 串口窗口不再触发板卡重启。
- **Ed25519 SSH 公钥登录**
  - 支持在设备端生成并 AES-GCM 加密保存 Ed25519 密钥对，屏幕直接生成公钥二维码供扫码复制，并支持 SSH 会话内 `F12 → K` 一键部署公钥至远端 `~/.ssh/authorized_keys`。

---

## V1.0（2026-12-25 · 独立联网终端）

- **独立 Wi-Fi 管理**
  - 支持扫描并连接 2.4 GHz 开放/WPA2/WPA3 Personal 及隐藏网络，最多保存 6 个网络（AES-256-GCM 加密存入 NVS），开机与掉线自动按最近成功顺序轮询重连。
- **独立板端 SSH 客户端**
  - 集成 LibSSH-ESP32，脱离 Linux 主机即可直连远端 SSH（50×18 `xterm` 交互式 Shell），支持首次连接 SHA-256 主机指纹核验、指纹变更拦截与最多 5 个加密账号保存。
- **笔记本键盘模式（PC keys / COM）**
  - 没有蓝牙键盘时，可 USB 直连电脑配合 PuTTY/Tera Term，长按板上 `KEY` 1 秒切换为电脑键盘输入，菜单、密码掩码与 SSH 输出仍在微雪屏完成，拔线自动退出并清理缓冲。
- **首页启动器、F12 系统菜单与延迟诊断**
  - 提供开机 Splash、首页双入口（Local TTY / Remote SSH）、`F12` 系统菜单、机器信息页（CPU/Flash/Wi-Fi/BLE/Heap/PSRAM）以及 SSH 按键回显分段延迟诊断工具。

---

## V0.5（2026-12-25 · 首个实机独立串口基线）

- **板端终端核心与渲染**
  - 在微雪 ESP32-S3-RLCD-4.2（400×300 黑白反射屏，ST7305）上移植 `libvterm 0.3.3`（主/备用屏分配于 PSRAM），支持 50 列 × 18 行终端解析、UTF-8、中文字体（U8g2 `8×13` + 文泉驿 GB2312）、反白、光标、备用屏与滚屏。
- **蓝牙键盘直连与本地 USB TTY**
  - 板端直连 MCHOSE K99 蓝牙键盘（BLE HID），通过 USB CDC 对接 Linux 主机（RDK X5）自带的 `agetty` / `login` / Bash，无需主机侧图形桥接程序即可完成登录、命令行操作与交互式 `top`。
- **主机侧安全接入与离线测试基线**
  - 提供 X5 侧 `udev` + `systemd` 精准设备匹配配置与本机离线 `libvterm` / HID / 真实 `top` 回放测试套件。
