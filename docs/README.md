# CyberTerm 项目知识总导航

> 本导航按**读者任务**组织全仓库知识体系，严格遵守 **Single Source of Truth** 与 **Documentation Follows Reality**。每个主题只设一个权威入口，历史文档统一归档并标明版本，绝不把旧键位或早期假设当作当前行为。

---

## 一、快速上手（使用者）

- [用户操作指南（双板版）](独立联网终端.md) — 4 入口首页、Vi / Local Shell 严格分离、PuTTY [笔记本键盘模式](独立联网终端.md#笔记本键盘模式)、Wi-Fi/BLE、统一 VFS 路径与 Tab、Shell `man` 分页器、`passwd`、4 路 SSH、临时 SSH、`CTH2` 模式隔离历史与加密备份
- [跨版本固件下载与资源对照表](../build/README.md) — 历史版本与双板发布的唯一资源表
- [硬件档案与证据规则](hardware/README.md) · [硬件环境与验证清单](开发环境.md) — 已验证硬件矩阵、两板实机验收状态与换板四条铁律
- [三层设备标识](设备标识.md) · [中英文界面与国际化](国际化.md)

## 二、产品愿景与中期路线图

- [产品策划书](产品策划书.md) — 产品定位、设计哲学、50 列教训与明确非目标（V0.2 原稿见 [历史归档](history/planning-v0.2/产品策划书-V0.2.md)）
- [技术开发路线图](技术开发路线图.md) — 正式中期规划（止于 V3.0）：V1.9.6 知识精炼 → V1.9.7 文件系统与易用性 → V2.0 三色键盘版 → V2.1 双板统一（未接入触控） → V2.2 交互体系精炼（已实施验证） → V3.0 无摩擦闭环与 `vimer.top`；V4.0 为候选研究；V5.0+ 未定义
- [探索与创意池](探索与创意.md) — 与正式路线图严格分离的长期设想与候选实验

## 三、架构、交互与开发规范（贡献者 & AI 智能体）

- [仓库结构与文件归属规范](REPOSITORY_STRUCTURE.md) — 全仓库目录职责、允许/禁止类型、新建文件归属决策表与维护流程（唯一权威）
- [AGENTS.md](../AGENTS.md) — AI 智能体最小强制契约：DSL 优先审查九问、文件归属门禁与安全边界
- [架构思想与设计准则](architecture/架构思想与设计准则.md) — 长期设计取舍、统一语义、硬件抽象、源码统一与独立构建、视觉及工程原则
- [系统架构与工程契约](architecture/系统架构与工程契约.md) — **三层工程知识**（通用 / 嵌入式终端 / CyberTerm 专属）、数据/控制面、四级 Feature 框架、连接树与 `.ctbak` 备份恢复、VFS/`ed`/SCP/`CTH2` 命令历史边界
- [本地交互设计原则](../skills/cyberterm/references/interaction.md) — Vi Mode、Buffer 模型、Vi/Shell 入口分离、静默成功与缩写规范（唯一权威）
- [功能设计模板](功能设计模板.md) — 新功能 8 节设计与 DSL 影响分析标准模板
- [首次运行与参与开发](../CONTRIBUTING.md) · [Windows 初始化指南](../skills/cyberterm/references/windows-setup.md) · [发布与资源计算规范](../skills/cyberterm/references/releases.md)
- [固件开发入口](../CyberTerm/README.md) · [开发与实机工具](../CyberTerm/tools/README.md) · [AI 任务技能](../skills/cyberterm/SKILL.md)

## 四、当前版本契约与质量验收

- [V2.7 使用体验精炼详细设计（开发中）](V2.7详细设计.md) · [体验优化清单（持续维护）](体验优化清单.md) — Shell 提示符精简与长命令换行、错误命令历史、`ll` 快捷命令、SCP 目录目标与进度优化、文档参数防漂移及统一大小写敏感语义。
- [V2.6 双板 Flash 分区架构统一详细设计](V2.6详细设计.md) — 统一 16 MiB 双 4 MiB OTA 分区（`ct_16m_ota4m_v1`）、一次性迁移与恢复手册、三路烧录强匹配与 Website 清单同步门禁。
- [V2.3 语义探索与实践详细设计](V2.3详细设计.md) — 虚拟与真实文件双向语义、对象跨域 `cp`、`CT-CONNECTION 1` 编解码、单尾部 `>`/`>>` 重定向、18 项已有命令优化及 10 个新增 Shell 命令。

- [V2.2 交互体系精炼详细设计（标签 `V2.2`）](V2.2详细设计.md) — Vi/Shell 独立语言、双端输出、Shell `man` 分页器、`passwd`、`CTH2` 历史、逐命令归属及兼容审计；继承并取代 [V2.0 专项历史草案](V2.0交互体系重构详细设计.md)。
- [V2.1 双板统一正式版验收报告](V2.1.md) · [V2.1 双板统一设计归档](V2.1详细设计.md) — 首个成对归档双板正式版，记录硬件差异、编译期选择、防误刷与逐板验收结果。
- [V1.9.7 开发与验收记录（已纳入 V2.1/V2.2）](V1.9.7.md) · [V1.9.7 详细设计（历史归档）](V1.9.7详细设计.md) — 统一 VFS、Tab 补全、man 内置手册基础；其中 `ct`/`sd` 快捷方式已在 V2.2 统一封禁。

- [测试验收与证据分级](quality/测试验收与证据分级.md) — 五级证据模型（严禁互相替代）、各基线验证状态、已知技术局限与未决问题追踪清单
- **受测试强绑定契约与历史黑白版（V1.9.5）文档**：
  - [V1.9.5 交互审计](V1.9.5交互审计.md)（已同步至 V2.7 的 69 主名契约，受 `run.py` 自动化校验，保持原路径）
  - [V1.9.5 命令兼容矩阵](V1.9.5命令兼容矩阵.md)（已同步至 V2.7 三列 256 项契约，受 `run.py` 自动化校验，保持原路径）
  - [V1.9.5 开发与发布记录](V1.9.5.md) · [V1.9.5 详细设计](V1.9.5详细设计.md)
  - [V1.9.5 实机验收总表](V1.9.5实机验收.md) · [V1.9.5 逐步验收命令](V1.9.5逐步验收.md)（维护者确认已验证）

## 五、V1.9.6 知识治理专项档案

- [V1.9.6 详细设计](V1.9.6详细设计.md)
- [实施前检查报告（`e0a8d9c` 增量评审与三基线区分）](governance/v1.9.6/00-precheck-review.md)
- [阶段 A：251 文件全仓库资产盘点与 PDF 逐页核验](governance/v1.9.6/01-asset-inventory.md)
- [阶段 B：知识原子提取、冲突登记与迁移追踪矩阵](governance/v1.9.6/02-knowledge-matrix.md)
- [阶段 C：目标知识体系与分批迁移方案](governance/v1.9.6/03-target-plan.md)
- [阶段 E：知识完整性审计与独立评审报告](governance/v1.9.6/04-integrity-audit.md)（治理评审归档）
- [阶段 F：跨智能体工程知识验证报告](governance/v1.9.6/05-cross-agent-eval.md)（治理验证归档）
- [治理总索引、变更/回退记录与 K01–K15 总验表](governance/v1.9.6/README.md)

## 六、历史演进与早期实证

- [全版本演进时间线（CHANGELOG）](CHANGELOG.md)
- [历史知识归档总索引](history/README.md) — 包含 V0.2 策划/路线图原稿、V1.0 操作指南快照、V1.9.2 `:set` 审查及 V1.1–V1.9.4 全套历史版本文档
- [V0.5–V1.1 历史实机联调记录](verification/README.md) · [V1.1-dev 优化验证](verification/V1.1-dev.md)
- [V0.5 串口终端基线说明](../CyberTerm/firmware/README.md) · [K99 BLE 诊断实验](../CyberTerm/experiments/K99Probe/README.md) · [RDK X5 早期原型与实测报告](../RDK-X5-RLCD-Terminal/README.md)
- [历史 PDF 渲染脚本](render_docs.py)（旧版 PDF 已逐页核验并退出维护，脚本按设计保留）

> **私有证据提示**：早期原型与 V0.5–V1.1 实机文档中指向 `.cyberterm/` 的实拍照片与原始日志属于作者原开发工作区的 Git 忽略私有文件，在公开克隆仓库中不可访问，特此明示。
