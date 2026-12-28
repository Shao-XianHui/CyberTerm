# CyberTerm

> Simple Primitives. Infinite Possibilities.

## 关于 CyberTerm

CyberTerm 诞生于人工智能时代，却在实践中不断重新发现计算机发展历史中那些具有持久生命力的思想。

它首先是一台字符终端。复古的是形式，现代的是能力，克制的是设计。它尝试将计算与交互分离，让一件简单、独立的器物成为人与计算世界之间的入口。

这个项目并不是为了刻意模仿 Unix、Vi 或早期计算机。在真实的软硬件环境中，通过不断开发、使用、发现问题和重新设计，一些曾经熟悉的思想自然地重新浮现：一切皆文件、单一职责、统一的交互语义、简单原语的组合，以及对资源和人的注意力的尊重。

例如，统一虚拟文件系统的设计并非源于对 Unix 的刻意致敬，而是因为实际使用中发现两套文件操作模式增加了认知负担；静默成功也不是为了模仿传统 Shell，而是因为重复的信息确实没有必要。

**思想的生命力，不在于它被多少人引用，而在于不同年代的人，面对不同的技术环境，仍然能够从实践中独立地走向它。**

AI 降低了实现的成本，却没有消除功能存在的成本。人仍然是创造的主体，AI 是创造的工具。我们希望借助现代技术，把一件自己喜欢的东西做好，而不是为了展示技术而增加技术。

2026 年 12 月 28 日，在一次没有事先准备的同事演示中，CyberTerm 使用临时配置的手机热点顺利运行。这是一次普通而真实的使用经历，也是项目逐渐离开开发环境、成为独立器物的一个节点。

### 设计取向

- **Simple Primitives. Infinite Possibilities.** 简单原语，无限可能。
- **Think in Vim.** 继承思想与交互逻辑，而非照搬全部实现。
- **One Namespace. One Mental Model.** 一个命名空间，一套心智模型（V1.9.7 设计方向）。
- **A Terminal First. Intelligence When Needed.** 首先是一台终端，智能按需参与。
- **Understand Before Adapting.** 先理解问题，再决定是否适应它。

不必回到过去，但可以带着过去积累的智慧走向未来。

微雪 **ESP32-S3-RLCD-4.2 黑白非触摸反射屏**上的独立字符终端。支持通用 BLE HID 蓝牙键盘或 USB 直连电脑键盘，可通过 Wi-Fi 直接登录最多 4 路并发 SSH，也可通过 USB CDC 连接 Linux 主机使用本地串口终端。

- **当前正式固件**：[V1.9.5 语义精炼与本地命令历史](docs/V1.9.5.md) · [下载默认应用固件（`+ping -scp`）](build/CyberTerm-V1.9.5.bin) · [跨版本固件与资源对照表](build/README.md)
- **当前知识治理里程碑**：[V1.9.6 知识精炼与发展规划](docs/V1.9.6详细设计.md)（正式固件仍为 V1.9.5，零代码/镜像变动；详见 [V1.9.6 治理报告](docs/governance/v1.9.6/00-precheck-review.md)）
- **下一版本设计**：[V1.9.7 文件系统与易用性完善](docs/V1.9.7详细设计.md)（待实施）
- **核心入口**：[用户操作指南](docs/独立联网终端.md) · [首次运行与参与开发](CONTRIBUTING.md) · [项目知识总导航](docs/README.md) · [仓库结构与文件归属规范](docs/REPOSITORY_STRUCTURE.md) · [版本演进记录](docs/CHANGELOG.md)

---

## 核心能力一览（V1.9.5）

- **统一 Vi 交互与本地 Shell**：首页 4 入口（`1 Local TTY` / `2 Remote SSH` / `3 Local Shell` / `4 Settings`）；全页面 Normal 导航（`j/k`、`gg/G`、`10j/10G/50%`、`i/o`、`dd` 确认、`/?` 双向搜索）与 `:` 命令行；`:intro`、`:tutor` 交互教程与中英文双语界面（[国际化](docs/国际化.md)）。
- **CT / SD 显式域与对象闭环**：CT 连接树（最多 16 分组、4 层、16 槽位加密账号，支持带点别名）与 SD 卡文件共享 `touch`、`cat`、`cp`、`ed`、`ls`、`cd`、`pwd`、`mkdir`、`mv`、`rm`；支持临时 `ssh [-k] [-p port] user@host` 与 Vi/Shell 共享 100 条本地命令历史（优先 PSRAM，SD 空闲合批至 `/cyberterm/.history`，`history -c` 确认清除）。[交互审计](docs/V1.9.5交互审计.md) · [命令兼容矩阵](docs/V1.9.5命令兼容矩阵.md)
- **连接诊断、裁剪与备份**：四级静态 Feature 框架（`Features.h.example` / 本地 `Features.h`）、Vim 风格 `:version`、`:ssh-keygen` / `:ssh-copy-id`、SSH 失败阶段诊断、L2 `:ping`（默认开）与 L3 `:scp`（1 MiB 上限，默认关）；[三层设备标识](docs/设备标识.md)；`:set` 统一查询与设置；`.ctbak` v2 加密备份与双区原子跨板恢复（`:save` / `:load`）。
- **无蓝牙键盘也能用**：USB 直连电脑配合 PuTTY，在首页按住 `KEY` 满 1 秒未满 3 秒松开进入人工键盘模式（无数据成功静默）；按满 3 秒进入 `PC API / COM` 机器协议模式。详见 [笔记本键盘模式](docs/独立联网终端.md#笔记本键盘模式)。

---

## 快速开始（Windows x64 + PowerShell 7）

需 Windows x64、PowerShell 7、Git 和 Python 3.12 x64。从仓库根目录执行：

```powershell
.\cyberterm.ps1 Init -BuildOnly   # 仅编译；一般开发用 Init，经 X5 联调用 Init -WithX5
.\cyberterm.ps1 Build             # 默认构建，产物在 .cyberterm/build/CyberTerm/CyberTerm.ino.bin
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
