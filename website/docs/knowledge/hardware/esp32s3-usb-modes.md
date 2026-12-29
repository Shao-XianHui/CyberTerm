# ESP32-S3 双 USB 模式与 1200 bps Touch 机制

> **关键发现**：CyberTerm 正常运行固件使用 Arduino-ESP32 `3.3.12` 的 **TinyUSB CDC**（`USBMode=default`, `CDCOnBoot=cdc`），而非硬件 USB-Serial/JTAG；但因历史 PID 复用，两者在 Windows 下均表现为 `VID=0x303A, PID=0x1001` [A][B]。

---

## 1. TinyUSB CDC 与 Hardware USB-Serial/JTAG 对比 [A][B]

| 维度 | 运行态：TinyUSB CDC（USB-OTG PHY） | 下载态：Hardware USB-Serial/JTAG（USJ） | 证据 |
| --- | --- | --- | --- |
| 触发来源 | CyberTerm 固件（Arduino-ESP32 `3.3.12`） | ESP32-S3 片内 ROM Bootloader | [B] |
| 端口属性 | `REV_0100`，`TinyUSB CDC`，12 位无冒号 MAC | `REV_0101`，`USB JTAG/serial debug unit`，17 位冒号 MAC | [A] |
| `UARTDEV_BUF_NO` (`0x3fcef14c`) | N/A（应用态） | **`4`**（`ESP_ROM_USB_SERIAL_DEVICE_NUM=4`，非 `3`） | [A][B] |
| 支持 ROM SLIP 协议 | 否（仅承载 Local TTY / VT100 DSR / PC API） | 是（直接响应 `ESP_SYNC`、`READ_REG`、`WRITE_REG` 等） | [A][B] |
| 进 ROM 方式 | 主机下发 `1200 bps` `SET_LINE_CODING` 触发 `reboot_enable` | 已处于 ROM 下载模式 | [A][B] |
| `esptool-js` 内置复位兼容性 | **不兼容**（TinyUSB 状态机与 USJ 硬复位逻辑不同） | 需以 `openAndSync("no_reset")` 直连 | [B][A] |

---

## 2. 1200 bps Touch 真实触发行为 [A][B]

### 2.1 固件侧触发原理 [B]
- Arduino-ESP32 `3.3.12` `USBCDC` 默认开启 `reboot_enable = true`。
- 当主机通过 USB CDC 下发 `SET_LINE_CODING` 将波特率设为 `1200 bps`（`USBCDC::_onLineCoding` / `_onLineState`）时，固件设置 `RTC_CNTL_OPTION1_REG[0] = 1`（`FORCE_DOWNLOAD_BOOT`）并触发芯片重启进入 ROM 下载模式。

### 2.2 Windows `usbser.sys` 下的 `NetworkError` 实测现象 [A]
在 B-02b-1（`B02b1-Edge-20261229-021137.json`）与 B-02b-3b 实机测试中反复观测到：
1. 浏览器调用 `await port.open({ baudRate: 1200 })`。
2. Windows `usbser.sys` 立即将 `1200 bps` 下发到芯片；ESP32-S3 在数毫秒内立即切断 USB PHY 并复位。
3. 因为设备瞬间掉线，Chromium 的 `port.open({ baudRate: 1200 })` 在 ~6 ms 后**抛出 `NetworkError: Failed to execute 'open' on 'SerialPort': Failed to open serial port.`**！
4. 紧接着（约 400–800 ms 内），浏览器收到该端口的 `disconnect` 事件，随后设备重新枚举为 ROM 态（`COM7`）。

### 2.3 工程判定准则（固化在 `BootloaderManager`）[A][C]
- **`open(1200)` 抛出 `NetworkError` + `≤ 1500 ms` 内收到 `disconnect`** ⇒ **触发成功（正常预期）**！绝不可直接判失败。
- **`open(1200)` 抛出异常且 `1500 ms` 内未收到 `disconnect`** ⇒ 端口被其他软件占用（`PORT_BUSY`）。
- **偶发弹回现象（1/3 实测发生）**：在 B-02b-3b-2 第一次尝试（`B02b3b2-Edge-20261229-025147-step2-bounce.log`）中，设备枚举 ROM 仅 `196 ms` 后即弹回 `COM11` 运行态。因此重枚举捕获后**必须以 `ESP_SYNC` 验真**，若失败则显式报错 `BOOTLOADER_BOUNCE` 并交由用户单次重试或手工 `BOOT + RESET`，严禁死循环。

---

## 3. `UARTDEV_BUF_NO = 4` 与上游 `esptool-js` 常量缺陷 [A][B]

- **实机实测 [A]**：B-02a 与 B-02b-2 读取地址 `0x3fcef14c`（`UARTDEV_BUF_NO`），手工 `BOOT + RESET` 与 `1200 bps` 自动进入 ROM 两种路径返回值均为 **`0x00000004`**。
- **官方资料对照 [B]**：ESP-IDF / `esptool@5.3.1` 定义 `ESP_ROM_USB_OTG_NUM = 3`，`ESP_ROM_USB_SERIAL_DEVICE_NUM = 4`。
- **上游缺陷 [B]**：`esptool-js@0.8.0` 仍将 `UARTDEV_BUF_NO_USB` 硬编码为 `3`，导致其无法正确识别 ESP32-S3 USJ 通道（进而漏掉 USJ 专用看门狗关闭与正确复位逻辑）。本工程在 `website/js/core/esp32s3-constants.js` 与 `flash-engine.js` 中独立修正，不改动官方 vendor 文件。
