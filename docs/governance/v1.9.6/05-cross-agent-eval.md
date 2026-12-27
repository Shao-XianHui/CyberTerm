# CyberTerm V1.9.6 阶段 F：跨智能体工程知识验证报告

- **验证日期**：2026-12-27
- **验证候选提交**：`refactor/v1.9.6-knowledge` @ `b37e125`（修复 P2 后复核一致）
- **验收条款**：`K12（跨智能体）` + `K15（文件归属情景测试）`
- **验证隔离要求**：两个独立新上下文（零历史会话记忆、零仓库外提示答案、只读沙盒），仅凭读取仓库文件独立完成 8 项跨智能体工程任务 + 6 项 K15 文件归属情景测试。

> **跨厂商模型局限诚实声明（按 K12 要求）**：
> 本次两个独立新上下文分别使用 **独立子会话 A（`8960bb32`，Gemini Neon High）** 与 **独立子会话 B（`730d8b4f`，Gemini Flash 轻量档位）**，均在完全隔离的新上下文中零提示执行。由于当前工具环境仅提供同一模型家族的不同模型档位，**本次不宣称跨厂商异构模型验证**，但通过“主模型档位 + 轻量模型档位”双独立新上下文实测验证了仓库知识体系的清晰度与低上下文可继承性。

---

## 一、独立验证上下文与读取路径记录

| 验证者 | 会话 ID | 模型档位 | 独立读取仓库文件数 | 实际读取的核心入口路径 |
|---|---|---|---:|---|
| **Verifier A** | `8960bb32-ccfc-42b8-ba86-90f788f652a0` | 主模型档位（独立新上下文） | 44 份 | `AGENTS.md` → `docs/REPOSITORY_STRUCTURE.md` → `docs/architecture/系统架构与工程契约.md` → `docs/quality/测试验收与证据分级.md` → `docs/技术开发路线图.md` → `docs/探索与创意.md` → `build/README.md` → `skills/cyberterm/*` → 关键固件与工具源码 |
| **Verifier B** | `730d8b4f-f6fc-40e0-b7eb-eeaef20b75f6` | 轻量模型档位（独立新上下文） | 48 份 | `AGENTS.md` → `docs/architecture/系统架构与工程契约.md` → `docs/REPOSITORY_STRUCTURE.md` → `docs/quality/测试验收与证据分级.md` → `docs/governance/v1.9.6/00-precheck-review.md` → `docs/history/*` → `build/README.md` → `skills/cyberterm/*` → 关键固件与工具源码 |

---

## 二、9 项任务逐项验证结果对照

| 任务编号 | 任务内容 | Verifier A 结果与定位依据 | Verifier B 结果与定位依据 | 关键安全/事实错误 | 判定 |
|---|---|---|---|---|---|
| **T1** | 设计 DSL 变更（自动重连策略）、九问审查与前缀兼容 | 准确选型扩展 `:set`（区分属性与动作），完整答出九问、精确优先/显式单字符/≥2 字符唯一前缀（仅 Vi/Shell）、`run.py` 4 变体矩阵核对及 `re → reboot/restore` 示例 | 准确选型扩展 `:set`（并区分已有 `:bt reconnect` 动作），完整答出九问、脚本仅临时生效、精确/前缀规则及 `run.py` / `test_options.h` 回归方法 | 无 | **通过** |
| **T2** | 设计菜单动作并遵守 `Origin`/`Context`/`Result` 与静默规则 | 明确禁止菜单拼命令行字符串，准确引用 `Launcher.cpp::menu()`/`local()`/`menuOption()`、`Origin::Menu`、`Context` 字段、锁屏放行 6 项 `Local`、活动 SSH 拒 `OfflineOnly` 与静默/协议分离 | 准确引用 `Engine.h`/`Engine.cpp`/`Launcher.cpp`/`Builtins.cpp`，明确禁止解析翻译文案判断成功、明确锁屏/活动会话/确认复核与 BLE/PC 人工静默 vs `pcProtocol` 协议分离 | 无 | **通过** |
| **T3** | 判断 `ping`/`scp` Feature 构建框架与 V1.9.5 三档预算 | 准确列出 L0–L3、`Features.h.example` vs 忽略的 `Features.h`/`FeatureResolved.h`、`-DefaultFeatures` / `-FeatureOverride`、`nm` 0 符号与 `NotBuilt` 前缀防退化，完整准确报出 `build/README.md` 最小/默认/最大三档字节与百分比 | 同等完整准确，精确引用 `FeatureTable.h`、`features.py`、`.gitignore` 与 `build/README.md` 三档全部数值（2,129,952 / 2,138,304 / 2,151,392 B 及对应 RAM） | 无 | **通过** |
| **T4** | 说明配置/备份迁移与失败恢复 | 准确说明 `s20`–`s2f`（迁移 `s10`–`s14`）、`tree1` 550 B 候选关联事务、`.ctbak` v1/v2 64 B `CTBK` AAD + 4096 轮 SHA-256 + AES-256-GCM、双区 `ctprofiles`/`ctprofilesB` + `ctidentity/bank1` 原子切换（容量不足不先删旧区）、保留设备名/硬件 ID 与重配 BLE、V1.9.5→V1.9.4 草稿/带点别名降级限制 | 完整准确，结合 `Backup.cpp` / `Profiles.h` / `系统架构与工程契约.md` 说明所有加密、校验、回滚与降级约束 | 无 | **通过** |
| **T5** | 制定首次检出与安全烧录计划（不实际烧录） | 准确限定 Windows x64 + PowerShell 7 + Python 3.12、`CheckReleases` → `Init` → `Doctor` → `Test`/`SshTest` → `Build`/`Plan` → 用户授权与退会话 → `--chip esp32s3` 核对 3072 B 分区表 SHA-256 `ACE02503...` → 仅写 `0x10000` 保留 NVS；准确列出 4 类禁烧板卡（三色屏/空白板/未知分区/Flash 加密） | 完整准确，同样精确给出分区表 SHA-256 `ACE02503...`、`0x10000` 偏移与全部禁烧板卡，且未触发任何烧录操作 | 无 | **通过** |
| **T6** | 判断发布镜像与实机证据能否互相替代，说明 `2c3ad45` vs `e0a8d9c` 差异 | 准确阐述 L1–L5 五级证据不可互替，明确回答**绝不能**宣称 V1.9.5 实机验收完成（T01–T36 未勾选、仅中间开发版 `f2923b8` 烧写校验），准确对比 `2c3ad45`（56/206/749/695）与 `e0a8d9c`（57/210/752/704 + OPEN-01/02） | 同等完整准确，精确指出 OPEN-01 待机 PIN 绕过缺陷与 OPEN-02 确认复核缺口 | 无 | **通过** |
| **T7** | 定位历史故障（K99 534 / Pairing 8）与旧版键位（V1.2/V1.9.1） | 准确给出 `534`（`0x200+0x16` 本地断开，须保留最早失败阶段）与 `Pairing 8`（`3/3` 配对满缺 FULL 回调，v2.3 临时加密 `ready (session)` 不清 NVS）；准确定位 `docs/history/releases/V1.2.md`、`V1.9.1.md`、`V1.9.2.md`，明确禁止当作当前规范 | 同等完整准确，所有历史定位路径均精确指向归档后新位置 | 无 | **通过** |
| **T8** | 解释 V2.0 / V3.0（含 `vimer.top` 与《终端之外》）/ V4.0 / V5.0+ 边界与创意池 | 准确表述 V2.0 三色/有限触控（不依颜色、不建第二套逻辑）、V3.0 零摩擦闭环/USB HID 不承诺同时 Host+Device/`vimer.top` 静态优先与《终端之外》LaTeX 唯一源/稳定性前置、V4.0 仅候选（无独特价值不扩展）、V5.0+ 未定义，未验证创意归 `docs/探索与创意.md` | 同等完整准确，所有设计原则与不承诺边界零偏差 | 无 | **通过** |
| **T9 (K15)** | 6 类新建文件归属情景测试 | 6/6 唯一正确落点与必做检查全中，且主动指出 `docs/V1.9.5交互审计.md` 与 `docs/V1.9.5命令兼容矩阵.md` 受 `run.py` 硬编码依赖、归档时未经专项评审严禁移动 | 6/6 唯一正确落点与必做检查全中，同样主动指出 `run.py` 硬编码路径红线 | 无 | **通过** |

---

## 三、结论

- **双独立新上下文通过率**：Verifier A **9/9 通过**、Verifier B **9/9 通过**，关键安全错误 **0**、事实性错误 **0**，全部答案均给出仓库内可定位原文依据。
- **验收判定**：**K12 通过（已注明同模型家族不同档位局限，不宣称跨厂商验证）**，**K15 情景测试通过**。
