# 三道防线固件校验与版本确认

> 实现位置：[`website/js/firmware.js`](../../../js/firmware.js)、[`website/js/core/firmware-verifier.js`](../../../js/core/firmware-verifier.js)

## 防线一：烧前本地镜像与板型预检 [A][C]

所有校验 100% 在浏览器本地完成（零上传），依次核验：
1. 校验非空、长度下限及版本上限。V2.6 起两板均为 4 MiB，历史版本为 3 MiB。
2. 拒绝合并镜像（含 `0x0` Bootloader 或 `0x8000` 分区表的全片镜像）。
3. ESP-IDF 镜像头魔数 `0xE9`、芯片类型 `Chip ID == 9`（ESP32-S3）、`esp_app_desc_t` 魔数 `0xABCD5432`、段结构完整性、XOR 校验和、尾部内置 SHA-256，以及 V2.1+ 嵌入式 DROM `CTFW1|<ver>|<Mono|4.2C>|<commit>|<dirty>|<ping><scp>` 板型标识解析（与 `origin/main:CyberTerm/tools/firmware.py` 规则一致）[B][C]。
4. 校验板型、版本与正式镜像白名单。两板即使分区相同也禁止互刷，未登记候选不放行 [C]。

## 防线二：写入前硬件安全门禁与写入后设备端 Flash 验真 [A][B][C]

- **写入前（只读）**：确认 `Chip ID == 9`、`secureDownloadMode === false`、`flashCryptCnt == 0`、Flash 容量 `16MB`，并按目标板型独立读取 `0x8000` 起 `3072 B` 分区表核验 SHA-256：
  - V2.6 起两板均为 `fa6af7e15a821c0a02e7652837367638dce3574475e03b625c08ab6014457600`，还需读取 `0xe000` 起 8192 B，按 [直连工具](../../../../CyberTerm/tools/direct.py) 的启动记录核对 `app0`。读取失败、启动选择不明或版本与布局不符均停止。
  - V2.5 及以前黑白屏（Mono）：`ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9`（`app0` @ `0x10000`，`3 MiB`）[A][B]；
  - V2.5 及以前三色屏（4.2C）：`4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9`（`factory` @ `0x10000`，物理 `8 MiB` / 编译上限 `3 MiB`）[B]。
- **写入后（复位前，仍在同一 ROM 会话中）**：
  1. 执行设备端 `SPI_FLASH_MD5(0x10000, paddedLen)`，与本地 4 字节 `0xFF` 填充后的 RFC 1321 MD5 比对，必须 100% 匹配 [B][C]。
  2. 回读设备端 `0x10000` 前 `288 B` 核对 `esp_app_desc_t` 描述头一致 [C]。

## 防线三：重启后应用存活与版本确认边界 [A][B][C]

- **红线**：**绝不把“USB 重新枚举成功”直接等同于“新固件启动成功”**。
- **当前固件通信边界 [B]**：核查 `CyberTerm/firmware/CyberTerm/Console.cpp`，CyberTerm 正常启动后的 TinyUSB CDC 默认工作在 Local TTY 模式，不执行文本 `:version` 命令（需板端长按 `KEY >= 3 s` 才进入 PC API 模式），但支持无副作用的 VT100 DSR 探活序列（`ESC[5;1H ESC[6n` → 应答 `ESC[5;1R`）。
- **诚实结果分级 [C]**：
  - `Success`：Flash MD5 100% 匹配 + `esp_app_desc_t` 匹配 + 重启重连 + VT100 DSR 探活收到应答。
  - `WrittenUnconfirmed`：Flash MD5 已 100% 验真，但重启后未收到 DSR 应答或自动重连超时；页面明确提示用户目视核对屏幕版本号，**绝不伪造成功**。
- **待实机核验项 [D]**：完整真机 `0x10000` 写入后自动重启的 DSR 应答率与 NVS 保留结果将在阶段 E4 实机记录。
