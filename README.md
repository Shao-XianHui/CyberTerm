# CyberTerm

微雪 **ESP32-S3-RLCD-4.2 黑白屏**和 **ESP32-S3-Touch-RLCD-4.2C 三色屏**上的独立字符终端。支持通用 BLE HID 蓝牙键盘或 USB 直连电脑键盘，可通过 Wi-Fi 直接登录最多 4 路并发 SSH，也可通过 USB CDC 连接 Linux 主机使用本地串口终端。

- **V2.1 正式版** · [下载 Mono 黑白板固件](build/CyberTerm-V2.1-Mono.bin) · [下载 4.2C 三色板固件](build/CyberTerm-V2.1-4.2C.bin) · [逐板资源和 SHA-256](build/README.md)
- 两板共用源码和键盘操作，分别编译，默认 `+ping -scp`。三色屏未启用触控。请先核对[板型和分区](docs/hardware/README.md)，禁止混刷。
- [双板验收报告](docs/V2.1.md) · [设计](docs/V2.1详细设计.md) · [构建与写入](CyberTerm/tools/README.md) · [发布流程](skills/cyberterm/references/releases.md)
- **核心入口**：[用户操作指南](docs/独立联网终端.md) · [首次运行与参与开发](CONTRIBUTING.md) · [项目知识总导航](docs/README.md) · [仓库结构与文件归属规范](docs/REPOSITORY_STRUCTURE.md) · [版本演进记录](docs/CHANGELOG.md)

---

## 核心能力一览（V2.1）

- **统一 Vi 交互与本地 Shell**：首页 4 入口（`1 Local TTY` / `2 Remote SSH` / `3 Local Shell` / `4 Settings`）；全页面 Normal 导航（`j/k`、`gg/G`、`10j/10G/50%`、`i/o`、`dd` 确认、`/?` 双向搜索）与 `:` 命令行；`:intro`、`:tutor` 交互教程与中英文双语界面（[国际化](docs/国际化.md)）。
- **统一路径与命令帮助**　在 `/connections` 管理连接，在 `/mnt/sd` 访问存储卡，通过 `/dev` 和 `/proc` 读取设备与系统信息。Vi 命令行与 Local Shell 共用 Tab 补全、双语 `man` 和 100 条命令历史。升级前请读[路径迁移指南](docs/独立联网终端.md)。
- **连接诊断、裁剪与备份**：四级静态 Feature 框架（`Features.h.example` / 本地 `Features.h`）、Vim 风格 `:version`、`:ssh-keygen` / `:ssh-copy-id`、SSH 失败阶段诊断、L2 `:ping`（默认开）与 L3 `:scp`（1 MiB 上限，默认关）；[三层设备标识](docs/设备标识.md)；`:set` 统一查询与设置；`.ctbak` v2 加密备份与双区原子跨板恢复（`:save` / `:load`）。
- **无蓝牙键盘也能用**：USB 直连电脑配合 PuTTY，在首页按住 `KEY` 满 1 秒未满 3 秒松开进入人工键盘模式（无数据成功静默）；按满 3 秒进入 `PC API / COM` 机器协议模式。详见 [笔记本键盘模式](docs/独立联网终端.md#笔记本键盘模式)。

---

## 快速开始（Windows x64 + PowerShell 7）

需 Windows x64、PowerShell 7、Git 和 Python 3.12 x64。从仓库根目录执行：

```powershell
.\cyberterm.ps1 Init -BuildOnly   # 仅编译；一般开发用 Init，经 X5 联调用 Init -WithX5
.\cyberterm.ps1 Build -Board Mono -DefaultFeatures
.\cyberterm.ps1 Build -Board 4.2C -DefaultFeatures
.\cyberterm.ps1 CheckReleases     # 复核 build/README.md 与正式发布镜像
```

详见 [首次运行与参与开发](CONTRIBUTING.md)、[Windows 初始化指南](skills/cyberterm/references/windows-setup.md) 与 [开发工具说明](CyberTerm/tools/README.md)。

---

## 仓库目录与长期规范

完整目录职责、允许文件类型与新建文件落点见唯一权威规范 [仓库结构与文件归属规范](docs/REPOSITORY_STRUCTURE.md)。

| 位置 | 作用 |
|---|---|
| [AGENTS.md](AGENTS.md) | AI 智能体最小强制契约：DSL 优先审查、文件归属门禁与三层工程知识入口 |
| [docs/](docs/README.md) | 产品策划、中期 [技术开发路线图](docs/技术开发路线图.md)、[探索与创意池](docs/探索与创意.md)、[系统架构与工程契约](docs/architecture/系统架构与工程契约.md)、[测试验收与证据分级](docs/quality/测试验收与证据分级.md) 与 [历史归档](docs/history/README.md) |
| [CyberTerm/](CyberTerm/README.md) | ESP32-S3 正式固件、桌面与 SSH/SFTP 回环测试、构建/烧录工具、X5 主机配置与 K99Probe 实验 |
| [build/](build/README.md) | 正式发布应用镜像与唯一跨版本资源统计对照表 |
| [skills/cyberterm/](skills/cyberterm/SKILL.md) | 按任务加载的 AI 技能与交互/发布/初始化流程参考 |
| [RDK-X5-RLCD-Terminal/](RDK-X5-RLCD-Terminal/README.md) | 历史 V0.1 主机渲染原型源码、测试数据与实验报告（只读对照） |
| `.cyberterm/` | Git 忽略的唯一本机工作目录（依赖、缓存、编译产物、私有实拍与已核验 `known_hosts`） |

> **安全提醒**：清理编译缓存时只清理 `.cyberterm/build/`，切勿整目录删除 `.cyberterm/`。X5 部署配置绑定原实验板，新板直连烧写请先阅读 [CONTRIBUTING.md](CONTRIBUTING.md)。
