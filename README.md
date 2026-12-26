# CyberTerm

微雪 ESP32-S3-RLCD-4.2 黑白反射屏上的独立字符终端。支持 K99 蓝牙键盘或 USB 笔记本键盘，可通过 Wi-Fi 直接登录 SSH，也可连接 Linux 主机使用本地串口终端。

**[首次运行与参与开发](CONTRIBUTING.md)** · [V1.9.1 加密版本化配置备份](docs/V1.9.1.md) · [发布记录](build/README.md) · [版本演进记录](docs/CHANGELOG.md)

**[V1.9.3-dev 实机验收前开发版](docs/V1.9.3.md)**　默认 CT，连接可分组。用 `ct` / `sd` 切换，`ls`、`rm`、`mkdir`、`mv` 作用于当前目录。旧 SD 操作先进入 `sd`。升级前使用正式版保留 v1 加密备份。[命令兼容矩阵](docs/V1.9.3命令兼容矩阵.md)。

**正式版 [V1.9.2 统一 Vi 交互](docs/V1.9.2.md)**　该版使用 `gg/G` 定位、`i/o` 编辑和新建账号、`dd` 请求删除、`/` 和 `?` 双向搜索。输入 `:intro` 查看介绍，`:tutor` 练习。仅显式登记的单字母命令有效，自动缩写从两个字符开始。

V1.9.2 支持[三层设备标识](docs/设备标识.md)。用 `:info` 查看设备名、节点 ID 和硬件 ID，用 `:hostname` 查询名称。按 F12 后按 `i` 即可修改左上角的设备名。设置菜单依次为 1 设备名、2 Wi-Fi、3 蓝牙键盘、4 系统信息、5 更多设置。

同时支持[英文和简体中文界面](docs/国际化.md)。按 F12 → 5 → 5 选择语言，或在设备命令模式输入 `:lan zh_CN` 切换到中文，输入 `:lan en_US` 切回英文。选择立即生效，重启后保留。

用 [`:set` 或 `:se`](docs/DSL能力审查.md) 查看自动待机时间、待机样式和提示音。输入 `:set idle=10` 设置空闲 10 分钟后待机，`:set standby=blank` 选择极简待机，`:set sound?` 只查询提示音。实时 TTY 或 SSH 中先按 F12 回到本地。

保留 [V1.9.1 的加密备份和跨板恢复](docs/V1.9.1.md)。使用 `:save` 保存配置，`:load` 恢复。备份包含已保存的界面语言，设备名称留在本机。V1.9.2 回归覆盖 43 个主命令、29 种 V1.3 兼容写法和 154 项命令用例。

保留全页面 Vi Mode、BLE 按键连发、1000 行 PSRAM 回看与 `/` 搜索、SSH 保活重连、电量监控、16 槽位 SSH 账号与主机别名（`:ssh <alias>`）、桌面时钟待机（`:clock` / `:sleep`）、PIN 锁屏（`:pin` / `:lock`）和交互式教程（`:tutor` / `:vimtutor`）。

[操作指南](docs/独立联网终端.md) · 首页按 1 进入本地 TTY，按 2 进入远程 SSH，按 3 进入本地 Shell（REPL），按 4 或 F12 设置网络、蓝牙、操作音或查看机器信息。没有蓝牙键盘时，可直连电脑，使用 [PuTTY 笔记本键盘模式](docs/独立联网终端.md#笔记本键盘模式)。

[下载 V1.9.2 黑白屏应用固件](build/CyberTerm-V1.9.2.bin) · [跨版本资源对照表](build/README.md) · 正式发布文件保存在 `build/`，本机编译结果保存在 `.cyberterm/build/`。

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
