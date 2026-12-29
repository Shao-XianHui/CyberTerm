# CyberTerm Web Flash 工程技能库（Project Skills Library）

> **设计目标**：让未来的 AI 智能体或工程师**完全不依赖历史聊天记录**，即可按确定、可审计、安全可控的标准流程完成 CyberTerm 网站开发、本地生产等效测试、Linux 云端开发、双目标固件构建衔接、双板实机验收、生产部署与版本库维护。

---

## 技能清单与分工（共 7 项）

| 技能名称 | 路径 | 核心职责 | 与根目录 `skills/cyberterm/` 关系 |
| --- | --- | --- | --- |
| `cyberterm-web-development` | [`cyberterm-web-development/SKILL.md`](cyberterm-web-development/SKILL.md) | 网站前端与 `js/core/` 开发、状态机、Chrome/Edge 自动化 E2E | 互补（覆盖 Web 侧工程） |
| `cyberterm-local-prod-testing` | [`cyberterm-local-prod-testing/SKILL.md`](cyberterm-local-prod-testing/SKILL.md) | 本地生产等效 HTTPS/301/CSP/404 模拟环境启停与验证 | 专职本地零部署验证 |
| `cyberterm-linux-cloud-dev` | [`cyberterm-linux-cloud-dev/SKILL.md`](cyberterm-linux-cloud-dev/SKILL.md) | Linux 云端容器 / CI / WSL 无硬件开发、跨平台 LF 审计与 Nginx 验证 | 专职 Linux 云端规范 |
| `cyberterm-firmware-build` | [`cyberterm-firmware-build/SKILL.md`](cyberterm-firmware-build/SKILL.md) | 双目标（Mono + 4.2C）固件构建、`CTFW1` 校验、成对发布与白名单同步 | 复用并衔接 `skills/cyberterm/` |
| `cyberterm-hardware-testing` | [`cyberterm-hardware-testing/SKILL.md`](cyberterm-hardware-testing/SKILL.md) | 只读 PnP 预检、单板隔离、人工确认暂停门禁、E4 V2.2 双板实机烧写验收 | 专职 Web Serial 硬件验收 |
| `cyberterm-production-deployment` | [`cyberterm-production-deployment/SKILL.md`](cyberterm-production-deployment/SKILL.md) | `vimer.top` 8 步安全部署（`inplace` / `symlink`）、HTTPS 核验与秒级回滚 | 专职生产上线与运维 |
| `cyberterm-repository-maintenance` | [`cyberterm-repository-maintenance/SKILL.md`](cyberterm-repository-maintenance/SKILL.md) | 四类文件治理、vendor 二进制保护、引用关系核查与 `TheHolyGrail/` 保护 | 专职仓库清洁与跨平台一致 |

---

## 外部技能库与知识库同步方案（如实记录，不虚报）

截至 2026-12-29 核查结果：
- 仓库根目录已保留既有 [`skills/cyberterm/SKILL.md`](../../skills/cyberterm/SKILL.md)（未修改）；
- 当前环境**未登录任何外部云端知识库或技能插件连接器**，未自动写入外部系统，亦未启用 `.agents/skills/` 自动加载。

### 精确待导入文件清单（可直接一键同步至 Antigravity / Obsidian / Notion）

**技能库（7 个标准 `SKILL.md`）**：
1. `website/skills/cyberterm-web-development/SKILL.md`
2. `website/skills/cyberterm-local-prod-testing/SKILL.md`
3. `website/skills/cyberterm-linux-cloud-dev/SKILL.md`
4. `website/skills/cyberterm-firmware-build/SKILL.md`
5. `website/skills/cyberterm-hardware-testing/SKILL.md`
6. `website/skills/cyberterm-production-deployment/SKILL.md`
7. `website/skills/cyberterm-repository-maintenance/SKILL.md`

**知识库（15 个标准 Markdown，位于 `website/docs/knowledge/`）** + **验收与治理基线（4 篇：`E4-ACCEPTANCE.md`、`QUALITY-GATES.md`、`REPOSITORY-HYGIENE.md`、`REPOSITORY-AUDIT.md`）**。

**Antigravity 自动发现启用方式**（由维护者择机执行）：
- 工作区共享：在仓库根创建 `.agents/skills/` 并复制/链接以上 7 个技能目录（或配置 `.agents/skills.json`）；
- 本机全局：复制至 `~/.gemini/config/skills/`。
