# CyberTerm Web Flash 项目知识库

> **目标**：将 CyberTerm ESP32-S3 Web 固件烧写从源码研究、双板实机验证到工程架构、测试门禁与生产部署的全部核心资产结构化沉淀，作为**不依赖聊天记录的单一长期事实源**。

---

## 证据分级标准（全库强制执行）

本知识库所有技术结论均显式标注证据等级，严禁将推断写成实测事实：

- **[A] 真实硬件实测**：经黑白屏（`ESP32-S3-RLCD-4.2`，MAC `44:B1:76:A3:2C:08`）或三色屏（`ESP32-S3-Touch-RLCD-4.2C`，MAC `E8:F6:0A:A7:A1:B8`）与真实桌面 Chrome/Edge 实测并归档原始证据的事实。
- **[B] 官方源码或文档证实**：经 ESP-IDF `v5.4.1`、Arduino-ESP32 `3.3.12`、ESP32-S3 TRM、`esptool@5.3.1` 或 `esptool-js@0.8.0` 精确版本源码核验的机制。
- **[C] 源码分析或模拟推断**：基于静态代码分析、单元测试或 Mock 状态机推导的行为与边界。
- **[D] 尚待实机验证**：尚未在目标真实硬件或真实生产服务器上完成闭环验证的事项（例如阶段 E4 双板实机烧写、`vimer.top` 正式部署）。

---

## 目录索引

### 1. 架构与身份（`architecture/`）
- [Web 烧写系统架构](architecture/web-flasher-architecture.md) — 纯静态架构、6 大核心模块、第三方 `esptool-js` 适配边界。
- [跨模式设备身份关联](architecture/device-identity.md) — 序列号格式差异、ContainerId 漂移、eFuse Base MAC 锚定与双板防误烧。

### 2. 硬件与 USB 底层（`hardware/`）
- [ESP32-S3 双 USB 模式与 1200 bps Touch](hardware/esp32s3-usb-modes.md) — TinyUSB CDC vs USB-Serial/JTAG、PID `0x1001` 碰撞、`open(1200)` `NetworkError` 判定、`UARTDEV_BUF_NO=4` 实证。
- [ESP32-S3 复位机制与寄存器实证](hardware/usb-reset-mechanisms.md) — `RTC_CNTL_OPTION1_REG` 与 `GPIO_STRAP_REG`、RTS HardReset vs RTC RWDT 实机对比、中途关口隐式复位风险。
- [双板硬件档案与差异](hardware/board-profiles.md) — 两板独立身份、V2.6 起的统一布局与历史分区条件。

### 3. 工程实现（`engineering/`）
- [烧写顶层状态机](engineering/flashing-state-machine.md) — 全链路状态转移、并发会话互斥与 `WrittenUnconfirmed` 诚实边界。
- [三道防线固件校验与版本确认](engineering/firmware-verification.md) — 镜像预检、`0x8000` 分区表、设备端 `SPI_FLASH_MD5`、应用描述头与 VT100 DSR 探活。
- [浏览器 Web Serial 生命周期与权限](engineering/browser-serial-lifecycle.md) — 首访二次授权、同源持久化权限、非 `===` 重连与 450 ms 去抖窗口。
- [异常分类与错误恢复策略](engineering/error-recovery.md) — 1200 bps 弹回、串口占用、中途断线与手工 `BOOT + RESET` 恢复。

### 4. 测试体系（`testing/`）
- [本地生产模拟环境](testing/local-testing.md) — 本地 HTTPS + HTTP(301)、Nginx 安全响应头等效、16 文件白名单隔离与一键命令。
- [单元与 Mock 测试边界](testing/mock-testing.md) — Node 零依赖测试、Playwright 模拟流与“绝不以 Mock 替代真机”红线。
- [双板实机验收标准](testing/hardware-acceptance.md) — 阶段 E4 单板隔离、人工确认暂停门禁与记录模板。

### 5. 生产部署与运维（`deployment/`）
- [vimer.top 生产部署规范](deployment/production-deployment.md) — `deploy-vimer.mjs` 8 步安全发布、`inplace` vs `symlink`、Nginx 与 HTTPS 核验。
- [故障自动回滚与手工秒级恢复](deployment/rollback.md) — 4 类故障注入自动回滚机制与生产手工恢复命令。

---

---

## 代码模块、测试用例与原始真机证据追溯索引

| 知识主题 | 对应工程源码模块 | 对应自动化测试用例 | 原始实机证据 / 官方来源 |
| --- | --- | --- | --- |
| 架构与第三方库适配 | `js/core/flash-engine.js`, `vendor/esptool-js/bundle.js` | `tests/static-audit.test.mjs`, `tests/core-modules.test.mjs` | `vendor/MANIFEST.md`, `web-flash-research.md` §1–§4 |
| 跨模式设备身份与 MAC | `js/core/device-manager.js`, `js/core/esp32s3-constants.js` | `tests/core-modules.test.mjs` | `research/results/raw/B01-20261229-010653.json`, `B02a-20261229-014516.json` |
| 双 USB 模式与 1200 bps | `js/core/bootloader-manager.js`, `js/core/esp32s3-constants.js` | `tests/core-modules.test.mjs`, `tests/orchestrator.test.mjs` | `research/results/b02b/raw/B02b1-Edge-20261229-021137.json`, `B02b3b2-...-step2-bounce.log` |
| 复位机制与寄存器实证 | `js/core/reset-manager.js`, `js/core/esp32s3-constants.js` | `tests/core-modules.test.mjs` | `research/results/b02b2/raw/B02b2-Edge-20261229-022224.json`, `b02b3a/raw/B02b3a-Edge-20261229-023517.json`, `b02b3b/raw/B02b3b{1,2}-*.json` |
| 双板档案与按版本校验分区 | `js/firmware.js`, `js/core/esp32s3-constants.js`, `js/core/firmware-verifier.js` | `tests/firmware.test.mjs`, `tests/core-modules.test.mjs` | `origin/main:CyberTerm/tools/direct.py`, `origin/main:CyberTerm/tools/firmware.py`, `origin/main:docs/hardware/ESP32-S3-Touch-RLCD-4.2C.md` |
| 状态机、串口与错误恢复 | `js/core/orchestrator.js`, `js/core/serial-session-manager.js`, `js/main.js` | `tests/orchestrator.test.mjs`, `tests/flasher.test.mjs`, `research/playwright/e3-site-e2e.mjs` | `research/results/b02b3a/raw/*.json`, `b02b3b/raw/*.json` |
| 本地生产等效与部署回滚 | `local-prod/{server,cli,hardware-preflight}.mjs`, `deploy/deploy-vimer.mjs` | `tests/local-prod.test.mjs`, `tests/deploy.test.mjs`, `research/playwright/e3-site-e2e.mjs` | `deploy/nginx-vimer.top.conf`, `deploy/DEPLOY.md` |

## 原始真机证据溯源

- 总研究报告（Phase A & B 已收口）：[`website/docs/web-flash-research.md`](../web-flash-research.md)
- 工程技术设计基线：[`website/docs/web-flash-engineering-design.md`](../web-flash-engineering-design.md)
- E4 V2.2 双板实机验收基线：[`website/docs/E4-ACCEPTANCE.md`](../E4-ACCEPTANCE.md)
- 质量门禁规范：[`website/docs/QUALITY-GATES.md`](../QUALITY-GATES.md)
- 版本库治理与逐文件审计：[`website/docs/REPOSITORY-HYGIENE.md`](../REPOSITORY-HYGIENE.md)、[`website/docs/REPOSITORY-AUDIT.md`](../REPOSITORY-AUDIT.md)
- 可执行工程技能库（7 项）：[`website/skills/README.md`](../../skills/README.md)

---

## 外部知识库同步说明（如 Notion / Obsidian / Antigravity 全局知识库）

截至 2026-12-29 核查，当前环境**未连接外部云端知识库插件**（`list_plugin_accounts` 无已登录外部连接器，本地 `C:\Users\13206\.gemini\antigravity\knowledge\` 仅含内部锁文件）。因此本知识库以**标准自包含 Markdown 树**交付在仓库内，可直接导入任意外部系统：

- **导入根目录**：`website/docs/knowledge/`（共 15 个标准 Markdown 文件，全部使用相对链接，无外部图床或平台私有语法）。
- **同步到 Obsidian**：直接将 `website/docs/knowledge/` 作为 Vault 子目录软链接或复制到目标 Vault 的 `Projects/CyberTerm-WebFlash/`。
- **同步到 Notion**：在目标 Workspace 使用 `Import → Markdown & CSV` 导入整个 `website/docs/knowledge/` 压缩包，保留目录层级与相对链接。
- **同步到 Antigravity 技能自动发现**：参见 [`website/skills/README.md`](../../skills/README.md) 的 `.agents/skills/` 或 `~/.gemini/config/skills/` 映射指南。
