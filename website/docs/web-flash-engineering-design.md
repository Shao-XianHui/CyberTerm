# CyberTerm Web Flash 工程技术设计文档

> **文档状态**：工程基线 V1.0（基于已正式收口的 Phase A / Phase B 真机与源码研究结论 `web-flash-research.md` §0–§13）  
> **适用硬件范围**：仅支持两款 ESP32-S3 设备——黑白屏（`rlcd42-mono`）与三色屏（`rlcd42-tricolor`），不做面向未知芯片的过度抽象。  
> **核心产品目标**：将 USB 模式、1200 bps touch、浏览器二次授权、ROM SYNC、`OPTION1[0]` 清理、复位与版本验证的全部底层复杂性封装在工程师模块内部，让终端用户只看到“插上设备 → 连接 → 选固件 → 烧写 → 完成”的确定、可预期流程。

---

## 1. 总体技术架构

系统保持 **零后端依赖、纯静态 ES Module** 架构（兼容现有静态托管），在保留官方 `website/vendor/esptool-js/bundle.js`（不破坏其哈希可校验性）的前提下，通过独立的核心适配与编排层（`website/js/core/`）隔离所有 ESP32-S3 实机特性与浏览器边界。

```mermaid
flowchart TD
    UI["UI 层 (website/index.html + js/main.js)"] --> ORCH["WebFlashOrchestrator 状态机"]
    ORCH --> DM["1. DeviceManager\n设备配置 / MAC 关联 / 模式判定"]
    ORCH --> SSM["2. SerialSessionManager\n串口生命周期 / 权限 / 去抖 / 禁中途关口"]
    ORCH --> BM["3. BootloaderManager\n1200 bps Touch / 二次授权引导 / ROM SYNC"]
    ORCH --> FE["4. FlashEngine\nesptool-js 适配层 / 看门狗 / 进度 / MD5"]
    ORCH --> RM["5. ResetManager\n清 OPTION1[0] / RTS 主复位 / RWDT 兜底"]
    ORCH --> FV["6. FirmwareVerifier\n镜像预检 / 分区表 / Flash MD5 / 应用探活与版本校验"]

    SSM --> WS["Browser Web Serial API"]
    BM --> SSM
    BM --> FE
    RM --> SSM
    RM --> FE
    FV --> SSM
    FV --> FE
    FE --> VENDOR["website/vendor/esptool-js/bundle.js (未修改官方产物)"]
```

### 第三方库策略
- **保留 `esptool-js@0.8.0` 作为 SLIP / ROM / RAM Stub 通信底层**，不重写 SLIP 与 Stub 加载栈。
- **不在 `vendor/esptool-js/bundle.js` 中打难以维护的魔改补丁**；所有上游缺口统一在 `FlashEngine` / `BootloaderManager` / `ResetManager` 适配层中显式处理：
  1. **绕过错误复位序列**：永不调用 `esptool-js` 内置的 `UsbJtagSerialReset`（与 TinyUSB CDC 状态机方向相反），始终以 `openAndSync("no_reset")` + 固定 `115200 bps` 连接 ROM。
  2. **修正 `UARTDEV_BUF_NO` 常量误判**：在适配层明确 `ESP_ROM_USB_SERIAL_DEVICE_NUM = 4`、`ESP_ROM_USB_OTG_NUM = 3`，不依赖 `esptool-js` 错误常量 `UARTDEV_BUF_NO_USB = 3`。
  3. **长时烧写看门狗保护**：在 USJ 通道（`UARTDEV_BUF_NO == 4`）上传 Stub 烧写前，按 `esptool@5.3.1` `disable_watchdogs()` 关闭 RWDT 并开启 SWD 自动喂狗，防止长时烧写被看门狗复位。
  4. **禁止中途 `changeBaud` 关口重开**：Windows `usbser.sys` 关口隐式 `SET_CONTROL_LINE_STATE` 会在 `OPTION1[0]=0` 时触发 USJ 复位，故全程单会话固定 `115200 bps`。

---

## 2. 顶层状态机设计

状态机是 UI 渲染与并发互斥的唯一事实来源，所有异步回调必须携带单调递增的 `sessionId`，过期回调一律静默丢弃。

```mermaid
stateDiagram-v2
    [*] --> Unsupported: 环境不支持 Web Serial / 非安全上下文
    [*] --> Idle: 环境就绪

    Idle --> Connecting: 用户点击“连接设备”
    Connecting --> DetectingMode: requestPort() 获权
    Connecting --> Idle: 用户取消授权

    DetectingMode --> EnteringBootloader: 判定为运行态 (TinyUSB CDC / 应用探活成功)
    DetectingMode --> VerifyingDevice: 已处于 ROM 态 (ROM SYNC 成功)

    EnteringBootloader --> VerifyingDevice: 1200 bps 触发后同源持久化权限自动捕获 ROM 端口
    EnteringBootloader --> AwaitingRomReauth: Windows 已重枚举 ROM 但浏览器需二次授权
    EnteringBootloader --> Error: 1200 bps 弹回应用态或超时 (提供单次重试 / 手动 BOOT+RESET)

    AwaitingRomReauth --> VerifyingDevice: 用户点击“继续选择下载端口”并授权 COM7/12
    AwaitingRomReauth --> Idle: 用户取消

    VerifyingDevice --> ReadyToFlash: Chip ID=9 + MAC 关联通过 + 分区表匹配
    VerifyingDevice --> Error: 芯片不匹配 / MAC 跨板不一致 / SDM 启用 / 分区表异常

    ReadyToFlash --> AwaitingConfirm: 用户已选合规固件并点击“开始烧写”
    AwaitingConfirm --> Flashing: 用户二次确认目标板型与镜像摘要
    AwaitingConfirm --> ReadyToFlash: 用户取消

    Flashing --> VerifyingFlash: 0x10000 写入完成 (全程单会话不关口)
    VerifyingFlash --> Resetting: 设备端 SPI_FLASH_MD5 与本地 100% 匹配
    VerifyingFlash --> Error: MD5 校验失败

    Resetting --> WaitingAppReconnect: 清 OPTION1[0] + RTS HardReset (或单次 RWDT 兜底) 已断开 ROM
    Resetting --> WrittenUnconfirmed: 复位失败 (Flash 已验真，提示用户手动断电重启)

    WaitingAppReconnect --> VerifyingApp: 去抖后捕获新 SerialPort 重连
    WaitingAppReconnect --> WrittenUnconfirmed: 8s 内未观测到自动重连 (提示检查屏幕)

    VerifyingApp --> Success: VT100 DSR 探活成功且版本一致
    VerifyingApp --> WrittenUnconfirmed: USB 已恢复但应用探活/版本未确认

    Error --> Idle: 用户重置/重连
    Success --> Idle: 开始新任务
    WrittenUnconfirmed --> Idle: 开始新任务
```

---

## 3. 六大核心模块职责与接口设计

### 3.1 `DeviceManager`（`website/js/core/device-manager.js`）
- **职责**：维护双板独立硬件档案、规范化 MAC 与跨模式身份关联、防双板误烧。
- **双板独立配置（不强行统一）**：
  - `rlcd42-mono`：Waveshare ESP32-S3-RLCD-4.2（黑白屏），`chipId=9`，`appOffset=0x10000`，`appMaxSize=3 MiB`，`partitionOffset=0x8000`，`partitionSize=3072 B`，`expectedPartitionSha256="ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9"`。
  - `rlcd42-tricolor`：三色屏 ESP32-S3 独立配置项（预留独立 `expectedPartitionSha256` 与固件校验表，不复用黑白屏哈希，待 E4 三色屏实机核验后填入精确基线）。
- **核心能力**：
  - `normalizeMac(raw)`：将 `44B176A32C08`、`44:B1:76:A3:2C:08`、`44-b1-76-a3-2c-08` 统一归一化为 12 位小写十六进制 `44b176a32c08`。
  - `correlateIdentity(expectedCanonicalMac, observedRomMac)`：若此前已知预期 MAC（例如多设备记忆或同会话重连），则严格 fail-closed 拦截跨板误选；未知时记录首次读出的 ROM Base MAC 作为本会话锚点，用于复位后重连关联。
  - `classifyUsbInfo(portInfo)`：仅将 `VID=0x303A, PID=0x1001` 视为必要过滤提示，**绝不**单凭 VID/PID 判断当前是运行态还是 ROM 态。

### 3.2 `SerialSessionManager`（`website/js/core/serial-session-manager.js`）
- **职责**：统一管理 Web Serial 端口打开、关闭、权限与热插拔事件。
- **关键实机约束固化**：
  1. **防中途关口锁（`sessionLock`）**：当处于 `VerifyingDevice` / `Flashing` / `VerifyingFlash` / `Resetting` 阶段时，**禁止任何 UI 卸载、波特率切换或重连逻辑主动调用 `port.close()`**（规避 Windows `usbser.sys` 关口隐式触发 USJ 复位）。
  2. **非引用相等重连追踪**：基于 B-02b-3b-1 实测（Chromium 重连时分配全新 `SerialPort` 实例 `P3 !== P1`），`waitForReconnect()` 通过 `VID/PID` + 排除当前已失活端口集合来捕获新连接对象，**绝不使用 `ev.target === oldPort`**。
  3. **去抖稳定窗口（`debounceMs = 450`）**：基于 B-02b-3b-2 实测（RWDT 全片复位后二级引导期间会产生 `~68 ms` 短暂 USJ 枚举 `P3` 再切至 `P4`），对复位后收到的 `connect` 事件要求至少稳定保持 `450 ms` 未发生 `disconnect` 才判定为稳态新端口。
  4. **统一单入口释放**：仅在进入 `Resetting` 观测到硬件断开后或错误退出时安全取消 `reader` 并释放句柄。

### 3.3 `BootloaderManager`（`website/js/core/bootloader-manager.js`）
- **职责**：自动探测设备当前处于运行态还是 ROM 态、执行 1200 bps touch 自动进 ROM、处理浏览器权限重授权、完成纯 ROM `ESP_SYNC` 与身份核验。
- **运行态探测与进入 ROM 策略**：
  1. **快速状态判定**：
     - 先尝试在已选端口上以 `115200 bps` 发起短超时（`1200 ms`）纯 ROM `ESP_SYNC`（零 DTR/RTS 复位）：若直接应答，说明设备**已在 ROM 态**，直接进入 `VerifyingDevice`（免 1200 bps、免二次弹窗！）。
     - 若未响应 ROM SYNC，先做 VT100 DSR 探活（可选，不阻断），关闭运行态句柄后进入 1200 bps touch。
  2. **1200 bps touch 判据（固化 B-02b-1 实测规律）**：
     - 调用 `port.open({ baudRate: 1200 })`，不发任何应用数据字节、不调 `setSignals`。
     - **将“`open(1200)` 抛出 `NetworkError` 且 `≤ 1500 ms` 内收到该端口 `disconnect` 事件”判定为触发成功**；仅当 `open(1200)` 报错且未发生 `disconnect` 时，才判定为真串口被占用（`PORT_BUSY`）。
  3. **弹回检测与权限衔接（固化 B-02b-3b-2 Attempt 1 规律）**：
     - 等待重枚举（最长 `2500 ms`），经去抖后检查是否通过同源持久化权限自动捕获到新端口：
       - 若自动捕获到新端口，立即执行 `openAndSync("no_reset")` 校验：
         - **成功**：无缝进入 `VerifyingDevice`（同源二次使用零弹窗！）；
         - **失败（设备弹回运行态 `COM11`）**：明确提示“设备自动进入下载模式未稳定（已弹回应用）”，提供 **1 次人工点击重试** 或 **手动按 `BOOT + RESET` 兜底指引**，绝不无限死循环。
       - 若未自动获权（首次访问源站），转入 `AwaitingRomReauth`，向用户展示极简一步指引：“设备已自动进入下载模式（无需按键），请点击下方按钮在弹窗中选择下载端口继续”。

### 3.4 `FlashEngine`（`website/js/core/flash-engine.js`）
- **职责**：封装 `vendor/esptool-js/bundle.js` 的单会话只读核验、Stub 上传、0x10000 独立应用烧写与设备端 MD5 校验。
- **关键适配与保护**：
  - 始终固定 `115200 bps`，**严禁调用 `changeBaudrate` 导致串口关闭重开**。
  - 读 `UARTDEV_BUF_NO (0x3fcef14c)` 按实测常量 `4 = USB-Serial/JTAG`、`3 = USB-OTG` 准确识别通道。
  - 在 `UARTDEV_BUF_NO == 4` 上传 RAM Stub 前执行看门狗保护（写 `WDTWPROTECT=0x50d83aa1 → WDTCONFIG0=0 → WDTWPROTECT=0`；写 `SWD_WPROTECT=0x8f1d312a → SWD_CONF |= BIT(31) → SWD_WPROTECT=0`），防止大固件烧写超时被看门狗打断。
  - **写范围硬约束**：仅允许写入 `offset = 0x10000`，长度 `<= 3 MiB`，4 字节对齐填充 `0xFF`，**禁止擦除全片（`eraseFlash`）、禁止写入 `0x0` Bootloader 或 `0x8000` 分区表或 NVS/eFuse**。
  - 实时上报节流后的真实字节进度，并挂接 30 s 无进展看门狗（`inactivityWatchdog`）。

### 3.5 `ResetManager`（`website/js/core/reset-manager.js`）
- **职责**：烧写并 MD5 验真完成后，按经 B-02b-3a / B-02b-3b 实测验证的确定性顺序将 ESP32-S3 退出 ROM 并恢复应用态。
- **唯一核验执行链（禁止盲目循环）**：
  1. **清除 `FORCE_DOWNLOAD_BOOT`**：执行 `ESP_WRITE_REG(0x6000812c, 0x00000000, mask=0x00000001)`，立即回读确认 `OPTION1[0] == 0` 且 `GPIO_STRAP_REG[3] == 1`。
  2. **主复位路径（Primary：USB-Serial/JTAG RTS HardReset）**：
     - 保持 ROM 串口打开，发送 `setSignals({ dataTerminalReady: false, requestToSend: true })` → `100 ms` → `setSignals({ dataTerminalReady: false, requestToSend: false })`。
     - 等待该 ROM 端口在打开状态下触发 `disconnect`（超时 `1500 ms`，实测 `561.2 ms`）。
  3. **受控单次兜底（Fallback：ESP-IDF `v5.4.1` RWDT 全片复位）**：
     - 仅当主路径 `1500 ms` 内未观测到 `disconnect`（或当前通道为 `USB-OTG(3)`）时触发 **1 次**：
       - `0x600080b0 ← 0x50d83aa1`（解锁）
       - `0x6000809c ← 2000`（Stage 0 超时）
       - `0x60008098 ← 0xc0012114`（`WDT_EN=1 | STG0=4(RESET_RTC) | CPU/SYS_RST_LEN=1 | CHIP_RESET_EN=1 | WIDTH=20`）
       - `0x600080ac ← 0x80000000`（喂狗）
       - `0x600080b0 ← 0x00000000`（加锁）
     - 等待 `disconnect`（超时 `2000 ms`，实测 `74.8 ms`）。
  4. **审计与安全停止**：每条写入均记入 `writeAuditLog`（地址、原值、新值、mask、原因）；若两条路径均未观测到断开，安全释放句柄并转入 `WrittenUnconfirmed`，提示用户断电重启。

### 3.6 `FirmwareVerifier`（`website/js/core/firmware-verifier.js`）
- **职责**：建立“烧前预检 + 烧后 Flash 验真 + 重启后应用存活与版本校验”三道防线，**绝不把 USB 重新枚举直接等同于应用启动成功**。
- **三道防线**：
  1. **烧前镜像预检**（复用并扩展 `website/js/firmware.js`）：校验文件大小、非合并镜像、`0xE9` 魔数、`Chip ID == 9`、`esp_app_desc_t` 魔数 `0xABCD5432`、段结构、XOR/SHA-256、以及目标板型白名单（黑白屏 / 三色屏独立校验表），并提取镜像内置版本元数据（`version`、`projectName`、`idfVer`、`compileDate/Time`）。
  2. **烧后设备端 Flash 验真（ROM 态完成，复位前）**：
     - 调用 `flashMd5sum(0x10000, paddedLen)` 比对本地 RFC 1321 MD5（必须 100% 匹配，否则直接判 `Error`）。
     - 读取设备端 `0x10000` 前 `288 B`，解析 `esp_app_desc_t`，确认写入 Flash 的应用描述头与本地镜像一致。
  3. **重启后应用存活与版本核验（复位后）**：
     - 经 `SerialSessionManager` 去抖捕获稳定重连的新端口后，打开运行态串口（`115200 bps`），发送 VT100 DSR 探活序列（`ESC[5;1H ESC[6n` → 期望 `ESC[5;1R`）确认 CyberTerm 终端进程已真正响应（而非仅 TinyUSB 底层初始化或卡死）。
     - 若固件后续提供轻量版本查询指令（或启动横幅包含版本串），进一步比对目标版本号；当前固件未输出版本串时，以“Flash MD5 100% 匹配 + `0x10000` `esp_app_desc_t` 匹配 + 重启后 VT100 DSR 探活通过”作为 `Success` 判据；若仅重枚举但 DSR 探活超时，诚实落入 **`WrittenUnconfirmed`（已校验写入，待目视确认屏幕启动）**，绝不谎报 `Success`。

---

## 4. 错误分类与安全恢复矩阵

| 场景 | 错误码 | 系统动作 | 用户可见指引（零底层术语） |
| --- | --- | --- | --- |
| 浏览器不支持 / 非 HTTPS | `UNSUPPORTED_ENV` | 锁定在 `Unsupported` | 请使用桌面版 Chrome 或 Edge，并通过 HTTPS 访问本页面 |
| 串口被其他软件占用 | `PORT_BUSY` | 安全回退 `Idle` | 请关闭串口终端、Arduino IDE 或其他占用设备的标签页后重试 |
| 1200 bps 后弹回应用态 | `BOOTLOADER_BOUNCE` | 停止等待，不自动死循环 | 自动进入升级模式未稳定，可点击“再试一次”，或按住 BOOT 键同时轻按复位键后重连 |
| 首次进 ROM 需浏览器二次授权 | `AWAITING_ROM_REAUTH` | 切入引导态（非错误） | 设备已自动进入升级模式，请点击按钮在弹出窗口中选择升级端口继续 |
| 芯片非 ESP32-S3 / MAC 跨板不匹配 | `DEVICE_MISMATCH` | 立即终止，零写入 | 检测到所选设备与目标板不一致，为防误刷已自动停止 |
| 分区表 SHA-256 不匹配 | `PARTITION_MISMATCH` | 立即终止，零写入 | 设备分区结构与目标型号不符，为保护数据已拒绝写入 |
| 写入中途 USB 断线 | `MID_FLASH_DISCONNECT` | 清理句柄，进入 `Error` | 升级中途断开了数据线；系统引导未损坏，请插稳数据线按住 BOOT 键重新上电后重试 |
| Flash MD5 校验失败 | `FLASH_MD5_MISMATCH` | 立即终止，不自动重启 | 写入校验未通过，请更换稳定 USB 数据线并重新写入 |
| Flash 已验真但自动重启/探活未确认 | `WRITTEN_UNCONFIRMED` | 进入警告态（非 `Success`） | 新固件已完整写入并通过校验，但未能自动确认启动；请查看设备屏幕，如未刷新请重新插拔电源 |

---

## 5. 硬性工程安全边界

1. **绝不擦除全片，绝不写入 `0x0` Bootloader、`0x8000` 分区表、`0x9000` NVS 或 eFuse**。
2. **所有寄存器写操作仅限白名单**：`0x6000812c`（`OPTION1[0]`）、`0x60008098`/`9c`/`ac`/`b0`（RWDT 保护与兜底复位）、`0x600080b4`/`b8`（SWD 自动喂狗保护），每次写入强制记入内存审计日志。
3. **烧写前必须二次确认**：向用户明确展示目标设备型号、固件版本号与 SHA-256 摘要，并强制绑定当前会话 `sessionId`；更换端口或文件立即作废确认态。
4. **日志脱敏与有界存储**：内存日志上限 200 行 / 32 KiB，不收集、不上传任何用户数据，全站零外网请求。
