# CyberTerm Web Flash 分阶段工程实施计划

> **前置条件**：Phase A（源码研究）与 Phase B（B-01 / B-02a / B-02b-1 / B-02b-2 / B-02b-3a / B-02b-3b）已全部收口。  
> **实施策略**：按 E1 → E2 → E3 → E4 四个增量阶段推进；每阶段保持现有静态网站可用且自动化测试 100% 通过，不搞一次性大爆炸重写。

---

## 阶段总览

| 阶段 | 目标 | 是否改动正式界面 | 核心验收门禁 |
| :---: | --- | :---: | --- |
| **E1** | 核心基础设施与底层模块落地（`website/js/core/`） | 否（新增模块，不影响现有页面） | Node 单元测试 100% 通过（覆盖全部 Phase B 边缘场景） |
| **E2** | `FlashEngine`、`FirmwareVerifier` 与 `WebFlashOrchestrator` 状态机集成 | 否（新旧控制器并存，待 E3 切换） | 全链路 Mock Web Serial 端到端单测 100% 通过 |
| **E3** | 正式网站 UI 切换（`website/index.html` + `js/main.js` + `css/site.css`）与双板支持 | 是 | 静态审计 + Playwright 本地无外网/交互 E2E 通过 |
| **E4** | 双板实机验收（黑白屏 + 三色屏）与发布准备 | 仅必要微调 | 黑白屏/三色屏实机完整升级、断线恢复、版本核验全项 PASS |

---

## 阶段 E1：核心底层模块与真机边界封装（立即启动）

### 修改与新增文件
- 新增 `website/js/core/esp32s3-constants.js`：统一管理 ESP32-S3 寄存器地址、掩码、RWDT 常量（`0x50d83aa1`, `2000`, `0xc0012114`）、`UARTDEV_BUF_NO_USJ = 4`、黑白屏/三色屏独立板型配置、超时常量。
- 新增 `website/js/core/device-manager.js`：`DeviceManager`（MAC 归一化、跨模式身份关联、双板配置查找、错板 fail-closed 拦截）。
- 新增 `website/js/core/serial-session-manager.js`：`SerialSessionManager`（Web Serial 生命周期、防中途关口锁、非 `===` 重连对象追踪、`≥ 450 ms` 复位后去抖窗口）。
- 新增 `website/js/core/reset-manager.js`：`ResetManager`（清 `OPTION1[0]` + `GPIO_STRAP[3]` 回读验证 → 主路径 RTS HardReset → 单次受控 RWDT 兜底、写入审计表）。
- 新增 `website/js/core/bootloader-manager.js`：`BootloaderManager`（状态探测、1200 bps touch 容错 `NetworkError + disconnect`、弹回检测、同源持久化自动获权 vs 二次授权引导、纯 ROM SYNC + 身份核验）。
- 新增 `website/tests/core-modules.test.mjs`：覆盖所有核心模块及 Phase B 实机边缘场景的自动化单元测试。

### 自动化测试要求
- `node --test website/tests/core-modules.test.mjs` 全量通过：
  - 模拟 `open({baudRate:1200})` 抛 `NetworkError` + `56 ms` 后 `disconnect` → 判触发成功；
  - 模拟 `open({baudRate:1200})` 抛 `NetworkError` 但无 `disconnect` → 判 `PORT_BUSY`；
  - 模拟 `COM7` 枚举 `196 ms` 后弹回 `COM11` → 准确返回 `BOOTLOADER_BOUNCE`（不死循环）；
  - 模拟重连返回全新 `SerialPort` 对象 `P3 !== P1` → 正确捕获；
  - 模拟 RWDT 复位后 `68 ms` 短暂 `P3` 抖动再出 `P4` → 去抖过滤 `P3`、稳定捕获 `P4`；
  - 模拟激活会话锁期间调用 `close()` → 硬拦截报错；
  - 模拟 RTS 超时不触发断开 → 恰好触发 1 次 RWDT 兜底，且记录全部 6 条写入审计；
  - 模拟 MAC 跨板不匹配 → 立即 fail-closed 拦截。

### 验收标准
- 原有 `website/tests/firmware.test.mjs`、`website/tests/flasher.test.mjs` 保持 100% 通过；新增 `core-modules.test.mjs` 100% 通过；零正式 UI 破坏。

---

## 阶段 E2：`FlashEngine`、`FirmwareVerifier` 与 `WebFlashOrchestrator` 集成

### 修改与新增文件
- 新增 `website/js/core/flash-engine.js`：`esptool-js@0.8.0` 独立适配层（USJ 看门狗禁用、单会话 `115200 bps` 烧写、真实进度节流、30 s 无进展超时、MD5 与 `0x10000` 头回读）。
- 新增 `website/js/core/firmware-verifier.js`：复用 `js/firmware.js` 并扩展双板配置校验、Flash MD5 验真、重启后 VT100 DSR 探活与版本检查。
- 新增 `website/js/core/orchestrator.js`：`WebFlashOrchestrator` 顶层状态机（完整串联 `DeviceManager` / `SerialSessionManager` / `BootloaderManager` / `FlashEngine` / `ResetManager` / `FirmwareVerifier`）。
- 新增 `website/tests/orchestrator.test.mjs`：模拟完整端到端流程（含首次访问二次授权、二次访问零弹窗全自动、1200 bps 弹回、RTS 成功、RWDT 兜底、中途断线、MD5 失败、DSR 超时降级 `WrittenUnconfirmed`）。

### 自动化测试要求
- `node --test website/tests/*.test.mjs`（除 Windows CRLF 基线问题另行在 E3 一并核验 `.gitattributes`）全部通过。

### 验收标准
- 端到端 Mock 覆盖全部 17 个状态转移与全部 9 类错误码，零未捕获 Promise 异常，零悬挂串口锁。

---

## 阶段 E3：正式网站界面集成与 Playwright E2E 验证

### 修改与新增文件
- 修改 `website/index.html`：接入清晰的两步/一键式用户引导（设备板型选择、自动进下载模式进度、首次访问二次授权极简卡片、真实进度条、错误与手动恢复折叠指引、隐藏底层术语）。
- 修改 `website/js/main.js`：切换到 `WebFlashOrchestrator`，保留安全 `textContent` 渲染与有界脱敏日志。
- 修改 `website/css/site.css`：新增二次授权引导卡与状态指示样式。
- 修复 `website/index.html` `/favicon.ico` 404（添加内联 SVG data URI icon，零外网请求）并评估 `.gitattributes` 锁定 `website/vendor/esptool-js/*` 为 `eol=lf` 使 `static-audit.test.mjs` 在 Windows 下全绿。
- 更新 `website/tests/flasher.test.mjs` 与 `website/research/playwright/` E2E 测试。

### 自动化测试要求
- `node --test website/tests/firmware.test.mjs website/tests/core-modules.test.mjs website/tests/orchestrator.test.mjs website/tests/static-audit.test.mjs` 全量通过。
- Playwright 在本地 Chrome + Edge 启动正式页面，验证零控制台错误、零未捕获异常、零外网请求、完整 Mock UI 交互流程通过。

---

## 阶段 E4：真实硬件双板验收（需维护者现场配合）

### 实机测试清单
1. **黑白屏（`44:B1:76:A3:2C:08`）端到端测试**：
   - 运行态 `COM11` 一键连接 → 自动 1200 bps 进 ROM → 首次授权 / 二次免弹窗 → 同版本 `V1.9.5`（或指定版本）烧写 → MD5 验真 → RTS HardReset 自动恢复 `COM11` → DSR 探活与目视屏幕确认；
   - Chrome `159` 与 Edge `159` 双浏览器实测；
   - 异常演练：中途拔线后手工 `BOOT + RESET` 恢复烧写。
2. **三色屏（`E8:F6:0A:A7:A1:B8`）独立实机建档与验收**：
   - 物理隔离黑白屏，采集三色屏只读 ROM 分区表 SHA-256 与 Flash 信息，写入 `rlcd42-tricolor` 独立板型配置；
   - 验证把黑白屏固件选给三色屏时 fail-closed 拦截生效；
   - 验证双板同时插在主机上时的 MAC 防误烧拦截。

### 最终上线验收标准
- 黑白屏与三色屏在 Chrome & Edge 下均完成至少 1 次完整端到端无按键升级并通过 MD5 + DSR + 目视屏幕验收。
- 全部自动化单测与静态审计 100% 通过，`website/vendor/esptool-js/bundle.js` 保持原版可校验。
