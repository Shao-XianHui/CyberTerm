# CyberTerm 黑白屏实机联调 · 2026-12-25

K99 蓝牙直连微雪 ESP32-S3-RLCD-4.2，操作者完成 Ubuntu 登录并运行交互式 top。X5 只使用系统自带的 agetty、login、Bash 和应用。SSH 用于部署、只读核验和拍照，未通过 SSH 注入键盘操作。旧 X5Mini 服务未运行。

## 部署记录

- 通过闪连 usb0 和已有 SSH 主机密钥确认 X5 地址为 192.168.128.10。黑白屏序列号 44:B1:76:A3:2C:08，设备 ttyACM0。请勿将此镜像直接用于三色屏。
- 本地重新编译 [CyberTerm](../../CyberTerm/firmware/README.md)，应用镜像与已存档镜像相同。SHA256 为 `a21b31a98d7b171b1be7e7181064efe17af0fe9f4cb67f85c281abd961ca97d1`。经 SFTP 校验后使用 X5 上的 esptool 5.3.1 仅写入应用分区 0x10000，942528 字节，7.8 秒。[写入校验通过](../../.cyberterm/CyberTerm/verification/flash.log)，保留原分区表和 NVS。
- 登录服务启动前发送光标定位和状态查询，ESP32-S3 正确返回第 5 行第 1 列，验证了 CDC 双向通信与终端应答。
- 安装 [设备规则](../../CyberTerm/host/x5/90-cyberterm.rules) 和 [登录模板](../../CyberTerm/host/x5/cyberterm-getty@.service)。复核 /etc/udev/rules.d 和 /etc/systemd/system 下对应文件与工作区逐字节一致。未修改桌面启动目标、账号或密码。
- 运行实例为 cyberterm-getty@ttyACM0.service，状态 active、NRestarts=0。stty 报告 18 行 50 列。登录前 agetty 的 PID 为 5241，登录后同一串口上的进程为 login 5241、bash 5546、top 5557。无自研常驻桥接进程。

## 实拍核验

[登录提示](../../.cyberterm/CyberTerm/verification/captures/20261225-112846-getty.jpg) 在用户输入凭据之前拍摄。随后关闭摄像头，用户确认登录后再核实 top 进程并拍照。图片已回传电脑并校验。

| 屏上时间 | 任务总数 | 运行中 | CPU 用户态 | 空闲内存 MiB | 进程列表首行 PID |
| --- | ---: | ---: | ---: | ---: | ---: |
| [11:30:47](../../.cyberterm/CyberTerm/verification/captures/20261225-113045-top-a.jpg) | 266 | 1 | 10.7% | 6004.4 | 5716 |
| [11:30:59](../../.cyberterm/CyberTerm/verification/captures/20261225-113057-top-b.jpg) | 266 | 2 | 9.0% | 6002.5 | 5838 |

时间和数值更新，表头反白、列位置稳定。摄像头未覆盖最下缘，不能从照片确认底栏；50 列只显示到进程状态 S，更多字段需调整 top 布局。拍摄会给 X5 带来额外负载，表中数据仅用来验证刷新。

## 后续复测

首次登录横幅换行后光标偏右，检查发现串口关闭了输出处理。已为登录模板加上 stty opost onlcr 并执行 daemon-reload。尚未验证整机冷启动、USB 热插拔和 K99 持久重连。键盘断开不会注销当前账号，离开时按 q 再执行 exit。

## X5 软件重启复测

**带电池的微雪屏通过 X5 软件重启测试。** 用户确认微雪屏装有电池，X5 重启后 K99 输入和串口登录均正常，无需手动重新配对。未持续监测蓝牙链路，无法区分全程保持连接和短暂断开后自动恢复。微雪屏自身断电重启后的配对恢复仍待验证。

用户执行 reboot 后，系统本次启动日志显示 +13.905 秒自动启动 cyberterm-getty@ttyACM0，agetty 等待登录，18×50、opost 和 onlcr 生效，服务重启计数 0，X5Mini 未运行。[重启后实拍](../../.cyberterm/CyberTerm/verification/captures/20261225-115128-reboot.jpg) 可见上次会话的 reboot 和新的 Ubuntu 横幅，中间没有成段启动日志。取景未覆盖最下方的登录提示及键盘状态栏，不能判断蓝牙是否保持连接，也没有连续记录关机和开机阶段。电脑闪连网卡临时恢复 192.168.128.100 后才重新接入 SSH，时间晚于系统串口登录服务自启。

