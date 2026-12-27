# CyberTerm V1.9.6 阶段 A：完整资产盘点清单

- 冻结起点提交：`e0a8d9c83e17a3c24c9b1f57b8c6b5736ff302e4`（分支 `refactor/v1.9.6-knowledge`）
- 基线树总跟踪文件数：**251**（100% 逐文件登记，覆盖全部非代码资产与作为事实核验/K10 对照依据的代码、测试、工具与发布镜像）
- 工作树状态：冻结起点干净（无未提交修改；忽略文件为 `.cyberterm/`、`Features.h`、`FeatureResolved.h`）

## 一、分类汇总

| 资产类别 | 文件数 | 处置策略 |
|---|---:|---|
| PDF/产品 | 1 | 见明细表 |
| PDF/路线图 | 1 | 见明细表 |
| 元数据/AI | 1 | 见明细表 |
| 技能/AI | 1 | 见明细表 |
| 技能/参考 | 3 | 见明细表 |
| 数据/原型 | 15 | 见明细表 |
| 数据/发布 | 1 | 见明细表 |
| 文档/专题 | 2 | 见明细表 |
| 文档/产品 | 1 | 见明细表 |
| 文档/入口 | 2 | 见明细表 |
| 文档/历史 | 2 | 见明细表 |
| 文档/历史版本 | 16 | 见明细表 |
| 文档/原型 | 1 | 见明细表 |
| 文档/原型报告 | 3 | 见明细表 |
| 文档/契约+测试 | 2 | 见明细表 |
| 文档/实机证据 | 2 | 见明细表 |
| 文档/工程 | 5 | 见明细表 |
| 文档/指南 | 1 | 见明细表 |
| 文档/版本 | 5 | 见明细表 |
| 文档/环境 | 1 | 见明细表 |
| 文档/路线图 | 1 | 见明细表 |
| 校验/基线 | 1 | 见明细表 |
| 模板/流程 | 1 | 见明细表 |
| 模板/设计 | 1 | 见明细表 |
| 源码/原型 | 19 | 见明细表 |
| 源码/固件 | 79 | 见明细表 |
| 源码/实验 | 7 | 见明细表 |
| 源码/工具 | 7 | 见明细表 |
| 源码/测试 | 43 | 见明细表 |
| 脚本/文档 | 1 | 见明细表 |
| 脚本/构建 | 3 | 见明细表 |
| 规范/AI入口 | 1 | 见明细表 |
| 许可/第三方 | 1 | 见明细表 |
| 配置/主机 | 3 | 见明细表 |
| 配置/仓库 | 2 | 见明细表 |
| 配置/固件 | 1 | 见明细表 |
| 镜像/发布 | 14 | 见明细表 |
| **合计** | **251** | **100% 覆盖（K01）** |

## 二、非跟踪私有目录（`.cyberterm/`）与本地文件缺口登记

遵守 V1.9.6 安全边界：**不读取、不迁移、不上传、不删除** `.cyberterm/` 中的私有资料与凭据；仅登记仓库文档对 `.cyberterm/` 的 44 处历史相对路径引用缺口（公开克隆环境中不可访问，须在对应文档中显式标注为“原开发工作区私有证据，未随 Git 分发”，绝不伪造可访问链接）：

- `CyberTerm/experiments/K99Probe/README.md`：2 处引用（`ble-20261225-103727.log`、`ble-20261225-104022.log`）
- `CyberTerm/firmware/README.md`：1 处引用（V0.5 本地存档镜像路径，公开下载见 `build/CyberTerm-V0.5.bin`）
- `CyberTerm/tools/README.md`：1 处引用（`.cyberterm/CyberTerm/verification/captures/` 拍摄输出目录）
- `docs/README.md`：1 处引用（`09-top-b.jpg`，重构时移除直链或明确标注仅原工作区存在）
- `docs/verification/README.md`：14 处引用（历史烧写日志与实拍照片）
- `RDK-X5-RLCD-Terminal/` 4 份报告：25 处引用（原型实拍、日志、本地厂商参考路径与 `known_hosts`）
- 本地忽略生成文件：`CyberTerm/firmware/CyberTerm/src/config/Features.h` 与 `FeatureResolved.h`（构建期本地配置，不纳入 Git）

## 三、旧 PDF 逐页核验记录（K05 门禁）

两份 PDF 均由同目录 `docs/render_docs.py` 直接读取 `docs/产品策划书.md` 与 `docs/技术开发路线图.md` 经 ReportLab 渲染生成（仅通过 `clean(t)` 去除 Markdown 链接语法，添加页眉 `CYBERTERM / V0.2 / 2026.12.25`、页脚页码与双色标题装饰条）。实施者已使用文档阅读工具逐页核验全部 12 页图像与提取文本：

| PDF 文件 | 页码 | 章节标题 | 图像/图表/排版独有信息 | 核验结论 | 对应保留源 |
|---|---:|---|---|---|---|
| `docs/产品策划书.pdf` | 1/6 | 01 一台可以带走的字符终端 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息（`.md` 保留更多超链接） | `docs/history/planning-v0.2/产品策划书-V0.2.md` |
| `docs/产品策划书.pdf` | 2/6 | 02 从已跑通的原型出发 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/产品策划书-V0.2.md` |
| `docs/产品策划书.pdf` | 3/6 | 03 三种连接体验 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/产品策划书-V0.2.md` |
| `docs/产品策划书.pdf` | 4/6 | 04 键盘、屏幕与会话 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/产品策划书-V0.2.md` |
| `docs/产品策划书.pdf` | 5/6 | 05 硬件语言与取舍 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/产品策划书-V0.2.md` |
| `docs/产品策划书.pdf` | 6/6 | 06 开箱即用与开源 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/产品策划书-V0.2.md` |
| `docs/技术开发路线图.pdf` | 1/6 | 01 先保住能用的路径，再验证独立性 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/技术开发路线图-V0.2.md` |
| `docs/技术开发路线图.pdf` | 2/6 | 02 0.1 基线与架构分界 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/技术开发路线图-V0.2.md` |
| `docs/技术开发路线图.pdf` | 3/6 | 03 0.2 让本地终端可以每天使用 | 无独有图表/注释；正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/技术开发路线图-V0.2.md` |
| `docs/技术开发路线图.pdf` | 4/6 | 04 0.2 独立性实验与 0.3 网络终端 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/技术开发路线图-V0.2.md` |
| `docs/技术开发路线图.pdf` | 5/6 | 05 0.4 让云端任务可以被审阅 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/技术开发路线图-V0.2.md` |
| `docs/技术开发路线图.pdf` | 6/6 | 06 0.5 试用与 1.0 发布 | 无独有图表/注释；1 张表格与正文逐字对应 `.md` | 无独有信息 | `docs/history/planning-v0.2/技术开发路线图-V0.2.md` |

> 结论：两份 V0.2 原文 Markdown 完整归档后，两份 PDF 满足 K05 删除前提（须由阶段 E 独立审阅者直接对照基线 `e0a8d9c` 复核确认）。`docs/render_docs.py` 按设计默认保留。

## 四、全仓库 251 个跟踪文件明细清单

| # | 路径 | 基线 blob | 字节 | 类型 | 用途 | 适用版本 | 状态 | 处置 | 目标位置 | 责任角色 |
|---:|---|---|---:|---|---|---|---|---|---|---|
| 1 | `.gitattributes` | `45862966b6b6` | 168 | 配置/仓库 | Git 忽略与行尾/二进制规则 | 当前 | 当前有效 | 原样保留(K10) | `.gitattributes` | V1.9.6 治理实施者 |
| 2 | `.github/pull_request_template.md` | `f94d3ca8ab68` | 619 | 模板/流程 | PR 审查模板 | 当前 | 当前有效(需加文件归属检查) | 更新保留 | `.github/pull_request_template.md` | V1.9.6 治理实施者 |
| 3 | `.gitignore` | `5d6d2691ee9a` | 1098 | 配置/仓库 | Git 忽略与行尾/二进制规则 | 当前 | 当前有效 | 原样保留(K10) | `.gitignore` | V1.9.6 治理实施者 |
| 4 | `AGENTS.md` | `5c0f1653f576` | 4725 | 规范/AI入口 | AI 最小契约与 DSL 审查 | 当前 | 当前有效(需补充归属与三层工程) | 更新保留 | `AGENTS.md` | V1.9.6 治理实施者 |
| 5 | `CONTRIBUTING.md` | `a69793e3586b` | 6709 | 文档/工程 | 克隆/构建/烧录/贡献指南 | V1.9.3(陈旧) | 当前有效(有版本漂移) | 更新保留 | `CONTRIBUTING.md` | V1.9.6 治理实施者 |
| 6 | `CyberTerm/README.md` | `303a3fefbe81` | 1053 | 文档/工程 | 固件/工具/实验说明 | V0.5–V1.9.5 | 当前/历史混合 | 原位保留+修链与去硬编码 | `CyberTerm/README.md` | V1.9.6 治理实施者 |
| 7 | `CyberTerm/experiments/K99Probe/K99Probe.ino` | `a12a4bc5a5df` | 107 | 源码/实验 | K99 BLE 诊断探针固件与监听脚本 | V0.5 | 历史实验对照 | 原样保留(K10) | `CyberTerm/experiments/K99Probe/K99Probe.ino` | V1.9.6 治理实施者 |
| 8 | `CyberTerm/experiments/K99Probe/Keys.h` | `6135df3938e5` | 2633 | 源码/实验 | K99 BLE 诊断探针固件与监听脚本 | V0.5 | 历史实验对照 | 原样保留(K10) | `CyberTerm/experiments/K99Probe/Keys.h` | V1.9.6 治理实施者 |
| 9 | `CyberTerm/experiments/K99Probe/Probe.cpp` | `8bc2b3118e62` | 15522 | 源码/实验 | K99 BLE 诊断探针固件与监听脚本 | V0.5 | 历史实验对照 | 原样保留(K10) | `CyberTerm/experiments/K99Probe/Probe.cpp` | V1.9.6 治理实施者 |
| 10 | `CyberTerm/experiments/K99Probe/Probe.h` | `214529d56992` | 52 | 源码/实验 | K99 BLE 诊断探针固件与监听脚本 | V0.5 | 历史实验对照 | 原样保留(K10) | `CyberTerm/experiments/K99Probe/Probe.h` | V1.9.6 治理实施者 |
| 11 | `CyberTerm/experiments/K99Probe/README.md` | `d599d349c78c` | 6855 | 文档/工程 | 固件/工具/实验说明 | V0.5–V1.9.5 | 当前/历史混合 | 原位保留+修链与去硬编码 | `CyberTerm/experiments/K99Probe/README.md` | V1.9.6 治理实施者 |
| 12 | `CyberTerm/experiments/K99Probe/ST7305_U8g2.cpp` | `e7e48ceb6f64` | 7583 | 源码/实验 | K99 BLE 诊断探针固件与监听脚本 | V0.5 | 历史实验对照 | 原样保留(K10) | `CyberTerm/experiments/K99Probe/ST7305_U8g2.cpp` | V1.9.6 治理实施者 |
| 13 | `CyberTerm/experiments/K99Probe/ST7305_U8g2.h` | `ae2d23ae1d7f` | 1029 | 源码/实验 | K99 BLE 诊断探针固件与监听脚本 | V0.5 | 历史实验对照 | 原样保留(K10) | `CyberTerm/experiments/K99Probe/ST7305_U8g2.h` | V1.9.6 治理实施者 |
| 14 | `CyberTerm/experiments/K99Probe/watch_ble.py` | `2822375bde66` | 1390 | 源码/实验 | K99 BLE 诊断探针固件与监听脚本 | V0.5 | 历史实验对照 | 原样保留(K10) | `CyberTerm/experiments/K99Probe/watch_ble.py` | V1.9.6 治理实施者 |
| 15 | `CyberTerm/firmware/CyberTerm/Battery.h` | `ed2abd52dc4b` | 3999 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Battery.h` | V1.9.6 治理实施者 |
| 16 | `CyberTerm/firmware/CyberTerm/Clock.h` | `f5326c4efcdb` | 2701 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Clock.h` | V1.9.6 治理实施者 |
| 17 | `CyberTerm/firmware/CyberTerm/Console.cpp` | `6c647c8080fc` | 9749 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Console.cpp` | V1.9.6 治理实施者 |
| 18 | `CyberTerm/firmware/CyberTerm/CyberTerm.ino` | `3950fad8cfc5` | 175 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/CyberTerm.ino` | V1.9.6 治理实施者 |
| 19 | `CyberTerm/firmware/CyberTerm/DeviceLabel.h` | `3a7364137767` | 668 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/DeviceLabel.h` | V1.9.6 治理实施者 |
| 20 | `CyberTerm/firmware/CyberTerm/Fields.h` | `2aad8ca9baa5` | 2272 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Fields.h` | V1.9.6 治理实施者 |
| 21 | `CyberTerm/firmware/CyberTerm/Keyboard.cpp` | `59c6b57884f6` | 13826 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Keyboard.cpp` | V1.9.6 治理实施者 |
| 22 | `CyberTerm/firmware/CyberTerm/Keyboard.h` | `379894212572` | 395 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Keyboard.h` | V1.9.6 治理实施者 |
| 23 | `CyberTerm/firmware/CyberTerm/KeyboardEvent.h` | `6659ee3b78cc` | 655 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/KeyboardEvent.h` | V1.9.6 治理实施者 |
| 24 | `CyberTerm/firmware/CyberTerm/Launcher.cpp` | `6695e2a213e1` | 178500 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Launcher.cpp` | V1.9.6 治理实施者 |
| 25 | `CyberTerm/firmware/CyberTerm/Launcher.h` | `6bb2bd47a6e5` | 853 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Launcher.h` | V1.9.6 治理实施者 |
| 26 | `CyberTerm/firmware/CyberTerm/LauncherState.h` | `062d6c9b7364` | 4801 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/LauncherState.h` | V1.9.6 治理实施者 |
| 27 | `CyberTerm/firmware/CyberTerm/Networks.h` | `0e8548bb5a97` | 3566 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Networks.h` | V1.9.6 治理实施者 |
| 28 | `CyberTerm/firmware/CyberTerm/Profiles.h` | `ada74723e928` | 18832 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Profiles.h` | V1.9.6 治理实施者 |
| 29 | `CyberTerm/firmware/CyberTerm/QrCode.h` | `bf774145b8c2` | 7123 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/QrCode.h` | V1.9.6 治理实施者 |
| 30 | `CyberTerm/firmware/CyberTerm/Remote.cpp` | `708de3102278` | 17215 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Remote.cpp` | V1.9.6 治理实施者 |
| 31 | `CyberTerm/firmware/CyberTerm/Remote.h` | `c7b7799265c9` | 1151 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Remote.h` | V1.9.6 治理实施者 |
| 32 | `CyberTerm/firmware/CyberTerm/ST7305_U8g2.cpp` | `f6dea8328ac7` | 7604 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/ST7305_U8g2.cpp` | V1.9.6 治理实施者 |
| 33 | `CyberTerm/firmware/CyberTerm/ST7305_U8g2.h` | `d66dfdb52d22` | 1029 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/ST7305_U8g2.h` | V1.9.6 治理实施者 |
| 34 | `CyberTerm/firmware/CyberTerm/SerialKeys.h` | `aef6565d6b17` | 2203 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/SerialKeys.h` | V1.9.6 治理实施者 |
| 35 | `CyberTerm/firmware/CyberTerm/Sound.h` | `bd4ee8805251` | 7823 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Sound.h` | V1.9.6 治理实施者 |
| 36 | `CyberTerm/firmware/CyberTerm/Standby.h` | `7dba26bd7db5` | 4760 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Standby.h` | V1.9.6 治理实施者 |
| 37 | `CyberTerm/firmware/CyberTerm/Terminal.h` | `8c38087a2c89` | 11752 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Terminal.h` | V1.9.6 治理实施者 |
| 38 | `CyberTerm/firmware/CyberTerm/TextRenderer.h` | `c0ea3ec0c827` | 3351 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/TextRenderer.h` | V1.9.6 治理实施者 |
| 39 | `CyberTerm/firmware/CyberTerm/Tutor.h` | `30f405187b36` | 19782 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Tutor.h` | V1.9.6 治理实施者 |
| 40 | `CyberTerm/firmware/CyberTerm/Version.h` | `7a613ad0886b` | 41 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Version.h` | V1.9.6 治理实施者 |
| 41 | `CyberTerm/firmware/CyberTerm/Vi.h` | `5c716a49e8f8` | 2409 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/Vi.h` | V1.9.6 治理实施者 |
| 42 | `CyberTerm/firmware/CyberTerm/src/command/Engine.cpp` | `dd1c808a21d1` | 4165 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/command/Engine.cpp` | V1.9.6 治理实施者 |
| 43 | `CyberTerm/firmware/CyberTerm/src/command/Engine.h` | `2337c8dfdc0d` | 3883 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/command/Engine.h` | V1.9.6 治理实施者 |
| 44 | `CyberTerm/firmware/CyberTerm/src/config/FeatureTable.h` | `d9ca492cf3c1` | 2000 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/config/FeatureTable.h` | V1.9.6 治理实施者 |
| 45 | `CyberTerm/firmware/CyberTerm/src/config/Features.h.example` | `793dd66d8925` | 52 | 配置/固件 | 四级 Feature 默认开关唯一源 | V1.9.4–V1.9.5 | 当前有效(构建依赖) | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/config/Features.h.example` | V1.9.6 治理实施者 |
| 46 | `CyberTerm/firmware/CyberTerm/src/config/FeaturesConfig.h` | `3d03238dbe59` | 687 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/config/FeaturesConfig.h` | V1.9.6 治理实施者 |
| 47 | `CyberTerm/firmware/CyberTerm/src/modules/Accounts.cpp` | `9c343270a3b4` | 3724 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/modules/Accounts.cpp` | V1.9.6 治理实施者 |
| 48 | `CyberTerm/firmware/CyberTerm/src/modules/Accounts.h` | `36e9ff528957` | 349 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/modules/Accounts.h` | V1.9.6 治理实施者 |
| 49 | `CyberTerm/firmware/CyberTerm/src/modules/Builtins.cpp` | `a97a2af91204` | 4704 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/modules/Builtins.cpp` | V1.9.6 治理实施者 |
| 50 | `CyberTerm/firmware/CyberTerm/src/modules/Modules.h` | `3a408c0dd715` | 4396 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/modules/Modules.h` | V1.9.6 治理实施者 |
| 51 | `CyberTerm/firmware/CyberTerm/src/services/Backup.cpp` | `0fac42833cb5` | 16754 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Backup.cpp` | V1.9.6 治理实施者 |
| 52 | `CyberTerm/firmware/CyberTerm/src/services/Backup.h` | `e3ceb370cf49` | 2233 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Backup.h` | V1.9.6 治理实施者 |
| 53 | `CyberTerm/firmware/CyberTerm/src/services/ConnectionTree.cpp` | `5a9accc56dd5` | 11119 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/ConnectionTree.cpp` | V1.9.6 治理实施者 |
| 54 | `CyberTerm/firmware/CyberTerm/src/services/ConnectionTree.h` | `4c05fdb14f56` | 1433 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/ConnectionTree.h` | V1.9.6 治理实施者 |
| 55 | `CyberTerm/firmware/CyberTerm/src/services/Editor.h` | `33ed041a727b` | 10337 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Editor.h` | V1.9.6 治理实施者 |
| 56 | `CyberTerm/firmware/CyberTerm/src/services/FileTask.h` | `407a10e2971e` | 3545 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/FileTask.h` | V1.9.6 治理实施者 |
| 57 | `CyberTerm/firmware/CyberTerm/src/services/History.cpp` | `457e8db5adfa` | 10429 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/History.cpp` | V1.9.6 治理实施者 |
| 58 | `CyberTerm/firmware/CyberTerm/src/services/History.h` | `30b5751dcadb` | 575 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/History.h` | V1.9.6 治理实施者 |
| 59 | `CyberTerm/firmware/CyberTerm/src/services/I18n.cpp` | `91fc106a8e78` | 1681 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/I18n.cpp` | V1.9.6 治理实施者 |
| 60 | `CyberTerm/firmware/CyberTerm/src/services/I18n.h` | `e80017787877` | 579 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/I18n.h` | V1.9.6 治理实施者 |
| 61 | `CyberTerm/firmware/CyberTerm/src/services/Identity.cpp` | `01a257d80ca8` | 1747 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Identity.cpp` | V1.9.6 治理实施者 |
| 62 | `CyberTerm/firmware/CyberTerm/src/services/Identity.h` | `40671ca1b519` | 297 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Identity.h` | V1.9.6 治理实施者 |
| 63 | `CyberTerm/firmware/CyberTerm/src/services/Messages.h` | `f25754234fc6` | 65285 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Messages.h` | V1.9.6 治理实施者 |
| 64 | `CyberTerm/firmware/CyberTerm/src/services/ObjectOps.h` | `85d829477863` | 4086 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/ObjectOps.h` | V1.9.6 治理实施者 |
| 65 | `CyberTerm/firmware/CyberTerm/src/services/Operation.h` | `9da97869bc4a` | 873 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Operation.h` | V1.9.6 治理实施者 |
| 66 | `CyberTerm/firmware/CyberTerm/src/services/Options.h` | `dd6c8d6d40c9` | 2402 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Options.h` | V1.9.6 治理实施者 |
| 67 | `CyberTerm/firmware/CyberTerm/src/services/PcFeedback.h` | `85d1650d2437` | 7183 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/PcFeedback.h` | V1.9.6 治理实施者 |
| 68 | `CyberTerm/firmware/CyberTerm/src/services/Ping.cpp` | `5dc620e1886e` | 9678 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Ping.cpp` | V1.9.6 治理实施者 |
| 69 | `CyberTerm/firmware/CyberTerm/src/services/Ping.h` | `5112d3a6a130` | 1574 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Ping.h` | V1.9.6 治理实施者 |
| 70 | `CyberTerm/firmware/CyberTerm/src/services/Scp.cpp` | `5c381a148b96` | 36934 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Scp.cpp` | V1.9.6 治理实施者 |
| 71 | `CyberTerm/firmware/CyberTerm/src/services/Scp.h` | `144be8256688` | 2549 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Scp.h` | V1.9.6 治理实施者 |
| 72 | `CyberTerm/firmware/CyberTerm/src/services/Script.cpp` | `232550d6ee1b` | 6999 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Script.cpp` | V1.9.6 治理实施者 |
| 73 | `CyberTerm/firmware/CyberTerm/src/services/Script.h` | `a74f9d31ea95` | 1081 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Script.h` | V1.9.6 治理实施者 |
| 74 | `CyberTerm/firmware/CyberTerm/src/services/Session.h` | `0730f99ad21a` | 6365 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Session.h` | V1.9.6 治理实施者 |
| 75 | `CyberTerm/firmware/CyberTerm/src/services/Storage.cpp` | `6dab164da2a8` | 34696 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Storage.cpp` | V1.9.6 治理实施者 |
| 76 | `CyberTerm/firmware/CyberTerm/src/services/Storage.h` | `85ea1f5a4ed2` | 2794 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Storage.h` | V1.9.6 治理实施者 |
| 77 | `CyberTerm/firmware/CyberTerm/src/services/Wireless.h` | `fd34b524b36f` | 1604 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/services/Wireless.h` | V1.9.6 治理实施者 |
| 78 | `CyberTerm/firmware/CyberTerm/src/vterm/LICENSE` | `0d051634b28b` | 1098 | 许可/第三方 | libvterm 0.3.3 MIT 许可 | 当前 | 当前有效 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/LICENSE` | V1.9.6 治理实施者 |
| 79 | `CyberTerm/firmware/CyberTerm/src/vterm/encoding.c` | `a256778f9474` | 5748 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/encoding.c` | V1.9.6 治理实施者 |
| 80 | `CyberTerm/firmware/CyberTerm/src/vterm/encoding/DECdrawing.h` | `47093ed0a81e` | 757 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/encoding/DECdrawing.h` | V1.9.6 治理实施者 |
| 81 | `CyberTerm/firmware/CyberTerm/src/vterm/encoding/uk.h` | `da1445decafa` | 119 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/encoding/uk.h` | V1.9.6 治理实施者 |
| 82 | `CyberTerm/firmware/CyberTerm/src/vterm/fullwidth.h` | `a703529a76dc` | 2544 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/fullwidth.h` | V1.9.6 治理实施者 |
| 83 | `CyberTerm/firmware/CyberTerm/src/vterm/keyboard.c` | `d31c8be12d31` | 6159 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/keyboard.c` | V1.9.6 治理实施者 |
| 84 | `CyberTerm/firmware/CyberTerm/src/vterm/mouse.c` | `f74abc3d9d2f` | 2507 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/mouse.c` | V1.9.6 治理实施者 |
| 85 | `CyberTerm/firmware/CyberTerm/src/vterm/parser.c` | `b43a549cefc5` | 10837 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/parser.c` | V1.9.6 治理实施者 |
| 86 | `CyberTerm/firmware/CyberTerm/src/vterm/pen.c` | `2227a6fcd33d` | 17535 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/pen.c` | V1.9.6 治理实施者 |
| 87 | `CyberTerm/firmware/CyberTerm/src/vterm/rect.h` | `2114f24c1be8` | 2022 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/rect.h` | V1.9.6 治理实施者 |
| 88 | `CyberTerm/firmware/CyberTerm/src/vterm/screen.c` | `cda63fb307e1` | 34827 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/screen.c` | V1.9.6 治理实施者 |
| 89 | `CyberTerm/firmware/CyberTerm/src/vterm/state.c` | `ce8e0342370c` | 62198 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/state.c` | V1.9.6 治理实施者 |
| 90 | `CyberTerm/firmware/CyberTerm/src/vterm/unicode.c` | `c0dfa328710d` | 14252 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/unicode.c` | V1.9.6 治理实施者 |
| 91 | `CyberTerm/firmware/CyberTerm/src/vterm/utf8.h` | `9a336d357ff3` | 1040 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/utf8.h` | V1.9.6 治理实施者 |
| 92 | `CyberTerm/firmware/CyberTerm/src/vterm/vterm.c` | `e1f676f5b62e` | 10703 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/vterm.c` | V1.9.6 治理实施者 |
| 93 | `CyberTerm/firmware/CyberTerm/src/vterm/vterm.h` | `44e15023c0bd` | 21151 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/vterm.h` | V1.9.6 治理实施者 |
| 94 | `CyberTerm/firmware/CyberTerm/src/vterm/vterm_internal.h` | `e79d74be6f75` | 7110 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/vterm_internal.h` | V1.9.6 治理实施者 |
| 95 | `CyberTerm/firmware/CyberTerm/src/vterm/vterm_keycodes.h` | `661759febd48` | 1106 | 源码/固件 | ESP32-S3 固件 C/C++/INO 源码 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/firmware/CyberTerm/src/vterm/vterm_keycodes.h` | V1.9.6 治理实施者 |
| 96 | `CyberTerm/firmware/README.md` | `54e51976fee5` | 5431 | 文档/工程 | 固件/工具/实验说明 | V0.5–V1.9.5 | 当前/历史混合 | 原位保留+修链与去硬编码 | `CyberTerm/firmware/README.md` | V1.9.6 治理实施者 |
| 97 | `CyberTerm/firmware/artifacts/rlcd42-mono/SHA256SUMS` | `3b5ed3fce615` | 80 | 校验/基线 | V0.5 原始实测镜像 SHA-256 | V0.5 | 历史权威校验 | 原样保留(K10) | `CyberTerm/firmware/artifacts/rlcd42-mono/SHA256SUMS` | V1.9.6 治理实施者 |
| 98 | `CyberTerm/host/x5/90-cyberterm.rules` | `29180dbb415c` | 319 | 配置/主机 | X5 udev/systemd 接入配置 | V0.5+ | 当前有效 | 原样保留(K10) | `CyberTerm/host/x5/90-cyberterm.rules` | V1.9.6 治理实施者 |
| 99 | `CyberTerm/host/x5/cyberterm-getty@.service` | `1d7e6099f930` | 640 | 配置/主机 | X5 udev/systemd 接入配置 | V0.5+ | 当前有效 | 原样保留(K10) | `CyberTerm/host/x5/cyberterm-getty@.service` | V1.9.6 治理实施者 |
| 100 | `CyberTerm/host/x5/install.sh` | `29b93027e2cd` | 1446 | 配置/主机 | X5 udev/systemd 接入配置 | V0.5+ | 当前有效 | 原样保留(K10) | `CyberTerm/host/x5/install.sh` | V1.9.6 治理实施者 |
| 101 | `CyberTerm/tests/capture_top.py` | `8b158dd77ed6` | 1719 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/capture_top.py` | V1.9.6 治理实施者 |
| 102 | `CyberTerm/tests/check_i18n.py` | `fd703bb31295` | 1917 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/check_i18n.py` | V1.9.6 治理实施者 |
| 103 | `CyberTerm/tests/commands/Environment.inc` | `453072f7ac93` | 528 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/Environment.inc` | V1.9.6 治理实施者 |
| 104 | `CyberTerm/tests/commands/fake_remote.h` | `24fc27390d5d` | 3529 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/fake_remote.h` | V1.9.6 治理实施者 |
| 105 | `CyberTerm/tests/commands/run.py` | `7190352a2864` | 7796 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/run.py` | V1.9.6 治理实施者 |
| 106 | `CyberTerm/tests/commands/runner.cpp` | `fab843ae0303` | 4564 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/runner.cpp` | V1.9.6 治理实施者 |
| 107 | `CyberTerm/tests/commands/test.ps1` | `3da7098d4777` | 2589 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test.ps1` | V1.9.6 治理实施者 |
| 108 | `CyberTerm/tests/commands/test_accounts.h` | `d4d2f7485091` | 1562 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_accounts.h` | V1.9.6 治理实施者 |
| 109 | `CyberTerm/tests/commands/test_engine.h` | `f9e7ae124bbb` | 2062 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_engine.h` | V1.9.6 治理实施者 |
| 110 | `CyberTerm/tests/commands/test_feedback.h` | `76cc026aa1fc` | 11334 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_feedback.h` | V1.9.6 治理实施者 |
| 111 | `CyberTerm/tests/commands/test_identity.h` | `b6113237c03b` | 6280 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_identity.h` | V1.9.6 治理实施者 |
| 112 | `CyberTerm/tests/commands/test_language.h` | `629ad4b78506` | 5292 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_language.h` | V1.9.6 治理实施者 |
| 113 | `CyberTerm/tests/commands/test_network.h` | `46e2f0646ccc` | 3970 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_network.h` | V1.9.6 治理实施者 |
| 114 | `CyberTerm/tests/commands/test_objects.h` | `8cc4470fb9be` | 7658 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_objects.h` | V1.9.6 治理实施者 |
| 115 | `CyberTerm/tests/commands/test_options.h` | `fff986fa64cc` | 7116 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_options.h` | V1.9.6 治理实施者 |
| 116 | `CyberTerm/tests/commands/test_restore.h` | `ac67a8e74f86` | 4432 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_restore.h` | V1.9.6 治理实施者 |
| 117 | `CyberTerm/tests/commands/test_settings.h` | `d0e408dc8654` | 1656 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_settings.h` | V1.9.6 治理实施者 |
| 118 | `CyberTerm/tests/commands/test_tree.h` | `6438ba8ef1fd` | 3264 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_tree.h` | V1.9.6 治理实施者 |
| 119 | `CyberTerm/tests/commands/test_v15.h` | `60320e77d658` | 18673 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_v15.h` | V1.9.6 治理实施者 |
| 120 | `CyberTerm/tests/commands/test_v16.h` | `7a263c6d2b3f` | 16212 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_v16.h` | V1.9.6 治理实施者 |
| 121 | `CyberTerm/tests/commands/test_v18.h` | `4824909c705c` | 9655 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_v18.h` | V1.9.6 治理实施者 |
| 122 | `CyberTerm/tests/commands/test_v19.h` | `11cec9940760` | 7256 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_v19.h` | V1.9.6 治理实施者 |
| 123 | `CyberTerm/tests/commands/test_v192.h` | `1593271c5302` | 8033 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_v192.h` | V1.9.6 治理实施者 |
| 124 | `CyberTerm/tests/commands/test_v194.h` | `b653a78ca096` | 12563 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_v194.h` | V1.9.6 治理实施者 |
| 125 | `CyberTerm/tests/commands/test_v195.h` | `246b08097473` | 37786 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/commands/test_v195.h` | V1.9.6 治理实施者 |
| 126 | `CyberTerm/tests/console_test.cpp` | `7722cc62ab18` | 8337 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/console_test.cpp` | V1.9.6 治理实施者 |
| 127 | `CyberTerm/tests/ssh/client.cpp` | `48161ec66ea8` | 29833 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/client.cpp` | V1.9.6 治理实施者 |
| 128 | `CyberTerm/tests/ssh/io_test.h` | `9a280ac887e5` | 6517 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/io_test.h` | V1.9.6 治理实施者 |
| 129 | `CyberTerm/tests/ssh/server.py` | `917ece2f51a6` | 8801 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/server.py` | V1.9.6 治理实施者 |
| 130 | `CyberTerm/tests/ssh/shim/Arduino.h` | `3f9b8d393a85` | 3590 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/Arduino.h` | V1.9.6 治理实施者 |
| 131 | `CyberTerm/tests/ssh/shim/Preferences.h` | `5b81748601b0` | 1121 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/Preferences.h` | V1.9.6 治理实施者 |
| 132 | `CyberTerm/tests/ssh/shim/SPI.h` | `fb6ab57440fc` | 29 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/SPI.h` | V1.9.6 治理实施者 |
| 133 | `CyberTerm/tests/ssh/shim/U8g2lib.h` | `74db999e04e3` | 1567 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/U8g2lib.h` | V1.9.6 治理实施者 |
| 134 | `CyberTerm/tests/ssh/shim/WiFi.h` | `6f70f09beec2` | 13 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/WiFi.h` | V1.9.6 治理实施者 |
| 135 | `CyberTerm/tests/ssh/shim/esp_mac.h` | `058f9eb87a99` | 290 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/esp_mac.h` | V1.9.6 治理实施者 |
| 136 | `CyberTerm/tests/ssh/shim/esp_random.h` | `1db5ef69adf8` | 160 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/esp_random.h` | V1.9.6 治理实施者 |
| 137 | `CyberTerm/tests/ssh/shim/freertos/stream_buffer.h` | `6f70f09beec2` | 13 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/freertos/stream_buffer.h` | V1.9.6 治理实施者 |
| 138 | `CyberTerm/tests/ssh/shim/libssh_esp32.h` | `6f70f09beec2` | 13 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/libssh_esp32.h` | V1.9.6 治理实施者 |
| 139 | `CyberTerm/tests/ssh/shim/mbedtls/gcm.h` | `63b4c5eb78a5` | 1733 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/shim/mbedtls/gcm.h` | V1.9.6 治理实施者 |
| 140 | `CyberTerm/tests/ssh/test.ps1` | `667135d40ef9` | 2184 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/ssh/test.ps1` | V1.9.6 治理实施者 |
| 141 | `CyberTerm/tests/test.ps1` | `76cc95b489e3` | 1971 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/test.ps1` | V1.9.6 治理实施者 |
| 142 | `CyberTerm/tests/test_flash.py` | `94a855598999` | 2112 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/test_flash.py` | V1.9.6 治理实施者 |
| 143 | `CyberTerm/tests/test_tools.py` | `50bcf1d3bd63` | 10133 | 源码/测试 | 离线回归、命令测试与 SSH 回环 | V1.9.5(e0a8d9c) | 事实核验依据 | 原样保留(K10) | `CyberTerm/tests/test_tools.py` | V1.9.6 治理实施者 |
| 144 | `CyberTerm/tools/README.md` | `b3024fae7f83` | 7155 | 文档/工程 | 固件/工具/实验说明 | V0.5–V1.9.5 | 当前/历史混合 | 原位保留+修链与去硬编码 | `CyberTerm/tools/README.md` | V1.9.6 治理实施者 |
| 145 | `CyberTerm/tools/ct.py` | `d025c0acbf97` | 10780 | 源码/工具 | 初始化/构建/烧录/发布脚本 | 当前 | 事实核验依据 | 原样保留(K10) | `CyberTerm/tools/ct.py` | V1.9.6 治理实施者 |
| 146 | `CyberTerm/tools/direct-flash.ps1` | `f022db552d63` | 3007 | 源码/工具 | 初始化/构建/烧录/发布脚本 | 当前 | 事实核验依据 | 原样保留(K10) | `CyberTerm/tools/direct-flash.ps1` | V1.9.6 治理实施者 |
| 147 | `CyberTerm/tools/features.py` | `126b7d81b292` | 6817 | 源码/工具 | 初始化/构建/烧录/发布脚本 | 当前 | 事实核验依据 | 原样保留(K10) | `CyberTerm/tools/features.py` | V1.9.6 治理实施者 |
| 148 | `CyberTerm/tools/flash-x5.sh` | `0a9256a0de4c` | 2853 | 源码/工具 | 初始化/构建/烧录/发布脚本 | 当前 | 事实核验依据 | 原样保留(K10) | `CyberTerm/tools/flash-x5.sh` | V1.9.6 治理实施者 |
| 149 | `CyberTerm/tools/init-windows.ps1` | `8fb169a00166` | 6790 | 源码/工具 | 初始化/构建/烧录/发布脚本 | 当前 | 事实核验依据 | 原样保留(K10) | `CyberTerm/tools/init-windows.ps1` | V1.9.6 治理实施者 |
| 150 | `CyberTerm/tools/release.py` | `277139768dbd` | 6326 | 源码/工具 | 初始化/构建/烧录/发布脚本 | 当前 | 事实核验依据 | 原样保留(K10) | `CyberTerm/tools/release.py` | V1.9.6 治理实施者 |
| 151 | `CyberTerm/tools/requirements-windows.txt` | `1f0799e8f9fb` | 114 | 源码/工具 | 初始化/构建/烧录/发布脚本 | 当前 | 事实核验依据 | 原样保留(K10) | `CyberTerm/tools/requirements-windows.txt` | V1.9.6 治理实施者 |
| 152 | `RDK-X5-RLCD-Terminal/README.md` | `36138a41d83b` | 5600 | 文档/原型 | 早期 X5 原型方案总说明 | V0.1(原型) | 历史有效(含私有链接) | 原位保留+加历史标注 | `RDK-X5-RLCD-Terminal/README.md` | V1.9.6 治理实施者 |
| 153 | `RDK-X5-RLCD-Terminal/X5Bench/ST7305_U8g2.cpp` | `e7e48ceb6f64` | 7583 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Bench/ST7305_U8g2.cpp` | V1.9.6 治理实施者 |
| 154 | `RDK-X5-RLCD-Terminal/X5Bench/ST7305_U8g2.h` | `ae2d23ae1d7f` | 1029 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Bench/ST7305_U8g2.h` | V1.9.6 治理实施者 |
| 155 | `RDK-X5-RLCD-Terminal/X5Bench/X5Bench.ino` | `a2756b9099ec` | 3505 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Bench/X5Bench.ino` | V1.9.6 治理实施者 |
| 156 | `RDK-X5-RLCD-Terminal/X5Link/ST7305_U8g2.cpp` | `e7e48ceb6f64` | 7583 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Link/ST7305_U8g2.cpp` | V1.9.6 治理实施者 |
| 157 | `RDK-X5-RLCD-Terminal/X5Link/ST7305_U8g2.h` | `ae2d23ae1d7f` | 1029 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Link/ST7305_U8g2.h` | V1.9.6 治理实施者 |
| 158 | `RDK-X5-RLCD-Terminal/X5Link/X5Link.ino` | `421931e40634` | 2007 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Link/X5Link.ino` | V1.9.6 治理实施者 |
| 159 | `RDK-X5-RLCD-Terminal/X5Mini/ST7305_U8g2.cpp` | `e7e48ceb6f64` | 7583 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Mini/ST7305_U8g2.cpp` | V1.9.6 治理实施者 |
| 160 | `RDK-X5-RLCD-Terminal/X5Mini/ST7305_U8g2.h` | `ae2d23ae1d7f` | 1029 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Mini/ST7305_U8g2.h` | V1.9.6 治理实施者 |
| 161 | `RDK-X5-RLCD-Terminal/X5Mini/X5Mini.ino` | `f938a6d8dbff` | 2428 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/X5Mini/X5Mini.ino` | V1.9.6 治理实施者 |
| 162 | `RDK-X5-RLCD-Terminal/bench.py` | `58c0296959b2` | 9507 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/bench.py` | V1.9.6 治理实施者 |
| 163 | `RDK-X5-RLCD-Terminal/build-mini.sh` | `c8996b90920b` | 334 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/build-mini.sh` | V1.9.6 治理实施者 |
| 164 | `RDK-X5-RLCD-Terminal/capture.py` | `732414ad1ddb` | 788 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/capture.py` | V1.9.6 治理实施者 |
| 165 | `RDK-X5-RLCD-Terminal/mini.py` | `6b3084cfa016` | 6924 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/mini.py` | V1.9.6 治理实施者 |
| 166 | `RDK-X5-RLCD-Terminal/mini_vt.c` | `78b3d57c2c6c` | 1384 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/mini_vt.c` | V1.9.6 治理实施者 |
| 167 | `RDK-X5-RLCD-Terminal/pty_test.py` | `cd04f8c30f76` | 2032 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/pty_test.py` | V1.9.6 治理实施者 |
| 168 | `RDK-X5-RLCD-Terminal/results/bitmap.csv` | `4ca6af9c699d` | 28592 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/bitmap.csv` | V1.9.6 治理实施者 |
| 169 | `RDK-X5-RLCD-Terminal/results/bitmap.json` | `7fd8bbd692d2` | 1592 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/bitmap.json` | V1.9.6 治理实施者 |
| 170 | `RDK-X5-RLCD-Terminal/results/bounds.csv` | `6d15542492f0` | 46256 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/bounds.csv` | V1.9.6 治理实施者 |
| 171 | `RDK-X5-RLCD-Terminal/results/bounds.json` | `82dee0d462d5` | 2381 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/bounds.json` | V1.9.6 治理实施者 |
| 172 | `RDK-X5-RLCD-Terminal/results/cached.csv` | `9a80528913bf` | 6594 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/cached.csv` | V1.9.6 治理实施者 |
| 173 | `RDK-X5-RLCD-Terminal/results/cached.json` | `f8ef0f72a3b7` | 171 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/cached.json` | V1.9.6 治理实施者 |
| 174 | `RDK-X5-RLCD-Terminal/results/char.csv` | `a1488a57ca66` | 78412 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/char.csv` | V1.9.6 治理实施者 |
| 175 | `RDK-X5-RLCD-Terminal/results/char.json` | `113e42294901` | 2767 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/char.json` | V1.9.6 治理实施者 |
| 176 | `RDK-X5-RLCD-Terminal/results/live.csv` | `b1337a5027b7` | 6358 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/live.csv` | V1.9.6 治理实施者 |
| 177 | `RDK-X5-RLCD-Terminal/results/live.json` | `9c15236a9475` | 167 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/live.json` | V1.9.6 治理实施者 |
| 178 | `RDK-X5-RLCD-Terminal/results/mini.csv` | `78bbe6dc102a` | 13939 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/mini.csv` | V1.9.6 治理实施者 |
| 179 | `RDK-X5-RLCD-Terminal/results/pace.csv` | `0547315a2e44` | 23222 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/pace.csv` | V1.9.6 治理实施者 |
| 180 | `RDK-X5-RLCD-Terminal/results/pace.json` | `d04537e3deef` | 1997 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/pace.json` | V1.9.6 治理实施者 |
| 181 | `RDK-X5-RLCD-Terminal/results/packed.csv` | `8d5d0abbdb98` | 6593 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/packed.csv` | V1.9.6 治理实施者 |
| 182 | `RDK-X5-RLCD-Terminal/results/packed.json` | `23caa5ca7c17` | 169 | 数据/原型 | X5Bench/X5Mini 实测 CSV/JSON 数据 | V0.1(原型) | 历史原始数据 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/results/packed.json` | V1.9.6 治理实施者 |
| 183 | `RDK-X5-RLCD-Terminal/snapshot.py` | `bab75d43f94f` | 2891 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/snapshot.py` | V1.9.6 治理实施者 |
| 184 | `RDK-X5-RLCD-Terminal/start-mini.sh` | `1cbc334f6b44` | 519 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/start-mini.sh` | V1.9.6 治理实施者 |
| 185 | `RDK-X5-RLCD-Terminal/test_link.py` | `ab4fcff10aee` | 2387 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/test_link.py` | V1.9.6 治理实施者 |
| 186 | `RDK-X5-RLCD-Terminal/test_mini.py` | `24f23729ec9c` | 3405 | 源码/原型 | X5Link/X5Bench/X5Mini 原型代码 | V0.1(原型) | 历史原型对照 | 原样保留(K10) | `RDK-X5-RLCD-Terminal/test_mini.py` | V1.9.6 治理实施者 |
| 187 | `RDK-X5-RLCD-Terminal/硬件环境与可行性报告.md` | `79ab5925f6bc` | 10877 | 文档/原型报告 | 一/二/三阶段硬件与实测报告 | V0.1(原型) | 历史有效(含私有链接) | 原样保留(K10) | `RDK-X5-RLCD-Terminal/硬件环境与可行性报告.md` | V1.9.6 治理实施者 |
| 188 | `RDK-X5-RLCD-Terminal/第三阶段测试报告.md` | `d6dcd3a6754a` | 5171 | 文档/原型报告 | 一/二/三阶段硬件与实测报告 | V0.1(原型) | 历史有效(含私有链接) | 原样保留(K10) | `RDK-X5-RLCD-Terminal/第三阶段测试报告.md` | V1.9.6 治理实施者 |
| 189 | `RDK-X5-RLCD-Terminal/第二阶段测试报告.md` | `d2d7840cc2dc` | 9118 | 文档/原型报告 | 一/二/三阶段硬件与实测报告 | V0.1(原型) | 历史有效(含私有链接) | 原样保留(K10) | `RDK-X5-RLCD-Terminal/第二阶段测试报告.md` | V1.9.6 治理实施者 |
| 190 | `README.md` | `c6e712f1ec00` | 5591 | 文档/入口 | 项目总览与入口 | V1.9.5/V1.9.6 | 当前有效(需精炼) | 更新保留 | `README.md` | V1.9.6 治理实施者 |
| 191 | `build/CyberTerm-V0.5.bin` | `23bf8fda5a03` | 942528 | 镜像/发布 | 正式历史应用固件镜像 | V0.5 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V0.5.bin` | V1.9.6 治理实施者 |
| 192 | `build/CyberTerm-V1.0.bin` | `fa8bbd872199` | 1665552 | 镜像/发布 | 正式历史应用固件镜像 | V1.0 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.0.bin` | V1.9.6 治理实施者 |
| 193 | `build/CyberTerm-V1.1.bin` | `0adf9efbca10` | 1891872 | 镜像/发布 | 正式历史应用固件镜像 | V1.1 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.1.bin` | V1.9.6 治理实施者 |
| 194 | `build/CyberTerm-V1.3.bin` | `66e36fea2792` | 1935360 | 镜像/发布 | 正式历史应用固件镜像 | V1.3 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.3.bin` | V1.9.6 治理实施者 |
| 195 | `build/CyberTerm-V1.4.bin` | `d49f042b8585` | 1941984 | 镜像/发布 | 正式历史应用固件镜像 | V1.4 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.4.bin` | V1.9.6 治理实施者 |
| 196 | `build/CyberTerm-V1.5.bin` | `c8ed9672de95` | 2010864 | 镜像/发布 | 正式历史应用固件镜像 | V1.5 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.5.bin` | V1.9.6 治理实施者 |
| 197 | `build/CyberTerm-V1.6.bin` | `206163b5eabb` | 2019840 | 镜像/发布 | 正式历史应用固件镜像 | V1.6 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.6.bin` | V1.9.6 治理实施者 |
| 198 | `build/CyberTerm-V1.7.bin` | `6aede29fc04d` | 2020592 | 镜像/发布 | 正式历史应用固件镜像 | V1.7 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.7.bin` | V1.9.6 治理实施者 |
| 199 | `build/CyberTerm-V1.8.bin` | `77c2305e27ff` | 2033664 | 镜像/发布 | 正式历史应用固件镜像 | V1.8 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.8.bin` | V1.9.6 治理实施者 |
| 200 | `build/CyberTerm-V1.9.1.bin` | `44927d7324be` | 2043696 | 镜像/发布 | 正式历史应用固件镜像 | V1.9.1 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.9.1.bin` | V1.9.6 治理实施者 |
| 201 | `build/CyberTerm-V1.9.2.bin` | `9ee94c981ea3` | 2084128 | 镜像/发布 | 正式历史应用固件镜像 | V1.9.2 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.9.2.bin` | V1.9.6 治理实施者 |
| 202 | `build/CyberTerm-V1.9.3.bin` | `060d298e9472` | 2103296 | 镜像/发布 | 正式历史应用固件镜像 | V1.9.3 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.9.3.bin` | V1.9.6 治理实施者 |
| 203 | `build/CyberTerm-V1.9.4.bin` | `f2bafba970ae` | 2116480 | 镜像/发布 | 正式历史应用固件镜像 | V1.9.4 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.9.4.bin` | V1.9.6 治理实施者 |
| 204 | `build/CyberTerm-V1.9.5.bin` | `31d6ceda2f95` | 2138304 | 镜像/发布 | 正式历史应用固件镜像 | V1.9.5 | 历史/当前发布物 | 原样保留(K10) | `build/CyberTerm-V1.9.5.bin` | V1.9.6 治理实施者 |
| 205 | `build/README.md` | `20e972d62dd4` | 5157 | 数据/发布 | 唯一跨版本资源统计权威源 | V0.5–V1.9.5 | 当前有效(权威) | 原样保留(K10) | `build/README.md` | V1.9.6 治理实施者 |
| 206 | `cyberterm.ps1` | `dc6d2b930fb0` | 5159 | 脚本/构建 | 根目录 PowerShell 工程入口 | 当前 | 当前有效(事实依据) | 原样保留(K10) | `cyberterm.ps1` | V1.9.6 治理实施者 |
| 207 | `docs/CHANGELOG.md` | `fd36a546d06d` | 24098 | 文档/历史 | 全版本演进时间线 | V0.5–V1.9.5 | 当前有效(需补三基线说明) | 更新保留 | `docs/CHANGELOG.md` | V1.9.6 治理实施者 |
| 208 | `docs/DSL能力审查.md` | `8817ed7e1887` | 5425 | 文档/历史 | V1.9.2 :set 能力审查记录 | V1.9.2 | 历史有效(已由V1.9.3/V1.9.5扩展) | 归档至history | `docs/history/V1.9.2-DSL能力审查.md` | V1.9.6 治理实施者 |
| 209 | `docs/README.md` | `a97eed37de33` | 3983 | 文档/入口 | docs 目录总导航 | V1.9.5 | 当前有效(含错误分类与私有直链) | 重构保留 | `docs/README.md` | V1.9.6 治理实施者 |
| 210 | `docs/V1.1.md` | `a91180bf7310` | 8027 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.1 | 历史有效 | 归档至history | `docs/history/releases/V1.1.md` | V1.9.6 治理实施者 |
| 211 | `docs/V1.2.md` | `7cb4caa72ca1` | 11002 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.2 | 历史有效 | 归档至history | `docs/history/releases/V1.2.md` | V1.9.6 治理实施者 |
| 212 | `docs/V1.3.md` | `143c7b2576c1` | 11546 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.3 | 历史有效 | 归档至history | `docs/history/releases/V1.3.md` | V1.9.6 治理实施者 |
| 213 | `docs/V1.4.md` | `b6a886ead686` | 6256 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.4 | 历史有效 | 归档至history | `docs/history/releases/V1.4.md` | V1.9.6 治理实施者 |
| 214 | `docs/V1.5.md` | `6085d66b7764` | 9527 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.5 | 历史有效 | 归档至history | `docs/history/releases/V1.5.md` | V1.9.6 治理实施者 |
| 215 | `docs/V1.6.md` | `1d2bd41c2439` | 9963 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.6 | 历史有效 | 归档至history | `docs/history/releases/V1.6.md` | V1.9.6 治理实施者 |
| 216 | `docs/V1.8.md` | `bcc1e4ead671` | 4297 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.8 | 历史有效 | 归档至history | `docs/history/releases/V1.8.md` | V1.9.6 治理实施者 |
| 217 | `docs/V1.9.1.md` | `06cd9584638f` | 2796 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.1.md` | V1.9.6 治理实施者 |
| 218 | `docs/V1.9.2.md` | `dc557d0d0190` | 19604 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.2.md` | V1.9.6 治理实施者 |
| 219 | `docs/V1.9.3.md` | `0e8ea251945e` | 15901 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.3.md` | V1.9.6 治理实施者 |
| 220 | `docs/V1.9.3命令兼容矩阵.md` | `8254fbabedb2` | 5127 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.3命令兼容矩阵.md` | V1.9.6 治理实施者 |
| 221 | `docs/V1.9.3详细设计.md` | `80131ee9feaa` | 22674 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.3详细设计.md` | V1.9.6 治理实施者 |
| 222 | `docs/V1.9.4.md` | `925261540187` | 9815 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.4.md` | V1.9.6 治理实施者 |
| 223 | `docs/V1.9.4命令兼容矩阵.md` | `959f648e8578` | 5969 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.4命令兼容矩阵.md` | V1.9.6 治理实施者 |
| 224 | `docs/V1.9.4能力审计与命令清单.md` | `b1f15ec2c80f` | 9426 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.4能力审计与命令清单.md` | V1.9.6 治理实施者 |
| 225 | `docs/V1.9.4详细设计.md` | `17197372c94b` | 18202 | 文档/历史版本 | 历史版本设计/发布/矩阵记录 | V1.9 | 历史有效 | 归档至history | `docs/history/releases/V1.9.4详细设计.md` | V1.9.6 治理实施者 |
| 226 | `docs/V1.9.5.md` | `131043380d02` | 18821 | 文档/版本 | 当前版 V1.9.5/V1.9.6 设计与验收记录 | V1.9.5/V1.9.6 | 当前有效 | 原位保留(按需加基线注记) | `docs/V1.9.5.md` | V1.9.6 治理实施者 |
| 227 | `docs/V1.9.5交互审计.md` | `1402432f3e76` | 11294 | 文档/契约+测试 | V1.9.5 命令审计与兼容矩阵(run.py硬编码读取) | V1.9.5(e0a8d9c) | 当前有效(测试依赖路径) | 原位保留(不得移动) | `docs/V1.9.5交互审计.md` | V1.9.6 治理实施者 |
| 228 | `docs/V1.9.5命令兼容矩阵.md` | `b9b277136a86` | 7067 | 文档/契约+测试 | V1.9.5 命令审计与兼容矩阵(run.py硬编码读取) | V1.9.5(e0a8d9c) | 当前有效(测试依赖路径) | 原位保留(不得移动) | `docs/V1.9.5命令兼容矩阵.md` | V1.9.6 治理实施者 |
| 229 | `docs/V1.9.5实机验收.md` | `b11b2577b482` | 5671 | 文档/版本 | 当前版 V1.9.5/V1.9.6 设计与验收记录 | V1.9.5/V1.9.6 | 当前有效 | 原位保留(按需加基线注记) | `docs/V1.9.5实机验收.md` | V1.9.6 治理实施者 |
| 230 | `docs/V1.9.5详细设计.md` | `2c55f3a48fe4` | 30516 | 文档/版本 | 当前版 V1.9.5/V1.9.6 设计与验收记录 | V1.9.5/V1.9.6 | 当前有效 | 原位保留(按需加基线注记) | `docs/V1.9.5详细设计.md` | V1.9.6 治理实施者 |
| 231 | `docs/V1.9.5逐步验收.md` | `68b48248098e` | 25152 | 文档/版本 | 当前版 V1.9.5/V1.9.6 设计与验收记录 | V1.9.5/V1.9.6 | 当前有效 | 原位保留(按需加基线注记) | `docs/V1.9.5逐步验收.md` | V1.9.6 治理实施者 |
| 232 | `docs/V1.9.6详细设计.md` | `ff51241589d2` | 18750 | 文档/版本 | 当前版 V1.9.5/V1.9.6 设计与验收记录 | V1.9.5/V1.9.6 | 当前有效 | 原位保留(按需加基线注记) | `docs/V1.9.6详细设计.md` | V1.9.6 治理实施者 |
| 233 | `docs/render_docs.py` | `36ba76ee9ec7` | 3869 | 脚本/文档 | Markdown 转 PDF 渲染脚本 | V0.2 | 历史辅助工具 | 原样保留(设计约定) | `docs/render_docs.py` | V1.9.6 治理实施者 |
| 234 | `docs/verification/README.md` | `04b782f91569` | 12757 | 文档/实机证据 | V0.5–V1.1 历史实机验证记录 | V0.5–V1.1 | 历史有效(含私有链接缺口) | 原位保留+标注历史与私有缺口 | `docs/verification/README.md` | V1.9.6 治理实施者 |
| 235 | `docs/verification/V1.1-dev.md` | `253b725ef70d` | 8046 | 文档/实机证据 | V0.5–V1.1 历史实机验证记录 | V0.5–V1.1 | 历史有效(含私有链接缺口) | 原位保留+标注历史与私有缺口 | `docs/verification/V1.1-dev.md` | V1.9.6 治理实施者 |
| 236 | `docs/产品策划书.md` | `d63efe847eab` | 10462 | 文档/产品 | 产品定位与愿景 | V0.2(历史) | 已被演进(需保留历史+精炼当前) | 归档原文+更新当前 | `docs/产品策划书.md + docs/history/planning-v0.2/产品策划书-V0.2.md` | V1.9.6 治理实施者 |
| 237 | `docs/产品策划书.pdf` | `6776fecdc12e` | 429006 | PDF/产品 | V0.2 产品策划书渲染版 | V0.2(历史) | 重复表达(6页逐页核验无独有内容) | 逐页核验后删除 | `见 docs/history/planning-v0.2/产品策划书-V0.2.md` | V1.9.6 治理实施者 |
| 238 | `docs/功能设计模板.md` | `dfbe4574ba23` | 2648 | 模板/设计 | 8节功能设计与 DSL 模板 | 当前 | 当前有效(权威) | 更新保留(补归属提示) | `docs/功能设计模板.md` | V1.9.6 治理实施者 |
| 239 | `docs/国际化.md` | `118dd5a827d5` | 3132 | 文档/专题 | 中英文界面与字库契约 | V1.9.2–V1.9.5 | 当前有效(补e0a8d9c差异说明) | 更新保留 | `docs/国际化.md` | V1.9.6 治理实施者 |
| 240 | `docs/开发环境.md` | `f070d2879348` | 3231 | 文档/环境 | 硬件验证与开发环境清单 | V0.2/当前 | 部分过时(需刷新已验证状态) | 更新保留 | `docs/开发环境.md` | V1.9.6 治理实施者 |
| 241 | `docs/技术开发路线图.md` | `db621088bcaf` | 10460 | 文档/路线图 | 早期技术路线图 | V0.2(历史) | 已被替代(升级为V1.9.6–V3.0路线图) | 归档原文+更新当前 | `docs/技术开发路线图.md + docs/history/planning-v0.2/技术开发路线图-V0.2.md` | V1.9.6 治理实施者 |
| 242 | `docs/技术开发路线图.pdf` | `583bec776919` | 406461 | PDF/路线图 | V0.2 路线图渲染版 | V0.2(历史) | 重复表达(6页逐页核验无独有内容) | 逐页核验后删除 | `见 docs/history/planning-v0.2/技术开发路线图-V0.2.md` | V1.9.6 治理实施者 |
| 243 | `docs/独立联网终端.md` | `45713b9b2b81` | 13003 | 文档/指南 | 用户操作指南(混杂V1.0与V1.9.5) | V1.0/V1.9.5 | 新旧混杂(需拆归档+更新当前) | 归档V1.0原稿+更新当前指南 | `docs/独立联网终端.md + docs/history/V1.0-独立联网终端.md` | V1.9.6 治理实施者 |
| 244 | `docs/设备标识.md` | `beb683b939cc` | 2444 | 文档/专题 | 三层设备标识契约 | V1.9.2–V1.9.5 | 当前有效(示例OK与V1.9.5静默冲突) | 更新保留 | `docs/设备标识.md` | V1.9.6 治理实施者 |
| 245 | `rlcd-cache.ps1` | `7977d5921ee8` | 1921 | 脚本/构建 | 根目录 PowerShell 工程入口 | 当前 | 当前有效(事实依据) | 原样保留(K10) | `rlcd-cache.ps1` | V1.9.6 治理实施者 |
| 246 | `rlcd.ps1` | `797b7dd9ebc8` | 9150 | 脚本/构建 | 根目录 PowerShell 工程入口 | 当前 | 当前有效(事实依据) | 原样保留(K10) | `rlcd.ps1` | V1.9.6 治理实施者 |
| 247 | `skills/cyberterm/SKILL.md` | `68cf5494bbc7` | 9485 | 技能/AI | 任务按需加载技能入口 | V1.9.5 | 当前有效(含E:硬编码与旧键位混杂) | 更新保留 | `skills/cyberterm/SKILL.md` | V1.9.6 治理实施者 |
| 248 | `skills/cyberterm/agents/openai.yaml` | `beae32b1b1f2` | 304 | 元数据/AI | Agent 技能展示元数据 | 当前 | 当前有效 | 原样保留 | `skills/cyberterm/agents/openai.yaml` | V1.9.6 治理实施者 |
| 249 | `skills/cyberterm/references/interaction.md` | `8cad65f0ddcb` | 9267 | 技能/参考 | 交互/发布/Windows初始化参考 | 当前 | 当前有效(权威) | 原样保留 | `skills/cyberterm/references/interaction.md` | V1.9.6 治理实施者 |
| 250 | `skills/cyberterm/references/releases.md` | `68a14e9f76e8` | 4766 | 技能/参考 | 交互/发布/Windows初始化参考 | 当前 | 当前有效(权威) | 原样保留 | `skills/cyberterm/references/releases.md` | V1.9.6 治理实施者 |
| 251 | `skills/cyberterm/references/windows-setup.md` | `e5599474f02f` | 11080 | 技能/参考 | 交互/发布/Windows初始化参考 | 当前 | 当前有效(权威) | 更新保留(微调去厂商绑定) | `skills/cyberterm/references/windows-setup.md` | V1.9.6 治理实施者 |
