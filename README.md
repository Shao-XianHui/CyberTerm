# CyberTerm

微雪 ESP32-S3-RLCD-4.2 黑白反射屏上的独立字符终端。支持 K99 蓝牙键盘或 USB 笔记本键盘，可通过 Wi-Fi 直接登录 SSH，也可连接 Linux 主机使用本地串口终端。

**[首次运行与参与开发](CONTRIBUTING.md)** · [V1.5 SD 卡与 PC 键盘交互](docs/V1.5.md) · [发布记录](build/README.md) · [版本演进记录](docs/CHANGELOG.md)

当前正式版本为 [V1.5](build/README.md)。本版新增微雪屏 SD 卡文件浏览（`:sd`）、长文本分段查看（`:view`）、确认式脚本执行（`:source`）、目录与文件创建（`:mkdir` / `:touch`）、PC 键盘本地命令行回显与状态反馈，以及 `:version` 构建版本与 Git 状态查询。自动化测试覆盖 25 个主命令、29 种 V1.3 兼容写法与 84 项用例。

保留全页面 Vi Mode、BLE 按键连发、1000 行 PSRAM 回看与 `/` 搜索、SSH 保活重连、电量监控、16 槽位 SSH 账号与主机别名（`:ssh <alias>`）、桌面时钟待机（`:clock` / `:sleep`）、PIN 锁屏（`:pin` / `:lock`）和交互式教程（`:tutor` / `:vimtutor`）。

[操作指南](docs/独立联网终端.md) · 首页按 1 进入本地 TTY，按 2 进入远程 SSH，按 F12 设置网络、蓝牙、操作音或查看机器信息。没有蓝牙键盘时，可直连电脑，使用 [PuTTY 笔记本键盘模式](docs/独立联网终端.md#笔记本键盘模式)。

[下载 V1.5 黑白屏应用固件](build/CyberTerm-V1.5.bin) · [跨版本资源对照表](build/README.md) · 正式发布文件保存在 `build/`，本机编译结果保存在 `.cyberterm/build/`。

**首次从 Git 检出**　使用 Windows x64、PowerShell 7、Git 和 Python 3.12，先在根目录运行 `.\cyberterm.ps1 Init`，然后运行 `.\cyberterm.ps1 Build`。仅编译可用 `Init -BuildOnly`，经 X5 开发可用 `Init -WithX5`。详见 [Windows 初始化、下载与解压目录](skills/cyberterm/references/windows-setup.md)。

开发入口为 [cyberterm.ps1](cyberterm.ps1)，默认只检查本机。参见 [操作说明](CyberTerm/tools/README.md) 和 [CyberTerm 专用技能](skills/cyberterm/SKILL.md)。

从 [项目文档](docs/README.md) 查看产品规划和实测记录，从 [固件开发入口](CyberTerm/README.md) 进入代码。Git 仓库位于工作区根目录。

| 位置 | 作用 |
|---|---|
| [docs](docs/README.md) | 产品策划书、技术路线图、开发环境、实机验收和 [PDF 生成脚本](docs/render_docs.py) |
| [CyberTerm](CyberTerm/README.md) | 固件、键盘探针、配套登录配置、构建及测试工具 |
| [RDK-X5-RLCD-Terminal](RDK-X5-RLCD-Terminal/README.md) | 原型源码、硬件报告和测试数据 |
| `.cyberterm/` | 唯一的本机工作目录，包含下载、厂商仓库、Python 环境、编译缓存、固件、日志、照片和 SSH 主机记录 |
| rlcd.ps1、rlcd-cache.ps1、skills | 编译、缓存脚本和 CyberTerm 专用技能 |
| [build](build/README.md) | 版本固件与跨版本资源对照表 |

本机数据按 [.gitignore](.gitignore) 排除。清理编译结果时只清理 `.cyberterm/build/`，不要整目录删除，里面还有私有实拍、历史固件及已核验的 SSH 主机公钥。部分实测链接仅在原工作区可用。发布前还应复核文档中的设备标识与环境信息。

旧项目归档、桌面程序和历史实拍不参与构建。X5 部署脚本绑定原实验设备，新板请先阅读[直连步骤](CONTRIBUTING.md)。
