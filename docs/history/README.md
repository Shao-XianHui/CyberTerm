# CyberTerm 历史知识归档索引

> **阅读警示**：本目录归档 CyberTerm 从 V0.1 原型、V0.2 早期策划、V1.0 独立联网终端至 V1.9.4 的全部历史规划、版本设计、能力审计、兼容矩阵与决策记录。历史文档保留当时的真实背景、旧键位、失败经验与取舍依据，**请勿将历史键位或早期设计假设直接当作当前 V2.2 行为**。
>
> 当前有效规范请返回 [文档总导航](../README.md)、[系统架构与工程契约](../architecture/系统架构与工程契约.md)、[V2.2 详细设计](../V2.2详细设计.md) 与 [V2.1 正式版验收报告](../V2.1.md)。

## 一、早期产品与路线图原稿（V0.2 · 2026-12-25）

两份 V0.2 原稿完整保留了项目最初的愿景、50 列屏幕教训、主机渲染 vs 独立终端 5 层边界、X5Mini 性能对照基线与早期阶段划分，同时作为已逐页核验并退出的旧版 PDF 的唯一无损文本源：

- [产品策划书（V0.2 原稿）](planning-v0.2/产品策划书-V0.2.md) — 对应当前演进版：[产品策划书](../产品策划书.md)
- [技术开发路线图（V0.2 原稿）](planning-v0.2/技术开发路线图-V0.2.md) — 对应当前正式中期路线图：[技术开发路线图](../技术开发路线图.md)

## 二、专题与操作指南历史快照

- [V1.0 独立联网终端操作指南原稿](V1.0-独立联网终端.md) — 记录 V1.0 时代双入口首页、5 槽位 SSH、单会话与延迟分段计时；当前指南见 [独立联网终端操作指南](../独立联网终端.md)
- [V1.9.2 现有能力与 `:set` DSL 审查](V1.9.2-DSL能力审查.md) — 记录 42→43 主命令引入 `:set` 时的审查与兼容结论；后续已由 V1.9.3–V2.2 持续扩展与精炼

## 三、V1.1 – V1.9.4 历史版本文档

| 版本 | 文档 | 核心演进主题 |
|---|---|---|
| V1.1 | [V1.1 优化计划](releases/V1.1.md) | 局部刷新优化、NTP 顶栏时钟、ES8311 提示音、通用 BLE HID、TinyUSB CDC、Ed25519 公钥、对外推送检查 |
| V1.2 | [V1.2 迭代计划](releases/V1.2.md) | 全页面 Vi Mode、`:` 命令模式、BLE 连发、1000 行 PSRAM 回看与 `/` 搜索、SSH 保活重连、电量监控 |
| V1.3 | [V1.3 迭代计划](releases/V1.3.md) | 16 槽位主机别名与 `s1x→s2x` 无损迁移、桌面时钟/空白待机、PIN 锁屏、6 关交互式 Vi 教程 |
| V1.4 | [V1.4 核心重构与验收](releases/V1.4.md) | 统一命令引擎 `CT::Registry`、编译期模块表 `Modules.h` 与离线命令回归体系 |
| V1.5 | [V1.5 SD 卡与 PC 键盘交互规划](releases/V1.5.md) | SDMMC 1-bit 浏览、确认式脚本（`.ctrc`/`.ct`）、PC 命令行回显与状态反馈、`:version` |
| V1.6 | [V1.6 规划与功能锁定](releases/V1.6.md) | 本地持续命令模式（`:shell` REPL）、PC 终端 PIN 门禁、SD 删除/重命名/搜索与 `:info` 运行期监控 |
| V1.7 | 见 [CHANGELOG](../CHANGELOG.md) | 新建 SSH 表单重排、两字符无歧义前缀缩写初版与 `uname -a` 彩蛋（未单独设 `V1.7.md`） |
| V1.8 | [V1.8 多 SSH 会话管理规划](releases/V1.8.md) | 4 路并发多 SSH（单共享 `select()` 24 KiB 栈泵）、`ps`/`fg`/`bg`/`kill`、`:b`/`:bn`/`:bp`/`:b#`、精简 F12 |
| V1.9.1 | [V1.9.1 加密版本化配置备份与恢复](releases/V1.9.1.md) | `.ctbak` v1 加密快照（`:save`/`:load`）、4096 轮加盐 SHA-256 + AES-256-GCM 跨板恢复 |
| V1.9.2 | [V1.9.2 统一 Vi 交互](releases/V1.9.2.md) | One Window / Buffer 统一 `gg/G`/`i/o`/`dd`/双向搜索、两字符起唯一前缀规则、`:intro` |
| V1.9.3 | [V1.9.3 发布与开发记录](releases/V1.9.3.md) · [详细设计](releases/V1.9.3详细设计.md) · [命令兼容矩阵](releases/V1.9.3命令兼容矩阵.md) | CT/SD 显式域与 16 分组 4 层连接树、有界 Count 定位（`10j`/`10G`/`50%`）、统一 `:set`、`.ctbak` v2 双区原子恢复 |
| V1.9.4 | [V1.9.4 开发与验收记录](releases/V1.9.4.md) · [详细设计](releases/V1.9.4详细设计.md) · [能力审计与命令清单](releases/V1.9.4能力审计与命令清单.md) · [命令兼容矩阵](releases/V1.9.4命令兼容矩阵.md) | 四级静态 Feature 裁剪框架、Vim 风格 `:version`、`ssh-keygen`/`ssh-copy-id`、SSH 失败阶段诊断、L2 `ping` 与 L3 `scp` |

## 四、其他原位保留的历史实证与原型目录

- [V0.5–V1.1 历史实机验证记录](../verification/README.md) · [V1.1-dev 优化验证](../verification/V1.1-dev.md)
- [V0.5 串口终端基线说明](../../CyberTerm/firmware/README.md) · [K99 BLE 诊断实验](../../CyberTerm/experiments/K99Probe/README.md)
- [RDK X5 早期原型源码、数据与测试报告](../../RDK-X5-RLCD-Terminal/README.md)
- [全版本演进时间线（CHANGELOG）](../CHANGELOG.md) · [跨版本固件与资源对照表](../../build/README.md)
