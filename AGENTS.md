# CyberTerm 开发与智能体协作约定

> **渐进阅读原则（Progressive Disclosure）**：本文件定义所有贡献者与 AI 智能体**必须遵守的最小强制契约**与导航入口，不在此复制长篇规范。执行具体任务前，请按需读取下列权威源（工作区根路径从当前检出目录动态发现，**禁止硬编码 `E:` / `D:` 等本地盘符**）：
>
> - **系统架构与三层工程知识**：[docs/architecture/系统架构与工程契约.md](docs/architecture/系统架构与工程契约.md)
> - **交互设计原则（Vi / 对象 / 静默反馈）**：[skills/cyberterm/references/interaction.md](skills/cyberterm/references/interaction.md)
> - **仓库结构与文件归属唯一规范**：[docs/REPOSITORY_STRUCTURE.md](docs/REPOSITORY_STRUCTURE.md)
> - **测试验收与五级证据边界**：[docs/quality/测试验收与证据分级.md](docs/quality/测试验收与证据分级.md)
> - **资源统计与发布计算**：[build/README.md](build/README.md) · [skills/cyberterm/references/releases.md](skills/cyberterm/references/releases.md)
> - **按任务加载的操作技能**：[skills/cyberterm/SKILL.md](skills/cyberterm/SKILL.md)

---

## 一、DSL First — DSL 优先审查原则

**新增功能、调整现有能力或重构架构时，实施前必须评估对 CyberTerm DSL 的影响。** 每次都要审查，只有现有表达不足时才增加命令。这里的 DSL 包括本地命令、参数、别名、缩写、脚本可用范围和调用方可观察的结果。

功能设计按[功能设计模板](docs/功能设计模板.md)编写，必须包含独立的 **DSL 影响分析（DSL Impact）**，写清结论、实现方式和依据。小改动没有单独设计文档时，在实施计划或变更说明中记录结论和理由。即使用户看不到新命令，也要检查原有行为是否改变。

### 实施前回答九个问题

1. **能力表达**　谁需要在菜单之外查询或执行这项能力？哪些入口应当开放？
2. **原子性**　能否用一个明确的对象、输入、前置条件和确定的状态变化描述操作？
3. **可组合性**　已有命令能否按顺序完成任务？后一步能否判断前一步的结果？
4. **复用性**　能否复用已有动作、查询字段、参数或子命令？先核对[命令表](CyberTerm/firmware/CyberTerm/src/modules/Modules.h)。
5. **命名规范**　Vim 或 UNIX 中有无语义一致的惯例？遵循[交互设计原则](skills/cyberterm/references/interaction.md)，不占用已有写法。
6. **可观测性**　如何查询当前状态，区分成功、等待、拒绝、取消和失败？失败后保留什么状态？
7. **安全性**　哪些来源、锁定状态或活动会话限制操作？何时确认、复核目标和检查资源？
8. **兼容性**　现有主名、别名、唯一前缀、脚本、输出和持久化语义会怎样变化？
9. **必要性**　新增原语解决了哪个现有接口无法表达的实际需求？没有具体需求时不设计新语法或控制协议。

### 如何决策

| 能力类型 | 默认处理 | 当前开发版示例 |
| --- | --- | --- |
| 设备配置 | 原则上同时提供查询和设置，明确默认值和保存时机 | [界面语言](docs/国际化.md)用 `:language` 查询，用 `:language zh_CN` 设置 |
| 业务操作 | 先尝试组合已有动作，有独立语义时再增加原语 | 会话列表和切换在 Shell 复用 `ps`、在 Vi 复用 `:b`、`:bn`、`:bp` |
| 状态信息 | 优先扩展已有查询 | [设备标识](docs/设备标识.md)用 `:info`（或 Shell `info`）展示三层标识，仅设备名可通过 `:hostname` / `hostname` 修改 |
| 交互调整 | 复用原动作和权限 | 将设备名移到设置首行不增加命令 |
| 视觉、内部算法、驱动适配 | 不为实现细节增加 DSL | 字形缩放、内存优化、屏幕驱动适配均无需新命令 |
| 高风险操作 | 仅开放必要能力，保留权限检查和人工确认 | Shell `kill` 必须确认目标，凭据留在受保护的输入流程 |

### 实现和验收

- **从操作链核对输出。** 依据[交互设计原则](skills/cyberterm/references/interaction.md)审查用户下一步能否自然推导。无数据成功默认静默，提示符和当前页面已经表达的状态不再复述。保留错误、确认、取消、必要进度和机器结果。涉及共用反馈时，逐命令审查双语、各入口和可选构建。
- **共享底层能力。** 菜单、Vi 命令行、Local Shell、获准的脚本及未来外部入口共用结构化操作和策略。菜单直接提交 [Request 或 Local 操作](CyberTerm/firmware/CyberTerm/src/command/Engine.h)，不要拼出命令行再解析。文本解析留在文本入口，禁止为不同入口复制业务逻辑。
- **显式区分来源。** 用 `Origin`、`Context` 和 `Result` 表达来源、上下文和结果。调用者不应靠解析翻译文案判断成功。共用实现不授予脚本额外权限。按需核对[注册策略](CyberTerm/firmware/CyberTerm/src/command/Engine.cpp)和[脚本预检](CyberTerm/firmware/CyberTerm/src/services/Script.cpp)，保留权限、确认、资源上限和实时 TTY/SSH 输入隔离。
- **对照变更前后的解析结果。** 主名和当前模式别名优先精确匹配，单字符仅认显式登记。自 V2.2 起，只有 Vi 命令行在精确匹配失败时尝试至少两字符的唯一前缀（歧义不执行）；Local Shell、菜单和脚本均要求精确写法（Shell 仅认精确主名与显式 Shell 别名，禁止前导冒号，借助 Tab 补全）。列出旧输入、新结果及替代方式，例如引入 `:hostname` 时用固定别名保留 `:ho` → `:home`。
- **用行为验证契约。** 按影响范围更新双语帮助、教程、文档及[命令回归](CyberTerm/tests/commands/)。覆盖正常调用、无效输入、拒绝或取消、旧写法和跨入口一致性。涉及配置时验证保存失败、重启和脚本临时生效范围。固件构建和测试流程见[贡献指南](CONTRIBUTING.md)。

---

## 二、仓库结构、文件归属与长期治理门禁

每次新增、移动、归档或删除文件，必须核对 [仓库结构与文件归属规范](docs/REPOSITORY_STRUCTURE.md)：

1. **禁止重复建规范**：先复用已有唯一权威文档，不另起炉灶制造同主题副本。
2. **禁止破坏路径契约**：`docs/V1.9.5交互审计.md` 与 `docs/V1.9.5命令兼容矩阵.md` 由 `CyberTerm/tests/commands/run.py` 直接读取，`build/README.md` 由 `release.py` 校验，未经专项评审不得移动。
3. **当前规范与历史隔离**：历史版本归档位于 `docs/history/`，阅读或修改时不得把历史旧键位、旧容量或早期规划当成当前契约。
4. **私有资料红线**：`.cyberterm/`、`Features.h`、`FeatureResolved.h` 及任何凭据、私钥、真实主机指纹或原始私拍严禁纳入 Git；历史文档对 `.cyberterm/` 的本地引用缺口不得伪造。

---

## 三、工程实事求是与安全边界

- **五级证据不可互替**：静态审查、桌面离线模拟（`Test`）、本机真实回环（`SshTest`）、直连烧写校验（`FlashDirect`）与真机实测分属不同证据等级，详见 [测试验收与证据分级](docs/quality/测试验收与证据分级.md)。不得以重编镜像冒充历史实测镜像，不得把离线通过宣称为实机验收完成。
- **开发迭代态（Dev 默认）与正式发布态（Strict / Release）分层**：
  - **日常开发默认走极速 Dev 模式**：`Test`（默认单板 + `standard` 变体 + 增量并行编译与运行，指定 `-Case` 时直跑目标用例）、`SshTest`（默认单板独立运行，不强绑全量 `Test`）、`Build`（按板型隔离 `gen/FeatureResolved.h` 与 `gen/BuildInfo.h` 保持增量缓存，支持 `-Board Mono,4.2C` 并行双板构建）、`FlashDirect`（默认允许脏工作区直接写入 `0x10000` 并保留 USB 序列号防混刷与写入 MD5 校验）、以及一键闭环 `.\cyberterm.ps1 Dev -Board <Mono|4.2C> [-Port COMx] [-WithTest]`。日常内部修复、UI 调整或显式无 DSL 影响的改动无需撰写长篇设计文档，仅在变更说明中一句话确认无 DSL 影响即可；调试阶段默认优先在当前开发板单板闭环，不再反复走发布级全量流程。
  - **正式发布前 / 发版触发严格流程（`-Strict` / `Release`）**：准备合入发版或归档候选时，须显式执行 `Test -Strict`（双板 × 5 变体全量回归）、`SshTest -Strict`（含全量 `Test` 与双板 SSH/SFTP 回环）、`Build -Board Mono,4.2C -DefaultFeatures`（干净提交默认 Feature）、`FlashDirect -Strict`（或 `-Candidate -Version $v`，强制干净提交 + 完整分区/`otadata`/安全只读复核 + `verify-flash`）、`Release` 与 `CheckReleases`。
- **双目标开发**：V2.1 共用源码，按[工具说明](CyberTerm/tools/README.md)分别构建 Mono 与 4.2C。只在配置与显示适配边界选择目标，不将板型写成 Feature。自 V2.1 起每版必须[成对发布](skills/cyberterm/references/releases.md)，两板使用同一干净提交与默认 Feature，独立统计资源。双板分别实机验收通过后才可将原候选转为正式版。归档不授权烧录。
- **平台与硬件诚实边界**：官方工程脚本仅支持 **Windows x64 + PowerShell 7**。开发环境已接入[黑白 Mono 和三色 4.2C](docs/hardware/README.md)。V2.1 起允许按明确授权使用 FlashDirect 分别写入对应专用应用。自 [V2.6](docs/V2.6详细设计.md) 起，Mono 与 4.2C 均使用 `ct_16m_ota4m_v1`（16 MiB Flash，两个 4 MiB OTA 槽）。普通升级须核对统一分区表摘要和 `otadata` 选中 `app0`，仅写 `0x10000` 的对应板型应用，保留引导、分区表、NVS 和 `app1`。V2.5 及以前才按历史规则区分 Mono 的 3 MiB `app0` 和 4.2C 原厂 8 MiB `factory`。共享布局不代表固件通用，板型、版本、布局或启动状态未知或不匹配时停止，禁止混刷、自动迁移或直接跨布局降级。X5 和至 V1.9.5 的历史正式应用只适用黑白板。
- **烧录与破坏性操作授权**：`Init`、`Build`、`Test`、`SshTest`、`Plan`、`CheckReleases` 绝不触发烧录或连接板卡；仅在用户明确授权、确认退出活动会话并核对板型/端口/分区表后才可执行 `Flash` 或 `FlashDirect`。分区迁移与整盘恢复须另行明确授权，按[工具说明](CyberTerm/tools/README.md)分别核对身份与备份。
- **长期设计意志**：人是创造的主体，AI 是创造的工具。更换实现者，不改变设计意志；延续工程实践，不依赖某个特定的 AI。
