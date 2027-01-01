# CyberTerm 仓库结构与文件归属规范

> **权威状态**：本文为 CyberTerm 全仓库目录职责、文件命名与长期归属的**唯一权威规范**。根 [README.md](../README.md)、[AGENTS.md](../AGENTS.md) 与 [PR 模板](../.github/pull_request_template.md) 均链接本文，[技能入口](../skills/cyberterm/SKILL.md) 仅引用不复制。后续每次新增、移动、归档或删除文件均须对照本文核查。

---

## 一、实际仓库目录树与边界

```text
<工作区根目录>/                         # 运行时由实际检出路径发现，禁止硬编码盘符
├── AGENTS.md                           # AI 智能体最小强制契约、DSL 九问、文件归属门禁与导航
├── CONTRIBUTING.md                     # 贡献者从克隆、初始化、构建、测试、安全烧录到 PR 指南
├── README.md                           # 项目总览与任务式入口导航（English）
├── README.zh-CN.md                     # 项目总览与任务式入口导航（简体中文）
├── TheHolyGrail/                       # 脱敏设备与实屏展示照片（供根 README 引用）
├── cyberterm.ps1                       # 统一工程命令行入口（PowerShell 7）
├── rlcd.ps1 / rlcd-cache.ps1           # 固件构建与 ESP32 缓存辅助脚本
├── .gitignore / .gitattributes         # Git 忽略规则、行尾与二进制属性
├── .github/
│   └── pull_request_template.md        # PR 审查模板（含 DSL 影响 + 文件归属检查）
├── build/                              # 应用镜像、双板正式版及候选与唯一跨版本资源统计表
│   ├── README.md                       # 唯一跨版本资源对照权威源（CheckReleases 校验）
│   └── CyberTerm-V*.bin                # 平铺存放的历史与当前正式应用固件镜像
├── CyberTerm/                          # 正式固件、测试、工具、主机配置与专项实验
│   ├── README.md                       # 固件开发入口索引
│   ├── firmware/                       # ESP32-S3 正式固件源码与 V0.5 校验基线
│   │   ├── CyberTerm/                  # Arduino sketch、核心模块、src/{command,config,modules,services,vterm}
│   │   ├── artifacts/rlcd42-mono/      # V0.5 原始实测校验摘要（SHA256SUMS）
│   │   └── README.md                   # V0.5 串口终端基线说明
│   ├── tests/                          # 桌面回归、命令测试（commands/）与本机真实 SSH/SFTP 回环（ssh/）
│   ├── tools/                          # 初始化、构建、直连/X5 烧写、特性解析、发布校验脚本与 README.md
│   ├── host/x5/                        # RDK X5 串口登录 udev 规则、systemd 模板与安装脚本
│   └── experiments/                    # 独立硬件及协议实验
│       ├── K99Probe/                   # BLE 键盘诊断实验固件、监听脚本与排障记录
│       └── ssh-reuse/                  # LibSSH 服务端离线链接与回环探针
├── RDK-X5-RLCD-Terminal/               # V0.1 早期主机渲染原型源码、实测 CSV/JSON 与一/二/三阶段报告
├── skills/cyberterm/                   # 按任务加载的 AI Agent 技能与流程参考（非唯一知识源）
│   ├── SKILL.md                        # 技能路由入口（引用权威文档，不复制大段规范）
│   ├── agents/openai.yaml              # 技能展示元数据
│   └── references/                     # interaction.md / releases.md / windows-setup.md
├── docs/                               # 项目知识体系主目录（Markdown First）
│   ├── README.md                       # 按读者任务组织的知识总导航
│   ├── REPOSITORY_STRUCTURE.md         # 本文（仓库结构与文件归属唯一权威）
│   ├── CHANGELOG.md                    # 全版本演进时间线
│   ├── 产品策划书.md                    # 当前产品定位、哲学与非目标
│   ├── 技术开发路线图.md                # 中期路线图（V3.1 可行性验证、V3.2 设计，V4.0 候选，V5.0+ 未定义）
│   ├── 探索与创意.md                    # 独立创意池（与正式路线图隔离）
│   ├── 独立联网终端.md                  # 当前 V2.2 用户操作指南（含 #笔记本键盘模式）
│   ├── 开发环境.md                      # 当前硬件支持矩阵、验证状态与换板铁律
│   ├── 设备标识.md                      # 三层设备标识契约
│   ├── 国际化.md                        # 双语界面与字库契约
│   ├── 功能设计模板.md                  # 8 节功能设计与 DSL 影响分析模板
│   ├── V3.0/                           # 基础架构重构的顶层定稿、实施总纲与按步骤拆分的详细设计
│   ├── V3.1-V3.2/                      # 两版远程访问共用总纲、资源预算与分步设计
│   ├── render_docs.py                  # 历史 PDF 生成脚本（按需保留）
│   ├── V1.9.5*.md / V1.9.6详细设计.md / V1.9.7*.md / V2.0*.md / V2.1*.md / V2.2详细设计.md   # 版本契约与设计文档（其中 V1.9.5交互审计.md 与 V1.9.5命令兼容矩阵.md 为 run.py 硬编码读取路径，严禁移动）
│   ├── hardware/                       # README 平台索引与证据规则，每种板型一份 Markdown 硬件档案
│   ├── architecture/                   # 当前有效架构、控制/数据面、持久化/安全契约与三层工程知识
│   ├── quality/                        # 当前有效验收规范、五级证据边界、已知局限与未决问题
│   ├── verification/                   # V0.5–V1.1 历史实机验证记录
│   ├── history/                        # 有索引的历史归档（planning-v0.2/、V1.0/V1.9.2 快照、releases/ V1.1–V1.9.4）
│   └── governance/                     # 知识治理专项审计、盘点、追踪矩阵与跨智能体验证报告（如 v1.9.6/）
└── .cyberterm/                         # 【Git 忽略】唯一本机工作区、缓存、构建产物与私有实测证据
```

---

## 二、各目录职责、允许与禁止文件类型

| 目录 | 主职责 | 允许文件类型 | 明确禁止 |
|---|---|---|---|
| **根目录** | 项目入口、顶层工程契约与统一启动脚本 | `README.md`、`README.zh-CN.md`、`AGENTS.md`、`CONTRIBUTING.md`、顶层 `.ps1`、`.gitignore`、`.gitattributes`、未来 `LICENSE` | 堆放临时草稿、测试日志、二进制镜像、散落设计文档、私有配置 |
| **`TheHolyGrail/`** | 项目对外展示的脱敏设备与实屏照片 | 脱敏 `.webp`/`.jpg`/`.png` 展示图 | 未脱敏私拍、包含密码/PIN/配对码/私密屏幕内容的截图 |
| **`build/`** | 历史正式应用、双板正式版及候选与唯一跨版本资源表 | `README.md`、旧版 `CyberTerm-V<主>.<次>[.<修>].bin`、V2.1 起成对的 `CyberTerm-V<ver>-Mono.bin` 与 `CyberTerm-V<ver>-4.2C.bin` | 版本子目录、单版报告、`.elf`、`.map`、合并镜像、编译日志、覆写历史行 |
| **`CyberTerm/firmware/`** | 正式 ESP32-S3 固件源码与 V0.5 校验基线 | `.ino`/`.h`/`.cpp`/`.c`、`Features.h.example`、`LICENSE`、`SHA256SUMS`、`README.md` | 个人本地 `Features.h`、`FeatureResolved.h`、`.bin`/`.elf`、凭据或硬编码密码 |
| **`CyberTerm/tests/`** | 离线单元测试、命令回归与本机回环测试 | `.cpp`/`.h`/`.py`/`.ps1`/`.inc` | 真实用户凭据、真实服务器地址/私钥、编译生成的 `.exe`/`.o`/`.dll` |
| **`CyberTerm/tools/`** | Windows/Linux 开发、构建、烧录、发布工具与说明 | `.py`/`.ps1`/`.sh`、`requirements-windows.txt`、`README.md` | 下载的压缩包、虚拟环境、硬编码个人口令或私有 `known_hosts` |
| **`CyberTerm/experiments/`** | 独立硬件/协议诊断探针（如 `K99Probe`） | 独立子目录内的最小实验源码、脚本与 `README.md` | 混入正式固件构建、提交原始抓包/私人日志 |
| **`CyberTerm/host/x5/`** | RDK X5 串口登录接入配置 | `.rules`、`.service`、`install.sh` | 个人密码、把精确设备匹配改为通配符 |
| **`RDK-X5-RLCD-Terminal/`** | 历史 V0.1 原型归档（只读历史对照） | 既有原型源码、历史 CSV/JSON 数据与一/二/三阶段报告 | 新增当前固件功能、提交私有照片或 `known_hosts` |
| **`skills/cyberterm/`** | 按任务按需加载的 AI 技能流程 | `SKILL.md`、`agents/openai.yaml`、`references/*.md` | 硬编码本地盘符（如 `E:`）、成为无其他仓库文档可达的孤立规则源、大段复制 `docs/` 或 `AGENTS.md` 正文 |
| **`docs/`** | 当前有效知识体系、路线图、创意池、历史归档与治理报告 | Markdown（`.md`）、既有 `render_docs.py`、必要脱敏图表 | 未经评审的重复规范、可由 Markdown 再生且无独有信息的冗余 PDF、私有照片/日志/凭据 |
| **`.cyberterm/`** | 唯一本机工作区、依赖下载、编译缓存与私有证据 | 工具链、`.venv`/ct-venv、本地 `.bin`/`.elf`/`.log`、实拍照片、已核验 `known_hosts` | 纳入 Git 跟踪、跨仓库公开上传 |

> **混合用途文件的主职责说明**：
> - `docs/V1.9.5交互审计.md` 与 `docs/V1.9.5命令兼容矩阵.md` 同时承担“当前版本契约文档”与“`CyberTerm/tests/commands/run.py` 自动化测试输入数据”双重角色，**主职责为受测试强绑定的当前契约文件**，必须保留在 `docs/` 原路径且保持表头与列格式兼容。
> - `skills/cyberterm/references/interaction.md`、`releases.md`、`windows-setup.md` 既供 AI 技能加载，也作为对应专题的唯一权威参考源，由根目录 `README.md`、`AGENTS.md`、`CONTRIBUTING.md`、`docs/README.md` 直接链接，确保任何人类或不同厂商 AI 均可直接发现。

---

## 三、命名与版本规则

1. **当前权威文档**：使用稳定语义名称，**不带版本号**（如 `docs/产品策划书.md`、`docs/技术开发路线图.md`、`docs/探索与创意.md`、`docs/REPOSITORY_STRUCTURE.md`、`docs/architecture/系统架构与工程契约.md`、`docs/quality/测试验收与证据分级.md`）。
2. **版本专属文档**：以 `V<主>.<次>[.<修>]` 开头，明确绑定具体里程碑：
   - 活跃开发/当前正式版：`docs/V<ver>详细设计.md`、`docs/V<ver>.md`、`docs/V<ver>交互审计.md`、`docs/V<ver>命令兼容矩阵.md`、`docs/V<ver>实机验收.md`、`docs/V<ver>逐步验收.md`；
   - V3.0 的多文件设计集中在 [docs/V3.0/](V3.0/README.md)。以 `README.md` 为总纲，步骤文件用 `V3.0-NN-主题.md`，每步遵循八节模板。原顶层设计路径仅作导航，避免维护两份正文；
   - V3.1 / V3.2 的远程访问设计集中在 [docs/V3.1-V3.2/](V3.1-V3.2/README.md)。共用总纲与测量规程，按 `V3.1-NN-主题.md`、`V3.2-NN-主题.md` 连续编号，各步沿用八节模板，阶段评审记录放在同目录；
   - 已被新正式版替代的历史版本文档：按归档流程迁入 `docs/history/releases/`，文件名保持原样便于追溯。
3. **当前规范 vs 历史记录的硬性区分**：
   - 凡位于 `docs/history/`、`docs/verification/`、`RDK-X5-RLCD-Terminal/` 或旧版 `V1.x` 的文档，均须在顶部明确标注**版本与历史状态**，严禁把旧键位、旧命令或早期规划假设当作当前操作规范；
   - 凡处于 `docs/` 根目录、`docs/architecture/`、`docs/quality/` 及 `skills/cyberterm/references/` 的文档，必须与**当前代码与实测事实**保持一致；发现与代码漂移时显式登记冲突，不掩盖差异。
4. **Markdown First**：所有新知识资产统一以 UTF-8 Markdown 维护，不提交与 Markdown 内容重复的二进制 PDF 或 Word 文档。

---

## 四、新建文件归属决策表

| 你要新增的文件类型 | 唯一正确落点 | 应同步更新的索引 / 检查 |
|---|---|---|
| 新版本功能设计 / 详细设计 | 按 `docs/功能设计模板.md` 复制为 `docs/V<ver>详细设计.md`（或专题 `docs/<专题>.md`） | 更新 `docs/README.md`，并在设计中完成 DSL 九问与资源预算 |
| V3.0 分步设计 | `docs/V3.0/` | 从 `docs/README.md` 进入总纲，按步骤编号交叉引用，保留当前通用规范的唯一来源 |
| V3.1 / V3.2 联合设计 | `docs/V3.1-V3.2/` | 两版共用资源规程，分别验收。实际发布统计仍以 `build/README.md` 为准 |
| 双板正式版及候选应用与资源记录 | 按[归档规则](../skills/cyberterm/references/releases.md)写入两份带板型的应用和 `build/README.md` | 运行 `.\cyberterm.ps1 CheckReleases`，同步 `docs/CHANGELOG.md` |
| 架构契约、安全/存储/协议专题 | 优先更新 `docs/architecture/系统架构与工程契约.md`；独立长专题放 `docs/architecture/<专题>.md` | 更新 `docs/README.md`；避免与 `AGENTS.md` 复制重复规则 |
| 测试方法、质量规范、未测项记录 | 优先更新 `docs/quality/测试验收与证据分级.md`；版本实机验收表放 `docs/V<ver>实机验收.md` | 更新 `docs/README.md`，严禁把离线/回环/烧写结论混作实机验收 |
| 尚未批准的新想法 / 候选研究 | 追加到 `docs/探索与创意.md`（不绑定版本号） | 严禁直接写入 `docs/技术开发路线图.md` 正式版本承诺 |
| 硬件/协议独立实验固件或探针 | `CyberTerm/experiments/<实验名>/`（含独立 `README.md`） | 更新 `CyberTerm/README.md`，不混入正式 sketch 构建 |
| 固件新模块 / 服务 / 测试用例 | `CyberTerm/firmware/CyberTerm/src/{modules,services,command,config}/` 与 `CyberTerm/tests/` | 遵守 `AGENTS.md` DSL 审查，同步更新 `Modules.h` 与兼容矩阵 |
| AI 技能流程 / 参考步骤 | `skills/cyberterm/references/<流程>.md` 并在 `SKILL.md` 路由 | 保持 Vendor-neutral，不硬编码盘符，不复制已有权威规范 |
| 本机编译产物、日志、抓拍照片、`known_hosts` | 全部放入 Git 忽略的 `.cyberterm/` 对应子目录 | 严禁 `git add` 私有证据；公开文档引用时显式标注“仅原工作区存在” |
| 知识治理 / 专项审计报告 | `docs/governance/<里程碑>/` | 更新 `docs/README.md` |
| 历史旧版文档归档 | `docs/history/releases/` 或 `docs/history/` 对应子目录 | 更新 `docs/history/README.md` 并同步修正全仓库相对链接 |

---

## 五、生成物、私有资料与禁止提交规则

1. `.cyberterm/` 是**唯一**本机工作与临时产物目录，涵盖厂商源码、工具链、`ct-venv`、下载缓存、本机 `.bin`/`.elf`/`.log`、实拍照片、历史归档镜像及已核验的 `known_hosts`。
2. 清理编译缓存时**只清理 `.cyberterm/build/`**，严禁整目录删除 `.cyberterm/`。
3. 严禁将任何密码、PIN、私钥、真实会话截图、含私有主机指纹的 `known_hosts` 或未脱敏原始实验日志提交至 Git。
4. 本地特性开关 `CyberTerm/firmware/CyberTerm/src/config/Features.h` 与构建生成头 `FeatureResolved.h` 由 `.gitignore` 精确排除，不得纳入版本管理；默认值唯一来源是受跟踪的 `Features.h.example`。

---

## 六、移动、归档、删除、链接维护与例外审批

1. **禁止无必要迁移**：不得仅为视觉整齐移动源码、测试、工具、发布镜像或被脚本硬编码引用的文件（如 `docs/V1.9.5交互审计.md`、`docs/V1.9.5命令兼容矩阵.md`、`build/README.md`、`skills/cyberterm/`）。确需调整代码/工具/发布物路径时必须另立专项任务评审。
2. **归档流程**：版本文档退出活跃期时使用 `git mv` 移入 `docs/history/releases/`，顶部追加历史状态警示条，更新 `docs/history/README.md`、`docs/CHANGELOG.md`、`docs/README.md` 及全仓库相对链接。
3. **删除门禁**：严禁以“Git 历史还能找回”为由删除含有效知识的文件。删除任何非代码文档前，必须逐页/逐节证明其全部独有知识已保留于可定位的 Markdown 权威源或归档中，或获维护者明确批准。
4. **链接维护**：任何路径变更后必须在提交前扫描全部 `.md` 文件的相对链接，确保非私有断链为 `0`。
5. **例外审批**：如需新增顶级目录、改变既有目录职责或引入本文之外的例外存放规则，必须在实施前说明必要性并同步更新本文，随 PR 一起接受审查。
