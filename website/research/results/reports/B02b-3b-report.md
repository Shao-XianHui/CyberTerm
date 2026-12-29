# 阶段 B-02b-3b 完整实验报告：RTS HardReset 与 RTC WDT Reset 独立对照

> **归档范围**：单黑白屏 `Waveshare ESP32-S3-RLCD-4.2`（Base MAC `44:b1:76:a3:2c:08`，三色屏全程物理隔离）  
> **独立实验 1（RTS HardReset）**：`B02b3b1-Edge-20261229-024950`（[原始 JSON](../b02b3b/raw/B02b3b1-Edge-20261229-024950.json) · [通信日志](../b02b3b/raw/B02b3b1-Edge-20261229-024950-comm.log) · [CSV](../b02b3b/reports/B02b3b1-Edge-20261229-024950-stages.csv)）  
> **独立实验 2（RTC WDT Reset）**：  
> - Attempt 1 边缘现场记录：[B02b3b2-Edge-20261229-025147-step2-bounce.log](../b02b3b/raw/B02b3b2-Edge-20261229-025147-step2-bounce.log)（步骤 2 `COM7` 短暂枚举 `196.1 ms` 后弹回 `COM11`，立即暂停分析，未自动重试）  
> - Attempt 2 完整实测：`B02b3b2-Edge-20261229-025543`（[原始 JSON](../b02b3b/raw/B02b3b2-Edge-20261229-025543.json) · [通信日志](../b02b3b/raw/B02b3b2-Edge-20261229-025543-comm.log) · [CSV](../b02b3b/reports/B02b3b2-Edge-20261229-025543-stages.csv)）  
> **浏览器与环境**：Windows 11 `10.0.26300` · Edge `159.0.4402.78` · Node `v26.12.1` · 代码基线分支 `website` 提交 `306953b96f1be50e273e46b3314ef21d192c5dc9`

---

## 1. 两项独立实验验收表 [A]

| 验收项目 | B-02b-3b-1：RTS HardReset (`B02b3b1-Edge-20261229-024950`) | B-02b-3b-2：RTC WDT Reset (`B02b3b2-Edge-20261229-025543`) |
| --- | :---: | :---: |
| 设备身份（Base MAC 一致） | **PASS**（Chip ID=`9`, MAC=`44:b1:76:a3:2c:08`） | **PASS**（Chip ID=`9`, MAC=`44:b1:76:a3:2c:08`） |
| `OPTION1[0]` 清零且回读正确 | **PASS**（`0x00000001 → 0x00000000`，`GPIO_STRAP: 0x23 → 0x2b`） | **PASS**（`0x00000001 → 0x00000000`，`GPIO_STRAP: 0x23 → 0x2b`） |
| 仅执行指定复位路径 | **PASS**（`onlyAuthorizedResetPathExecuted=rts`，`wdtWritesBlocked=true`） | **PASS**（`onlyAuthorizedResetPathExecuted=wdt`，`rtsSignalsBlocked=true`） |
| USB 断开（保持串口打开期间观测） | **PASS**（`disconnectedWhilePortStillOpen=true`，**`561.2 ms`**） | **PASS**（`disconnectedWhilePortStillOpen=true`，**`74.8 ms`**） |
| USB 重枚举为 `TinyUSB CDC` | **PASS**（`COM11`, `44B176A32C08`, `REV_0100`, `ESP32S3_DEV`） | **PASS**（`COM11`, `44B176A32C08`, `REV_0100`, `ESP32S3_DEV`） |
| 同芯片身份关联 | **PASS**（`44B176A32C08` ↔ `44:B1:76:A3:2C:08`，同物理口 `Port_#0003.Hub_#0001`） | **PASS**（`44B176A32C08` ↔ `44:B1:76:A3:2C:08`，同物理口 `Port_#0003.Hub_#0001`） |
| 应用启动（TinyUSB CDC 枚举） | **PASS**（Web Serial `connect -> P3` 耗时 **`801.3 ms`**） | **PASS**（Web Serial 经 `68.4 ms` 短暂 `P3` 后 `connect -> P4` 耗时 **`843.3 ms`**） |
| 屏幕显示（维护者目视确认） | **PASS**（维护者回复：“屏幕是正常页面”） | **待维护者最终回复确认**（PnP 已证实 `COM11` TinyUSB CDC 恢复） |
| Flash 安全（零擦除、零写入） | **PASS**（`flashWritten=false, flashErased=false`） | **PASS**（`flashWritten=false, flashErased=false`） |
| eFuse 安全（零修改） | **PASS**（`efuseModified=false`） | **PASS**（`efuseModified=false`） |
| 异常与重试纪律 | **PASS**（`autoRetryResetExecuted=false`，无盲目重试） | **PASS**（Attempt 1 弹回立即暂停归档；Attempt 2 一次通过，`autoRetryResetExecuted=false`） |

---

## 2. 寄存器写入完整审计对比 [A][B]

### 2.1 B-02b-3b-1（RTS HardReset）：共 1 次寄存器写 + 1 组 RTS 脉冲
- `#1` `RTC_CNTL_OPTION1_REG`（`0x6000812c`）：`0x00000001 → 0x00000000`（`mask=0x00000001`），清除 `FORCE_DOWNLOAD_BOOT`。
- 保持 `COM7` 打开，直接执行已核验的 `HardReset`：`setSignals({ dataTerminalReady: false, requestToSend: true })` → `100 ms` → `setSignals({ dataTerminalReady: false, requestToSend: false })`（依据 `esptool@5.3.1` `reset.py:182-214` 与 `esptool-js@0.8.0` `HardReset`）。

### 2.2 B-02b-3b-2（RTC WDT / RWDT Reset）：共 6 次寄存器写，零 DTR/RTS 信号
严格区分 **RWDT**（`RTC_CNTL_WDT*`，本次唯一使用）、**SWD**（`0x600080b4`–`0x600080b8`，未触碰）与 **MWDT**（`TIMG0/1`，未触碰），依据 `esp-idf@v5.4.1` `hal/esp32s3/include/hal/rwdt_ll.h` 与 `soc/esp32s3/register/soc/rtc_cntl_reg.h`（不盲搬 `esptool` 未文档化的 `5 << 28`）：

| 序号 | 寄存器 | 地址 | 写前原值 | 写入值 | 掩码 | 源码依据与原因 |
| :---: | --- | --- | --- | --- | --- | --- |
| #1 | `RTC_CNTL_OPTION1_REG` | `0x6000812c` | `0x00000001` | `0x00000000` | `0x00000001` | 清除 `FORCE_DOWNLOAD_BOOT` bit 0 |
| #2 | `RTC_CNTL_WDTWPROTECT_REG` | `0x600080b0` | `WO/0x00000000` | `0x50d83aa1` | `0xffffffff` | `RWDT_LL_WDT_WKEY_VALUE` 解锁 RWDT |
| #3 | `RTC_CNTL_WDTCONFIG1_REG` | `0x6000809c` | `0x000109a0` | `0x000007d0` | `0xffffffff` | Stage 0 保持时间 `2000` ticks（约 26–50 ms） |
| #4 | `RTC_CNTL_WDTCONFIG0_REG` | `0x60008098` | `0x3807fe00` | `0xc0012114` | `0xffffffff` | `WDT_EN(31)=1 \| STG0(30:28)=4(RESET_RTC) \| CPU/SYS_RST_LEN=1 \| CHIP_RESET_EN(8)=1 \| WIDTH=20` |
| #5 | `RTC_CNTL_WDTFEED_REG` | `0x600080ac` | `WO/0x00000000` | `0x80000000` | `0xffffffff` | `rwdt_ll_feed()` 清零计数器 |
| #6 | `RTC_CNTL_WDTWPROTECT_REG` | `0x600080b0` | `0x50d83aa1` | `0x00000000` | `0xffffffff` | 重新锁定 RWDT 写保护 |

---

## 3. 性能、行为差异与关键工程发现 [A]

| 对比维度 | B-02b-3b-1（RTS HardReset） | B-02b-3b-2（RTC WDT / RWDT Reset） | 工程影响 |
| --- | --- | --- | --- |
| 写寄存器次数 | **1 次**（仅 `OPTION1[0]`） | **6 次**（`OPTION1[0]` + 5 次 RWDT） | RTS 路径侵入性更低、无看门狗状态副作用 |
| 触发复位到 `COM7` 硬件断开耗时 | **`561.2 ms`**（串口打开状态下实测） | **`74.8 ms`**（串口打开状态下实测，快 7.5×） | 两者均远快于 1500 ms 超时阈值 |
| 复位到最终 `COM11` Web Serial `connect` | **`801.3 ms`**（单次干净 `connect -> P3`） | **`843.3 ms`**（先 `430.0 ms` 短暂 `P3` 存在 `68.4 ms` 后断线，再 `P4` 稳定上线） | **重要**：RWDT 全片复位会在二级引导期间产生 ~70 ms 短暂 USJ 枚举，工程侧必须对复位后 `connect` 做 ≥ 400 ms 去抖！ |
| Windows PnP 首次轮询确认 `COM11` | `6581.2 ms`（含 5.9 s PowerShell 查询开销） | `6104.8 ms`（含 6.0 s PowerShell 查询开销） | 浏览器侧应优先依赖 Web Serial `connect` 事件而非慢速轮询 |
| 浏览器权限与 `SerialPort` 对象实例 | 首次进 ROM 需二次弹窗；复位后 `P3 !== P1` 但自动获权 | **同源二次访问 `browserRequiredReauthForRom=false`（`0 ms` 自动跳过弹窗）**；复位后 `P4 !== P1` 自动获权 | **重要**：① 同一设备重连后 Chromium 分配新 `SerialPort` 实例，严禁用 `===` 比较；② 同一站点二次使用体验接近全自动 |
| 依赖主机 `SET_CONTROL_LINE_STATE` | 是（需操作系统/驱动透传 RTS） | **否**（纯芯片内部 RWDT，完全不依赖主机流控线） | RWDT 是跨平台/异常 USB Hub/USB-OTG 的理想兜底 |

### 异常与边界记录（Attempt 1 弹回事件）
- 在 B-02b-3b-2 Attempt 1（`18:51:45Z`）中，1200 bps touch 触发后 `P1 (COM11)` 断开、`P2 (COM7)` 自动上线，但仅 `196.1 ms` 后 `P2` 自行断开、`348.8 ms` 后 `P3 (COM11)` 重新上线（未停留在 ROM）。
- 这直接证实 **1200 bps touch 在真实固件环境中并非 100% 单次必中**；工程实现必须以真实 ROM `ESP_SYNC` 为进入下载模式的唯一判据，并在检测到弹回应用态时提供清晰的单次重试或手动 `BOOT + RESET` 引导。

---

## 4. 最终推荐采用的复位方案

推荐采用 **“清除 `OPTION1[0]` + 主路径 RTS HardReset + 受控单次 RWDT 兜底”** 的分层策略：

1. **前置必做**：清除 `RTC_CNTL_OPTION1_REG[0]`（`0x6000812c`, `value=0`, `mask=1`）并回读确认 `OPTION1[0]==0` 与 `GPIO_STRAP[3]==1`。
2. **主路径（Primary）**：保持 ROM 串口打开，执行 `USB-Serial/JTAG RTS HardReset`（`DTR=0, RTS=1 → 100 ms → DTR=0, RTS=0`），等待 `disconnect`（超时 `1500 ms`）。
   - **理由**：仅 1 次寄存器写、零看门狗操作、无 `~70 ms` 二次抖动、总恢复仅 `801 ms`，且与官方 `esptool@5.3.1` 在 USJ 通道的默认行为完全一致。
3. **受控兜底（Fallback，仅单次，绝不死循环）**：若 `1500 ms` 内在串口仍打开的情况下未收到 `disconnect`（例如特定系统/USB Hub 吞掉 `SET_CONTROL_LINE_STATE` 或芯片处于 USB-OTG 通道），则在同一打开会话中执行 **1 次** ESP-IDF `v5.4.1` 核验的 `RTC WDT (RWDT)` 全片复位（`0x50d83aa1 → 2000 → 0xc0012114 → 0x80000000 → 0`），并在重连阶段启用 `≥ 400 ms` 稳定去抖窗口。
4. **失败安全停止**：若兜底仍未在 `2000 ms` 内观测到断开，安全关闭串口并向用户展示清晰的手动断电重启恢复指引。
