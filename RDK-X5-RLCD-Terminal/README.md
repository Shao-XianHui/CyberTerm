# RDK X5 与微雪 4.2 英寸反射屏 Shell 终端方案

> **历史原型归档（V0.1 · 只读对照）**：本目录保存早期由 RDK X5 主机渲染位图的 `X5Link`/`X5Bench`/`X5Mini` 原型源码、实测 CSV/JSON 与一/二/三阶段报告，不参与当前固件构建。当前正式终端已在 ESP32-S3 独立运行，请前往 [根目录 README](../README.md) 与 [项目知识总导航](../docs/README.md)。文中指向 `../.cyberterm/` 的实拍照片、日志与 `known_hosts` 为原开发工作区私有文件，公开克隆环境中不可访问。

[硬件环境与串口终端可行性报告](硬件环境与可行性报告.md)

RDK X5 接上键盘和微雪屏即可独立使用。日常冷启动无需 HDMI、SSH 或另一台电脑，用户直接在微雪屏上登录 Linux 并操作 Shell。

## 第三阶段 · 最小交互版

当前为 [X5Mini](第三阶段测试报告.md)，已在 X5 上通过临时 tty9 接入系统登录，保留 tty7 桌面，未修改开机方式。默认不开启摄像头。登录后用 `exit` 注销，`Ctrl+]` 结束临时终端。重启后须在 X5 上重新运行 `sudo sh /opt/x5mini-proto/start-mini.sh`。

## 第二阶段进度

[测试报告](第二阶段测试报告.md) · [摄像头实拍](../.cyberterm/RDK-X5-RLCD-Terminal/captures/) · [原始数据](results/)

X5Bench 2.0 阶段已通过临时 Bash 伪终端、双模式压力测试、自动抓拍和回传核验。

## 第一阶段进度

已通过 X5 烧写 [X5Link 1.0](X5Link/X5Link.ino)，[串口测试](test_link.py)通过 10/10 条显示请求。该版仅测试单行显示。详见[烧写记录](../.cyberterm/RDK-X5-RLCD-Terminal/flash.log)与[串口记录](../.cyberterm/RDK-X5-RLCD-Terminal/serial.log)。

## 已确定的范围

- 使用带广角摄像头的 [RDK X5](https://developer-legacy.d-robotics.cc/information)，键盘接在 X5 上。
- 为[微雪 ESP32-S3-RLCD-4.2](https://docs.waveshare.net/ESP32-S3-RLCD-4.2/) 设计显示固件，通过 USB 连接 X5。
- 保留 X5 已安装的图形桌面，默认启动到命令行模式。需要时可手动启动 HDMI 桌面。
- 微雪屏上电即显示自定义启动画面，待 X5 的 Linux 登录界面就绪后自动切换。键盘接在 X5 上，用户通过系统登录。
- 输入普通命令时逐字显示，按回车后显示输出和下一条提示符。
- 支持 Bash 的 Tab 补全、命令历史、方向键编辑和 Ctrl+C 中断。
- 支持 Vim、Nano、top、htop 等全屏程序，以及 SSH 客户端和 Python 交互。
- 仅使用英文键盘输入，支持显示中文文件名、中文输出和中英文混排。首版不集成中文输入法。
- 支持用键盘回看最近 1000 行终端输出。

## 建议的工作方式

```text
USB 键盘 → RDK X5（系统登录 / Shell）
                ↓
          PTY + libvterm → 中英文渲染 → 黑白画面差分
                                            ↓ USB CDC
                                   ESP32-S3 帧缓冲
                                            ↓
                                    400 × 300 RLCD
```

建议由 X5 开机启动显示服务，通过专用前台文本控制台接收键盘输入，再交给系统登录程序和 Shell。服务只向屏幕发送终端画面，普通输入只显示一次，密码保持隐藏。退出 Shell 后返回登录提示。

[X5 的 USB 主机口](https://sdk.d-robotics.cc/downloads/hardware/rdk_x5/RDK_X5_Product_Brief_V1.0.pdf)可分别连接键盘和屏幕。根据[乐鑫串口文档](https://docs.espressif.com/projects/esp-idf/zh_CN/stable/esp32s3/api-guides/usb-serial-jtag-console.html)，目标板实测乐鑫 USB 设备由 cdc_acm 驱动，节点为 `/dev/ttyACM0`。HDMI 断开时前台仍是 tty7，未检测到外接键盘。独立登录和实屏回显待验证。

建议屏幕收到首个完整的登录画面后再切换。仅打开串口时继续显示启动画面，避免等待期间出现空白屏。

建议由 X5 通过[伪终端](https://man7.org/linux/man-pages/man7/pty.7.html)运行系统登录程序和 Shell，用 [libvterm](https://www.leonerd.org.uk/code/libvterm/) 解析终端输出并跟踪光标，再绘制单色位图。每帧 15,000 字节，平时只发送变化区域，重连时发送完整画面。

建议横屏 400 × 300，先用 [GNU Unifont](https://www.unifoundry.com/unifont/doc/unifont.pdf) 的 8 × 16 英文和 16 × 16 中文点阵验证 50 列 × 18 行。另可试 8 × 12 的紧凑布局，显示 25 行，实机比较中文可读性。通过 [Linux 窗口尺寸接口](https://man7.org/linux/man-pages/man2/TIOCSWINSZ.2const.html)同步实际行列数，验证本地及 SSH 远端的尺寸和 htop 窄屏布局。

建议由 X5 在内存中缓存当前会话滚出屏幕的最近 1000 行，退出登录时清空。普通终端用 `Shift + PageUp`、`Shift + PageDown` 翻页，`Shift + End` 返回最新输出。Vim 等全屏程序自行处理翻页。

## 建议的验收方式

首项验收建议断网且不接 HDMI 冷启动，确认启动画面持续至登录提示出现，输入密码时没有明文回显。登录后执行 `uname -m` 查看结果，再执行 `exit` 重新登录。随后接入 HDMI，验证可手动启动桌面，重启后仍默认进入命令行。

交互验收建议用 Vim 打开含中文的文件，移动光标并保存退出，检查提示符恢复。运行 htop 检查连续刷新，再分别验证 Nano、top、SSH、Python 和 Bash 快捷键。

输出超过 1000 行带编号的文本，确认能回看最近滚出的 1000 行，返回实时画面后能继续输入。退出登录后验证上一会话的输出已清空。

拔插屏幕后验证能否恢复当前画面。记录输入回显延迟和连续滚屏表现，作为调整字体及刷新策略的依据。

## 后续项目

广角摄像头已用于开发阶段拍摄屏幕。摄像头预览、拍照和 AI 视觉结果显示留到后续项目。

---

[在线方案原文](https://chatgpt.com/space/page_4937f94eaa18819199c30ffb7d1768d2) · 本文为当前方案的本地副本，已完成双模式测试和实屏核验。
