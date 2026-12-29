<!-- product-description:zh-CN:start -->
# CyberTerm

**一台属于现代时代的字符终端。**

独立的物理终端，连接远方的计算能力。通过 USB 或无线网络访问计算设备，专注于字符交互。

- 微雪 4.2 英寸黑白与三色两种全反射屏硬件版本，均提供 50 × 18 字符终端显示与本地回看。
- 支持 BLE 蓝牙键盘与 USB 电脑串口键盘输入。
- 独立本地 USB TTY 与多路 Wi-Fi SSH 会话，全页面 Vi 风格操作。

这是一个向计算机发展史致敬的项目。致敬那些开创计算机时代的先驱、领导者与工程师，致敬人类在软硬件领域留下的无数设计思想。它不是为了成为生产力工具而诞生，也不试图解决某种商业效率问题。它是一项真实的工程实践，也是一次对计算机发展历程、经典设计原则及其在 AI 时代生命力的探索。
<!-- product-description:zh-CN:end -->

> 简体中文 | [English](README.md) · [产品描述权威源](docs/product/README.md) · [在线烧写网站（vimer.top）](website/README.md)

---

## 技术说明与开发文档

**[首次运行与参与开发](CONTRIBUTING.md)** · [V1.9.1 加密版本化配置备份](docs/V1.9.1.md) · [发布记录](build/README.md) · [版本演进记录](docs/CHANGELOG.md)

**当前分支固件说明**：本分支（`website`）聚焦于 `vimer.top` 静态网站与 ESP32-S3 Web 固件烧写工具（详见 [`website/README.md`](website/README.md)）；`build/` 目录保留历史已审核应用镜像（最新本地镜像 [V1.9.5](docs/V1.9.5.md)，主线 `main` 已演进至 V2.2 双板源码与 V2.1 成对镜像）。

- **交互与命令体系**：CT 中用 `touch lab` 建立草稿，`cat lab` 查看非秘密配置，`ed lab` 编辑，`ssh lab` 连接，`cp lab test` 完整复制已保存的密码和指纹；支持带点连接名、临时 `ssh [-k] [-p port] user@host` 与 Vi/Shell 共享本地命令历史；操作 SD 文件先执行 `sd`，可选 SCP 双向上限 1 MiB。[交互审计](docs/V1.9.5交互审计.md) · [兼容矩阵](docs/V1.9.5命令兼容矩阵.md)
- **PC 直连模式**：直连电脑时，按住 KEY 满 1 秒、未满 3 秒松开使用人工键盘，无数据成功静默；已有自动化请按满 3 秒进入 PC API / COM，沿用原串口反馈。[接线和模式选择](docs/独立联网终端.md)
- **特性裁剪与配置**：保留 [V1.9.4](docs/V1.9.4.md) 的四级静态 Feature 框架（`Features.h.example` / 本地 `Features.h`）、`:version` `+/-` 特性展示、`:ssh-keygen`、`:ssh-copy-id`、SSH 失败阶段诊断、L2 `:ping`（默认启用）与 L3 `:scp`（默认关闭）。[能力审计与 52 命令清单](docs/V1.9.4能力审计与命令清单.md) · [命令兼容矩阵](docs/V1.9.4命令兼容矩阵.md)。
- **对象目录、配置与备份**：保留 [V1.9.3](docs/V1.9.3.md) 对象目录、计数定位与 v2 原子加密备份（`:save` / `:load`），以及 [V1.9.2](docs/V1.9.2.md) 统一 Vi 交互、`:set` 配置管理、[三层设备标识](docs/设备标识.md)与[英文和简体中文界面](docs/国际化.md)。
- **常用功能**：1000 行 PSRAM 回看与 `/` 搜索、SSH 保活重连、电量监控、16 槽位 SSH 账号与主机别名（`:ssh <alias>`）、桌面时钟待机（`:clock` / `:sleep`）、PIN 锁屏（`:pin` / `:lock`）和交互式教程（`:tutor` / `:vimtutor`）。

[操作指南](docs/独立联网终端.md) · 首页按 1 进入本地 TTY，按 2 进入远程 SSH，按 3 进入本地 Shell（REPL），按 4 或 F12 设置网络、蓝牙、操作音或查看机器信息。没有蓝牙键盘时，可直连电脑，使用 [PuTTY 笔记本键盘模式](docs/独立联网终端.md#笔记本键盘模式)。

## 构建与目录导航

**首次从 Git 检出**　使用 Windows x64、PowerShell 7、Git 和 Python 3.12，先在根目录运行 `.\cyberterm.ps1 Init`，然后运行 `.\cyberterm.ps1 Build`。仅编译可用 `Init -BuildOnly`，经 X5 开发可用 `Init -WithX5`。详见 [Windows 初始化、下载与解压目录](skills/cyberterm/references/windows-setup.md)。

开发入口为 [cyberterm.ps1](cyberterm.ps1)，默认只检查本机。参见 [操作说明](CyberTerm/tools/README.md) 和 [CyberTerm 专用技能](skills/cyberterm/SKILL.md)。

| 位置 | 作用 |
|---|---|
| [docs/product](docs/product/README.md) | 唯一权威中英文产品描述源文件与同步规范 |
| [website](website/README.md) | `vimer.top` 静态网站、双语 Web 固件烧写器、本地 HTTPS 模拟环境与发布脚本 |
| [docs](docs/README.md) | 产品策划书、技术路线图、开发环境、实机验收和 [PDF 生成脚本](docs/render_docs.py) |
| [CyberTerm](CyberTerm/README.md) | 固件、键盘探针、配套登录配置、构建及测试工具 |
| [RDK-X5-RLCD-Terminal](RDK-X5-RLCD-Terminal/README.md) | 原型源码、硬件报告和测试数据 |
| `.cyberterm/` | 唯一的本机工作目录，包含下载、厂商仓库、Python 环境、编译缓存、固件、日志、照片和 SSH 主机记录 |
| rlcd.ps1、rlcd-cache.ps1、skills | 编译、缓存脚本和 CyberTerm 专用技能 |
| [build](build/README.md) | 版本固件与跨版本资源对照表 |

本机数据按 [.gitignore](.gitignore) 排除。清理编译结果时只清理 `.cyberterm/build/`，不要整目录删除，里面还有私有实拍、历史固件及已核验的 SSH 主机公钥。旧项目归档、桌面程序和历史实拍不参与构建。X5 部署脚本绑定原实验设备，新板请先阅读[直连步骤](CONTRIBUTING.md)。
