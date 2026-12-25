# CyberTerm 工作区

[V1.0 操作指南](docs/独立联网终端.md) · 首页按 1 进入本地 TTY，按 2 进入远程 SSH，按 F12 设置网络、蓝牙或查看机器信息。没有蓝牙键盘时，可直连电脑，使用 [PuTTY 笔记本键盘模式](docs/独立联网终端.md#笔记本键盘模式)。

[下载 V1.0 黑白屏应用固件](build/CyberTerm-V1.0.bin) · [跨版本资源对照表](build/README.md) · 正式发布文件保存在 `build/`，本机编译结果保存在 `.cyberterm/build/`。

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

旧项目归档和桌面程序位于 `E:\微雪工具`。通用技能副本、重复的 Windows 烧写工具及根目录历史日志位于其 `Workspace-Extras` 子目录，`manifest.csv` 记录工作区原相对路径、文件大小和 SHA-256。
