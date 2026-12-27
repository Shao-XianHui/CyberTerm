# CyberTerm V1.9.6 实施前检查报告（针对增量提交 `e0a8d9c`）

- 检查日期：2026-12-27
- 检查对象：最新 `main` 增量提交 `e0a8d9c83e17a3c24c9b1f57b8c6b5736ff302e4`（16 个文件）
- 参照基线：V1.9.5 正式源码 `2c3ad45`、发布打包 `1652449`、统计快照 `65ec31e`
- 纪律边界：本报告仅记录静态代码核查与只读自动化测试结果，**不在 V1.9.6 知识治理分支中修改任何固件、测试或构建代码**。以下发现的缺陷应作为独立 V1.9.5 收尾任务评审修复后再更新正式发布镜像与基线。

---

## 一、三基线明确区分

| 基线名称 | 对应提交 | 固件版本与镜像状态 | 命令与回归状态 | 说明 |
|---|---|---|---|---|
| **V1.9.5 已发布固件基线** | 源码 `2c3ad45` / 镜像 `1652449` / 文档 `65ec31e` | `build/CyberTerm-V1.9.5.bin`（`+ping -scp`，2,138,304 B，静态 RAM 121,008 B，SHA-256 `8300eff8...770dcdc3`） | 56 主名元数据（默认 55 可执行）、206 兼容矩阵词项、749 双语文案、695 命令用例 | `build/README.md`、`docs/V1.9.5.md`、`docs/CHANGELOG.md` 均对应此基线；不含 `reboot`、不含 BLE/PC 自动切换、中文仍用 `Wi-Fi` |
| **V1.9.5 最新源码基线** | `e0a8d9c`（当前 `main` HEAD） | `Version.h` 仍为 `"V1.9.5"`；**未重新构建与发布新镜像**，与 `build/CyberTerm-V1.9.5.bin` 不一致 | 57 主名元数据（默认 56 可执行）、210 兼容矩阵词项、752 双语文案、704 命令用例 | 新增 `reboot`、BLE/PC 自动切换、中文 `Wi-Fi → 无线网络`；仅同步更新了 `docs/V1.9.5交互审计.md` 与 `docs/V1.9.5命令兼容矩阵.md` |
| **V1.9.6 知识治理基线** | `e0a8d9c`（本分支 `refactor/v1.9.6-knowledge` 起点） | 零代码/零镜像/零版本号变动（K10 强制约束） | 完整保留 `e0a8d9c` 全部代码、测试与工具 blob | 在文档中显式区分已发布镜像（`2c3ad45`）与最新源码（`e0a8d9c`）差异，不掩盖漂移，不将未发布源码冒充已发布镜像 |

---

## 二、四项实施前检查结论

### 检查 1：BLE 与 PC 键盘自动切换的交互与安全风险（发现 P0/P1 级缺陷，建议在 V1.9.5 收尾中修复）

核查源码：`CyberTerm/firmware/CyberTerm/Console.cpp`（`pollUserKey`，L147–L199）与 `CyberTerm/firmware/CyberTerm/Launcher.cpp`（`switchPcMode` L703–L736、`canAutoSwitchInput` L737–L747、`enterStandby`/`wakeFromStandby` L304–L330、`isTextInputPage`/`confirmation` L2468–L2478）。

1. **【严重 / 安全越权与功耗状态泄漏】`StandbyPage` 未被 `canAutoSwitchInput()` 排除，导致自动切回 BLE 时绕过待机唤醒 PIN 锁**
   - 触发路径：已启用 PIN 锁（`Profiles::hasPin() == true`）→ 设备经自动切换进入 PC 模式（`pc == true`, `manualPc == false`）→ 进入待机（`page == StandbyPage`，`setStandbyPower(true)`）→ 蓝牙键盘唤醒重连（`ble == true`）。
   - 代码行为：`canAutoSwitchInput()` 未排除 `StandbyPage`，返回 `true` → `pollUserKey()` 调用 `switchInput(false)` → `switchPcMode(false)` 中 `page != PinUnlock && page != PinResetConfirm` 且 `pc` 变为 `false`，直接走 `else` 分支执行 `go(Home)`。
   - 后果：① **完全跳过 `wakeFromStandby()` 的 `Profiles::hasPin()` 检查，直接进入 `Home`，绕过待机唤醒 PIN 锁**；② 未调用 `setStandbyPower(false)`，导致 `standbySlow` 保持 `true` 且 Wi-Fi 留在 `WIFI_PS_MAX_MODEM` 状态。（注：USB 拔线触发 `switchInput(false)` 时 `switchPcMode(false)` 本身也存在同一路径缺口，应一并收敛。）
2. **【高风险 / 交互中断与未提交数据丢失】`canAutoSwitchInput()` 漏排除大量表单、密码、确认、扫描、命令栏与 Shell 页面**
   - 当 `enable == true`（自动进入 PC 模式）时，`switchPcMode(true)` 有页面白名单（仅允许 `Home`/`TutorPage`/`PinUnlock`/`PinResetConfirm`），但仍存在两个问题：
     - 在 `Home` / `TutorPage` 正在输入 `:` 命令栏（`cmdMode`）或搜索（`searching`）时，自动进入 PC 模式会调用 `go()` 清空未提交命令。
     - 在 `PinUnlock` 已输入部分 PIN 时触发切换会调用 `secret.clear()` 清空当前输入。
   - 当 `enable == false`（蓝牙键盘连上后自动切回 BLE）时，`switchPcMode(false)` **无页面白名单**，会直接调用 `secret.clear()`、取消 `scriptPlan`、调用 `wireless.cancel()`、`releaseScan()` 并强制 `go(page==TutorPage ? TutorPage : Home)`。
   - 对照 `Launcher.cpp` 同文件 L3753–L3764 的 `History::poll()` 空闲守卫，`canAutoSwitchInput()` 漏排除了以下全部非空闲状态：
     - **密码/PIN/凭据/表单页（`isTextInputPage` 及相关状态）**：`WifiPass`、`Manual`、`Address`、`GroupName`、`editingName`、`PinSetup`、`PinUnlock`、`PinResetConfirm`、`BackupSavePage`、`BackupLoadPage`（注：SSH `Password`/`Verify` 在 `pendingSlot >= 0` 时被 `anySshActive()` 覆盖，但显式排除 `isTextInputPage(page)` 更稳妥）。
     - **所有确认页（`confirmation(page)`）**：`Reconnect`、`ForgetBt`、`ForgetWifi`、`Forget`、`RegenKey`、`ForgetKey`、`Verify`、`ScriptConfirm`、`SdDeleteConfirm`、`SessionConfirm`、`HistoryConfirm`、`RebootConfirm`。
     - **网络/交互活跃页**：`Scan`、`Joining`、`Networks`、`LocalShellPage`（包括正在输入 `shellField` 或停留在 REPL 工作态——当前 `io_test.h` 在 `ed` 退出后回 `LocalShellPage` 会被立即踢回 `Home`）、`SdViewer`、`cmdMode`、`searching`、`scrollSearching`、`StandbyPage`。
3. **建议收敛方向（供 V1.9.5 收尾任务采用）**：
   - 将 `canAutoSwitchInput()` 收敛到与 `switchPcMode(true)` 对称的真正空闲安全白名单（例如仅限 `Home` / `TutorPage` 且 `!cmdMode && !searching && !scrollSearching && !editingName && !anySshActive() && !editor && !fileTask && !wireless.op.active() && !Ping::active() && !Scp::active() && !scpAwaitConfirm`，或明确评估是否允许在未输入时的 `PinUnlock` 切入 PC 模式但禁止自动清零已输入内容）；
   - 同时修复 `switchPcMode(false)` 在 `StandbyPage` 下不得绕过 `wakeFromStandby()` / PIN 锁与 `setStandbyPower(false)`；
   - 补充 `io_test.h` 覆盖 `WifiPass`、`PinSetup`、`BackupSavePage`、`Address`、`RebootConfirm`、`ScriptConfirm`、`LocalShellPage`、`cmdMode`、`StandbyPage`（含启用 PIN 时）的防打断与防绕过回归用例。

---

### 检查 2：`reboot` 命令的安全复核、SD 卡与历史数据处理

核查源码：`Modules.h` L40、`Engine.h` L30/L81、`History.cpp` L78、`Launcher.cpp` L309/L358/L1030/L1167/L2190–L2203/L2263/L2476/L3189–L3215/L3506/L3861/L3927–L3930、`Messages.h` L717–L719。

1. **已符合预期之处**：
   - 注册策略为 `NoArgs | OfflineOnly`，不加入脚本白名单（`Script.cpp` 拒绝），锁定态由 `Registry::submit` 拒绝；
   - `History.cpp::eligible()` 已将 `"reboot"` 列入排除名单，不写入命令历史；
   - 必须进入 `RebootConfirm` 显式按小写 `y` 确认，`Enter` / `n` / `N` / `Esc` 取消并保留原状态；
   - `enterStandby`、`startPinLock`、`openLocalShell`、`keyboardLost` 均已将 `RebootConfirm` 纳入返回与安全清理；
   - 重启前调用 `CT::Storage::unmount()` 卸载 SD 卡，并在 ESP32 下关闭 Wi-Fi、刷新串口、延迟 50 ms 后 `ESP.restart()`。
2. **发现的问题与待明确契约**：
   - **【中 / 确认执行时未对称复核全部忙碌条件】**：进入确认页前 `perform(A::Reboot)` 检查了 `anySshActive() || editor || fileTask || Ping::active() || Scp::active() || scpAwaitConfirm`（L2191–L2198），但按下 `y` 确认执行时（L3192）**仅复核了 `if(anySshActive())`**，未复核 `editor`、`fileTask`、`Ping`、`Scp`、`scpAwaitConfirm` 及 `wireless.op.active()`。建议抽出统一 `rebootBusy()` 辅助函数在请求与确认两处对称校验。
   - **【低 / Local Shell 失败时 PC 协议模式遗漏 `emitStatus`】**：对照 `HistoryConfirm`（L3172–L3177），`RebootConfirm` 在确认执行返回错误且 `ret == LocalShellPage` 时（L3211）仅调用 `shellWrite("ERR: ")`，未在 `pc && pcFeedback.protocol()` 下调用 `pcFeedback.emitStatus(r)`。
   - **【低 / 未提交命令历史行为契约与双语文案细微差异】**：
     - `History::poll()` 存在 5 秒合批延迟且在 `confirmation(page)` 期间暂停，因此若用户在 5 秒内刚执行其他命令便执行 `reboot → y`，未落盘的 RAM 历史将丢失。
     - 英文文案 `RebootDeviceDetail` 明确写 `"Uncommitted history may be lost."`，中文写 `"未保存的临时状态将丢失。"`。该行为（不阻塞重启、允许未落盘历史丢失并给出提示）可作为明确行为契约写入文档，或在 V1.9.5 收尾时按需决定是否保持该契约并使中英文提示对齐。

---

### 检查 3：新增命令对原有缩写、脚本权限及机器反馈协议的影响

1. **命令数量与缩写兼容**：
   - `Modules.h` 主名总数由 56 增至 **57**（默认 `+ping -scp` 构建可执行 **56** 条，全开 57 条，最小 55 条）；
   - 原先在 V1.9.4/V1.9.5(`2c3ad45`) 中唯一解析到 `load`（别名 `restore`）的交互缩写 **`re`** 变为歧义（`reboot/restore`），拒绝执行，替代写法为 `res`（→ `load`）和 `reb`（→ `reboot`）；
   - `docs/V1.9.5命令兼容矩阵.md` 表格已如实新增 `reb`/`rebo`/`reboo`/`reboot` 并更新 `re` 行（共 **210** 词项），但该文件顶部的《DSL 影响分析》摘要段落尚未补述 `reboot` 及 `re` 歧义变化（待文档同步说明）。
2. **脚本权限**：
   - `reboot` 未加入 `Script.cpp` 白名单，普通 `.ct` 脚本与 `.ctrc` 均明确拒绝（`test_v195.h` 的 `reboot` 用例已验证）。
3. **机器反馈协议**：
   - `execShellLine`（L2263）已将 `RebootConfirm` 加入 PC 协议模式的 `CONFIRM on device` 发送条件；
   - `test_feedback.h` 与 `run.py` 已覆盖 57 个主名 × 2 语言 × 4 特性组合（每变体 114 个反馈场景）；
   - 上述检查 2 指出的 `RebootConfirm` 确认失败时 `LocalShellPage` 缺少 `pcFeedback.emitStatus(r)` 属于边界小瑕疵。

---

### 检查 4：自动化测试、固件镜像、资源统计与发布记录一致性（已实测验证）

2026-12-27 在当前 `e0a8d9c` 工作区执行只读校验与离线回归（不改代码、不重编固件镜像、不烧录）：

1. **`.\cyberterm.ps1 CheckReleases`**：**PASS**（`OK: build/README.md and release images`）
   - 确认 `build/CyberTerm-V1.9.5.bin` 与 `build/README.md` 内部一致（对应 `2c3ad45` 发布镜像）。
2. **`.\cyberterm.ps1 SshTest`（含完整 `Test`）**：**全部 PASS**（退出码 0，耗时 2m36s）
   - `test_tools.py`：12/12 通过；
   - `console_test.exe` + 真实 `top` 50×18 回放：通过；
   - `check_i18n.py`：**752** 条双语文案、470 个非 ASCII 字形全命中 GB2312；
   - 四配置命令矩阵：**210** 词项 × 4 来源（Vi/Shell/Menu/Script）× 4 特性变体通过；
   - 主命令与用例：默认配置 **56/56** 主命令、V1.3 兼容写法 29/29、命令用例 **704/704** 通过；
   - 真实 libssh + Paramiko SFTP 回环与 `io_test.h`：全部通过（含 SHA-256 校验与 BLE/PC 自动切换基础用例）。
3. **文档与发布物漂移清单（必须如实登记，不得掩盖）**：
   - `build/CyberTerm-V1.9.5.bin` 与 `build/README.md` 仍对应 `2c3ad45`，**不包含** `e0a8d9c` 的改动；
   - `docs/V1.9.5.md` 与 `docs/CHANGELOG.md` 仍记录 `2c3ad45` 的 56 主名 / 55 默认 / 206 矩阵 / 749 双语 / 695 用例及构建数据；
   - `docs/V1.9.5实机验收.md` 全部复选框仍为未勾选状态（V1.9.5 正式版及 `e0a8d9c` 均**未完成**完整实机验收，仅中间开发版 `f2923b8 dirty 12:59:03` 记录过直连烧写校验）；
   - `docs/独立联网终端.md`、`skills/cyberterm/SKILL.md` 仍记录旧的“仅长按 KEY 切入 PC 模式”规则，未说明 `e0a8d9c` 的 BLE/PC 自动适配（且该功能应先修复检查 1 缺陷再定型文档）。

---

## 三、结论与处置建议

1. **固件收尾建议（另立 V1.9.5 收尾任务，不混入 V1.9.6 知识治理）**：
   - 修复 `canAutoSwitchInput()` 与 `switchPcMode(false)` 的待机 PIN 锁绕过、功耗状态泄漏及未排除表单/确认/Shell/扫描页问题；
   - 对称补齐 `RebootConfirm` 确认执行时的全部忙碌条件复核及 PC 协议错误反馈，确认未提交历史行为契约；
   - 修复完成后重新构建最小/默认/最大三档固件，同步更新测试计数、资源统计及（如决定刷新正式版）发布镜像或发布 V1.9.5.1。
2. **V1.9.6 知识治理处理方式**：
   - 严格遵守 K10，**零修改任何代码、测试、工具与 `build/` 镜像**；
   - 在全部新旧知识文档中显式区分 **V1.9.5 已发布固件基线（`2c3ad45`）**、**V1.9.5 最新源码基线（`e0a8d9c`）** 与 **V1.9.6 知识治理里程碑**，把上述未修复缺陷与未测实机项如实登记在《测试验收与证据分级》及未决问题清单中。
