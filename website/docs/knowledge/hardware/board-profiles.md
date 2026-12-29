# 双板硬件档案与差异（Board Profiles）

> **设计原则**：黑白屏（`Mono`）与三色屏（`4.2C`）**分别编译、分别识别、分别配置、分别校验分区表**，绝不强行用一个固件兼容两块板，也不允许用另一块板的测试结果替代目标板实机验收。

---

## 1. 两款目标 ESP32-S3 设备对照（已同步 `origin/main` `96b0c7c` 实测基线）

| 属性 | 黑白屏：`rlcd42-mono`（`Mono`） | 三色屏：`rlcd42-tricolor`（`4.2C`） | 证据 |
| --- | --- | --- | --- |
| 硬件型号 / 显示驱动 | Waveshare ESP32-S3-RLCD-4.2 / ST7305（无触控） | Waveshare ESP32-S3-Touch-RLCD-4.2C / ST7306（V2.2 仅键盘，未接触控） | [A][B] |
| 目标芯片 / Chip ID | ESP32-S3 / `9`（16 MiB Flash, 8 MiB OPI PSRAM） | ESP32-S3 / `9`（16 MiB Flash, 8 MiB OPI PSRAM） | [A][B] |
| 实验室样本 eFuse Base MAC | `44:B1:76:A3:2C:08`（`44b176a32c08`） | `E8:F6:0A:A7:A1:B8`（`e8f60aa7a1b8`） | [A] |
| 历史运行态端口（TinyUSB CDC） | `COM11`（`44B176A32C08`） | `COM13`（`E8F60AA7A1B8`） | [A] |
| 历史 ROM 态端口（USJ） | `COM7`（`44:B1:76:A3:2C:08`） | `COM12`（`E8:F6:0A:A7:A1:B8`） | [A] |
| 应用分区槽位与偏移 | `app0` @ `0x10000`，物理 `3 MiB`（`0x300000`） | **`factory` @ `0x10000`，物理 `8 MiB`（`0x800000`）**，编译上限仍严格约束为 `3 MiB` | [A][B] |
| `0x8000` 分区表 SHA-256 | `ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9` | **`4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9`** | [A][B] |
| 原厂引导/OTA 附加指纹 | `otadata` @ `0xe000`（`8192 B`，`ota_0` 生效） | 原厂 Bootloader @ `0x0`（`0x8000 B`）SHA-256 `8d43366a78d2b1dda31a27dd18c7b59af95e40520006ff3a12460bcdd031100c` | [B] |
| NVS 保护区 | `0x9000`（`0x5000`） | `0x9000`（`0x6000`）+ `phy_init` `0xf000`（`0x1000`） | [B] |
| `origin/main` 最新已归档镜像 | `CyberTerm-V2.1-Mono.bin`（`ccf757ca...`） | `CyberTerm-V2.1-4.2C.bin`（`9e509d6f...`） | [B] |
| V2.2 正式 `.bin` 归档状态 | **缺失**（`origin/main` 仅有 V2.2 源码与 tag `V2.2`，尚未成对归档 `.bin`） | **缺失**（同左） | [A][B] |
| Web Flash E4 实机验收状态 | 基础设施就绪；**待生成 V2.2-Mono `.bin` 并登记 SHA-256 后独立验收** [D] | 基础设施就绪；**待生成 V2.2-4.2C `.bin` 并登记 SHA-256 后独立验收** [D] | [C][D] |

---

## 2. 四重防跨板误烧机制 [B][C]

实现位于 [`website/js/firmware.js`](../../../js/firmware.js)、[`website/js/core/esp32s3-constants.js`](../../../js/core/esp32s3-constants.js) 与 [`website/js/core/firmware-verifier.js`](../../../js/core/firmware-verifier.js)：
1. **嵌入式 DROM `CTFW1|` 板型自证（V2.1+）**：解析 DROM 段 0 内唯一标记 `CTFW1|<ver>|<Mono|4.2C>|<commit>|<dirty>|<ping><scp>\0`；若板型与页面目标不一致，双向阻断（`BOARD_FIRMWARE_MISMATCH`）。
2. **SHA-256 正式发布白名单**：按板型登记经审核的正式 `.bin` 精确大小与 SHA-256（未登记镜像默认保守拒绝）。
3. **独立设备分区表核验**：Mono 仅接受 `ace02503...`（`app0` 3 MiB），4.2C 仅接受 `4b2ac7db...`（`factory` 8 MiB），互不放行。
4. **人工二次确认与 MAC 锚定**：写入前展示设备 Base MAC、板型与镜像摘要，强制勾选确认。
