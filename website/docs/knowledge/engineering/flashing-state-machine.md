# 烧写顶层状态机（Flashing State Machine）

> 实现位置：[`website/js/core/orchestrator.js`](../../../js/core/orchestrator.js)

## 1. 核心设计约束 [B][C]

- **单一事实源**：UI 层（`website/js/main.js`）严禁维护独立的连接/烧写布尔标志或自行操作串口，所有状态严格由 `WebFlashOrchestrator` 派发。
- **单调递增 `sessionId` 防竞态**：每次新连接或重置都递增 `sessionId`；任何迟到的异步回调、进度事件或串口断线事件若携带过期 `sessionId` 一律静默丢弃。
- **二次确认绑定**：更换目标板型、更换固件文件或断开重连时，强制撤销已有的二次确认状态，防止“张冠李戴”写入。

## 2. 完整状态流转 [C]

| 状态 | 含义 | 允许出口 |
| --- | --- | --- |
| `Unsupported` | 非 HTTPS / 缺 Web Serial / 缺 Web Crypto | 终态（提示使用桌面 Chrome/Edge + HTTPS） |
| `Idle` | 就绪，未持有活动硬件会话 | `Connecting` |
| `Connecting` | 弹出浏览器串口选择器等待用户授权 | `DetectingMode` / `Idle`（用户取消） |
| `DetectingMode` | 以短超时 `openAndSync("no_reset")` 判断当前已在 ROM 还是运行态 | `VerifyingDevice` / `EnteringBootloader` |
| `EnteringBootloader` | 执行 `1200 bps` touch 并等待重枚举 | `VerifyingDevice`（同源自动捕获） / `AwaitingRomReauth`（首访需二次授权） / `Error`（弹回/占用） |
| `AwaitingRomReauth` | 等待用户点击一次按钮授权重枚举后的 ROM 端口（非错误态） | `VerifyingDevice` / `Idle` |
| `VerifyingDevice` | 核验 Chip ID=9、MAC 关联、非 SDM/未加密、16MB、分区表 SHA-256 | `ReadyToFlash` / `Error` |
| `ReadyToFlash` | 设备身份已验真且单会话锁定，等待选定合规固件 | `AwaitingConfirm` |
| `AwaitingConfirm` | 展示 MAC、板型、固件版本与 SHA-256，要求人工勾选确认 | `Flashing` / `ReadyToFlash` |
| `Flashing` | 全程不关口单会话 `115200 bps` 写 `0x10000`（`eraseAll: false`） | `VerifyingFlash` / `Error` |
| `VerifyingFlash` | 设备端 `SPI_FLASH_MD5` + 读回 `0x10000` `esp_app_desc_t` | `Resetting` / `Error` |
| `Resetting` | 清 `OPTION1[0]` + RTS 主复位（失败单次 RWDT 兜底） | `WaitingAppReconnect` / `WrittenUnconfirmed` |
| `WaitingAppReconnect` | 非引用相等监听 + `450 ms` 去抖等待应用态重枚举 | `VerifyingApp` / `WrittenUnconfirmed` |
| `VerifyingApp` | 发送无副作用 VT100 DSR 探活 | `Success` / `WrittenUnconfirmed` |
| `Success` | Flash 验真 + 重启重连 + VT100 DSR 探活全部通过 | `Idle` |
| `WrittenUnconfirmed` | Flash 已 100% 写入并验真，但自动重启或应用探活未确认（**绝不谎报 `Success`**） | `Idle` |
| `Error` | 任意前置/写入/校验失败，已安全释放句柄并附带恢复步骤 | `Idle` |
