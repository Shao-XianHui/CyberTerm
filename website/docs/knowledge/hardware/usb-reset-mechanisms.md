# ESP32-S3 复位机制与关键寄存器实证

> **核心结论**：`1200 bps` 自动进 ROM 会锁存 `RTC_CNTL_OPTION1_REG[0] = 1`；退出 ROM 前必须先清零 `OPTION1[0]`，然后优先使用 **USB-Serial/JTAG RTS HardReset**，失败时仅允许单次降级到 **ESP-IDF `v5.4.1` RTC RWDT 全片复位** [A][B]。

---

## 1. `RTC_CNTL_OPTION1_REG` 与 `GPIO_STRAP_REG` 的实机关系 [A][B]

来自 B-02b-2（`B02b2-Edge-20261229-022224.json`）与 B-02b-3a（`B02b3a-Edge-20261229-023517.json`）实机寄存器对照：

| 寄存器 | 地址 | 手动 `BOOT+RESET` 进入 ROM | `1200 bps` 自动进入 ROM | 清 `OPTION1[0]` 后回读 | 结论与证据 |
| --- | --- | --- | --- | --- | --- |
| `RTC_CNTL_OPTION1_REG` | `0x6000812c` | `0x00000000` | **`0x00000001`**（`FORCE_DOWNLOAD_BOOT=1`） | **`0x00000000`** | [A] `1200 bps` 强制置位 bit 0，不清零则复位后仍落回 ROM |
| `GPIO_STRAP_REG` | `0x60004038` | `0x0000002b`（`GPIO0/bit3=1`） | **`0x00000023`**（`bit3=0`） | **`0x0000002b`**（`bit3=1` 即时恢复） | [A] 清除 `OPTION1[0]` 后硬件立即恢复 SPI Flash 启动绑带值 |
| `UARTDEV_BUF_NO` | `0x3fcef14c` | `0x00000004` | `0x00000004` | `0x00000004` | [A] 两条路径均走硬件 USB-Serial/JTAG |

### 严禁中途关闭串口的致命发现 [A]
- 在 B-02b-3a 实验中，仅清零 `OPTION1[0]` 而未发任何主动复位命令，随后调用 `port.close()` 正常关闭 ROM 串口时，Windows `usbser.sys` 在关闭句柄阶段发出的隐式控制线状态变更直接触发了 USJ 复位，导致设备退出 ROM 并重启回 `COM11`！
- **硬性工程约束**：进入 ROM 后（核验 → 上传 Stub → 写入 `0x10000` → 设备端 MD5 校验 → 准备复位），**必须保持单一打开的 `115200 bps` 会话，严禁中途调用 `port.close()` 或 `changeBaudrate()`** [A][C]。

---

## 2. 两条退出 ROM 复位路径的真机对比（B-02b-3b）[A][B]

数据来源：`website/research/results/reports/B02b-3b-report.md`（均在黑白屏 `44:B1:76:A3:2C:08` 独立执行、零 Flash 擦写、目视确认 CyberTerm 正常启动）。

| 对比维度 | 路径 1：USB-Serial/JTAG RTS HardReset（**主推荐**） | 路径 2：ESP-IDF `v5.4.1` RTC RWDT Reset（**单次受控兜底**） |
| --- | --- | --- |
| 寄存器写入次数 | **1 次**（仅清 `OPTION1[0]`） | **6 次**（清 `OPTION1[0]` + RWDT 解锁/设超时/使能/喂狗/加锁） |
| 关键操作序列 | 清 `0x6000812c[0]` → 保持串口打开 → `setSignals({DTR:false, RTS:true})` → `100 ms` → `setSignals({DTR:false, RTS:false})` | 清 `0x6000812c[0]` → `0x600080b0=0x50d83aa1` → `0x6000809c=2000` → `0x60008098=0xc0012114` → `0x600080ac=0x80000000` → `0x600080b0=0` |
| 触发至 ROM 断开耗时 | `561.2 ms`（在保持串口打开期间真实断开） | `74.8 ms` |
| ROM 断开至应用稳态重连 | `801.3 ms`（**单次干净重连**，无抖动） | `843.3 ms`（二级引导期间出现 `68.4 ms` 短暂 USJ 瞬闪 `P3`，随后切至稳态 `P4`） |
| 新句柄引用关系 | `P3 !== P1`（Chromium 分配全新 `SerialPort` 对象） | `P4 !== P1` |
| 适用通道 | 硬件 USB-Serial/JTAG（`UARTDEV_BUF_NO == 4`） | USJ 与 USB-OTG（`3`/`4` 均适用，全芯片级复位） |
| 工程采用策略 | **Primary（默认首选）** | **Fallback（仅当主路径 `1500 ms` 未断开或通道为 USB-OTG 时触发 1 次）** |

---

## 3. RWDT / SWD / MWDT 严格区分 [B]

- **RWDT（RTC Watchdog Timer，`0x60008098`–`0x600080b0`）**：属于 RTC 域，可触发包含整个数字与 RTC 域的全片复位（`STG0=4 RESET_RTC` + `CHIP_RESET_EN=1`），用于兜底退出 ROM；长时烧写前须清零 `WDTCONFIG0` 防止超时。
- **SWD（Super Watchdog，`0x600080b4`–`0x600080b8`，写保护密钥 `0x8f1d312a`）**：独立超级看门狗，长时烧写前设置 `SWD_AUTO_FEED_EN (BIT31)` 避免误复位，**不用于主动复位**。
- **MWDT（Main System Timer Group WDT）**：属主系统外设，在 ROM 态默认不主导 USB 退出复位，切勿与 RWDT 混淆。
