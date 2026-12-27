# CyberTerm V1.9.6 阶段 C：目标知识体系、目录结构与分批迁移方案

- 基线提交：`e0a8d9c83e17a3c24c9b1f57b8c6b5736ff302e4`
- 实施分支：`refactor/v1.9.6-knowledge`
- 约束基线：零代码/零测试/零工具/零构建脚本/零发布镜像改动（K10）；`CyberTerm/tests/commands/run.py` 硬编码读取的 `docs/V1.9.5交互审计.md` 与 `docs/V1.9.5命令兼容矩阵.md` 保持原位不动。

---

## 一、目标知识体系逻辑分层（按读者任务组织）

| 知识层次 | 面向读者 | 唯一权威位置（Single Source of Truth） | 其他入口处理方式 |
|---|---|---|---|
| **产品与规划** | 用户、贡献者、AI | `docs/产品策划书.md`、`docs/技术开发路线图.md`、`docs/探索与创意.md` | 根 `README.md` 与 `docs/README.md` 摘要导航；V0.2 原文归档于 `docs/history/planning-v0.2/` |
| **仓库与治理** | 贡献者、维护者、AI | `docs/REPOSITORY_STRUCTURE.md`、`docs/governance/v1.9.6/` | 根 `README.md`、`AGENTS.md`、PR 模板链接；`SKILL.md` 引用不复制 |
| **架构与契约** | 开发者、AI | `docs/architecture/系统架构与工程契约.md`、`docs/设备标识.md`、`docs/国际化.md`、`docs/功能设计模板.md` | `AGENTS.md` 提供最小规则与链接；不复制大段实现细节 |
| **交互与命令** | 开发者、评审者、AI | `AGENTS.md`（DSL 九问与原则）、`skills/cyberterm/references/interaction.md`（Vi/对象/反馈原则）、`docs/V1.9.5交互审计.md`、`docs/V1.9.5命令兼容矩阵.md` | 严禁复制两份相同规则；保持 `V1.9.5` 审计与矩阵原路径兼容 `run.py` |
| **使用与工程** | 使用者、贡献者、AI | `docs/独立联网终端.md`（当前操作指南）、`docs/开发环境.md`、`CONTRIBUTING.md`、`CyberTerm/tools/README.md`、`skills/cyberterm/references/windows-setup.md`、`skills/cyberterm/references/releases.md`、`build/README.md` | 根 `README.md` 与 `SKILL.md` 按任务路由 |
| **质量与验收** | 测试者、维护者、AI | `docs/quality/测试验收与证据分级.md`、`docs/V1.9.5实机验收.md`、`docs/V1.9.5逐步验收.md`、`docs/verification/` | 明确五级证据不可互替，显式列出未测项与 `e0a8d9c` 待修问题 |
| **历史与演进** | 追溯者、研究者 | `docs/CHANGELOG.md`、`docs/history/README.md`、`docs/history/planning-v0.2/`、`docs/history/V1.0-独立联网终端.md`、`docs/history/V1.9.2-DSL能力审查.md`、`docs/history/releases/`、`RDK-X5-RLCD-Terminal/` | 顶栏显式标注历史状态，不与当前规范混放 |

---

## 二、目标仓库目录树（实际交付形态）

```text
<工作区根目录>/
├── AGENTS.md                           # AI 最小强制契约、DSL 九问、文件归属检查与渐进导航
├── CONTRIBUTING.md                     # 从克隆、初始化、构建、测试、安全烧录到 PR 提交
├── README.md                           # 项目总览与任务式入口导航
├── cyberterm.ps1 / rlcd.ps1 / rlcd-cache.ps1  # 工程脚本（K10 零改动）
├── .gitignore / .gitattributes         # Git 规则（K10 零改动）
├── .github/pull_request_template.md    # PR 模板（含 DSL 审查 + 文件归属检查）
├── build/                              # 正式发布应用镜像与唯一跨版本资源表（K10 零改动）
├── CyberTerm/                          # 固件源码、测试、工具、X5 主机配置、K99Probe 实验（代码零改动）
├── RDK-X5-RLCD-Terminal/               # V0.1 早期原型源码、数据与测试报告（源码/数据零改动，README 标历史）
├── skills/cyberterm/                   # 按任务加载的 AI 技能（去 E: 硬编码、去厂商绑定、引用权威源）
├── docs/
│   ├── README.md                       # 按读者任务组织的文档总导航
│   ├── REPOSITORY_STRUCTURE.md         # 【新增】唯一权威《仓库结构与文件归属规范》
│   ├── CHANGELOG.md                    # 全版本演进时间线
│   ├── 产品策划书.md                    # 精炼后的当前产品定位与非目标（V0.2 原文见 history/）
│   ├── 技术开发路线图.md                # 正式中期路线图（V1.9.6 / V2.0 / V3.0 / V4.0 候选 / V5.0+ 未定义）
│   ├── 探索与创意.md                    # 【新增】独立创意池
│   ├── 独立联网终端.md                  # 精炼后的当前 V1.9.5 用户操作指南（V1.0 原文见 history/，保留锚点）
│   ├── 开发环境.md                      # 刷新后的硬件环境与验证矩阵
│   ├── 设备标识.md                      # 三层设备标识契约（同步 V1.9.5 静默示例）
│   ├── 国际化.md                        # 中英文与字库契约（补充 e0a8d9c 差异注记）
│   ├── 功能设计模板.md                  # 8 节功能设计模板（补充文件归属提示）
│   ├── render_docs.py                  # 保留不改（V1.9.6 设计默认保留）
│   ├── V1.9.5.md                       # 当前正式版开发记录（补充三基线注记）
│   ├── V1.9.5详细设计.md                # V1.9.5 设计契约
│   ├── V1.9.5交互审计.md                # 当前交互审计（run.py 依赖路径，原位保留）
│   ├── V1.9.5命令兼容矩阵.md            # 当前兼容矩阵（run.py 依赖路径，原位保留）
│   ├── V1.9.5实机验收.md                # V1.9.5 实机验收总表（未勾选状态保持真实）
│   ├── V1.9.5逐步验收.md                # V1.9.5 逐步验收命令
│   ├── V1.9.6详细设计.md                # 本版详细设计
│   ├── architecture/
│   │   └── 系统架构与工程契约.md        # 【新增】三层工程知识、架构边界、存储/备份/安全/Feature 契约
│   ├── quality/
│   │   └── 测试验收与证据分级.md        # 【新增】五级证据边界、已知限制、未测项与未决问题清单
│   ├── verification/                   # V0.5–V1.1 历史实机记录（原位保留，顶栏标注历史与私有缺口）
│   ├── history/                        # 【新增】有索引的历史归档（物理隔离旧键位与旧规划）
│   │   ├── README.md                   # 历史归档总索引与阅读警示
│   │   ├── V1.0-独立联网终端.md         # V1.0 操作指南原稿
│   │   ├── V1.9.2-DSL能力审查.md        # 迁自 docs/DSL能力审查.md
│   │   ├── planning-v0.2/
│   │   │   ├── 产品策划书-V0.2.md       # V0.2 策划书原稿（替代已验证 PDF）
│   │   │   └── 技术开发路线图-V0.2.md   # V0.2 路线图原稿（替代已验证 PDF）
│   │   └── releases/                   # 迁自 docs/V1.1.md – docs/V1.9.4*.md（16 份历史版本文档）
│   └── governance/
│       └── v1.9.6/                     # V1.9.6 知识治理全部审计与验证交付物
└── .cyberterm/                         # Git 忽略：唯一本机工作与私有证据目录（不纳入公开仓库）
```

---

## 三、分批迁移计划（阶段 D–G）

| 批次 | 变更内容 | 涉及知识 ID | 验收检查 |
|---|---|---|---|
| **Batch 0（已完成）** | 阶段 A–C 治理基线文档：`00-precheck-review.md`、`01-asset-inventory.md`、`02-knowledge-matrix.md`、`03-target-plan.md` | 盘点与规划 | 251 文件全覆盖，基线 blob 完整 |
| **Batch D-1** | 归档历史资产：`planning-v0.2/` 原稿、`V1.0-独立联网终端.md`、`V1.9.2-DSL能力审查.md`、`history/releases/V1.1..V1.9.4*.md`、`history/README.md`；同步修复全部历史归档内相对链接与 `V1.8.md → V1.7` 断链；暂保留两份 PDF 至阶段 E 独立核验前或于 D-1 归档原稿完成后再按 K05 清理 | KA-01..04, KA-23 | 历史正文零删减，断链数 = 0 |
| **Batch D-2** | 创建/重构核心权威文档：`docs/REPOSITORY_STRUCTURE.md`、`docs/产品策划书.md`、`docs/技术开发路线图.md`、`docs/探索与创意.md`、`docs/architecture/系统架构与工程契约.md`、`docs/quality/测试验收与证据分级.md`、`docs/独立联网终端.md`、`docs/开发环境.md`、`docs/设备标识.md`、`docs/国际化.md`、`docs/功能设计模板.md`、`docs/CHANGELOG.md`、`docs/V1.9.5.md`（加基线注记） | KA-01,03,08..20,25..30 | 对照源码核验数字/契约/路线图/创意池 |
| **Batch D-3** | 更新全仓库入口与技能：`README.md`、`AGENTS.md`、`CONTRIBUTING.md`、`.github/pull_request_template.md`、`docs/README.md`、`skills/cyberterm/SKILL.md`、`skills/cyberterm/references/windows-setup.md`、`CyberTerm/README.md`、`CyberTerm/firmware/README.md`、`CyberTerm/tools/README.md`、`CyberTerm/experiments/K99Probe/README.md`、`docs/verification/README.md`、`docs/verification/V1.1-dev.md`、`RDK-X5-RLCD-Terminal/README.md`；删除已完成逐页核验的两份冗余 PDF | KA-02,04,05,16,20..22,31,32 | 全库链接校验（K07）、`CheckReleases`、`Test`、blob 对比（K10） |
| **Batch E** | 独立新上下文审阅者直接读取基线 `e0a8d9c` 与候选树逐文件复核（含两份 PDF 独立核验），输出 `04-integrity-audit.md`；修复全部 P0/P1/P2 问题并复审 | K01–K11, K13, K15 | P0=0、P1=0、P2 全部清零 |
| **Batch F** | 两个独立新上下文仅凭仓库执行全部 8 项跨智能体工程任务 + K15 文件归属情景测试，输出 `05-cross-agent-eval.md`；根据结果修订并复测 | K12, K15 | 8 项任务全部准确且可定位依据 |
| **Batch G** | 汇总 `docs/governance/v1.9.6/README.md`（变更/回退记录、K01–K15 总验表、未决问题清单），再跑 `CheckReleases`、`Test` 与 K10 blob 校验，合并 `refactor/v1.9.6-knowledge` 至 `main` 并推送 | K14 | 全部门禁通过、基线 `e0a8d9c` 可随时回退 |

---

## 四、链接维护与回退方案

1. **自动化链接审计**：每批迁移后运行 Python 链接审计脚本遍历仓库全部 `.md` 文件，验证相对路径与锚点有效性，确保非私有断链为 `0`，全部 `.cyberterm/` 私有路径均有显式本地缺口说明。
2. **构建与测试零破坏（K10）**：对比基线 `e0a8d9c` 与候选提交的所有代码、测试、工具、配置、脚本与 `build/` 文件的 Git blob，要求 100% 字节一致，并重新执行 `.\cyberterm.ps1 CheckReleases` 与 `.\cyberterm.ps1 Test`。
3. **可回退性（K14）**：所有变更均在独立分支 `refactor/v1.9.6-knowledge` 按阶段小步提交，保留 `e0a8d9c` 为完整未改动基线，不重写历史、不强推，随时可通过 `git revert` 或 `git checkout e0a8d9c` 完整恢复。
