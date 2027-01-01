# 双板实机验收标准（Hardware Acceptance — Phase E4）

> 本页仅记录 E4 V2.2 历史验收。V2.6 起使用[统一布局](../hardware/board-profiles.md)，不得沿用下列分区条件。
>
> **权威验收基线**：详见独立正式基线文档 [`website/docs/E4-ACCEPTANCE.md`](../../E4-ACCEPTANCE.md)。  
> **当前状态**：**[D] 尚未具备启动 V2.2 实机烧写的全部前置条件**（`origin/main` 与 `website` 分支 `build/` 中均尚无 `CyberTerm-V2.2-Mono.bin` 与 `CyberTerm-V2.2-4.2C.bin`，且两块实物板均处于离线状态）。**严禁用 V1.9.5 或 V2.1 替代 V2.2 进行正式验收。**

---

## 1. 强硬安全与人工暂停门禁

1. **单板物理隔离**：每次仅允许接入**一块目标设备**（测黑白屏拔三色屏，测三色屏拔黑白屏）。
2. **先只读预检，后人工授权**：运行 `cd website && npm run test:hardware` 核验目标板在线、非目标板离线、`CyberTerm-V2.2-*.bin` 存在且 SHA-256 吻合。
3. **禁止未授权写入/擦除**：未收到维护者明确书面批准，严禁打开串口烧写、全片擦除或修改 eFuse / Bootloader / 分区表。
4. **双板互不阻塞、互不替代**：一旦 `CyberTerm-V2.2-Mono.bin` 构建归档并登记白名单，黑白屏即可独立启动 E4 验收，无需等待三色屏；但两者验收结论必须独立记录。

---

## 2. 双板核心指标速查

| 指标 | 黑白屏（`E4-Mono`） | 三色屏（`E4-4.2C`） |
| --- | --- | --- |
| 目标设备 MAC | `44:B1:76:A3:2C:08` | `E8:F6:0A:A7:A1:B8` |
| 目标 V2.2 镜像 | `build/CyberTerm-V2.2-Mono.bin`（**待构建归档**） | `build/CyberTerm-V2.2-4.2C.bin`（**待构建归档**） |
| 预期内置 `CTFW1` | `CTFW1\|V2.2\|Mono\|<commit>\|0\|10` | `CTFW1\|V2.2\|4.2C\|<commit>\|0\|10` |
| 分区表 SHA-256（`0x8000`） | `ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9`（`app0` 3 MiB） | `4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9`（`factory` 8 MiB） |
| 烧写与验证红线 | 仅写 `0x10000`、`eraseAll: false`、保留 NVS、设备端 MD5、RTS/RWDT 复位、Chrome+Edge 双覆盖、目视确认 `V2.2-Mono` | 仅写 `0x10000`、`eraseAll: false`、保留原厂 Bootloader(`0x0`) 与 NVS、设备端 MD5、复位、Chrome+Edge 双覆盖、目视确认 `V2.2-4.2C` |
