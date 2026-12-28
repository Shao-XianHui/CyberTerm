# CyberTerm 固件开发

V2.1 同源构建 [Mono 和 4.2C](../docs/hardware/README.md)，均为键盘输入。两款开发板分别使用[受保护的 USB 直连入口](tools/README.md)。V0.5 通过 USB CDC 与 X5 串口登录服务交互。V1.0 增加 [笔记本键盘模式、K99 菜单、Wi-Fi 和 SSH](../docs/独立联网终端.md)，可由屏端直接连接服务器。串口在 Local TTY 和 PC 键盘模式中互斥使用。

| 目录 | 内容 |
|---|---|
| [firmware](firmware/README.md) | [Arduino 入口](firmware/CyberTerm/CyberTerm.ino)、屏幕驱动、键盘和终端核心 |
| [experiments/K99Probe](experiments/K99Probe/README.md) | 独立蓝牙键盘测试固件 |
| [host/x5](host/x5/) | 配套的 udev 规则、systemd 登录模板和安装脚本 |
| [tests](tests/) | 终端回放、输入和烧写流程测试 |
| [tools](tools/README.md) | 初始化、构建、烧写、实机联调和发布工具 |

在仓库根目录执行 `.\cyberterm.ps1 Build` 和 `.\cyberterm.ps1 Test`。参见 [Windows 初始化](../skills/cyberterm/references/windows-setup.md)、[固件版本](../build/README.md) 和 [项目文档](../docs/README.md)。
