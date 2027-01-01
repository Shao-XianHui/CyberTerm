# CyberTerm 固件开发

自 V2.1 起同源构建 [Mono 和 4.2C](../docs/hardware/README.md)（当前源码版本为 **V2.2**，`build/` 最新归档正式版为 V2.1），均为键盘输入。两款开发板分别使用[受保护的 USB 直连入口](tools/README.md)。V0.5 通过 USB CDC 与 X5 串口登录服务交互，后续版本陆续增加 [笔记本键盘模式、蓝牙键盘、Wi-Fi/SSH、统一 VFS 与 V2.2 Vi/Shell 严格分离](../docs/独立联网终端.md)，可由屏端直接连接服务器。串口在 Local TTY 和 PC 键盘模式中互斥使用。

| 目录 | 内容 |
|---|---|
| [firmware](firmware/README.md) | [Arduino 入口](firmware/CyberTerm/CyberTerm.ino)、屏幕驱动、键盘和终端核心 |
| [experiments/K99Probe](experiments/K99Probe/README.md) | 独立蓝牙键盘测试固件 |
| [experiments/ssh-reuse](experiments/ssh-reuse/README.md) | V3.1 LibSSH 可达代码测量和本机回环探针 |
| [host/x5](host/x5/) | 配套的 udev 规则、systemd 登录模板和安装脚本 |
| [tests](tests/) | 终端回放、输入和烧写流程测试 |
| [tools](tools/README.md) | 初始化、构建、烧写、实机联调和发布工具 |

在仓库根目录执行 `.\cyberterm.ps1 Build` 和 `.\cyberterm.ps1 Test`。参见 [Windows 初始化](../skills/cyberterm/references/windows-setup.md)、[固件版本](../build/README.md) 和 [项目文档](../docs/README.md)。
