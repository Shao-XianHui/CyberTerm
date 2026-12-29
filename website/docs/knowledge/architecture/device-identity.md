# 跨模式设备身份关联（Device Identity）

> **核心结论**：在 ESP32-S3 上，运行态与 ROM 态共享相同的 `VID=0x303A, PID=0x1001`，但 **USB 序列号格式、Windows `ContainerId`、COM 端口号全部会变化**。跨模式唯一可靠锚点是芯片不可变 **eFuse Base MAC**（归一化为 12 位小写十六进制）[A][B]。

---

## 1. 两块实机跨模式身份对照表 [A]

数据来源：阶段 B-01（`B01-20261229-010653.json`）、B-02a（`B02a-20261229-014516.json`）及 B-02b-1 真机实测。

| 属性字段 | 黑白屏（运行态） | 黑白屏（ROM 态） | 三色屏（运行态） | 三色屏（ROM 态） | 可靠性评级 |
| --- | --- | --- | --- | --- | --- |
| USB VID / PID | `0x303A:0x1001` | `0x303A:0x1001` | `0x303A:0x1001` | `0x303A:0x1001` | **不可区分模式/板型** |
| USB 硬件版本 `REV` | `REV_0100` | `REV_0101` | `REV_0100` | `REV_0101` | 仅辅助（Windows PnP 可见，Web Serial 不可见） |
| 总线描述符 | `TinyUSB CDC` | `USB JTAG/serial debug unit` | `TinyUSB CDC` | `USB JTAG/serial debug unit` | 仅 OS 层可见，浏览器不可见 |
| USB 序列号格式 | `44B176A32C08`（12 位无冒号） | `44:B1:76:A3:2C:08`（17 位冒号分隔） | `E8F60AA7A1B8` | `E8:F6:0A:A7:A1:B8` | **归一化后完全一致** [A] |
| Windows COM 口 | `COM11` | `COM7` | `COM13` | `COM12` | **会变化，不可作为唯一身份** |
| Windows `ContainerId` | 不同 GUID | 不同 GUID | 不同 GUID | 不同 GUID | **跨模式必变，不可用于关联** [A] |
| 归一化 eFuse Base MAC | `44b176a32c08` | `44b176a32c08` | `e8f60aa7a1b8` | `e8f60aa7a1b8` | **唯一强可靠跨模式身份锚点** [A][B] |

---

## 2. 为什么序列号和 ContainerId 会变化？ [B]

1. **运行态（Arduino-ESP32 TinyUSB CDC）**：固件构建 USB 字符串描述符时调用 `esp_efuse_mac_get_default()` 并按 `%02X%02X%02X%02X%02X%02X` 格式化，输出 12 字符无分隔符串（如 `44B176A32C08`）。
2. **ROM 态（ESP32-S3 硬件 USB-Serial/JTAG）**：硅片 ROM 内置描述符将同一 6 字节 eFuse Base MAC 按 `%02X:%02X:%02X:%02X:%02X:%02X` 格式化，输出 17 字符冒号串（如 `44:B1:76:A3:2C:08`）。
3. **Windows 侧影响**：由于 `iSerialNumber` 字符串及 `bcdDevice`（`REV_0100` vs `REV_0101`）不同，Windows 将其识别为两个独立的 USB 设备实例，分别分配不同的 `ContainerId` 和 COM 端口号；Chromium Web Serial 也因此将首次出现的 ROM 设备视为新设备（需要一次二次授权）[A]。

---

## 3. 工程身份核验与双板防误烧规则 [C]

实现位于 `website/js/core/device-manager.js` 与 `firmware-verifier.js`：
1. **浏览器内无 PnP 字符串，绝不盲信 VID/PID**：仅用 `{ usbVendorId: 0x303a }` 过滤串口选择器，进入 ROM 后通过 `identifyChip()` 实读硅片 eFuse Base MAC 并归一化为 `normalizeMac()`（12 位小写 hex）。
2. **Fail-Closed 跨板拦截**：若会话已锚定预期 MAC，而重连/二次授权后读出的 ROM MAC 不一致，立即中止并报 `DEVICE_MISMATCH`，零写入。
3. **板型与固件双重门禁**：用户必须显式选定目标板型（`rlcd42-mono` / `rlcd42-tricolor`），系统联合核验芯片 ID（`9`）、`0x8000` 分区表 SHA-256 与板型专属固件清单；三色屏选中黑白屏固件时立刻阻断 [C]。
