# CyberTerm Web Flash 阶段 E4 双板真实硬件验收基线（V2.2）

> **文档状态**：正式 E4 验收基线 V2.0（第二轮工程审查对齐 `origin/main` `96b0c7c` 与标签 `V2.2` `8d886107`）  
> **核心铁律**：
> 1. **严禁拿旧固件（V1.9.5 / V2.1）代替 V2.2 作为正式验收产物**。
> 2. **黑白屏（Mono）与三色屏（4.2C）验收任务完全独立隔离**：两者拥有不同的硬件分区布局与专用固件；任一板产物缺失不得迫使另一板停滞，也不得以一板结果代替另一板。
> 3. **禁止未授权硬件操作**：任何串口打开、进 ROM、Flash 写入或复位前，必须先经维护者接入单板并显式书面批准。

---

## 1. 当前分支与固件产物真实状态核查（2026-12-29）

| 检查对象 | 当前提交 / 状态 | 固件源码版本 | `build/` 最新已归档镜像 | 事实结论与证据 |
| --- | --- | --- | --- | --- |
| `origin/main` | `96b0c7c06f427433a8178e7d56d4b2ae09bc443c`（标签 `V2.2` = `8d886107`） | **`V2.2`**（`Version.h`: `CT_SOFTWARE_VERSION "V2.2"`） | **`V2.1` 成对双板镜像**（`CyberTerm-V2.1-Mono.bin` + `CyberTerm-V2.1-4.2C.bin`） | **[B]** `origin/main:docs/CHANGELOG.md` 明确记录：V2.2 源码已完成，但 `build/` 最新归档镜像仍为 V2.1；**V2.2 正式 `.bin` 对尚未生成归档** |
| 当前工作分支 `website` | `306953b96f1be50e273e46b3314ef21d192c5dc9`（未合入 `origin/main`） | V1.9.5 时期快照 | `V0.5`–`V1.9.5`（14 个黑白屏镜像） | **[A]** `website` 分支本地 `build/` 既无 V2.1 对也无 V2.2 对 |
| GitHub Releases | `https://api.github.com/repos/Shao-XianHui/CyberTerm/releases` | — | 无 V2.2 Release 资产 | **[A]** 只读 API 核查无 V2.2 附件 |
| 本机 `.cyberterm/build/` | 不存在 | — | 无本地构建产物 | **[A]** 本地未初始化 Arduino CLI 固件编译产物 |

### 1.1 历史最新已归档双板对照（V2.1，仅作架构核验与对比，不替代 V2.2）

| 镜像文件（`origin/main:build/`） | 大小 | SHA-256 | 内置 DROM `CTFW1` 身份标记 | 目标板型 |
| --- | ---: | --- | --- | --- |
| `CyberTerm-V2.1-Mono.bin` | `2,158,704 B` | `ccf757ca49f83aae359eb6c4039e1e20717c370dda2f66696f45905ad3df3d4b` | `CTFW1\|V2.1\|Mono\|9931ec695703ad53c7dd974735b15d9eeb017298\|0\|10` | `rlcd42-mono` |
| `CyberTerm-V2.1-4.2C.bin` | `2,157,840 B` | `9e509d6fd51c7aeafebddcb86507e60ac54ff570adc750cd0c96d5f30b759064` | `CTFW1\|V2.1\|4.2C\|9931ec695703ad53c7dd974735b15d9eeb017298\|0\|10` | `rlcd42-tricolor` |

### 1.2 V2.2 目标双板产物基线表（当前均处于 MISSING / 待生成状态）

| 目标板型 | 预期归档文件 | 预期内置 `CTFW1` 标识 | 预期应用偏移 / 编译上限 | 预期 SHA-256 | 当前状态 |
| --- | --- | --- | --- | --- | :---: |
| 黑白屏（Mono） | `build/CyberTerm-V2.2-Mono.bin` | `CTFW1\|V2.2\|Mono\|<40-hex-clean-commit>\|0\|10` | `0x10000` / `<= 3 MiB` | **待干净提交构建后生成并登记** | **MISSING（阻断 E4-Mono）** |
| 三色屏（4.2C） | `build/CyberTerm-V2.2-4.2C.bin` | `CTFW1\|V2.2\|4.2C\|<40-hex-clean-commit>\|0\|10` | `0x10000` / `<= 3 MiB`（写入 8 MiB `factory` 槽） | **待干净提交构建后生成并登记** | **MISSING（阻断 E4-4.2C）** |

> **解除阻断的标准步骤**：在干净的 V2.2 提交（例如 `8d886107` 或同步 `main` 后的干净发布提交）上按 `.\cyberterm.ps1 Build -Board Mono -DefaultFeatures`（及 `-Board 4.2C`）编译、验证并归档成对 `.bin` 至 `build/` 与 `build/README.md`，再将其精确字节大小与 SHA-256 登记到 `website/js/firmware.js` 的 `KNOWN_RELEASE_IMAGES`（注意：网站已具备 `CTFW1` 双向板型解析与双板独立分区表校验能力）。

---

## 2. E4-Mono：黑白屏独立实机验收标准

### 2.1 目标硬件与分区基线
- **硬件型号**：Waveshare `ESP32-S3-RLCD-4.2`（黑白非触摸屏，ST7305）
- **目标设备 eFuse Base MAC**：`44:B1:76:A3:2C:08`（归一化 `44b176a32c08`）[A]
- **物理隔离要求**：执行期间**必须物理拔除三色屏 USB 线**，仅允许本块黑白屏在线。
- **硬件分区基线（`0x8000`，`3072 B`）**：
  - 方案：`app3M_fat9M_16MB`
  - 预期 SHA-256：`ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9` [A][B]
  - 应用槽位：`app0` @ `0x10000`，容量 `3 MiB`（`0x300000`）
  - NVS 保护区：`nvs` @ `0x9000`（`0x5000`），`otadata` @ `0xe000`（`0x2000`）——**严禁触碰**
- **指定验收固件**：`build/CyberTerm-V2.2-Mono.bin`（**待归档后填入精确 SHA-256 与字节数**；内置 `CTFW1|V2.2|Mono|<commit>|0|10`）。

### 2.2 逐项验收门槛（Chrome 与 Edge 分别独立记录）

| 编号 | 验收项 | 合格标准 | 证据要求 |
| --- | --- | --- | --- |
| M01 | 只读预检与物理隔离 | `cd website && npm run test:hardware` 确认仅 `44:B1:76:A3:2C:08` 在线、三色屏离线、`CyberTerm-V2.2-Mono.bin` SHA-256 匹配 | 归档预检 JSON |
| M02 | 本地生产等效 HTTPS 入口 | 通过 `https://localhost:8443/`（严格 CSP + `Permissions-Policy: serial=(self)`）打开正式页面，零控制台报错 | 浏览器日志 |
| M03 | 烧前双保险校验 | 选定黑白屏 + 加载 `CyberTerm-V2.2-Mono.bin`：通过 SHA-256 白名单 + `CTFW1\|V2.2\|Mono` 匹配；尝试加载 `4.2C` 镜像时必须立刻阻断 | 截图/日志 |
| M04 | 自动进入 ROM 与身份核验 | `1200 bps` touch 自动进入 ROM（首访允许 1 次二次授权，复访 0 弹窗）；ROM 读出 `Chip ID=9`、`MAC=44:b1:76:a3:2c:08`、`16MB`、分区表 `ace02503...`、非 SDM/未加密 | 页面诊断日志 |
| M05 | 安全单会话写入与 NVS 保留 | 人工勾选板型确认后，全程单会话固定 `115200 bps` 仅写 `0x10000`（`eraseAll: false`），进度真实单调递增 | 耗时与日志 |
| M06 | 设备端 Flash MD5 与头回读 | 写入后 `SPI_FLASH_MD5` 与本地 MD5 100% 匹配，回读 `0x10000` `esp_app_desc_t` 一致 | 日志记录 |
| M07 | 自动复位与重枚举 | 清 `OPTION1[0]` + RTS HardReset（失败最多 1 次 RWDT 兜底）退出 ROM，重新枚举为 `TinyUSB CDC` | 日志与耗时 |
| M08 | 应用存活与版本核验 | 浏览器重连执行 VT100 DSR 探活（诚实记录 `Success` 或 `WrittenUnconfirmed`，绝不伪造）；并在设备端 `:version` / 首页确认版本显示 **`V2.2-Mono`** | 维护者核验记录 |
| M09 | 屏幕启动与 NVS 保留目视确认 | 黑白屏正常点亮显示 CyberTerm V2.2，原有 Wi-Fi/账号/设置等 NVS 配置完整保留 | 维护者目视确认 |
| M10 | 双浏览器覆盖 | 桌面 Chrome 与桌面 Edge 均各自独立完成上述验证并记录版本号、耗时、成功率与异常日志 | 独立验收报告 |

---

## 3. E4-4.2C：三色屏独立实机验收标准

> **独立声明**：三色屏硬件分区与引导结构与黑白屏**完全不同**，严禁复用黑白屏镜像（`*-Mono.bin`）或 `app3M_fat9M_16MB` 分区表假设！

### 3.1 目标硬件与分区基线（源自 `origin/main:CyberTerm/tools/direct.py` 与 `docs/hardware/ESP32-S3-Touch-RLCD-4.2C.md` [B]）
- **硬件型号**：Waveshare `ESP32-S3-Touch-RLCD-4.2C`（三色屏，ST7306；V2.2 仅键盘输入，未接入 CST836U 触控）
- **目标设备 eFuse Base MAC**：`E8:F6:0A:A7:A1:B8`（归一化 `e8f60aa7a1b8`）[A]
- **物理隔离要求**：执行期间**必须物理拔除黑白屏 USB 线**，仅允许本块三色屏在线。
- **独立硬件分区基线（`0x8000`，`3072 B`）**：
  - 方案：微雪原厂 `factory` 分区布局
  - 预期分区表 SHA-256：**`4b2ac7dbc3675ac76721aae542453adeb8548e9ac588adc9c5c7809f1bb1ced9`** [B]
  - 预期原厂引导区（`0x0`，`0x8000` / `32,768 B`）SHA-256：**`8d43366a78d2b1dda31a27dd18c7b59af95e40520006ff3a12460bcdd031100c`** [B]
  - 应用槽位：`factory` @ `0x10000`，物理容量 **`8 MiB`（`0x800000`）**，编译上限仍严格约束为 `3 MiB`（`0x300000`）
  - 保护区：`nvs` @ `0x9000`（`0x6000`）、`phy_init` @ `0xf000`（`0x1000`）、后接 `storage` 与 `model`——**严禁触碰**
- **指定验收固件**：`build/CyberTerm-V2.2-4.2C.bin`（**待归档后填入精确 SHA-256 与字节数**；内置 `CTFW1|V2.2|4.2C|<commit>|0|10`）。

### 3.2 逐项验收门槛（Chrome 与 Edge 分别独立记录）

| 编号 | 验收项 | 合格标准 | 证据要求 |
| --- | --- | --- | --- |
| C01 | 只读预检与物理隔离 | `npm run test:hardware` 确认仅 `E8:F6:0A:A7:A1:B8` 在线、黑白屏离线、`CyberTerm-V2.2-4.2C.bin` SHA-256 匹配 | 归档预检 JSON |
| C02 | 双向防错门禁 | 选定三色屏后加载任意黑白屏镜像（`V1.9.5` / `V2.1-Mono` / `V2.2-Mono`）必须立刻报 `BOARD_FIRMWARE_MISMATCH` 禁止写入 | 截图/日志 |
| C03 | 三色屏 ROM 态独立核验 | `1200 bps` 进 ROM（记录三色屏实测耗时与是否需二次授权），核验 `Chip ID=9`、`MAC=e8:f6:0a:a7:a1:b8`、`16MB`、分区表 `4b2ac7db...`（`factory` 8 MiB），并拒绝 `ace02503...` | 页面诊断日志 |
| C04 | 安全单会话写入与保护区完整 | 人工勾选确认后，全程单会话固定 `115200 bps` 仅写 `0x10000`（`eraseAll: false`），绝不写 `0x0` 原厂引导或 `0x8000` 分区表 | 耗时与日志 |
| C05 | 设备端 Flash MD5 与头回读 | `SPI_FLASH_MD5` 与本地 100% 匹配，回读 `0x10000` `esp_app_desc_t` 一致 | 日志记录 |
| C06 | 自动复位、版本与三色屏目视确认 | 清 `OPTION1[0]` + RTS/RWDT 退出 ROM 恢复 `TinyUSB CDC`；记录 DSR 探活结果；维护者目视确认三色屏正常显示 **`V2.2-4.2C`**（含黑白红显示正常）与 NVS 保留 | 维护者目视确认 |
| C07 | 双浏览器覆盖 | 桌面 Chrome 与桌面 Edge 分别独立完成并归档原始日志 | 独立验收报告 |

---

## 4. 异常恢复预案（两块板通用）

- 网站烧写全程不修改 `0x0` Bootloader、不修改 `0x8000` 分区表、不执行全片擦除。
- 如烧写中途断线、校验失败或无法开机：
  1. 更换稳固 USB 数据线；
  2. **按住板载 `BOOT` 键不放 → 轻按一次 `RESET` 键 → 松开 `BOOT` 键**，手动进入硬件 ROM 下载模式；
  3. 重新连接对应板型的下载端口并刷入对应板型的正式 `0x10000` 应用镜像（或使用桌面端 `.\cyberterm.ps1 FlashDirect -Board Mono|4.2C -Port COMx` 恢复）。

---

## 5. 已完成的实机烧写验收记录（2026-12-29，Edge + 黑白屏）

> **如实边界**：本节记录 2026-12-29 在本地生产等效 HTTPS 环境（`https://localhost:8443/`）上完成的**黑白屏（`44:B1:76:A3:2C:08`）+ Microsoft Edge** 两次真实全链路烧写验证（`V2.1-Mono` 与 `V1.9.5`）；**不替代**后续 `V2.2` 正式镜像、Chrome 实机及三色屏（`4.2C`）的独立验收。

| 轮次 | 浏览器 / 源站 | 目标设备 / MAC | 烧写固件 | 授权与进 ROM 行为 | 写入、校验与复位结果 | 最终结论 [A] |
| --- | --- | --- | --- | --- | --- | --- |
| **第 1 次（首访）** | Edge / `https://localhost:8443/` | 黑白屏 `44:B1:76:A3:2C:08` | `CyberTerm-V2.1-Mono.bin`（`CTFW1\|V2.1\|Mono`） | `COM11` → 自动 `1200 bps` 进 ROM → 首访二次授权 `COM7`（免实体按键） | 写入 `0x10000`、校验通过、自动退出 ROM 恢复 `COM11`（只读 PnP 实测确认） | **PASS**（维护者目视确认黑白屏正常点亮进入 CyberTerm） |
| **第 2 次（同源复访）** | Edge / `https://localhost:8443/` | 黑白屏 `44:B1:76:A3:2C:08` | `CyberTerm-V1.9.5.bin`（SHA-256 `8300eff81daf…`） | `COM11` → `open(1200)` `NetworkError` 准确判定 → **零二次弹窗自动捕获 `COM7`**（~2 秒） | **`8.489 s`** 写入 `2,138,304 B`（压缩 `1,378,466 B`）；`SPI_FLASH_MD5` 一致（`8b1a640bf730b65a8e65063e249a5671`）；`0x10000` 应用头一致；主路径 **`rts_hard_reset`** 一次退出 ROM；自动重连 + **VT100 DSR 探活通过** | **PASS（真 `Success` / 100%）**，UI 显示“设备已恢复正常运行” |

- **原始脱敏通信日志归档**：[`website/research/results/e4/E4-Edge-Mono-20261229-0836.log`](../research/results/e4/E4-Edge-Mono-20261229-0836.log)
- **后续待补齐验收项 [D]**：`CyberTerm-V2.2-Mono.bin` / `CyberTerm-V2.2-4.2C.bin` 归档后的 V2.2 实机验收、Chrome 浏览器实机对照、以及三色屏 `4.2C` 独立实机烧写验收。
