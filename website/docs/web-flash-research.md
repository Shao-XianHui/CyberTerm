# Web 固件烧写专项研究报告（第二轮源码级审查修订版）

> **文档状态**：第二轮源码级审查已完成，等待维护者评审；**尚未执行任何实机复位、寄存器写入、串口打开或 Flash 操作**。  
> **工作边界**：严格限定在 `website` 分支研究文档范围内；未修改正式网站代码（`website/index.html`、`js/*`、`css/*`、`vendor/*`），未修改固件分支，未部署生产环境。

---

## 0. 冻结基线与参考源码版本清单

| 对象 | 精确版本 / 提交 | 核验来源 |
| --- | --- | --- |
| 仓库与分支 | `Shao-XianHui/CyberTerm` `website` 分支，提交 `306953b96f1be50e273e46b3314ef21d192c5dc9` | 本地 Git 克隆 |
| 微雪板卡上游固定配置 | `waveshareteam/ESP32-S3-RLCD-4.2` 提交 `f7ba4c49773d4a285491916a797783b82cb8ef6f`（`.github/product.json`） | `CyberTerm/tools/init-windows.ps1:8` + 上游原始文件 |
| Arduino-ESP32 Core | `esp32:esp32@3.3.12`，Git tag `3.3.12` → commit `94afccf35fb1e401facddbcf9e13bcf7c76a31d8` | GitHub `espressif/arduino-esp32` tag API + 原始源码 |
| ESP-IDF 寄存器头参考 | `espressif/esp-idf@v5.4.1`（`soc/esp32s3/register/soc/*.h`、`hal/esp32s3/include/hal/rwdt_ll.h`）；微雪 `product.json` 注明 `v5.5.5` | 上游原始头文件 |
| 网站当前固定库 | `esptool-js@0.8.0`（Apache-2.0，npm tarball SHA-256 `ee96f3a3...`） | `website/vendor/esptool-js/bundle.js` + npm `esptool-js@0.8.0` 未压缩 `lib/*.js` |
| 上游最新对照库 | `@espressif/esptool-js@0.8.3`（Apache-2.0，`esptool-js` 已更名迁移，2026-12-28 发布） | npm `@espressif/esptool-js@0.8.3` 未压缩 `lib/*.js` |
| 桌面烧录对照工具 | 项目 `CyberTerm/tools/direct-flash.ps1` + `esptool@5.3.1`（GPL-2.0-or-later） | 仓库脚本 + `espressif/esptool@v5.3.1` 原始源码 |
| 主机与浏览器环境 | Windows 11 Pro `10.0.26300`；Chrome `159.0.8154.113`；Edge `159.0.4402.78`；Node `v26.12.1`；Python `3.12.4`；USBPcap 已安装 | 本机只读环境查询 |

> **基线附加发现（源码/本地测试已证实 [A]）**：Windows 克隆检出因 `.gitattributes` 使用 `* text=auto` 且未将 `website/vendor/esptool-js/{bundle.js,LICENSE}` 固定为 `eol=lf`，导致工作区 LF→CRLF 转换（`bundle.js` 由 `337,121 B` 变为 `337,123 B`），使 `website/tests/static-audit.test.mjs:50` 失败；LF 归一化后 SHA-256 与 `website/vendor/MANIFEST.md` 逐字节一致。

---

## 1. USB 模式事实核验

### 1.1 实际固件编译链与编译宏核验 [A]

1. **微雪基础 FQBN**（`waveshareteam/ESP32-S3-RLCD-4.2@f7ba4c49` `.github/product.json`）：
   ```text
   esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,FlashMode=qio,PartitionScheme=app3M_fat9M_16MB,USBMode=hwcdc,CDCOnBoot=cdc
   ```
   指定 `arduino.core = "3.3.12"`。
2. **CyberTerm 实际编译替换**（`rlcd.ps1:122-124`，自 V1.1 提交 `40ef3c19` 引入）：
   ```powershell
   if ((Split-Path $Sketch -Leaf) -eq 'CyberTerm') {
       $fqbn = $fqbn -replace 'USBMode=hwcdc', 'USBMode=default'
   }
   ```
   替换后的实际编译 FQBN 为：
   ```text
   esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,FlashMode=qio,PartitionScheme=app3M_fat9M_16MB,USBMode=default,CDCOnBoot=cdc
   ```
3. **编译宏映射**（`arduino-esp32@3.3.12` commit `94afccf3`）：
   - `boards.txt:1198-1204`、`1283-1291`：
     - `esp32s3.build.board=ESP32S3_DEV`
     - `esp32s3.menu.USBMode.hwcdc.build.usb_mode=1`（Hardware CDC and JTAG）
     - `esp32s3.menu.USBMode.default.build.usb_mode=0`（USB-OTG / TinyUSB）
     - `esp32s3.menu.CDCOnBoot.cdc.build.cdc_on_boot=1`（Enabled）
   - `platform.txt:80`：
     ```text
     build.extra_flags.esp32s3=-DARDUINO_USB_MODE={build.usb_mode} -DARDUINO_USB_CDC_ON_BOOT={build.cdc_on_boot} -DARDUINO_USB_MSC_ON_BOOT={build.msc_on_boot} -DARDUINO_USB_DFU_ON_BOOT={build.dfu_on_boot}
     ```
   - 因此 CyberTerm 实际生效编译宏为：
     - **V0.5 / V1.0**：`ARDUINO_USB_MODE=1`、`ARDUINO_USB_CDC_ON_BOOT=1` → `Serial` 绑定 `HWCDC`（硬件 USB-Serial/JTAG）。
     - **V1.1 – V1.9.5**：`ARDUINO_USB_MODE=0`、`ARDUINO_USB_CDC_ON_BOOT=1` → `Serial` 绑定 `USBCDC`（TinyUSB CDC，见 `USBCDC.h:135`、`USBCDC.cpp:477-479`）。
4. **启动初始化顺序**（`cores/esp32/main.cpp:99-111`）：
   - `#if ARDUINO_USB_CDC_ON_BOOT && !ARDUINO_USB_MODE` → `Serial.begin();`（`USBCDC::begin()` 注册 `devices[0]` 与 `load_cdc_descriptor`）
   - `#if ARDUINO_USB_ON_BOOT && !ARDUINO_USB_MODE` → `USB.begin();`（`ESPUSB::begin()` 初始化 TinyUSB 并切换内部 PHY 至 USB-OTG）
   - `CyberTerm/firmware/CyberTerm/Console.cpp:142` 与 `:224` 均按 `ARDUINO_USB_MODE` 做了条件编译（`!ARDUINO_USB_MODE` 时走 `bool(Serial)` 且不调 `Serial.setTxBufferSize`）。
5. **发布镜像二进制实证（不仅凭配置名推断）[A]**：
   对仓库 `build/` 已有正式应用镜像执行只读字符串扫描结果：
   - `build/CyberTerm-V0.5.bin`：含 `ESP32S3_DEV`，**不含** `TinyUSB CDC`（证实为 `HWCDC` 构建）。
   - `build/CyberTerm-V1.0.bin`：含 `ESP32S3_DEV`，**不含** `TinyUSB CDC`（证实为 `HWCDC` 构建）。
   - `build/CyberTerm-V1.1.bin`、`build/CyberTerm-V1.9.5.bin`：均含 **`TinyUSB CDC`**、`ESP32S3_DEV`、`Espressif Systems`（证实为 `USBCDC` / TinyUSB 构建）。

### 1.2 为什么正常运行态 TinyUSB CDC 的 PID 也是 `0x1001`？[A]

这是第一轮需要重点澄清的关键事实。虽然 `cores/esp32/USB.cpp:29-31` 中写有兜底默认值：

```cpp
#ifndef USB_PID
#define USB_PID 0x0002
#endif
```

但在其上方第 20 行先包含了板级变体头文件 `#include "pins_arduino.h"`。对 `esp32s3` 板型，实际包含的是 `variants/esp32s3/pins_arduino.h`，其第 7–8 行明确预定义了：

```cpp
// arduino-esp32@3.3.12 (94afccf3) variants/esp32s3/pins_arduino.h:7-8
#define USB_VID 0x303a
#define USB_PID 0x1001
```

因此编译期 `USB_PID` 已被宏定义为 **`0x1001`**，`USB.cpp:30` 的 `0x0002` 兜底分支不会生效。在 `ESPUSB` 构造函数（`USB.cpp:124-126`）中：
- `vid = USB_VID = 0x303A`
- `pid = USB_PID = 0x1001`
- `manufacturer_name = USB_MANUFACTURER = "Espressif Systems"`
- `product_name = USB_PRODUCT = ARDUINO_BOARD = "ESP32S3_DEV"`（来自 `boards.txt:1201`）
- `serial_number = USB_SERIAL = "__MAC__"` → 在 `ESPUSB::begin()`（`USB.cpp:155-162`）中被替换为 `esp_efuse_mac_get_default(m)` 格式化后的 **12 位无冒号大写十六进制** `%02X%02X%02X%02X%02X%02X`
- CDC 接口描述符由 `USBCDC.cpp:29-35` `load_cdc_descriptor()` 注册，接口字符串为 **`"TinyUSB CDC"`**，仅声明 1 组 CDC-ACM（接口 `0` 通知 + 接口 `1` 数据，**无 JTAG 接口 `MI_02`**）。

### 1.3 正常运行态（TinyUSB CDC）与硬件 USB-Serial/JTAG（ROM / HWCDC）完整对照

结合源码 [A]、官方文档 [B] 与本机 Windows PnP 只读采集（`Get-PnpDevice`，未打开任何串口，含在位与历史记录），两类模式在 Windows 上的完整属性对照如下：

| 维度 | 正常运行态 TinyUSB CDC（V1.1–V1.9.5） | 硬件 USB-Serial/JTAG（ROM 下载态 / V0.5–V1.0 HWCDC） | ROM USB-OTG 模式（仅作对照，见 §3.3） |
| --- | --- | --- | --- |
| 硬件控制器 | ESP32-S3 内部 USB-OTG（DWC2）+ TinyUSB 栈 [A] | ESP32-S3 集成硬件 USB-Serial/JTAG 控制器 [A][B] | ESP32-S3 ROM 内置 USB-OTG CDC/DFU 栈 [A][B] |
| VID : PID | `0x303A : 0x1001`（`pins_arduino.h:7-8`）[A] | `0x303A : 0x1001`（芯片固定硬件描述符）[A][B] | `0x303A : 0x0009`（`IMAGE_CHIP_ID=9`）[A][B] |
| 产品描述（BusDesc） | `ESP32S3_DEV` [A] + Windows PnP 实测 | `USB JTAG/serial debug unit` [B] + Windows PnP 实测 | `ESP32-S3`（ROM 默认）[B] |
| 串口接口 `MI_00` | `TinyUSB CDC`（`usbser.inf`）[A] + PnP 实测 | `USB JTAG/serial debug unit`（`usbser.inf`）[B] + PnP 实测 | CDC-ACM（`usbser.inf`）[B] |
| JTAG 接口 `MI_02` | **无** [A] + PnP 实测 | **有**（`Class=USBDevice`，本机 `oem112.inf` / WinUSB）PnP 实测 | **无** [B] |
| USB 序列号格式 | **12 位无冒号**，如 `44B176A32C08` / `E8F60AA7A1B8`（`USB.cpp:159`）[A] + PnP 实测 | **17 位带冒号**，如 `44:B1:76:A3:2C:08` / `E8:F6:0A:A7:A1:B8` [B] + PnP 实测 | 固定值或芯片默认 [B] |
| 本机 Windows PnP 实例记录（板 1） | `USB\VID_303A&PID_1001\44B176A32C08` → `COM11`；`ContainerId {3F646645-...}` | `USB\VID_303A&PID_1001\44:B1:76:A3:2C:08` → `COM7` + `MI_02`；`ContainerId {D64A54F5-...}` | 本机 PnP 无此记录 |
| 本机 Windows PnP 实例记录（板 2） | `USB\VID_303A&PID_1001\E8F60AA7A1B8` → `COM13`；`ContainerId {8CF7F0F3-...}` | `USB\VID_303A&PID_1001\E8:F6:0A:A7:A1:B8` → `COM12` + `MI_02`；`ContainerId {A0EC1E4E-...}` | 本机 PnP 无此记录 |

> **关键观察**：本机 Windows PnP 记录直接证实了同两块物理板卡在两种 USB 模式下的**双套设备实例、双套 `ContainerId`、双套 COM 口号**（板 1：`COM11` vs `COM7`；板 2：`COM13` vs `COM12`），且均使用相同的 `VID=0x303A, PID=0x1001`！

---

## 2. DTR/RTS 与 1200 bps touch 逐状态源码审计

### 2.1 `esptool-js@0.8.0` 与 `@espressif/esptool-js@0.8.3` 精确比对 [A]

逐文件比对 npm 官方未压缩产物 `esptool-js@0.8.0/lib/*` 与 `@espressif/esptool-js@0.8.3/lib/*`：

| 文件 | `0.8.0` vs `0.8.3` 差异 |
| --- | --- |
| `lib/reset.js` | **逐字节完全一致**（6,420 B） |
| `lib/targets/esp32s3.js` | **逐字节完全一致**（8,013 B） |
| `lib/webserial.js` | `0.8.3` 增加 `dataWaiters` / `readLoopActive` 与流唤醒优化；**`setRTS` / `setDTR` / `setSignals` / `connect` / `changeBaudrate` 逻辑完全一致**（`0.8.0` L498-585 vs `0.8.3` L538-625） |
| `lib/esploader.js` | `0.8.3` 增加 `ESP32FirmwareImage` 导入等少量调整；`constructResetSequence`、`openAndSync`、`after` 逻辑一致；**两个版本均无 1200 bps touch**（全文件唯一含 `1200` 的位置仅为 `CHIP_ERASE_TIMEOUT = 120000`） |

### 2.2 `Transport` 控制线实现与 `SET_LINE_CODING` 行为 [A]

在 `esptool-js@0.8.0`（`lib/webserial.js:61-63, 498-531, 542-554`）与 `@espressif/esptool-js@0.8.3`（`lib/webserial.js:64-66, 538-571, 582-594`）中：

- 初始状态：`this._DTR_state = false`，`this._RTS_state = undefined`。
- `connect(115200)` 调用 `this.device.open({ baudRate: 115200, bufferSize: 65536 })` → 向设备下发 `SET_LINE_CODING` 为 **115200 bps**（从未发送 1200 bps）。
- `setRTS(state)` 实现（含 Windows `usbser.sys` 变通）：
  ```js
  async setRTS(state) {
      await this.device.setSignals({ requestToSend: state });
      this._RTS_state = state;
      await this.setDTR(this._DTR_state); // 补发一次 DTR 以迫使 usbser.sys 推送 SET_CONTROL_LINE_STATE
  }
  ```
- `setDTR(state)` 实现：
  ```js
  async setDTR(state) {
      await this.device.setSignals({ dataTerminalReady: state });
      this._DTR_state = state;
  }
  ```

### 2.3 `reboot_enable` 实际状态核验 [A]

- `arduino-esp32@3.3.12`（`94afccf3`）`cores/esp32/USBCDC.cpp:103-104`：
  ```cpp
  USBCDC::USBCDC(uint8_t itfn)
    : itf(itfn), bit_rate(0), stop_bits(0), parity(0), data_bits(0), dtr(false), rts(false), connected(false), reboot_enable(true), ...
  ```
  构造函数默认将 `reboot_enable` 初始化为 **`true`**。
- 全仓库 `git grep -n -E "enableReboot|reboot_enable" -- CyberTerm/firmware/` 返回 **0 处匹配**。
- 结论：**CyberTerm V1.1–V1.9.5 运行态下 `USBCDC::reboot_enable` 实际为 `true`（开启）** [A]。

### 2.4 `UsbJtagSerialReset` 与 `USBCDC::_onLineState` / `_onLineCoding` 逐状态对比 [A]

因运行态 TinyUSB CDC 同样上报 `VID=0x303A, PID=0x1001`，`esptool-js` 中 `isUsbJtagSerialPort()` 返回 `true`（`esploader.js` L553/L561），故 `constructResetSequence("default_reset")` **必然选择 `UsbJtagSerialReset`**（不走 `ClassicReset`）。

`arduino-esp32@3.3.12` `USBCDC::_onLineState(bool _dtr, bool _rts)`（`USBCDC.cpp:216-261`）状态机规则：
- 若 `dtr == _dtr && rts == _rts` 直接 `return`（去重）。
- 唯一能触发 `usb_persist_restart(RESTART_BOOTLOADER)` 的合法转移路径为：
  `CDC_LINE_IDLE (0)` $\xrightarrow{(DTR=0, RTS=1)}$ `CDC_LINE_1 (1)` $\xrightarrow{(DTR=1, RTS=1)}$ `CDC_LINE_2 (2)` $\xrightarrow{(DTR=1, RTS=0)}$ `CDC_LINE_3 (3)` $\xrightarrow{(DTR=0, RTS=0)}$ **`usb_persist_restart(RESTART_BOOTLOADER)`**。
- 任何偏离该顺序的状态组合都会将 `lineState` 重置为 `CDC_LINE_IDLE (0)`。
- 值得特别指出：`USBCDC.cpp:234-235` 与 `247-248` 保留了**被注释掉的 `//esptool.js` 分支**：
  ```cpp
  // line 234-235 (inside if (!dtr && rts)):
  // } else if(lineState == CDC_LINE_2){//esptool.js
  //     lineState++;
  // line 247-248 (inside else if (dtr && !rts)):
  // } else if(lineState == CDC_LINE_IDLE){//esptool.js
  //     lineState++;
  ```

下表逐条列出 `UsbJtagSerialReset.reset()`（`lib/reset.js:51-65`，`0.8.0` 与 `0.8.3` 相同）实际执行的每一条调用与 `USBCDC::_onLineState` 的逐状态演化（从 `lineState=0` 起算）：

| 步骤 | `reset.js` 调用 | `webserial.js` 实际调用 | 等效 `(DTR, RTS)` | 延时 | `USBCDC::_onLineState` 状态迁移（`USBCDC.cpp:216-261`） |
| --- | --- | --- | --- | --- | --- |
| 0 | `connect(115200)` | `port.open({baudRate:115200})` | 初始未定，`SET_LINE_CODING=115200` | — | `_onLineCoding`: `115200 != 1200`，仅记录 `bit_rate=115200`，不重启 |
| 1 | `setRTS(false)` | `setSignals({rts:false})`；再 `setSignals({dtr:false})` | `(0, 0)` | 0 ms | 进入 `!dtr && !rts`：`lineState(0) != 3` → 保持 `IDLE (0)` |
| 2 | `setDTR(false)` | `setSignals({dtr:false})` | `(0, 0)` | 0 ms | 与当前 `(0,0)` 重复 → L219 直接 `return`，保持 `IDLE (0)` |
| 3 | `sleep(100)` | — | `(0, 0)` | 100 ms | 保持 `IDLE (0)` |
| 4 | `setDTR(true)` | `setSignals({dtr:true})` | **`(1, 0)`** | 0 ms | 进入 `dtr && !rts`：`lineState(0) != CDC_LINE_2(2)` → **重置为 `IDLE (0)`**（L247 `//esptool.js` 分支已注释） |
| 5 | `setRTS(false)` | `setSignals({rts:false})`；再 `setSignals({dtr:true})` | `(1, 0)` | 0 ms | 重复 → `return`，保持 `IDLE (0)` |
| 6 | `sleep(100)` | — | `(1, 0)` | 100 ms | 保持 `IDLE (0)` |
| 7 | `setRTS(true)` | `setSignals({rts:true})`；再 `setSignals({dtr:true})` | **`(1, 1)`** | 0 ms | 进入 `dtr && rts`：`lineState(0) != CDC_LINE_1(1)` → **重置为 `IDLE (0)`**（并置 `connected=true`） |
| 8 | `setDTR(false)` | `setSignals({dtr:false})` | **`(0, 1)`** | 0 ms | 进入 `!dtr && rts`：`lineState == IDLE(0)` → **进入 `CDC_LINE_1 (1)`**（L234 `//esptool.js` 分支已注释） |
| 9 | `setRTS(true)` | `setSignals({rts:true})`；再 `setSignals({dtr:false})` | `(0, 1)` | 0 ms | 重复 → `return`，保持 `CDC_LINE_1 (1)` |
| 10 | `sleep(100)` | — | `(0, 1)` | 100 ms | 保持 `CDC_LINE_1 (1)` |
| 11 | `setRTS(false)` | `setSignals({rts:false})`；再 `setSignals({dtr:false})` | **`(0, 0)`** | 0 ms | 进入 `!dtr && !rts`：`lineState(1) != CDC_LINE_3(3)` → **重置为 `IDLE (0)`，不触发重启** |
| 12 | `setDTR(false)` | `setSignals({dtr:false})` | `(0, 0)` | 0 ms | 重复 → `return`，保持 `IDLE (0)` |

**对第一轮结论的审查结论：明确确认（并补充细节）[A]**。
- `UsbJtagSerialReset` 产生的有效 `(DTR, RTS)` 序列为 `(0,0) → (1,0) → (1,1) → (0,1) → (0,0)`；
- `USBCDC::_onLineState` 唯一接受的序列为 `(0,0) → (0,1) → (1,1) → (1,0) → (0,0)`；
- 二者确为**精确逆序**，且 `USBCDC.cpp:234-235, 247-248` 被注释掉的 `//esptool.js` 分支直接印证了当年曾为该逆序写过适配但已被上游注释关闭。
- **补充细化**：
  1. `ClassicReset`（`lib/reset.js:24-35`）发出 `(0,1) → 100ms → (1,0) → delay → (0,0)`，因跳过了 `(1,1)` 也不满足 `USBCDC::_onLineState`（且因 PID=`0x1001` 根本不会被选中）[A]。
  2. 对 `V0.5 / V1.0`（`HWCDC` 固件），设备连接的是硬件 USB-Serial/JTAG，`UsbJtagSerialReset` 是硬件原生支持的，但对 `V1.1–V1.9.5`（`USBCDC` 固件）必然失效 [A]。
  3. 实际 Windows `usbser.sys` 在 `Web Serial` `port.open()` 阶段是否会附带初始 `SET_CONTROL_LINE_STATE` 包以及 1200 bps `SET_LINE_CODING` 是否在 `open({baudRate:1200})` 立即生效，标记为 **[D] 尚待实机/USBPcap 实验证实**。

### 2.5 `USBCDC::_onLineCoding` 与 1200 bps touch [A]

`arduino-esp32@3.3.12` `USBCDC.cpp:283-299`：
```cpp
void USBCDC::_onLineCoding(uint32_t _bit_rate, uint8_t _stop_bits, uint8_t _parity, uint8_t _data_bits) {
  if (bit_rate != _bit_rate || data_bits != _data_bits || stop_bits != _stop_bits || parity != _parity) {
    // ArduinoIDE sends LineCoding with 1200bps baud to reset the device
    if (reboot_enable && _bit_rate == 1200) {
      usb_persist_restart(RESTART_BOOTLOADER);
    } else {
      bit_rate = _bit_rate;
      ...
```
- 只要主机下发 `SET_LINE_CODING` 且 `bit_rate == 1200`（且 `bit_rate` 当前不是 `1200`；正常初始为 `0` 或 `115200`），且 `reboot_enable == true`，`USBCDC` **无需接收任何串口数据字节**，直接调用 `usb_persist_restart(RESTART_BOOTLOADER)` [A]。
- 桌面脚本 `CyberTerm/tools/direct-flash.ps1:21-22` 正是利用 `serial.Serial(port, 1200); s.close()` 触发此路径 [A]。
- 对比安全优势：1200 bps touch 仅通过 USB CDC 控制端点（EP0 `SET_LINE_CODING`）传输，**零字节进入 `Console.cpp` 数据流**，即使设备处于 SSH、PIN 锁屏、Local Shell、`ed` 或 Local TTY，也绝不会向应用或远端主机注入任何垃圾字符 [A]（具体多状态实测行为仍列入阶段 B 验证 [D]）。

---

## 3. ESP32-S3 复位路径与硬件寄存器机制

### 3.1 六种复位/进入路径逐一解析

1. **USB-Serial/JTAG reset（硬件控制器内建复位）** [A][B]
   - 仅当内部 USB PHY 连接至 **硬件 USB-Serial/JTAG 控制器**（即 `HWCDC` 固件如 V0.5/V1.0，或已处于 ROM 下载态）时有效。
   - 主机通过 CDC `SET_CONTROL_LINE_STATE` 发送 `UsbJtagSerialReset` 序列：`(0,0) → (1,0) → (1,1) → (0,1) → (0,0)`。硬件 USB-Serial/JTAG 内部状态机锁存下载启动请求并触发芯片复位进入 Joint Download Boot（`esptool@5.3.1/esptool/reset.py:143-163`，Espressif ESP32-S3 官方文档）。
   - **对 TinyUSB CDC 运行态完全无效**（因为此时 USB PHY 归 USB-OTG 接管，硬件 USB-Serial/JTAG 未连接至 D+/D-）。

2. **USB CDC 1200 bps touch（TinyUSB 软切硬件复位）** [A]
   - 调用链（`arduino-esp32@3.3.12` `94afccf3`）：
     `tud_cdc_line_coding_cb()` (`USBCDC.cpp:66`) → `USBCDC::_onLineCoding(1200, ...)` (`USBCDC.cpp:286`) → `usb_persist_restart(RESTART_BOOTLOADER)` (`esp32-hal-tinyusb.c:697-708`)。
   - **必须先明确一个关键源码事实**：在 `esp32-hal-tinyusb.c:570` 与 `:777` 中，`static bool usb_persist_enabled = false;` 且置 `true` 的代码已被注释（`//usb_persist_enabled = true;`）。因此 `usb_persist_enabled` 实际恒为 **`false`**。
   - 实际执行顺序（`esp32-hal-tinyusb.c:590-708`）：
     1. **`usb_switch_to_cdc_jtag()`**（L590-655）：关闭 USB-OTG（`deinit_usb_hal()`、`periph_ll_reset(PERIPH_USB_MODULE)`、`periph_ll_disable_clk_set_rst(PERIPH_USB_MODULE)`）；清除 `RTC_CNTL_USB_CONF_REG` (`0x60008120`) 的 `SW_HW_USB_PHY_SEL`、`SW_USB_PHY_SEL`、`USB_PAD_ENABLE`；清除 `USB_SERIAL_JTAG_CONF0_REG` (`0x60038018`) 的 `PHY_SEL` 与 `USB_PAD_ENABLE`；将 GPIO19/20 (D-/D+) 开漏拉低强制主机 USB 断开重枚举（BUS_RESET）；挂载 `USB_SERIAL_JTAG_INTR_BUS_RESET` 中断并置位 `USB_SERIAL_JTAG_USB_PAD_ENABLE`；等待主机 `BUS_RESET`（最多 1000 ms）。
     2. **`esp_restart()`** 调用已注册的关机回调 `usb_persist_shutdown_handler()`（L658-694）：因 `usb_persist_enabled == false`，**不写 `USBDC_PERSIST_ENA`**；直接执行 `REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT)`（`0x6000812C` 写入 `0x1`）。
     3. 芯片执行数字系统软件复位；由于 RTC 域在软件复位期间保持不掉电，`RTC_CNTL_OPTION1_REG[0]=1` 被保留。

3. **ROM 下载模式进入与 USB 形态区分** [A][B]
   - ESP32-S3 ROM 启动时检查两类条件决定是否进入 **Joint Download Boot**：
     - 硬件绑带引脚：`GPIO0 == LOW` 且 `GPIO46 == LOW`（锁存在 `GPIO_STRAP_REG 0x60004038`，`GPIO_STRAP_SPI_BOOT_MASK = BIT(3)` 为 `0` 表示下载模式）[A][B]。
     - RTC 强制下载标志：`RTC_CNTL_OPTION1_REG (0x6000812C)` bit 0 (`RTC_CNTL_FORCE_DOWNLOAD_BOOT`) 为 `1` [A][B]。
   - 在本项目的两种常见进入方式（1200 bps touch 经 `usb_switch_to_cdc_jtag()`，以及手工按 BOOT+RESET）下，ROM 下载模式均通过 **硬件 USB-Serial/JTAG**（`VID=0x303A, PID=0x1001`，`UARTDEV_BUF_NO = 3`）暴露；仅当芯片以 USB-OTG ROM 模式进入时才会枚举为 `VID=0x303A, PID=0x0009`（`UARTDEV_BUF_NO = 4`）[A][B]。

4. **Hard Reset（RTS 硬复位）** [A][B]
   - `esptool@5.3.1` (`targets/esp32s3.py:346-369` & `reset.py:166-204`) 的完整流程：
     1. 先写 `RTC_CNTL_OPTION1_REG (0x6000812C)` 掩码 `0x1` 为 `0`（清除 `FORCE_DOWNLOAD_BOOT`，专治 `arduino-esp32#6762`）；
     2. 若为 USB-OTG（`PID=0x0009`）且 `GPIO_STRAP_REG` bit 3 为 0 且 `FORCE_DOWNLOAD_BOOT` 为 0，转走 `watchdog_reset()`；
     3. 否则执行 `HardReset`：置 `DTR=false`，置 `RTS=true`（延时 100 ms / USB 200 ms），置 `RTS=false`。
   - **关键差异**：
     - 硬件 USB-Serial/JTAG 收到 `RTS=true` 后直接触发芯片复位并立即断开 USB；`esptool@5.3.1` 在 `ResetStrategy.__call__`（`reset.py:45-64`）中捕获 `OSError`，而 `esptool-js@0.8.0`/`0.8.3` 的 `HardReset` 既**未清除 `RTC_CNTL_OPTION1_REG`**，也**未捕获 `setRTS(true)` 引发的瞬时 `NetworkError`** [A]。

5. **Watchdog Reset（RTC WDT 整片复位）** [A][B]
   - `esptool@5.3.1` (`esptool/targets/esp32s3.py:335-344`) 逐行操作序列：
     1. `write_reg(0x600080B0, 0x50D83AA1)` — 解锁 `RTC_CNTL_WDTWPROTECT_REG`；
     2. `write_reg(0x6000809C, 2000)` — 设置 `RTC_CNTL_WDTCONFIG1_REG`（Stage 0 超时计数值 `2000` 个 RTC 慢时钟周期）；
     3. `write_reg(0x60008098, (1 << 31) | (5 << 28) | (1 << 8) | 2)`（即 `0xD0000102`）— 配置 `RTC_CNTL_WDTCONFIG0_REG`；
     4. `write_reg(0x600080B0, 0)` — 重新加锁写保护；
     5. 等待 `500 ms` 生效。
   - **位域逐位核对（对照 `esp-idf@v5.4.1` `rtc_cntl_reg.h:1988-2067` 与 `rwdt_ll.h:26-52, 240-260`）[A]**：
     - `bit 31` (`1 << 31`): `RTC_CNTL_WDT_EN` — 使能 RTC WDT。
     - `bits [30:28]` (`5 << 28`): `RTC_CNTL_WDT_STG0` — Stage 0 动作选择。**透明标注**：ESP-IDF `rwdt_ll.h:31-35` 与 `wdt_types.h:35-41` 公开枚举为 `0=OFF, 1=INT, 2=RESET_CPU, 3=RESET_SYSTEM, 4=RESET_RTC`，而 `esptool@5.3.1` (`esp32s3.py:341`) 及 `esptool-js` (`ESP32P4ROM`/`ESP32S31ROM`) 均写 `5 << 28`；二者差异在源码中客观存在，其在目标双板芯片上的实际表现归为 **[D] 待实机验证**。
     - `bit 8` (`1 << 8`): `RTC_CNTL_WDT_CHIP_RESET_EN` — 使能 **WDT 整片复位**（`rwdt_ll.h:240-245` 注释明确说明：*“A chip reset also resets the analog portion of the chip”*）。
     - `bits [7:0]` (`2`): `RTC_CNTL_WDT_CHIP_RESET_WIDTH` — 整片复位脉冲宽度（单位 `RTC_SLOW_CLK` 周期）。

6. **`FORCE_DOWNLOAD_BOOT` 清除与启动绑带重新采样** [A][B][C]
   - **`FORCE_DOWNLOAD_BOOT` 持久性**：`RTC_CNTL_OPTION1_REG` (`0x6000812C`) 位于 RTC 域，普通数字系统复位/软复位/USB-Serial/JTAG 复位不会将其清零。若经 1200 bps touch 进入 ROM，必须在退出前显式将其 bit 0 清零，否则复位后再次进入 ROM 下载模式（`esptool@5.3.1/targets/esp32s3.py:346-355`，`arduino-esp32#6762`）[A][B]。
   - **启动绑带 `GPIO_STRAP_REG` (`0x60004038`) 重新采样**：
     - `GPIO0`（`BIT(3)`）和 `GPIO46` 仅在 **Power-On Reset / `CHIP_PU` / 整片芯片复位（如带 `WDT_CHIP_RESET_EN` 的 RTC WDT 芯片复位）** 时重新采样 [B]。
     - 若用户是手工按 `BOOT` + 复位进入 ROM 后松开 `BOOT`，数字软复位不会重新采样 `GPIO_STRAP_REG`；需确认硬件 USB-Serial/JTAG RTS 复位与 RTC WDT `CHIP_RESET_EN` 复位在目标双板上是否均能重新采样 `GPIO_STRAP_REG` 并可靠退出下载模式（列入阶段 B 实测 [D]）。

### 3.2 四类看门狗与控制器复位的严格区分 [A][B]

| 机制 | 所在电源/时钟域 | 控制寄存器（ESP32-S3） | 作用范围 | 与 Web 烧录的关系 |
| --- | --- | --- | --- | --- |
| **RTC WDT (`RWDT`)** | RTC 域（软件复位后保留） | `0x60008098` (`WDTCONFIG0`)、`0x6000809C` (`WDTCONFIG1`)、`0x600080B0` (`WDTWPROTECT`, key `0x50D83AA1`) | 可配中断/CPU/系统/RTC/整片复位（`CHIP_RESET_EN`） | USB-Serial/JTAG 进入 ROM 时可能未被复位，需连接后清零 `WDTCONFIG0` 禁用（`esptool` `disable_watchdogs`）；也可主动配置用于退出 ROM [A] |
| **Super Watchdog (`SWD`)** | RTC 域 | `0x600080B4` (`SWD_CONF`)、`0x600080B8` (`SWD_WPROTECT`, key `0x8F1D312A`) | 超时强制芯片复位 | USB-Serial/JTAG 进入 ROM 时需置 `SWD_AUTO_FEED_EN (BIT(31))` 防止烧写中途误复位（`esptool` `disable_watchdogs`）[A] |
| **主系统看门狗 (`MWDT0/1`)** | 数字域（Timer Group 0/1） | `TIMG0` / `TIMG1` WDT 寄存器 | FreeRTOS 任务/中断看门狗，复位 CPU 或数字系统 | 运行态应用由 ESP-IDF 管理；ROM 下载态不运行应用任务，非本问题主因 [A][B] |
| **USB 控制器/PHY 复位** | 数字外设 + RTC USB PHY 路由 | `0x60008120` (`RTC_CNTL_USB_CONF_REG`)、`0x60038018` (`USB_SERIAL_JTAG_CONF0_REG`)、`PERIPH_USB_MODULE` | **仅复位 USB 外设与 D+/D- PHY 归属，不复位 CPU 或清除 `OPTION1`** | 用于 TinyUSB ⇄ USB-Serial/JTAG 切换与触发主机 `BUS_RESET` 重枚举（`esp32-hal-tinyusb.c:590-655, 923-935`）[A] |

### 3.3 官方寄存器速查表（全部核对自 ESP-IDF `v5.4.1` 头文件与 `esptool@5.3.1`）[A]

| 寄存器名 | 绝对地址 | 基址 + 偏移 | 关键位 / 写入值 | 来源文件与行号 |
| --- | --- | --- | --- | --- |
| `GPIO_STRAP_REG` | `0x60004038` | `0x60004000 + 0x38` | `BIT(3)` = `GPIO_STRAP_SPI_BOOT_MASK`（GPIO0） | `reg_base.h:9`, `gpio_reg.h:157`, `esp32s3.py:93-94` |
| `EFUSE_RD_MAC_SPI_SYS_0` (`MAC_EFUSE_REG`) | `0x60007044` | `0x60007000 + 0x44` | 6 字节出厂 Base MAC | `reg_base.h:13`, `esp32s3.py:47`, `targets/esp32s3.js:9` |
| `RTC_CNTL_WDTCONFIG0_REG` | `0x60008098` | `0x60008000 + 0x98` | `BIT(31)` `WDT_EN`; `[30:28]` `WDT_STG0`; `BIT(8)` `WDT_CHIP_RESET_EN`; `[7:0]` `CHIP_RESET_WIDTH` | `reg_base.h:14`, `rtc_cntl_reg.h:1988-2067` |
| `RTC_CNTL_WDTCONFIG1_REG` | `0x6000809C` | `0x60008000 + 0x9C` | `[31:0]` `WDT_STG0_HOLD`（`esptool` 写 `2000`） | `rtc_cntl_reg.h:2069-2075`, `esp32s3.py:338` |
| `RTC_CNTL_WDTWPROTECT_REG` | `0x600080B0` | `0x60008000 + 0xB0` | 解锁密钥 `0x50D83AA1`，加锁写 `0` | `rtc_cntl_reg.h:2109-2110`, `rwdt_ll.h:27` |
| `RTC_CNTL_SWD_CONF_REG` | `0x600080B4` | `0x60008000 + 0xB4` | `BIT(31)` `SWD_AUTO_FEED_EN`; `BIT(30)` `SWD_DISABLE` | `rtc_cntl_reg.h:2117-2129` |
| `RTC_CNTL_SWD_WPROTECT_REG` | `0x600080B8` | `0x60008000 + 0xB8` | 解锁密钥 `0x8F1D312A`，加锁写 `0` | `rtc_cntl_reg.h:17, 2167` |
| `RTC_CNTL_USB_CONF_REG` | `0x60008120` | `0x60008000 + 0x120` | `BIT(20)` `SW_HW_USB_PHY_SEL`; `BIT(19)` `SW_USB_PHY_SEL`; `USB_PAD_ENABLE` | `rtc_cntl_reg.h:3071-3081`, `esp32-hal-tinyusb.c:603` |
| `RTC_CNTL_OPTION1_REG` | `0x6000812C` | `0x60008000 + 0x12C` | `BIT(0)` `RTC_CNTL_FORCE_DOWNLOAD_BOOT` | `rtc_cntl_reg.h:3209-3214`, `esp32s3.py:96-97` |
| `USB_SERIAL_JTAG_CONF0_REG` | `0x60038018` | `0x60038000 + 0x18` | `BIT(14)` `USB_PAD_ENABLE`; `BIT(0)` `PHY_SEL` | `reg_base.h:49`, `usb_serial_jtag_reg.h:353, 370, 442` |
| `UARTDEV_BUF_NO`（ROM DRAM） | `0x3FCEF14C` | ROM 内部变量 | `3` = USB-Serial/JTAG；`4` = USB-OTG（`esptool-js` 沿用） | `targets/esp32s3.js:27-28` |

---

## 4. 重枚举与同设备身份识别设计

### 4.1 正常应用与 ROM 模式下 USB 序列号变化的根因 [A][B]

- **共同硬件源**：二者均读取同一块 ESP32-S3 的 6 字节出厂 eFuse Base MAC（`0x60007044`，`esp_efuse_mac_get_default()`），也是 CyberTerm 固件 `CT::Identity` 派生 `Node ID`（`SHA256("CyberTerm:NodeID:v1\x01" || mac6)[0..7]`，见 `Identity.cpp:36-41`）的同一源头 [A]。
- **格式分歧原因**：
  - **TinyUSB CDC（正常应用 V1.1–V1.9.5）**：`arduino-esp32@3.3.12` `cores/esp32/USB.cpp:39, 155-162` 将 `USB_SERIAL` 默认设为 `"__MAC__"`，并在 `ESPUSB::begin()` 中以 `%02X%02X%02X%02X%02X%02X` 格式化为 **12 位无冒号字符串**（如 `44B176A32C08`）[A]。
  - **硬件 USB-Serial/JTAG（ROM 下载态 / HWCDC）**：ESP32-S3 芯片 ROM / 硬件 USB-Serial/JTAG 控制器将出厂 Base MAC 格式化为 **17 位带冒号字符串**（如 `44:B1:76:A3:2C:08`，并额外暴露 `MI_02` JTAG 接口）[B] + 本机 Windows PnP 实测。
- **直接后果**：
  - Windows PnP 以 `(VID, PID, SerialNumber)` 构造不同的设备实例 ID、`ContainerId` 和 COM 口号（本机已观察到 `COM11`↔`COM7`、`COM13`↔`COM12`）。
  - Web Serial `SerialPort.getInfo()` 规范仅暴露 `{ usbVendorId, usbProductId }`，**不暴露 USB 序列号、COM 口名或 `ContainerId`** [B]。
  - Chromium Web Serial 持久化授权按 USB 设备实例/序列号记录 [C]：首次访问网站时，仅授权了运行态端口（无冒号），切入 ROM 态（带冒号）后浏览器大概率将其视为**未授权的新设备**（是否必然弹窗一次待阶段 B 在 Chrome/Edge 实测验证 [D]）。

### 4.2 可验证的同设备身份关联方案（以规范化 6 字节 eFuse MAC 为锚点）

定义统一规范化设备身份 `CanonicalMac`（小写 12 位十六进制，去除冒号，如 `44b176a32c08`），并与 `Node ID`（`CT-XXXXXXXXXXXXXXXX`）建立确定性双射：

1. **连接前/连接态身份锚定**：
   - **现状（旧固件 V0.5–V1.9.5，无管理协议）**：Web Serial 仅能持有用户选中的精确 `SerialPort` 对象引用 `appPort`（OS 底层句柄绑定单个 COM 口，不会串到另一块板）[B]；若需在进入 ROM 前获知序列号，纯 Web Serial 无法提供（阶段 B 将实测 WebUSB 只读 `serialNumber` 是否可用作辅助参考，但不得因 WebUSB 不可用而伪造绑定）[C][D]。
   - **目标态（含 C5 最小固件只读管理协议，独立评审）**：连接 `appPort` 后先通过带外只读查询获取 `{ product, board, version, buildHash, nodeId / macHash }`，在触发复位前即锁定 `expectedCanonicalMac` 与 `expectedBoard`。
2. **进入 ROM 后的强身份核验**：
   - 在 `appPort` 上触发 1200 bps touch 时，同步记录 `appPort` 发生 `disconnect` 的精确时刻与当前 `getPorts()` 快照差集。
   - **单一候选门禁**：只有当“恰好 1 个此前不存在的 `303A:1001` ROM 端口出现”且已获授权，或用户通过提示选定了 ROM 端口时，才进入只读 ROM 同步。
   - 连接 ROM 后立即通过 `readMac()` 读取 `0x60007044` 6 字节 eFuse Base MAC（`romCanonicalMac`）：
     - 若此前已拿到 `expectedCanonicalMac`（如经 C5 协议或同一设备先前读取），要求 **`romCanonicalMac === expectedCanonicalMac`**，不等立即拒绝写入！
     - 同时只读核验芯片 ID=9、非 SDM、非 Flash 加密、Flash 容量与 `0x8000` 分区表摘要及板型匹配证据。
3. **退出 ROM 重连回运行态的强身份闭环**：
   - 清除 `RTC_CNTL_OPTION1_REG[0]` 并复位后，等待**原 `appPort` 同一对象引用**触发 `connect`（或新枚举端口经 C5 只读查询返回 `appCanonicalMac === romCanonicalMac` 且 `version + buildHash` 匹配目标镜像）。
   - 若仅有 `appPort` 恢复连接而无 C5 版本与 MAC 响应（旧固件），诚实降级为“写入已校验，实际运行版本未确认”，绝不宣称完整成功。

### 4.3 异常与边界场景分析（全部遵循 Fail-Closed 原则）

| 场景 | 风险点 | 处理策略（绝不误写、绝不误报成功） |
| --- | --- | --- |
| **两块同型/异型 ESP32-S3 同时连接**（如 `COM11` + `COM13`） | 二者 `getInfo()` 均为 `303A:1001`，Web Serial 无法仅凭 `VID:PID` 区分 | 1. 只在用户选中的 `appPort` 上发 1200 bps touch，另一块板保持在线不掉线；<br>2. 进入 ROM 时用 `getPorts()` 差集剔除原本就在线的端口；若同时出现 `>=2` 个新 ROM 端口或已有另一块板在 ROM 态，**拒绝自动选择**，要求断开多余板卡或明确确认；<br>3. 写入前核对 `readMac()` 与分区表/板型，不匹配立即中止。 |
| **操作中途拔插换板** | 旧授权/确认绑定到了板 A，实际接入的是板 B | `disconnect` 事件在非预期重枚举窗口内立即清空会话并使确认失效；在预期重枚举窗口内，以 `romCanonicalMac`（以及运行态 C5 `nodeId`）与会话初始锚点比对，不一致则硬拒绝。 |
| **首次访问 vs 再次访问权限变化** | 首次访问切入 ROM 时因串行号加冒号，Chrome/Edge 可能不自动放行 ROM 端口 | 阶段 B 实测确认是否必然触发二次权限弹窗；若是浏览器原生安全限制（非代码缺陷），按计划 §1/§11 形成证据报告并提交维护者决策（选项包括：在 C5 中评估统一 TinyUSB 串行号格式，或接受首次单次额外授权）。 |
| **重枚举超时 / 重连失败** | 芯片卡在 ROM、USB 线瞬断、或重启后未出现预期端口 | 严禁无限等待或静默忽略；在有界超时内释放 reader/writer/port 锁，区分“写入前未进 ROM（设备无损）”与“写入校验后未确认重连（给出明确恢复/观察指引）”。 |

---

## 5. 全量结论分级表（A / B / C / D）

> 分级定义：**[A] 源码已经证实** · **[B] 官方文档已经证实** · **[C] 静态分析推断** · **[D] 尚待实机实验**

| 编号 | 结论摘要 | 级别 | 精确文件、版本与代码证据 |
| --- | --- | --- | --- |
| F01 | CyberTerm V1.1–V1.9.5 实际以 `arduino-esp32@3.3.12`（`94afccf3`）、`USBMode=default`（`ARDUINO_USB_MODE=0`）、`CDCOnBoot=cdc`（`ARDUINO_USB_CDC_ON_BOOT=1`）编译，运行 TinyUSB CDC；V0.5/V1.0 为 `HWCDC` | **A** | `waveshareteam/ESP32-S3-RLCD-4.2@f7ba4c49` `.github/product.json`；`rlcd.ps1:122-124`；`arduino-esp32@3.3.12` `boards.txt:1284-1291`、`platform.txt:80`、`main.cpp:99-111`；`build/CyberTerm-V{0.5,1.0,1.1,1.9.5}.bin` 实测字符串 |
| F02 | 正常运行态 TinyUSB CDC 的 `VID:PID` 仍为 `0x303A:0x1001`、产品名 `ESP32S3_DEV`、接口名 `TinyUSB CDC`、序列号为 12 位无冒号 Base MAC | **A** | `arduino-esp32@3.3.12` `variants/esp32s3/pins_arduino.h:7-8`（覆盖 `USB.cpp:30` 默认 `0x0002`）；`USB.cpp:20, 34-40, 124-126, 155-162`；`USBCDC.cpp:29-35`；且与本机 Windows PnP 只读采集完全吻合 |
| F03 | 硬件 USB-Serial/JTAG（ROM/HWCDC）使用 `0x303A:0x1001`、描述 `USB JTAG/serial debug unit`、序列号为 17 位带冒号 Base MAC，并额外带 `MI_02` JTAG 接口 | **B**（并有本机 PnP 实测佐证） | Espressif ESP32-S3 官方文档（USB Serial/JTAG MAC 序列号说明）；本机 Windows PnP 记录 `COM7`/`COM12` 与 `MI_02` |
| F04 | CyberTerm 固件未禁用 `USBCDC::reboot_enable`，其默认值为 `true` | **A** | `arduino-esp32@3.3.12` `USBCDC.cpp:104`；全仓库 `CyberTerm/firmware/` `git grep` 零处调用 `enableReboot` |
| F05 | `esptool-js@0.8.0` 与 `@espressif/esptool-js@0.8.3` 的 `reset.js`、`targets/esp32s3.js` 逐字节一致，均无 1200 bps touch | **A** | npm 官方包 `esptool-js@0.8.0` 与 `@espressif/esptool-js@0.8.3` 源码逐字节比对 |
| F06 | `esptool-js` 对 `0x303A:0x1001` 选走 `UsbJtagSerialReset`，发出 `(0,0)→(1,0)→(1,1)→(0,1)→(0,0)`，与 `USBCDC::_onLineState` 要求的 `(0,0)→(0,1)→(1,1)→(1,0)→(0,0)` **精确逆序**，故 TinyUSB 不重启且 SLIP SYNC 字节被送入 `Console.cpp` | **A** | `esptool-js@0.8.0` & `0.8.3` `lib/reset.js:51-65`、`lib/webserial.js:498-531`、`lib/esploader.js:553/561`；`arduino-esp32@3.3.12` `USBCDC.cpp:216-261`（含 L234/L247 已注释的 `//esptool.js` 分支） |
| F07 | `USBCDC::_onLineCoding` 收到 `1200 bps` 即执行 `usb_persist_restart(RESTART_BOOTLOADER)`，零数据字节进入应用流；桌面 `direct-flash.ps1` 正是使用此路径 | **A** | `arduino-esp32@3.3.12` `USBCDC.cpp:283-299`；`CyberTerm/tools/direct-flash.ps1:18-30` |
| F08 | `arduino-esp32@3.3.12` 中 `usb_persist_enabled` 为 `false`，`usb_persist_restart(RESTART_BOOTLOADER)` 先调 `usb_switch_to_cdc_jtag()` 切回硬件 USB-Serial/JTAG 并拉低 D+/D- 强制总线复位，再置 `RTC_CNTL_OPTION1_REG[0]=1` 并 `esp_restart()` | **A** | `arduino-esp32@3.3.12` `esp32-hal-tinyusb.c:570, 590-708, 777` |
| F09 | `esptool-js@0.8.0` & `0.8.3` 的 `ESP32S3ROM` 相比桌面 `esptool@5.3.1` 缺失 `disable_watchdogs()`、`RTC_CNTL_OPTION1_REG` 清零、`watchdog_reset()` 及 `HardReset` 瞬断容错 | **A** | `esptool@5.3.1` `esptool/targets/esp32s3.py:310-369`、`esptool/reset.py:45-64` vs `esptool-js@0.8.0` & `0.8.3` `lib/targets/esp32s3.js`、`lib/reset.js`、`lib/esploader.js` |
| F10 | `website/js/flasher.js` 传入 `baudrate: 460800 != romBaudrate: 115200`，导致 Web Serial 在 stub 启动后无意义地关闭并重开原生 USB 串口 | **A** | `website/js/flasher.js:659-660`；`esptool-js@0.8.0` `lib/webserial.js:567-585`、`lib/esploader.js:1580` |
| F11 | 现有固件 V0.5–V1.9.5 无跨页面/锁屏/SSH 安全隔离的只读版本与身份查询通道 | **A** | `CyberTerm/firmware/CyberTerm/Console.cpp:191-276`、`SerialKeys.h`、`src/services/PcFeedback.h`、`src/modules/Builtins.cpp:95-115` |
| F12 | Web Serial `SerialPort.getInfo()` 仅提供 `usbVendorId`/`usbProductId`，不提供 USB 序列号或端口名 | **B** | W3C/WICG Web Serial API 规范（`SerialPortInfo`） |
| F13 | 用户此前真实网站测试中“烧写过程中出现断开提示、手工电源操作后启动 V0.5”可能与缺失 `disable_watchdogs()`、`changeBaudrate` 关口重开、`HardReset` 瞬断抛错或未清 `RTC_CNTL_OPTION1_REG` 相关 | **C** | 基于 F09/F10 的静态推理；用户历史操作无抓包，不得推定唯一原因 |
| F14 | 首次访问网站时，从无冒号 TinyUSB 切至带冒号 ROM USB-Serial/JTAG 会被 Chromium 视为未授权新设备，可能需要二次 `requestPort()`；复位回运行态时原端口可自动重连 | **C**（待实测转实证） | 基于本机 Windows PnP 双 `ContainerId` + 双序列号观察与 Chromium 授权模型静态推断 |
| F15 | Windows 下 `usbser.sys` 对 `open({baudRate:1200})`、4 步 TinyUSB DTR/RTS 及 WebUSB `claimInterface(MI_00)` 的真实 USB 控制请求时序与行为 | **D** | 需在阶段 B 通过 Chrome/Edge 与可选 USBPcap 实测 |
| F16 | `RTC_CNTL_OPTION1_REG[0]` 清零后 `HardReset` 与 `RTC WDT` (`0xD0000102` / `STG0=5` vs `4`) 在黑白板与三色板上的实际退出 ROM 与绑带重采样表现 | **D** | 需在阶段 B 双板实测验证 |
| F17 | 黑白板（`44B176A32C08`）与第二块板（`E8F60AA7A1B8`）各自的 Flash 容量、分区表摘要、应用描述头与双板识别判据 | **D** | 需在阶段 B 只读 ROM 检查实测 |
| F18 | 多初始状态（首页/TTY/Shell/SSH/锁屏/待机/已在 ROM）下 1200 bps touch 是否零输入污染，以及双板各 30 次无写入循环成功率与分阶段耗时 | **D** | 需在阶段 B 按受控顺序实测 |

---

## 6. 最小化、风险可控的阶段 B 实验方案（待维护者审查与授权）

> **核心原则**：先“零状态改变”，再“单块已知黑白板单变量可逆操作”，最后才扩展至第二块板与循环测试。**全阶段 B 严禁任何 Flash 写入、擦除或 eFuse 操作**。执行每一步前先确认设备当前无未保存远端会话，且确认手工恢复路径有效（按住 `BOOT` 键 + 按复位/重新上电进入 ROM；松开 `BOOT` 断电重启恢复运行态）。

### 6.1 操作风险分层总览

| 层级 | 操作性质 | 是否改变芯片/会话状态 | 副作用 | 恢复方法 |
| --- | --- | --- | --- | --- |
| **Tier 0：纯只读枚举** | 仅调用 `getPorts()`、`requestPort()`、`getInfo()`、WebUSB `requestDevice()` 读取描述符（**不调 `port.open()`**） | **否（纯只读）** | 无任何芯片/串口/会话副作用 | 无需恢复 |
| **Tier 1：已处于 ROM 态的只读体检** | 在设备已处于 ROM 态时 `open(115200)`、`no_reset` SYNC、读寄存器（MAC、`UARTDEV_BUF_NO`、`GPIO_STRAP`、`OPTION1`）、按需禁 WDT、上传 RAM stub、读 Flash ID/`0x8000`/`0x10000` | **是（改变 RAM 与 WDT 寄存器，不改 Flash/NVS/eFuse）** | stub 驻留片内 RAM；`disable_watchdogs()` 临时关闭 RTC WDT 并开启 SWD 自动喂狗 | 复位或断电重启即完全清除 RAM 与易失寄存器 |
| **Tier 2：单变量复位与重枚举** | 执行 1200 bps touch / 4 步 DTR-RTS 进 ROM；以及清 `RTC_CNTL_OPTION1_REG[0]` 后执行 RTS Hard Reset 或 RTC WDT Reset | **是（重启芯片，中断当前会话；不改 Flash/NVS/eFuse）** | 当前运行态会话断开；设备在 TinyUSB CDC 与 USB-Serial/JTAG 之间重枚举 | 若未自动退出 ROM：按复位/重新上电；若未进 ROM：按手工 BOOT+RESET |
| **Tier 3：多状态与双板稳定性验证** | 仅在 Tier 0–2 全部通过后执行：多初始状态零污染验证、双板同时连接防串板验证、T13 无写入循环 | **同 Tier 1 + Tier 2（零 Flash 写入）** | 反复重启测试板，不消耗 Flash 擦写寿命 | 任一轮失败立即中止循环并记录日志，按需上电复位恢复 |

### 6.2 最小化分步实验步骤（单变量递增）

| 步骤 | 风险层 | 目标设备 | 单一变量与操作 | 预期观测证据（解决的问题） | 异常中止与恢复 |
| --- | --- | --- | --- | --- | --- |
| **B-01** | Tier 0（纯只读） | 单板（仅接黑白板，先拔除或隔离第二块板） | 在 Chrome 与 Edge 打开本地 `http://localhost:<port>/diag/`，仅执行 `requestPort()`、`getPorts()` 与 WebUSB `requestDevice()`（**不打开串口**） | 记录 `getInfo()` 字段与 WebUSB 是否读出 `serialNumber`（验证 F12/F15）；验证零外网请求 | 无副作用，直接关闭标签页即可 |
| **B-02** | Tier 1（仅改易失态） | 黑白板（若已处于 ROM 态，否则先留待 B-03 后执行） | `no_reset` 连接（固定 `115200`）→ 读 MAC、Chip Rev、Security Info、`UARTDEV_BUF_NO`、`GPIO_STRAP`、`RTC_CNTL_OPTION1` → 禁 WDT → 跑 stub → 读 Flash 容量、`0x8000`（3072 B）与 `0x10000`（288 B） | 验证 F10/F17：确认 `115200` 免重开稳定、读取精确 MAC 与黑白板分区表 SHA-256 | 释放端口；必要时重新上电 |
| **B-03** | Tier 2（单次复位） | 黑白板（从首页运行态开始） | **单变量 1：1200 bps touch**（可选同步 USBPcap 仅抓测试设备）：`open({baudRate:1200})` + 保持 120 ms + `close()`（零数据字节） | 验证 F07/F08/F14/F15：记录断连与重枚举毫秒耗时、Windows 新 COM 口、Chrome/Edge `getPorts()` 是否自动获权（**核心权限实证**） | 若未进 ROM，保持原状无需恢复；若卡在 ROM，执行 B-05 或重新上电 |
| **B-04** | Tier 2（单次复位） | 黑白板（首页运行态） | **单变量 2 对照**：分别测试（a）标准 `UsbJtagSerialReset` 与（b）TinyUSB 4 步 DTR/RTS `(0,1)→(1,1)→(1,0)→(0,0)`（均零数据字节） | 实机实证 F06（对照 `UsbJtagSerialReset` 无效）并对比 4 步 DTR/RTS 与 1200 bps touch 的可靠性 | 同 B-03 |
| **B-05** | Tier 2（单次复位） | 黑白板（经 B-03 处于 ROM 态） | **单变量 3：退出 ROM 对照**：<br>（a）不清除 `OPTION1[0]` 执行 RTS Hard Reset（复现死锁）；<br>（b）清除 `OPTION1[0]` 后执行 RTS Hard Reset（带 `NetworkError` 容错）；<br>（c）清除 `OPTION1[0]` 后执行 RTC WDT Reset | 实证 F09/F14/F16：确认是否 100% 退出 ROM 启动 CyberTerm 且原运行态端口自动触发 `connect` 重连；确认无需手工按 PWR | 若（a）停留在 ROM 属预期复现，紧接执行（b）或重新上电即恢复 |
| **B-06** | Tier 1 + Tier 2 | 第二块板（`E8F60AA7A1B8`，单独接入） | 重复 B-01 / B-02 / B-03 / B-05 | 实证 F17：采集第二块板实际 MAC、Chip Rev、Flash 容量、`0x8000` 分区表摘要与 `0x10000` 应用头，评估双板硬件/分区区分依据 | 同 B-03 / B-05 |
| **B-07** | Tier 3（零写入） | 黑白板 → 双板同时接入 | （a）分别在 Local TTY、Local Shell、受控本地测试 SSH、PIN 锁屏、待机状态下测 B-03，核对零字符污染；<br>（b）两块板同时接入验证防串板与 `getPorts()` 差集隔离；<br>（c）仅在以上均通过后，按授权运行双板 T13（30 次无写入循环）并统计成功率与分阶段耗时 | 完成 Q01–Q05、Q07、Q08、T01–T04、T13 的全部无写入实证数据，作为阶段 C 选型评审输入 | 任一轮失败或出现非预期输入即刻中止并保存脱敏日志 |

---

## 7. 等待维护者审查与决策

请审查本第二轮研究报告（特别是 §1–§5 的源码实证与 A/B/C/D 分级，以及 §6 的最小化阶段 B 实验方案）。待您确认后，再按批准范围启动阶段 B（例如可先仅批准 **B-01 至 B-05 单块黑白板验证**，或一次性批准 **B-01 至 B-07**）。

---

## 8. 阶段 B-01 实测追加记录（2026-12-29，纯只读、零串口打开）

> **说明**：本节为经维护者分级授权后完成的 **阶段 B-01** 追加实测记录，完整保留前述第二轮源码研究历史不被覆盖。本次实验严格遵守只读红线：`serialPortOpened=false`、`dataSentToDevice=false`、`deviceStateChanged=false`，**完成后已立即停止，未执行 B-02 及之后任何设备操作**。

### 8.1 本地实验环境与一键运行入口

- 独立本地研究工程：`website/research/`（固定依赖 `playwright@1.66.1`，不改动正式网站静态部署架构）。
- 一键初始化：`cd website/research && npm ci --ignore-scripts`
- 一键执行 B-01：`cd website/research && npm run b01`
- 完整产物：
  - 不可覆盖原始 JSON：`website/research/results/raw/B01-20261229-010653.json`
  - 汇总 CSV：`website/research/results/reports/B01-20261229-010653-summary.csv`
  - B-01 详细报告：`website/research/results/reports/B01-20261229-010653-report.md`
  - Chrome / Edge 只读截图：`website/research/results/raw/B01-20261229-010653-{chrome,msedge}-{main,diag}.png`

### 8.2 B-01 直接观测结果摘要 [A]

1. **环境基线 [A]**：Windows 11 Pro `10.0.26300` (x64)、PowerShell `7.6.11`、Node `v26.12.1`、npm `11.20.0`、Python `3.12.4`、Playwright `1.66.1`、Chrome `159.0.8154.113`、Edge `159.0.4402.78`；USB 总线在位 22 个设备、串口在位 6 个、乐鑫 `VID_303A` 在位节点 4 个 / 历史+在位总节点 10 个。
2. **双板 USB 身份实测对照 [A]**：
   - **黑白屏（`44b176a32c08`）**：
     - 当前在位（TinyUSB CDC）：`0x303A:0x1001`、序列号 `44B176A32C08`（12 位无冒号）、`COM11`、`BusDesc=ESP32S3_DEV` / `TinyUSB CDC`、接口仅 `MI_00`（`usbser.inf`）、`ContainerId={3F646645-30D5-51B2-A50E-E1720B71B73D}`、位置 `Port_#0001.Hub_#0001`。
     - 历史记录（Hardware USB-Serial/JTAG）：`0x303A:0x1001`、序列号 `44:B1:76:A3:2C:08`（17 位带冒号）、`COM7`、`BusDesc=USB JTAG/serial debug unit`、接口 `MI_00`（`usbser.inf`）+ `MI_02`（`oem112.inf`）、`ContainerId={D64A54F5-242C-5BCA-8A59-DC40B0334D20}`。
   - **三色屏（`e8f60aa7a1b8`）**：
     - 当前在位（TinyUSB CDC）：`0x303A:0x1001`、序列号 `E8F60AA7A1B8`（12 位无冒号）、`COM13`、`BusDesc=ESP32S3_DEV` / `TinyUSB CDC`、接口仅 `MI_00`（`usbser.inf`）、`ContainerId={8CF7F0F3-42C6-592C-BF8A-3B0FC1337E02}`、位置 `Port_#0003.Hub_#0001`。
     - 历史记录（Hardware USB-Serial/JTAG）：`0x303A:0x1001`、序列号 `E8:F6:0A:A7:A1:B8`（17 位带冒号）、`COM12`、`BusDesc=USB JTAG/serial debug unit`、接口 `MI_00`（`usbser.inf`）+ `MI_02`（`oem112.inf`）、`ContainerId={A0EC1E4E-4145-5AC9-8E3B-EC6444DEC140}`。
3. **5 次重复只读采样稳定性 [A]**：间隔 1500 ms 连续 5 次枚举，在位节点数（4）、总节点数（10）、设备身份、COM 端口（`COM11` / `COM13`）、`ContainerId` 与 USB 序列号均为 **5/5 完全一致（100% 稳定）**。
4. **Playwright 实测（真机只读 vs 模拟严格隔离）[A][B]**：
   - 真实 Chrome `159.0.8154.113` 与 Edge `159.0.4402.78` 访问本地 `http://localhost` 均证实 `isSecureContext=true`、`Web Serial=true`、`WebUSB=true`、`Web Crypto=true`、`getPorts()=0`（零端口打开、零外网请求、零未捕获页面异常、初始未加载 `esptool-js`；`main` 页仅有 1 条 `/favicon.ico` 404 日志）。
   - Playwright 无法绕过浏览器 Web Serial 用户授权选择框，故 `realUsbHardwareVerified=false`。
   - 独立离线模拟测试 `mock-browser.test.mjs` 通过（断言 `open()` 调用为 `0`），明确标记为 `SIMULATED_MOCK_ONLY`，不作为真机证据。

### 8.3 后续待授权事项（已停止等待维护者审查）

- **B-02 最小化建议**详见 `website/research/results/reports/B01-20261229-010653-report.md` §7：建议仅保留单块黑白屏，在获得明确授权后先验证 ROM 态只读核验（`115200` `no_reset`、读 MAC/寄存器/分区表/应用头，零 Flash 写/擦），再单独授权单次 1200 bps touch 重枚举与退出 ROM 复位验证。

---

## 9. 阶段 B-02a 实测追加记录（2026-12-29，单黑白屏 ROM 只读体检，零 Flash/WDT 写入）

> **说明**：本节为经维护者确认（`COM7`，三色屏物理隔离）后完成的 **阶段 B-02a** 真机实测追加记录，保留所有前期历史。全程零 Flash 写/擦、零 eFuse 修改、零看门狗寄存器写入、零自动复位；完成后经维护者手动复位并由只读 PnP 核验设备已完全恢复至正常运行态 `COM11`（TinyUSB CDC）。**本阶段已停止，未自行启动 B-02b。**

### 9.1 归档数据位置

- 原始 JSON：`website/research/results/raw/B02a-20261229-014516.json`
- 通信与跟踪日志：`website/research/results/raw/B02a-20261229-014516-comm.log`
- 恢复态只读 PnP 快照：`website/research/results/raw/B02a-20261229-014516-recovery-pnp.json`
- 分步汇总 CSV：`website/research/results/reports/B02a-20261229-014516-summary.csv`
- 完整报告：`website/research/results/reports/B02a-20261229-014516-report.md`

### 9.2 核心真机实测结果 [A]

1. **全流程 12/12 一步通过（总耗时 `435.4 ms`，0 重试、0 断线）**：在 Edge `159.0.4402.78` 上经 Web Serial + 本地 `esptool-js@0.8.0`（固定 `115200`，`no_reset`）一次完成 ROM SYNC（`14.0 ms`）、Chip ID=`9`（`2.4 ms`）、Base MAC=`44:b1:76:a3:2c:08`（`4.0 ms`）、ESP32-S3 QFN56 rev v0.2 / 8MB PSRAM / 40MHz XTAL（`97.1 ms`）、Security Info `flags=0x0, flashCryptCnt=0, SDM=false`（`6.2 ms`）、`GPIO_STRAP=0x00000000`（`5.0 ms`）、只读寄存器（`21.1 ms`）、RAM Stub（`121.7 ms`）、Flash ID `0x184046` / `16MB`（`118.9 ms`）、`0x8000` 3072 B 分区表 SHA-256 `ace02503447d0f47...` 精确匹配（`20.6 ms`）、`0x10000` 288 B 应用头 `arduino-lib-builder` / `6671d0b` / `idf v5.5.5`（`12.0 ms`）及正常关闭串口（`12.4 ms`）。
2. **真机抓出 `esptool-js` 上游真实 Bug [A][B]**：硬件 USB-Serial/JTAG（`COM7`）下实测 `UARTDEV_BUF_NO (0x3fcef14c) = 0x4`，核对 `esp-idf@v5.4.1` `esp_rom/esp32s3/esp_rom_caps.h` 证实 ESP32-S3 为 `ESP_ROM_USB_OTG_NUM = 3`、`ESP_ROM_USB_SERIAL_DEVICE_NUM = 4`，而 `esptool-js@0.8.0` & `0.8.3` `targets/esp32s3.js:27` 误写 `UARTDEV_BUF_NO_USB = 3`。
3. **恢复验证 [A]**：手动复位后，黑白屏正常启动进入 CyberTerm，Windows PnP 只读快照证实 `COM7`（`44:B1:76:A3:2C:08`, `REV_0101`）消失、`COM11`（`44B176A32C08`, `REV_0100`, `TinyUSB CDC`）恢复在位。
4. **后续待授权事项**：现已停止，等待维护者审查 B-02a 报告并决定是否授权进入 **B-02b**（单黑白屏 1200 bps touch 自动进 ROM、重枚举权限边界、清除 `OPTION1[0]` 复位退出 ROM 与自动重连验证）。

---

## 10. 阶段 B-02b-1 实测追加记录（2026-12-29，单黑白屏 1200 bps touch 自动进 ROM 与重枚举权限边界）

> **说明**：本节为经维护者明确批准后完成的 **阶段 B-02b-0 / B-02b-1** 真机实测追加记录，保留 §0–§9 所有前期历史。本次仅保留单块黑白屏（`44:B1:76:A3:2C:08`，三色屏物理隔离），全程零 Flash 写/擦、零 eFuse 修改、零寄存器写入、零看门狗修改、零 DTR/RTS 复位、零 RAM stub 上传、零应用层数据字节发送。**B-02b-1 现已停止，未启动 B-02b-2 与 B-02b-3。**

### 10.1 归档数据位置

- 原始 JSON（不可覆盖）：`website/research/results/b02b/raw/B02b1-Edge-20261229-021137.json`
- 完整事件与生命周期日志：`website/research/results/b02b/raw/B02b1-Edge-20261229-021137-events.log`
- 分阶段耗时 CSV：`website/research/results/b02b/reports/B02b1-Edge-20261229-021137-summary.csv`
- B-02b-1 专项报告：`website/research/results/b02b/reports/B02b1-Edge-20261229-021137-report.md`

### 10.2 核心真机实测结果（Edge `159.0.4402.78`）[A]

1. **无需物理按键，1200 bps touch 成功将运行态 CyberTerm 切入 ROM 下载模式 [A]**：
   - 触发前 Windows PnP：`COM11`（`0x303A:0x1001`, `REV_0100`, 序列号 `44B176A32C08`, `TinyUSB CDC`, `ContainerId={3F646645-30D5-51B2-A50E-E1720B71B73D}`, `Port_#0003.Hub_#0001`）。
   - 在 Web Serial `P1(0x303a:0x1001)` 调用 `port.open({ baudRate: 1200 })` 后，**`56.9 ms`** 内收到 `P1` 的 `disconnect` 事件，Windows 在同一物理口（`Port_#0003.Hub_#0001`）自动卸载 `COM11` 并枚举出 **`COM7`**（`0x303A:0x1001`, `REV_0101`, 序列号 `44:B1:76:A3:2C:08`, `USB JTAG/serial debug unit`, `MI_00 + MI_02`, `ContainerId={D64A54F5-242C-5BCA-8A59-DC40B0334D20}`）。
2. **关键时序发现：`open({ baudRate: 1200 })` 在 `13.3 ms` 抛出 `NetworkError` 是触发成功的正常伴生现象 [A][B][C]**：
   - 浏览器下发 `SET_LINE_CODING(1200)` 后，`arduino-esp32@3.3.12` `USBCDC::_onLineCoding(1200)` 当场触发 `usb_persist_restart(RESTART_BOOTLOADER)` 使 TinyUSB 在数毫秒内断开 USB 总线，打断了 Windows `usbser.sys` 侧 `open()` 的收尾流程（`open()` 报 `NetworkError`，`close()` 报 `InvalidStateError`），紧随其后 `56.9 ms` 即收到 `disconnect`。
   - **工程准则**：正式烧写器必须把“`open({ baudRate: 1200 })` 报 `NetworkError` + 短时内原端口 `disconnect`”判定为 1200 bps 触发成功，而不能当作串口占用失败处理。
3. **浏览器首次权限边界实测坐实（`browserRequiredReauth = true`）[A]**：
   - 在干净源站 `http://localhost:18733` 上，重枚举出 `COM7` 后，`t+600ms`、`t+2000ms`、`t+4s` 三次 `navigator.serial.getPorts()` 均为 `0`，且未触发自动 `connect` 事件；因序列号（`44B176A32C08` → `44:B1:76:A3:2C:08`）与描述符/`ContainerId` 变化，Edge 强制要求二次调用 `requestPort()`（返回新 `SerialPort` 对象 `P2`，`sameObjectAsAppPort=false`）。
4. **只读 ROM SYNC 与跨模式身份关联一次通过（`89.4 ms`）[A]**：
   - 二次授权 `COM7` 后，纯 ROM 只读 SYNC（`no_reset`, `115200`, 零 stub, 零寄存器写）读取 Chip ID=`9`（ESP32-S3）、Base MAC=`44:b1:76:a3:2c:08`（归一化 `44b176a32c08`），与触发前 `COM11` 序列号 `44B176A32C08` 100% 匹配。

### 10.3 尚待后续授权事项 [D]

- **Chrome `159.0.8154.113` 对照（及同源二次访问权限持久化验证）**：待维护者决定是否在恢复 `COM11` 后补测 Chrome。
- **B-02b-2（只读寄存器对照）**：黑白屏目前恰好处于 1200 bps 进入后的 ROM 态（`COM7`），经维护者授权即可直接只读采集 `GPIO_STRAP_REG`、`RTC_CNTL_OPTION1_REG`、`WDTCONFIG0`、`UARTDEV_BUF_NO` 等与 B-02a 手动 BOOT 态逐项对照。
- **B-02b-3（退出 ROM 与恢复 `COM11`）**：须在 B-02b-2 之后单独申请授权，验证清除 `RTC_CNTL_OPTION1_REG[0]` + 合法复位路径退出 ROM 并恢复正常运行态 CyberTerm。

---

## 11. 阶段 B-02b-2 实测追加记录（2026-12-29，手动 BOOT vs 1200 bps 自动进 ROM 纯只读寄存器对照）

> **说明**：本节为经维护者批准后完成的 **阶段 B-02b-2** 纯只读对照实验追加记录，保留 §0–§10 所有历史。全程启用运行时硬拦截，零 RAM Stub 上传、零寄存器写入、零看门狗修改、零清除 `FORCE_DOWNLOAD_BOOT`、零 DTR/RTS/WDT 复位、零 Flash 操作；采集后正常关闭 `COM7`，设备继续保持在 1200 bps 进入后的 ROM 状态。**本阶段现已停止，未启动 B-02b-3。**

### 11.1 归档数据位置

- 原始 JSON（不可覆盖）：`website/research/results/b02b2/raw/B02b2-Edge-20261229-022224.json`
- 通信日志：`website/research/results/b02b2/raw/B02b2-Edge-20261229-022224-comm.log`
- 逐项对照 CSV：`website/research/results/b02b2/reports/B02b2-Edge-20261229-022224-comparison.csv`
- 专项报告：`website/research/results/b02b2/reports/B02b2-Edge-20261229-022224-report.md`

### 11.2 实测逐项对照摘要（Edge `159.0.4402.78`，总耗时 `170.5 ms`，8/8 一次通过）[A]

| 项目 | 地址/来源 | B-02a（手动 `BOOT+RESET`） | B-02b-2（1200 bps 自动进 ROM） | 判定 |
| --- | --- | --- | --- | :---: |
| 芯片身份 / Base MAC | `0x14` + `0x60007044/48` | `Chip ID=9`, `44:b1:76:a3:2c:08` | `Chip ID=9`, `44:b1:76:a3:2c:08` | **完全一致** |
| Chip Revision / Security Info | eFuse / `0x14` | `ESP32-S3 (QFN56) v0.2`, `40 MHz`, `flags=0x0` | `ESP32-S3 (QFN56) v0.2`, `40 MHz`, `flags=0x0` | **完全一致** |
| `UARTDEV_BUF_NO` | `0x3fcef14c` | `0x4` (`USB-Serial/JTAG(4)`) | `0x4` (`USB-Serial/JTAG(4)`) | **完全一致** |
| `RTC_CNTL_OPTION1_REG` | `0x6000812c` | `0x00000000` (`FORCE_DL=false`) | **`0x00000001`** (`FORCE_DL=true`) | **存在差异** |
| `GPIO_STRAP_REG` | `0x60004038` | `0x00000000` (`bit3=0`) | **`0x00000023`** (`bit5=1, bit3=0, bit1=1, bit0=1`) | **部分一致** |
| `RTC_CNTL_WDTCONFIG0_REG` | `0x60008098` | `0x00013214` (`WDT_EN=false`，硬复位默认值) | **`0x3807fe00`** (`WDT_EN=false`，保留应用期配置) | **部分一致** |
| `RTC_CNTL_SWD_CONF_REG` | `0x600080b4` | `0x04b00000` (`AUTO_FEED=false`，硬复位默认值) | **`0x84b00000`** (`AUTO_FEED=true`) | **存在差异** |

### 11.3 核心硅片级结论与对 B-02b-3 的工程启示 [A][B][C]

1. **逐位证实“硬复位清空 RTC 域 vs 1200 bps 软复位保留 RTC 域” [A][B]**：B-02a 的 `WDTCONFIG0=0x00013214` 与 `SWD_CONF=0x04b00000` 与 `esp-idf@v5.4.1` `rtc_cntl_reg.h` 硬复位默认值分毫不差；而 B-02b-2 的 `OPTION1=0x00000001`、`WDTCONFIG0=0x3807fe00`、`SWD_CONF=0x84b00000` 均保留了运行期及 `usb_persist_restart(RESTART_BOOTLOADER)` 写入的 RTC 域状态。
2. **真机意外捕捉到 `GPIO_STRAP_REG = 0x00000023`（`bit3` 仍为 `0`）[A][B][C]**：尽管未按 `BOOT` 键，`GPIO_STRAP_REG` 的 `bit3`（`GPIO_STRAP_SPI_BOOT_MASK=1<<3`）仍读出 `0`（仅 `bit5/1/0` 为 `1`），直接说明 B-02b-3 退出 ROM 时必须实机验证“先清除 `RTC_CNTL_OPTION1_REG[0]`，再通过 USB-Serial/JTAG RTS `HardReset`（硬件复位重新采样绑带引脚）或 RTC WDT 复位”哪条路径能可靠退出 ROM 并重新枚举为运行态 `COM11`。
3. **当前停止状态**：黑白屏仍完好停留在 `COM7` ROM 态，等待维护者审查 B-02b-2 报告并决定是否授权 **B-02b-3**。

---

## 12. 阶段 B-02b-3a 实测追加记录（2026-12-29，清除 `OPTION1[0]` 与写后回读状态变化）

> **说明**：本节为经维护者审阅参数并授权后完成的 **阶段 B-02b-3a** 实测追加记录，保留 §0–§11 所有历史。全程启用运行时单次白名单护栏，仅执行 1 次 `ESP_WRITE_REG(0x6000812c, 0x00000000, mask=0x00000001)`，零其他寄存器写、零 Stub、零 Flash/eFuse 操作、零显式 `setSignals`/复位调用。**本阶段现已停止，未启动 B-02b-3b。**

### 12.1 归档数据位置

- 原始 JSON（不可覆盖）：`website/research/results/b02b3a/raw/B02b3a-Edge-20261229-023517.json`
- 通信日志：`website/research/results/b02b3a/raw/B02b3a-Edge-20261229-023517-comm.log`
- 前后对照 CSV：`website/research/results/b02b3a/reports/B02b3a-Edge-20261229-023517-diff.csv`
- 专项报告：`website/research/results/b02b3a/reports/B02b3a-Edge-20261229-023517-report.md`

### 12.2 核心真机实测结果（Edge `159.0.4402.78`，6/6 通过，总耗时 `84.1 ms`）[A]

1. **直接证实 `OPTION1[0]` 在硬件上实时门控 `GPIO_STRAP_REG[3]` [A]**：
   - `W03`（写前）→ `W04`（`ESP_WRITE_REG(0x6000812c, 0, mask=1)`，`4.8 ms`）→ `W05`（写后回读）：
     - `RTC_CNTL_OPTION1_REG (0x6000812c)`：`0x00000001` → **`0x00000000`**（`FORCE_DOWNLOAD_BOOT: true → false`）
     - **`GPIO_STRAP_REG (0x60004038)`**：`0x00000023`（`bit3=0`）→ **`0x0000002b`**（**`bit3=1 / SPI_FAST_FLASH_BOOT`**，无需复位即即时恢复！）
     - `RTC_CNTL_WDTCONFIG0_REG`（`0x3807fe00`）、`RTC_CNTL_SWD_CONF_REG`（`0x84b00000`）、`UARTDEV_BUF_NO`（`0x4`）均**逐位保持不变**。
2. **重要意外发现：清除 `OPTION1[0]` 后，仅调用 `port.close()` 即导致设备在 ≤ 4.8 s 内退出 ROM 并重枚举为 `COM11`（`TinyUSB CDC`）[A][C]**：
   - 尽管全程禁用了一切显式 DTR/RTS/WDT 复位，但在 `W06`（`18:35:12.006Z`）执行 `port.close()` 后仅 `4.8 s`（`18:35:16.838Z`），Windows PnP 观测到 `COM7`（`44:B1:76:A3:2C:08`, `usb_serial_jtag`）已卸载，并在同一物理 USB 口（`Port_#0003.Hub_#0001`）重枚举为 **`COM11`（`44B176A32C08`, `tinyusb_cdc`, `BusDesc=ESP32S3_DEV / TinyUSB CDC`, `{3F646645-30D5-51B2-A50E-E1720B71B73D}`）**。
   - **根因推断 `[C]`**：Windows `usbser.sys` 在 `CloseHandle` 关闭串口时隐式下发 `SET_CONTROL_LINE_STATE` 撤销流控线，触发了 ESP32-S3 硬件 `USB-Serial/JTAG` 复位；由于 `OPTION1[0]` 刚刚被清零且 `GPIO_STRAP_REG` 已恢复为 `0x0000002b`，芯片直接从 Flash 启动并初始化 TinyUSB CDC。
   - **工程警示**：这也从反面印证了在 Windows Web Serial 烧写 ESP32-S3 时**绝不可在 ROM 会话中途关闭并重开串口**（如切换波特率重开），否则 `usbser.sys` 关口时的隐式信号可能把芯片踢出 ROM；此外 `COM11` 重枚举不直接等同于应用界面正常启动，需维护者目视确认屏幕状态 `[D]`。
3. **当前停止状态**：阶段 B-02b-3a 已完成并停止，等待维护者审查及确认是否授权 **B-02b-3b**。

---

## 13. 阶段 B-02b-3b 最终实测结论与研究阶段正式收口（Phase A / Phase B CLOSED）

> **阶段状态**：**硬件专项研究阶段（Phase A + Phase B）已于 2026-12-29 正式完成并关闭**，不再新增硬件探索阶段，全面转入工程设计与实现（详见 [web-flash-engineering-design.md](web-flash-engineering-design.md) 与 [web-flash-implementation-plan.md](web-flash-implementation-plan.md)）。

### 13.1 B-02b-3b 两项独立复位实验归档与实测结论 [A]

- **完整对照报告**：`website/research/results/reports/B02b-3b-report.md`
- **B-02b-3b-1（仅 USB-Serial/JTAG RTS HardReset）**：`B02b3b1-Edge-20261229-024950`（`wdtWritesBlocked=true`）
  - 清 `OPTION1[0]` 后保持 `COM7` 打开下发 `setSignals(DTR=0,RTS=1) → 100 ms → setSignals(DTR=0,RTS=0)`：保持关口前 **`561.2 ms`** 触发硬件 `disconnect`，**`801.3 ms`** 自动触发 `COM11` Web Serial `connect`（新对象实例 `P3 !== P1`），PnP 确认恢复 `COM11 (44B176A32C08, tinyusb_cdc)`，维护者目视确认屏幕正常显示 CyberTerm（**全项 PASS**）。
- **B-02b-3b-2（仅 RTC WDT / RWDT Reset）**：`B02b3b2-Edge-20261229-025543`（`rtsSignalsBlocked=true`；Attempt 1 弹回现场另行归档于 `B02b3b2-Edge-20261229-025147-step2-bounce.log`）
  - 同源二次进入 ROM 时 `browserRequiredReauthForRom=false`（`0 ms` 自动获权免弹窗）；清 `OPTION1[0]` 后保持 `COM7` 打开执行 ESP-IDF `v5.4.1` `rwdt_ll.h` 核验的 5 步 RWDT 序列（`WKEY=0x50d83aa1 → WDTCONFIG1=2000 → WDTCONFIG0=0xc0012114 → FEED → LOCK`）：**`74.8 ms`** 触发硬件 `disconnect`，经 `68.4 ms` 短暂启动态 USJ 枚举后于 **`843.3 ms`** 稳定触发 `COM11` Web Serial `connect`（`P4`），PnP 确认恢复 `COM11 (44B176A32C08, tinyusb_cdc)`（技术项全 PASS，最终目视屏幕待维护者随手确认）。
- **最终选型结论**：工程阶段采用 **清 `OPTION1[0]` + 主路径 RTS HardReset + 受控单次 RWDT 兜底（带 ≥ 400 ms 重连去抖）**。

### 13.2 仍然存在的客观边界与已知限制（工程阶段必须显式处理）

1. **浏览器首次跨模式授权边界 [A]**：在全新源站首次从运行态（`44B176A32C08`）切入 ROM 态（`44:B1:76:A3:2C:08`）时，Chromium Web Serial 强制要求一次人工 `requestPort()`（第二次同源访问可自动持久化跳过）。
2. **Chromium 重连分配新 `SerialPort` 对象 [A]**：即使浏览器自动触发 `connect`，事件对象也是新实例（`P3 !== P1`），工程层不得用对象引用 `===` 识别设备。
3. **1200 bps touch 偶发弹回边缘情况 [A]**：实机 3 次测试中出现 1 次 `COM7` 短暂枚举 `196 ms` 后弹回 `COM11` 的现象；必须以 ROM `ESP_SYNC` 为唯一成功判据并提供单次重试或手动 `BOOT + RESET` 兜底。
4. **Windows `usbser.sys` 关口隐式复位风险 [A][C]**：在 `OPTION1[0]=0` 状态下调用 `port.close()` 可能因驱动隐式 `SET_CONTROL_LINE_STATE` 触发 USJ 复位；烧写会话全程严禁中途关闭/重开串口。
5. **上游 `esptool-js@0.8.0 / 0.8.3` 适配缺口 [A][B]**：`UARTDEV_BUF_NO_USB` 误写为 `3`（ESP32-S3 USJ 实测为 `4`）；且 USJ 长时烧写前需由适配层禁用 RWDT 并开启 SWD 自动喂狗（对齐 `esptool@5.3.1` `disable_watchdogs()`）。
6. **尚未覆盖的平台/硬件矩阵 [D]**：Chrome（与 Edge 同内核但尚未单独跑 B-02b）、macOS / Linux 主机串口行为、三色屏实机烧写验证（三色屏在 Phase B 全程按安全要求保持物理隔离，将在工程阶段 E4 实机验收中单独覆盖）。
