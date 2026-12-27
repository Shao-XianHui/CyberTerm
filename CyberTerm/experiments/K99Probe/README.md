# CyberTerm · K99 直连验证

适配已验证接线的微雪 ESP32-S3-RLCD-4.2 黑白屏。不要直接刷到三色屏。屏端作为 BLE Central 和 HID Host，电脑通过 USB 供电、烧写和查看状态。无需 X5、Windows 蓝牙配对或串口转发。

## 实机验收

1. 屏幕出现 Scanning 和 HID decoder self-test OK。自检只覆盖模拟输入。
2. 将 K99 切换至蓝牙模式，选空闲通道，长按 Fn + 1、2 或 3 至指示灯快闪。屏端寻找 MCHOSE K99 5.0。[键盘说明书](https://www.mchose.store/pages/mchose-k99-user-manual)
3. 若屏幕出现 Enter PIN，在 K99 输入屏上的六位数字并回车。无需在电脑输入。等待 Connected。
4. 依次按 a、b、c、Shift+A，文本应为 abcA。退格应恢复 abc，左方向键应显示 Left 并保留文本。回车或 Esc 清空文本。仅用测试字符。
5. 测试键盘关机再开机，观察能否恢复 Connected。断线清空输入。v2.1 首次连接成功后会在 NVS 记住设备身份地址，下次也能识别地址相同且不带名称的可连接广播。随机地址变化时仍可能需要重新广播名称。

## v2.3 串口诊断

在工作区根目录运行以下命令可监听 120 秒。请先关闭占用同一串口的工具。脚本按本块黑白屏序列号匹配设备，仅保存 BLE 事件和状态计数到工作区的 .cyberterm/CyberTerm/experiments/K99Logs 文件夹。

~~~powershell
.\.cyberterm\tools\ct-venv\Scripts\python.exe .\CyberTerm\experiments\K99Probe\watch_ble.py 120
~~~

每条 BLE 记录包含板端毫秒时间、事件名、结果码 rc 和两个事件参数 a、b。日志不包含设备地址、按键原文或 PIN。

| 事件 | a | b |
| --- | --- | --- |
| match | RSSI，单位 dBm | 是否通过已知地址匹配 |
| interval_latency | 连接间隔，单位 1.25 ms | 外设延迟计数 |
| bond_ltk_sc | 是否有长期密钥 | 是否使用安全连接 |
| store_peer_local | 对端记录条数 | 本地记录条数 |
| bonding_capacity | 本次是否请求保存配对 | 每类记录上限 |
| store_event | 2 为容量预警，1 为写入溢出 | 对象类型 |
| enc_change | 已加密 | 已绑定 |
| subscribe | 特征索引 | 特征 UUID 十进制值 |

v2.2 记录 ble-20261225-103727.log 中，设备在匹配后 226 ms 建立 BLE 连接。当前地址查询返回 5（无记录），security_start 返回 8（不支持），本地调用 terminate，50 ms 后 disconnect 返回 534。v2.3 增加存储状态回调。无空位且当前设备无匹配密钥时尝试本次加密连接，不淘汰其他设备。此模式可能需要下次重新配对。

### K99 配对与输入复测结果

> **私有证据说明**：下方指向 `.cyberterm/CyberTerm/experiments/K99Logs/` 的原始日志属于作者原开发工作区的 Git 忽略私有文件，公开克隆环境中不可访问，关键量化结果已摘录于本节正文。

[v2.2 失败记录](../../../.cyberterm/CyberTerm/experiments/K99Logs/ble-20261225-103727.log) 与 [v2.3 成功记录](../../../.cyberterm/CyberTerm/experiments/K99Logs/ble-20261225-104022.log) 对照确认，屏端两类配对记录各占 3/3。NimBLE 在协商前对两类记录发出 FULL 事件。旧版缺少存储回调，返回 8。参见 [NimBLE 配对容量检查](https://github.com/espressif/esp-nimble/blob/nimble-1.6.0-idf/nimble/host/src/ble_sm.c) 和 [存储事件分发](https://github.com/espressif/esp-nimble/blob/nimble-1.6.0-idf/nimble/host/src/ble_store.c)。

v2.3 两次容量预警均处理成功。自广播匹配至 Connected 共 3823 ms，加密已启用，本次没有持久绑定，6 路通知订阅成功。未清空既有配对记录。重启自动回连尚未验证。

10:41:05 采样时累计 81 份通知、31 份未解析、10 次局部刷新、0 队列丢弃。连接间隔 7.5 ms，最大排队 0.428 ms，触发刷新到 SPI 写入结束最大 6.148 ms。操作者反馈打字流畅。此处不推断每份通知的按键含义，也不能由此计算物理按键到屏幕可见的总延迟。旧版缺少同口径计时，尚不能确定单项优化各自的贡献。

## v2.1 重连诊断

先短按原蓝牙通道并唤醒键盘。首次从旧固件升级时还没有已知地址，若一直 Scanning，可长按专门用于微雪屏的通道进入配对，避免覆盖其他设备通道。键盘报告密钥缺失或请求重复配对时，屏端只尝试替换当前连接的配对记录。无需清空整块板。

旧版 Link code 534 对应 NimBLE 的 0x200 + 0x16，表示本地主机终止连接。v2.1 保留同一次尝试中最早捕获的失败阶段及错误码，断开通知不再覆盖它。Scanning 下的 Last 表示上次失败，串口 last=Starting/0 表示本次启动尚未记录失败。Pairing 表示安全协商阶段，Finding HID 表示服务发现与订阅阶段。-3 表示服务发现未成功，-4 表示没有成功订阅，-5 表示阶段超时。

v2 状态日志中 test=1 表示模拟输入通过。Connected 时 info 为订阅数，reports 为输入通知数，other 为未解析数，drop 为队列丢弃数。串口不输出键值和配对码。配对信息可保存在板端 NVS。

## v2 延迟复测

旧版连接 K99 后订阅 6 路通知，一次采样收到 424 份，其中 159 份未解析，队列丢弃 0。未解析数不能直接换算成丢键数。新版按来源分别记录按键状态，队列来消息即唤醒，按键名或文本有变化才局部刷屏。屏上统计随按键更新，最后一次松键等通知以串口统计为准。空闲时每 1.5 秒尝试一次非阻塞日志输出。

先单击并停顿，再快速输入 1234567890 三遍，检查顺序、重复和遗漏。重复一次串口关闭时的测试，观察有无成批显示。

| 日志字段 | 含义 |
| --- | --- |
| interval_us / latency | BLE 连接间隔（微秒）和允许外设跳过的连接事件数 |
| frames | 输入触发的局部刷新次数 |
| qMax_us | 本次连接的通知入队到处理最大耗时（微秒） |
| draw_us | 最近一次绘制及 SPI 写入耗时（微秒） |
| frameMax_us | 本次连接内从触发刷新的首份通知到写完屏的最大耗时（微秒） |

这些数据不包含键盘扫描、空中传输和液晶光学响应。未发生局部刷新时 frameMax_us 为零，不能作为延迟结果。

优先使用 Boot Keyboard，无法订阅时尝试 Report 通知。当前解析美式布局的标准 8 字节键盘报告，兼容前置一字节 ID。未实现通用报告描述符解析、媒体键、自动连发或锁定灯同步。文本保留最近 38 个字符，Keys 统计普通键按下次数，单独按修饰键只更新按键名。

## 从工作区根目录运行

先核对设备和端口，以下示例使用 COM7。烧写会替换当前应用。

~~~powershell
.\rlcd.ps1 -Sketch .\CyberTerm\experiments\K99Probe -Port COM7 -Flash -ReadSeconds 6
.\rlcd.ps1 -Port COM7 -ReadSeconds 10
~~~

需要重新运行 X5Mini 原型时可从原源码重新烧写。

~~~powershell
.\rlcd.ps1 -Sketch .\RDK-X5-RLCD-Terminal\X5Mini -Port COM7 -Flash
~~~
