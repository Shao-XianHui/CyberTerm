<!-- product-description:zh-CN:start -->
# CyberTerm

**一台属于现代时代的字符终端。**

独立的物理终端，连接远方的计算能力。通过 USB 或无线网络访问计算设备，专注于字符交互。

- 微雪 4.2 英寸黑白与三色两种全反射屏硬件版本，均提供 50 × 18 字符终端显示与本地回看。
- 支持 BLE 蓝牙键盘与 USB 电脑串口键盘输入。
- 通过 USB TTY 使用本地终端，或通过 Wi-Fi 同时连接最多 4 路 SSH 会话。本地页面采用 Vi 风格导航。实时终端将按键发给主机，按 F12 打开本地菜单。

这是一个向计算机发展史致敬的项目。致敬那些开创计算机时代的先驱、领导者与工程师，致敬人类在软硬件领域留下的无数设计思想。它不是为了成为生产力工具而诞生，也不试图解决某种商业效率问题。它是一项真实的工程实践，也是一次对计算机发展历程、经典设计原则及其在 AI 时代生命力的探索。
<!-- product-description:zh-CN:end -->

<p align="center">
  简体中文 | <a href="README.md">English</a> · <a href="https://vimer.top/">项目网站与在线烧写（vimer.top）</a> · <a href="docs/product/README.md">产品描述权威源</a>
</p>

<p align="center">
  <img src="TheHolyGrail/X4和CyberTerm.jpg" alt="CyberTerm 实际使用场景" width="800">
</p>

> **[V3.0 正式版](build/README.md)**　按 F12 后用 `:b` 列出 B1～B8，用 `:b#` 返回。Shell 的 `~` 现指向 SD 上的逻辑目录 `/home`，原连接分组请用 `/connections/work`。外接 GPIO、UART 和 I²C 仅供离线测试。

## 硬件平台

CyberTerm 支持微雪科技的两款 ESP32-S3 显示设备。

### 黑白屏版本

<p align="center">
  <img src="TheHolyGrail/两个串口终端.webp" alt="CyberTerm 黑白屏设备" width="700">
</p>

**Waveshare ESP32-S3-RLCD-4.2**

- 4.2 英寸黑白反射式 LCD
- ESP32-S3 微控制器
- 蓝牙 HID 键盘输入
- USB CDC 连接
- Wi-Fi 网络连接

### 三色屏版本

<p align="center">
  <img src="TheHolyGrail/三色屏到货.webp" alt="CyberTerm 三色屏硬件" width="700">
</p>

**Waveshare ESP32-S3-Touch-RLCD-4.2C**

- 4.2 英寸三色反射式 LCD
- ESP32-S3 微控制器
- 蓝牙 HID 键盘输入
- USB CDC 连接
- Wi-Fi 网络连接

两板首页每页 4 列 × 2 行。用 `Ctrl+f` / `Ctrl+b` 翻页，`Ctrl+d` / `Ctrl+u` 翻半页。4.2C 还支持点按菜单、首页左右滑动翻页和子菜单右滑返回。

### 一套源码，两种专用构建

两种板卡共用同一套应用源码、命令体系、交互模型和可复用服务。每种板卡根据自身硬件配置独立构建。这使硬件差异集中在构建配置和驱动边界，而不必让板型判断散布在整个应用层。

## 核心能力

### 紧凑而完整的终端环境

<p align="center">
  <img src="TheHolyGrail/四个菜单.webp" alt="CyberTerm 主菜单" width="700">
</p>

- 通过 USB CDC 使用本地终端
- 通过 Wi-Fi 和 SSH 访问远程 Linux
- 最多支持 4 路并发 SSH 会话
- 支持蓝牙 HID 和 USB 连接的电脑键盘
- 内置本地命令环境
- 统一虚拟文件系统
- 内置中英文帮助和离线手册

### 两套独立的交互环境

<p align="center">
  <img src="TheHolyGrail/四个菜单2.webp" alt="CyberTerm 交互界面" width="700">
</p>

**Vi 模式**是一种以设备屏幕为中心、借鉴 Vim 交互思想的操作环境，提供键盘导航、Buffer 页面、命令行和上下文帮助。

**Local Shell** 是一种以终端为中心的命令环境，提供直接命令执行、命令历史、Tab 补全、帮助与手册，以及密码管理等交互操作。

两种环境共享底层能力，但保持各自独立的命令语言、输出行为和交互边界。Local Shell 的输出在设备屏幕与接入的 PC 终端之间保持一致的语义。

### SSH 远程连接

<p align="center">
  <img src="TheHolyGrail/SSH远程主机.webp" alt="CyberTerm 连接远程 Linux 主机" width="800">
</p>

通过 Wi-Fi 连接远程 Linux 系统，管理连接配置，使用多路并发会话和 SSH 密钥。CyberTerm 希望成为访问现有计算机与服务器的实用入口，而不是取代它们。

### 统一虚拟文件系统

CyberTerm 使用统一的虚拟命名空间组织本地资源。例如：

- `/connections` — 已保存的连接配置
- `/dev` — 设备接口
- `/proc` — 系统信息
- `/mnt/sd` — SD 卡存储

### 日常使用体验

- 命令和路径的上下文感知 Tab 补全
- 内置中英文帮助与离线手册
- 命令历史
- 加密 `.ctbak` 备份与恢复

## 设计思想

CyberTerm 并不打算完整复刻历史上的 Unix 系统，也不追求为了功能数量而不断增加复杂性。

| 原则 | 含义 |
|---|---|
| Simple Primitives. Infinite Possibilities. | 用少量可靠、可组合的原语构建能力。 |
| Think in Vim. | 继承有价值的交互思想，而不是照搬不必要的复杂性。 |
| One Namespace. One Mental Model. | 保持资源访问方式和用户心智模型的一致。 |
| A Terminal First. Intelligence When Needed. | 保持终端的本质，需要时再引入智能。 |
| Understand Before Adapting. | 理解问题，再决定如何改变设计。 |

CyberTerm 的许多设计取舍来自真实的开发与使用过程。历史上的思想在这里并非怀旧装饰，而是因为它们至今仍能解决实际问题。

## 版本与项目状态

V3.0 固件下载 · [Mono](build/CyberTerm-V3.0-Mono.bin) · [4.2C](build/CyberTerm-V3.0-4.2C.bin) · [SHA-256](build/README.md) · [验收记录](docs/V3.0/V3.0-M6-候选与综合验收记录.md)

项目文档：

- [项目网站与本地 Web Serial 烧写工具（`vimer.top`）](website/README.md)
- [架构思想与设计准则](docs/architecture/架构思想与设计准则.md)
- [硬件文档](docs/hardware/README.md)
- [用户操作指南](docs/独立联网终端.md)
- [固件构建与烧写工具](CyberTerm/tools/README.md)

## 快速开始

CyberTerm 是一个嵌入式固件项目。官方开发流程使用 Windows x64 和 PowerShell 7，项目脚本负责准备工具链与依赖。

在仓库根目录执行：

```powershell
.\cyberterm.ps1 Init -BuildOnly
.\cyberterm.ps1 Build -Board Mono -DefaultFeatures
.\cyberterm.ps1 Build -Board 4.2C -DefaultFeatures
```

烧写前务必阅读[硬件与分区说明](docs/hardware/README.md)，并选择与实际板型完全匹配的固件。禁止在黑白屏和三色屏设备之间混刷。

如需在本地开发或以本地生产模拟 HTTPS 验证在线烧写网站（Node.js `>= 20`，零运行时依赖）：

```bash
cd website
npm run build
npm run test:all
```

完整环境配置和贡献流程见 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 仓库结构

| 路径 | 用途 |
|---|---|
| `CyberTerm/firmware/` | ESP32-S3 固件源码 |
| `CyberTerm/tests/` | 自动化与集成测试 |
| `CyberTerm/tools/` | 构建、烧写和开发工具 |
| `CyberTerm/host/` | Linux 主机集成 |
| `website/` | `vimer.top` 双语静态网站、Web Serial 烧写工具、本地 HTTPS 测试环境与部署脚本 |
| `docs/product/` | 唯一权威中英文产品描述源文件与同步规范 |
| `build/` | 正式固件及版本资源对照表 |
| `docs/` | 产品、设计、架构和用户文档 |
| `TheHolyGrail/` | 设备与显示屏实拍照片 |
| `skills/` | AI 辅助开发工作流 |

## 参与项目

CyberTerm 是一个持续演进的工程项目。欢迎提交问题、参与技术讨论和贡献代码。开始修改前，请阅读 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 许可证

请参阅仓库中的许可证及第三方组件声明，了解适用的授权条款。

---

<p align="center">
  <strong>Simple Primitives. Infinite Possibilities.</strong>
  <br>
  带着好奇心、工程纪律，以及对历经时间检验的思想的尊重，认真做好一件喜欢的东西。
</p>
