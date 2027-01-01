# 双板硬件档案与差异（Board Profiles）

> **设计原则**：黑白屏（`Mono`）与三色屏（`4.2C`）**分别编译、分别识别、分别配置、分别校验分区表**，绝不强行用一个固件兼容两块板，也不允许用另一块板的测试结果替代目标板实机验收。

---

## 当前分区约定

自 [V2.6](../../../../docs/V2.6详细设计.md) 起，两板共用 `ct_16m_ota4m_v1`。16 MiB Flash 上的 `app0`（`0x10000`）和 `app1`（`0x410000`）各 4 MiB。普通升级只写 `app0`。分区表一致无法识别板型，必须单独核对设备和专用镜像。

## 1. V2.2 历史实测基线（当时的 origin/main 96b0c7c）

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
| `origin/main` 当时已归档镜像 | `CyberTerm-V2.1-Mono.bin`（`ccf757ca...`） | `CyberTerm-V2.1-4.2C.bin`（`9e509d6f...`） | [B] |
| V2.2 正式 `.bin` 归档状态 | **缺失**（`origin/main` 仅有 V2.2 源码与 tag `V2.2`，尚未成对归档 `.bin`） | **缺失**（同左） | [A][B] |
| Web Flash E4 实机验收状态 | 基础设施就绪；**待生成 V2.2-Mono `.bin` 并登记 SHA-256 后独立验收** [D] | 基础设施就绪；**待生成 V2.2-4.2C `.bin` 并登记 SHA-256 后独立验收** [D] | [C][D] |

---

## 2. 四重防跨板误烧机制 [B][C]

实现位于 [`website/js/firmware.js`](../../../js/firmware.js)、[`website/js/core/esp32s3-constants.js`](../../../js/core/esp32s3-constants.js) 与 [`website/js/core/firmware-verifier.js`](../../../js/core/firmware-verifier.js)：
1. **嵌入式 DROM `CTFW1|` 板型自证（V2.1+）**：解析 DROM 段 0 内唯一标记 `CTFW1|<ver>|<Mono|4.2C>|<commit>|<dirty>|<ping><scp>\0`；若板型与页面目标不一致，双向阻断（`BOARD_FIRMWARE_MISMATCH`）。
2. **SHA-256 正式发布白名单**：按板型登记经审核的正式 `.bin` 精确大小与 SHA-256（未登记镜像默认保守拒绝）。
3. **按版本和板型核验**。V2.6 起必须匹配统一表并核对 `otadata` 选择 `app0`。V2.5 及以前只接受上表对应板型的旧布局。遇到未知布局或版本不符，停止写入。网页不执行迁移。
4. **人工二次确认与 MAC 锚定**：写入前展示设备 Base MAC、板型与镜像摘要，强制勾选确认。
