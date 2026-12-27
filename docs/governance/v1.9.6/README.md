# CyberTerm V1.9.6 知识治理总索引与交付记录

- **里程碑**：CyberTerm V1.9.6 — Knowledge Refinement（知识精炼与发展规划）
- **日期**：2026-12-27
- **实施分支**：`refactor/v1.9.6-knowledge`（起点基线 `e0a8d9c83e17a3c24c9b1f57b8c6b5736ff302e4`）
- **正式固件状态**：**仍为 V1.9.5**（已发布镜像 `build/CyberTerm-V1.9.5.bin` 对应 `2c3ad45`，SHA-256 `8300eff81daf9b06d64dd2f53388fbf60d26b18a23721aebecea9e60770dcdc3`；本版零固件/代码/测试/工具/镜像改动）

---

## 一、V1.9.6 全套交付物索引

### 1. 重构后的长期权威文档
- [README.md](../../../README.md) — 项目总览与任务式入口导航
- [AGENTS.md](../../../AGENTS.md) — AI 智能体最小强制契约、DSL 九问、文件归属门禁与渐进导航
- [CONTRIBUTING.md](../../../CONTRIBUTING.md) · [PR 模板](../../../.github/pull_request_template.md) · [功能设计模板](../../功能设计模板.md)
- [docs/README.md](../../README.md) — 按读者任务组织的文档总导航
- [docs/REPOSITORY_STRUCTURE.md](../../REPOSITORY_STRUCTURE.md) — **唯一权威《仓库结构与文件归属规范》**
- [docs/产品策划书.md](../../产品策划书.md) · [docs/技术开发路线图.md](../../技术开发路线图.md)（止于 V3.0） · [docs/探索与创意.md](../../探索与创意.md)（独立创意池）
- [docs/architecture/系统架构与工程契约.md](../../architecture/系统架构与工程契约.md) — 三层工程知识、架构边界与持久化/安全/Feature/历史契约
- [docs/quality/测试验收与证据分级.md](../../quality/测试验收与证据分级.md) — 五级证据模型、已知技术局限与未决问题追踪清单
- [docs/独立联网终端.md](../../独立联网终端.md) · [docs/开发环境.md](../../开发环境.md) · [docs/设备标识.md](../../设备标识.md) · [docs/国际化.md](../../国际化.md) · [docs/CHANGELOG.md](../../CHANGELOG.md)
- [docs/history/README.md](../../history/README.md) — V0.2 原稿、V1.0 指南、V1.9.2 DSL 审查与 V1.1–V1.9.4 历史版本完整归档索引
- [skills/cyberterm/SKILL.md](../../../skills/cyberterm/SKILL.md) — 去硬编码盘符、厂商无关的任务式技能路由

### 2. V1.9.6 治理专项档案（本目录）
- [00-precheck-review.md](00-precheck-review.md) — 实施前检查报告（`e0a8d9c` 增量评审、三基线区分与 `SshTest`/`CheckReleases` 实测）
- [01-asset-inventory.md](01-asset-inventory.md) — 阶段 A：251 文件完整资产盘点清单、`.cyberterm/` 缺口登记与旧 PDF 逐页核验记录
- [02-knowledge-matrix.md](02-knowledge-matrix.md) — 阶段 B：11 项冲突登记表与 33 组核心知识原子 16 字段迁移追踪矩阵
- [03-target-plan.md](03-target-plan.md) — 阶段 C：目标知识体系、目录结构与分批迁移方案
- [04-integrity-audit.md](04-integrity-audit.md) — 阶段 E：两轮独立新上下文逐文件完整性评审报告（最终 `P0=0, P1=0, P2=0`）
- [05-cross-agent-eval.md](05-cross-agent-eval.md) — 阶段 F：双独立新上下文 9 项跨智能体工程与文件归属验证报告

---

## 二、K01–K15 验收总表

| ID | 验收项 | 最终结论 | 核验依据 |
|---|---|---|---|
| **K01** | 基线完整 | **通过** | 基线 `e0a8d9c` 全树 251/251 跟踪文件 100% 登记处置，非跟踪 `.cyberterm/` 缺口显式登记 |
| **K02** | 知识覆盖 | **通过** | 33 组主知识原子完整覆盖全部关键知识领域，未映射数为 0 |
| **K03** | 防遗漏 | **通过** | 独立审阅者直接对照基线原文逐文件复核，17 份归档重命名文档 0 行正文丢失 |
| **K04** | 语义完整 | **通过** | 数字、默认值、否定约束、异常与降级路径、理由、版本及证据等级无未批准变更 |
| **K05** | PDF/图表 | **通过** | 12 页图文核验 + 独立二进制流/生成器/归档交叉复核确认无独有信息后退出两份 PDF，保留 `render_docs.py` |
| **K06** | 当前事实 | **通过** | 显式区分 `2c3ad45` 发布镜像、`e0a8d9c` 最新源码与 V1.9.6 治理三基线，保留 V1.9.5 未实机验收状态 |
| **K07** | 可导航 | **通过** | 全仓库 `.md` 相对文件断链 = 0、相对锚点断链 = 0、过时纯文本旧路径 = 0，43 处私有引用缺口已明示 |
| **K08** | 唯一来源 | **通过** | 全部专题具备唯一权威文档，入口引用不复制，历史快照物理隔离并加警示 |
| **K09** | 安全 | **通过** | 0 秘密泄露、0 硬编码本地盘符、安全/信任/烧录授权/恢复与局限约束完整保留 |
| **K10** | 不改行为 | **通过** | 代码/测试/工具/主机配置/脚本/`build/` 镜像 Git blob 100% 零变更；`CheckReleases` 与 `.\cyberterm.ps1 Test`（704/704、210 矩阵 × 4 变体、752 双语）全部通过 |
| **K11** | 路线图 | **通过** | V2.0/V3.0（含 `vimer.top` 与《终端之外》LaTeX 唯一源）完整、V4.0 仅候选、V5.0+ 未定义、`docs/探索与创意.md` 独立 |
| **K12** | 跨智能体 | **通过** | 双独立新上下文（主模型档位 + 轻量模型档位）零提示 9/9 全通过、0 安全/事实错误；已如实注明同模型家族局限，不宣称跨厂商验证 |
| **K13** | 独立评审 | **通过** | 独立只读审阅者两轮评审闭环完整（首轮 6 项 P2 → 修复 → 复审 P0=0/P1=0/P2=0） |
| **K14** | 回退与交付 | **通过** | 全部交付物可访问、按阶段独立小提交保留完整历史、基线 `e0a8d9c` 可随时无损回退、未决问题单列 |
| **K15** | 结构与持续治理 | **通过** | `docs/REPOSITORY_STRUCTURE.md` 唯一权威、README/AGENTS/PR 模板/SKILL/设计模板一致、构建与 `run.py` 路径不变、6 类新建归属情景双验证通过 |

---

## 三、分批变更记录与回退说明

分支 `refactor/v1.9.6-knowledge` 自基线 `e0a8d9c` 起的全部提交均按阶段原子切分（不含任何强推或历史重写）：

1. `7b56b56` — 阶段 A–C：实施前检查报告、251 文件资产盘点、知识追踪矩阵与迁移方案
2. `3d08ab5` — 阶段 D-1a：历史资产无损归档（V0.2 原稿、V1.0 指南、V1.9.2 DSL 审查、V1.1–V1.9.4）与链接修复
3. `b2f63a2` — 阶段 D-1b：新增 `REPOSITORY_STRUCTURE.md`、`探索与创意.md`，升级 `产品策划书.md` 与 `技术开发路线图.md`
4. `c5b6525` — 阶段 D-2：新增 `系统架构与工程契约.md` 与 `测试验收与证据分级.md`，精炼用户指南、硬件环境、标识、国际化、模板与 CHANGELOG
5. `798a21d` — 阶段 D-3：更新 `README.md`、`AGENTS.md`、`CONTRIBUTING.md`、PR 模板、`docs/README.md`、`SKILL.md` 及子目录说明，退出两份已核验 PDF
6. `b37e125` — 修正冲突表字面链接写法
7. `1c3399d` — 阶段 E 首轮评审修复：清零全部 6 项 P2 与 P3-01
8. 本次收尾提交 — 落盘阶段 E/F/G 最终审计、跨智能体验证与总索引报告

**安全回退方式**：如需完整回到 V1.9.6 治理前状态，在 `main` 上执行 `git revert -m 1 <merge-commit>` 或另开分支检出基线 `git checkout -b rollback/pre-v1.9.6 e0a8d9c`，即可 100% 恢复治理前工作树（含原始 PDF）。

---

## 四、未决问题清单（需后续独立任务跟进）

完整追踪见 [测试验收与证据分级 §四](../../quality/测试验收与证据分级.md#四未决问题与待办追踪清单) 与 [实施前检查报告](00-precheck-review.md)：

1. **`OPEN-01`（高优 · 独立 V1.9.5 收尾修复）**：`e0a8d9c` 的 `canAutoSwitchInput()` 未排除 `StandbyPage`（BLE 重连切回时绕过待机唤醒 PIN 锁并泄漏 `setStandbyPower` 状态），且漏排除密码/PIN/表单/确认页/扫描/LocalShell/命令栏等活跃态；
2. **`OPEN-02`（中 · 独立 V1.9.5 收尾修复）**：`RebootConfirm` 确认 `y` 时仅复核 `anySshActive()` 未对称复核其他忙碌状态，`LocalShellPage` 失败时 PC 协议模式遗漏 `pcFeedback.emitStatus(r)`；
3. **`OPEN-03`（发布对齐）**：`OPEN-01/02` 修复后统一决定是否刷新 V1.9.5 正式发布镜像或发 V1.9.5.1 并同步资源统计；
4. **`OPEN-04`（实机验证）**：完成 `docs/V1.9.5实机验收.md` T01–T36 实机验收与 72h 长稳测试；
5. **`OPEN-05` / `OPEN-06`**：根目录正式开源 `LICENSE` 决策；V2.0 启动前核实微雪三色全反射屏硬件规格。
