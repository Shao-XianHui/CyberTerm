# CyberTerm 独立串口终端 · 黑白屏首版

> **历史基线说明**：下文记录 **V0.5** 黑白屏串口基线架构与实板切换步骤，当前源码已演进至 **V2.2** 双板同源构建（见 [系统架构与工程契约](../../docs/architecture/系统架构与工程契约.md)、[V2.2 详细设计](../../docs/V2.2详细设计.md) 与 [用户操作指南](../../docs/独立联网终端.md)）。编译当前固件请先运行 `.\cyberterm.ps1 Init -BuildOnly`，再分别运行 `.\cyberterm.ps1 Build -Board Mono -DefaultFeatures` 与 `.\cyberterm.ps1 Build -Board 4.2C -DefaultFeatures`。

目标是接上 RDK X5 就能用 K99 操作 Ubuntu 登录、Bash 和交互式 top。首版以昨天的 50 列 × 18 行为基准，400×300 横屏，底部 12 像素常驻键盘和串口状态。仅针对 ESP32-S3-RLCD-4.2 黑白非触摸板，三色屏需另做显示驱动。

## 数据流

K99 → BLE HID → ESP32-S3 按键编码 → USB CDC → X5 的 agetty、login 和 Shell。反向只有串口文本和终端控制序列，ESP32-S3 解析并绘制。X5 无需运行 X5Mini、Python 桥接、PTY 模拟器或字体渲染进程。仍需系统自带的登录服务，安装脚本只运行一次。无需切换桌面启动目标。

- [入口](CyberTerm/CyberTerm.ino) 和 [屏幕与串口](CyberTerm/Console.cpp) 使用 32 KiB 接收队列，按行比较字符格，变化较大时整帧提交。输入由主机回显，密码阶段无本地回显。USB 只传终端数据。不要用 K99Probe 的日志监听脚本读取登录端口。
- [键盘](CyberTerm/Keyboard.cpp) 保留 K99Probe v2.3 的扫描、配对容量处理和连接参数。键盘名 MCHOSE K99 5.0。K99 ready (session) 表示本次没有请求持久绑定，重启后可能需要长按专用通道重新配对。屏上如出现 PIN，在 K99 输入并回车。未清空 NVS。
- [终端核心](CyberTerm/Terminal.h) 使用 [libvterm 0.3.3](CyberTerm/src/vterm/LICENSE)，主、备用屏均分配在 PSRAM。原始包与 X5Mini 使用的 SHA256 一致。为适配 Arduino CLI，合并 src 和 include，三份 .inc 表改名为 .h 并同步引用。字体使用 U8g2 8×13 和文泉驿 GB2312，缺字用方框表示。
- [X5 配置](../host/x5/) 按 USB VID、PID、序列号和 by-id 双重限制。udev 在设备出现时启动模板实例，systemd 负责终端归属和重启。同一个终端文件描述符先设定行列，再 exec 系统 [agetty](https://manpages.ubuntu.com/manpages/jammy/en/man8/agetty.8.html)。不自动登录，不修改账户或密码。

## 构建和验证

在工作区根目录使用 PowerShell 7。第二步需要本机 Ubuntu WSL，第三步按 [Windows 初始化指南](../../skills/cyberterm/references/windows-setup.md) 自动探测本机 MSYS2 MinGW（或由 `CYBERTERM_MINGW_BIN` 指定）。第三步在捕获文件存在时还会做真实 top 回放。

~~~powershell
.\rlcd.ps1 -Sketch .\CyberTerm\firmware\CyberTerm
wsl.exe -d Ubuntu -- python3 CyberTerm/tests/capture_top.py
.\CyberTerm\tests\test.ps1
~~~

本次 ESP32 Arduino 3.3.12 编译占用 942375 字节，静态 RAM 34860 字节。已核对 [应用镜像](../../.cyberterm/CyberTerm/firmware/artifacts/rlcd42-mono/CyberTerm.bin)（仅原开发工作区存在，公开归档镜像见 [build/CyberTerm-V0.5.bin](../../build/CyberTerm-V0.5.bin)）和 [SHA256](artifacts/rlcd42-mono/SHA256SUMS)。镜像为应用分区文件，长度 942528 字节，适用现有相同分区布局的板卡，地址 0x10000，禁止写到 0x0。

| 测试 | 结果 |
| --- | --- |
| 本机 libvterm 与 HID 联合测试 | 逐字节 UTF-8、备用屏、光标、反白、滚动、无本地回显、Ctrl+C/D、方向键、q 和终端应答通过 |
| WSL Ubuntu | systemd-analyze verify 和 udevadm verify 通过，伪终端执行同一条 stty / agetty 命令，出现 login 提示，保持 50×18 |
| 真实交互 top | PTY 捕获动态输出并用 q 退出。使用固件同一份解析核心每 37 字节回放，确认首行、PID 表头和反白 |
| 实板验收 | ESP32 启动、USB 双向查询、K99 键盘登录和动态 top 已通过。微雪屏装有电池时，X5 软件重启后可直接使用 K99 登录。[实拍和部署记录](../../docs/verification/README.md)。整机冷启动、屏端断电后配对恢复和 USB 热插拔待测 |

## 实板切换顺序

1. 保存原会话，确认 X5Mini 已退出且串口空闲。确认 SSH 仍可用。先烧写应用，再启用串口登录，避免旧实验固件的日志被当作登录输入。应用烧写完成并校验后，关闭烧写器和串口监视器。
2. 将 [host/x5](../host/x5/) 内三个文件放到 X5 的同一目录，执行 `sudo sh install.sh`。安装脚本核对设备、占用及配置冲突。当前模板只匹配已验证的黑白板，不依赖 ttyACM 编号。无需额外 enable，重插由 udev 触发。
3. 等待 K99 ready 和系统登录提示。使用普通账户登录，确认密码不回显。执行 `stty size` 应为 `18 50`，`echo "$TERM"` 应为 `xterm`。若未见提示可在键盘就绪后按一次 Enter。
4. 运行 `seq 1 25`、`top`，观察反白表头和两次动态更新，按 q 返回。用 Ctrl+C 中断 sleep，最后 exit 注销。不要拍摄密码画面。50 列只能看到部分进程字段。
5. 回滚时先注销，停止本实例，再移除本项目安装的规则和模板并重载 systemd 和 udev。确认串口空闲后可刷回原 [X5Mini](../../RDK-X5-RLCD-Terminal/X5Mini/) 或 [K99Probe](../experiments/K99Probe/)。

## 首版边界

只处理美式英文键盘的标准 8 字节报告及前置 ID 的 9 字节报告。暂未做通用 HID 描述符解析、自动连发、1000 行回看或完整 Unicode 字库。底栏 waiting for X5 表示尚未收到串口数据，收到首批数据后显示尺寸，不代表实时在线检测。蓝牙按名称和已知地址匹配，设备名称不能证明身份，键盘断开也不会自动注销 Shell。当前用于受控环境联调，离开时先 exit。

