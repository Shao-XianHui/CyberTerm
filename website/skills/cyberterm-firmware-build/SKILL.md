---
name: cyberterm-firmware-build
description: 执行或衔接 CyberTerm 双目标（Mono 黑白屏 + 4.2C 三色屏）ESP32-S3 固件构建、CTFW1 身份校验、成对发布归档及网站白名单 SHA-256 同步。
---

# CyberTerm 双目标固件构建、验证与发布技能（cyberterm-firmware-build）

## 1. 适用场景
- 构建并离线检验 **Mono（黑白屏）** 与 **4.2C（三色屏）** 成对 ESP32-S3 应用固件（例如生成 V2.2 正式 `.bin` 对）；
- 校验 `CTFW1|<ver>|<Mono|4.2C>|<commit>|<dirty>|<ping><scp>` 嵌入式身份标记、版本对应的分区表与 SHA-256；
- 将已验收的正式双板固件 SHA-256 登记同步到 `website/js/firmware.js` 白名单。

## 2. 前置条件
- 同步阅读根目录 [`skills/cyberterm/SKILL.md`](../../../skills/cyberterm/SKILL.md)、[`skills/cyberterm/references/releases.md`](../../../skills/cyberterm/references/releases.md) 与 [`website/docs/E4-ACCEPTANCE.md`](../../docs/E4-ACCEPTANCE.md)；
- 如涉及修改固件源码或新增命令，必须先按根目录 [`AGENTS.md`](../../../AGENTS.md) 完成 DSL 优先审查；
- 确认当前分支已同步目标版本源码（例如 V2.2 位于 `origin/main` `96b0c7c` / tag `V2.2` `8d886107`），且工作区干净（`CT_GIT_DIRTY=0`）。

## 3. 工具和环境
- Windows x64 + PowerShell 7 + `.\cyberterm.ps1` + Arduino CLI `1.6.1` + ESP32 Arduino `3.3.12` + Python 3.12 + Node.js `>= 20`；
- 中间构建产物落盘在被 `.gitignore` 忽略的 `.cyberterm/build/CyberTerm/`（Mono）与 `.cyberterm/build/CyberTerm-4.2C/`（4.2C）。

## 4. 标准操作流程
1. **环境检查与离线回归（不连硬件）**：
   ```powershell
   .\cyberterm.ps1 Doctor
   .\cyberterm.ps1 Test
   ```
2. **分别构建并离线核验双目标固件（按版本采用默认特性）**：
   ```powershell
   # 黑白屏（Mono）
   .\cyberterm.ps1 Build -Board Mono -DefaultFeatures
   .\cyberterm.ps1 Plan -Board Mono

   # 三色屏（4.2C）
   .\cyberterm.ps1 Build -Board 4.2C -DefaultFeatures
   .\cyberterm.ps1 Plan -Board 4.2C
   ```
   核验每个产物均包含唯一 DROM 标记 `CTFW1|<ver>|<Mono|4.2C>|<40-hex-commit>|0|<ping><scp>`、对应版本默认特性与大小上限（V2.6 起 4 MiB，此前 3 MiB）、合法 `0xE9` / `Chip ID=9` / `esp_app_desc_t` / XOR / 内置 SHA-256。
3. **成对归档发布（须维护者批准）**：
   - 将审核通过的镜像对归档为 `build/CyberTerm-V<ver>-Mono.bin` 与 `build/CyberTerm-V<ver>-4.2C.bin`，并同步追加到 `build/README.md`；
   - 运行 `.\cyberterm.ps1 CheckReleases` 核验所有历史行与新行 SHA-256 一致。
4. **双板实机通过并正式发布后同步网站校验白名单**。候选不得登记。详见[成对发布](../../../skills/cyberterm/references/releases.md)。：
   - 在 `website/js/firmware.js` 的 `KNOWN_RELEASE_IMAGES` 登记两个新镜像的精确 SHA-256、字节数与 `board`（`rlcd42-mono` / `rlcd42-tricolor`）；
   - 核对 `website/js/core/esp32s3-constants.js`。自 V2.6 起两板共用 `ct_16m_ota4m_v1`，均要求 `app0` 启动。历史布局只用于对应旧版。参见[工程工具](../../../CyberTerm/tools/README.md)。
   - 运行 `cd website && npm run test:unit && npm run test:all` 验证通过。

## 5. 自动化测试命令
```powershell
.\cyberterm.ps1 CheckReleases
Set-Location website
npm run test:unit
# 仅 E4 V2.2 历史基线使用 npm run test:hardware，不适用于当前布局
```

## 6. 安全边界
- **严禁**拿旧版镜像（如 V1.9.5、V2.1）冒充 V2.2 验收产物；
- **严禁**把重新编译但未实测的脏提交二进制（`CT_GIT_DIRTY=1`）登记为正式发布镜像；
- **严禁**跨板互刷或跨布局直接升降级。仅 V2.5 及以前按 Mono 3 MiB `app0` 与 4.2C 原厂 8 MiB `factory` 区分旧表。
- **严禁**未经维护者授权修改正式固件源码或覆盖既有 `build/CyberTerm-V*.bin`。

## 7. 常见故障及恢复方法
- **Web 端提示 `UNLISTED_IMAGE` 但已识别 `CTFW1|V2.2|Mono`**：说明镜像结构与板型标记合法，但尚未将正式 SHA-256 登记入 `website/js/firmware.js` 白名单；待正式归档后登记即可（本地开发板调试请用 `.\cyberterm.ps1 FlashDirect`）。
- **报 `BOARD_FIRMWARE_MISMATCH`**：所选 `.bin` 内置 `CTFW1` 板型与界面所选板型冲突，切换正确板型或更换对应 `.bin`。

## 8. 验收标准
- `build/CyberTerm-V<ver>-Mono.bin` 与 `build/CyberTerm-V<ver>-4.2C.bin` 字节数、SHA-256、`CTFW1` 标记与 `build/README.md` 100% 一致；
- `cd website && npm run test:unit` 全部通过（含双向跨板阻断与版本分区匹配用例）。

## 9. 相关知识文档链接
- [E4 V2.2 双板验收基线](../../docs/E4-ACCEPTANCE.md)
- [双板硬件档案与差异](../../docs/knowledge/hardware/board-profiles.md)
- [三道防线固件校验与版本确认](../../docs/knowledge/engineering/firmware-verification.md)
