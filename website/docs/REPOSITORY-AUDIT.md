# CyberTerm 版本库逐文件审查报告（Repository Audit）

> **审查日期**：2026-12-29（第二轮工程审查更新，已同步核查 `origin/main` `96b0c7c` 与标签 `V2.2` `8d886107`）  
> **审查分支**：`website`（基线提交 `306953b96f1be50e273e46b3314ef21d192c5dc9`）  
> **重要说明**：本次审查**未执行任何文件删除操作**。所有 D 类（过时/重复/待定）文件均原样保留并标注引用关系，待维护者审查确认后再处理。

---

## 1. 审查总览与关键发现

1. **生产静态文件高度洁净**：16 个白名单静态文件全部清晰归类为 A 类，无任何外网依赖，官方 `vendor/esptool-js/{bundle.js,LICENSE}` 经 `.gitattributes` 二进制保护后 `git status` 为空、LF 字节一致、SHA-256 100% 匹配。
2. **`TheHolyGrail/` 跨分支核查结果（重要保护资产）**：
   - 在 `origin/main`（`96b0c7c`）中**存在 `TheHolyGrail/` 目录**，包含 6 张经脱敏的实物展示照片：`SSH远程主机.webp`、`X4和CyberTerm.jpg`、`三色屏到货.webp`、`两个串口终端.webp`、`四个菜单.webp`、`四个菜单2.webp`（源自提交 `fb9d2fd`）。
   - 当前 `website` 分支工作区（`306953b`）尚未合入 `origin/main`，因此工作区暂未检出该目录。**铁律：合并分支或清理仓库时，严禁删除、移动或重命名 `TheHolyGrail/` 及其全部照片！**
3. **固件产物跨分支核查结果**：
   - `origin/main` 与标签 `V2.2` 源码已演进至 `V2.2`，但 `origin/main:build/` 最新正式归档镜像仍为 **`V2.1` 成对双板镜像**（`CyberTerm-V2.1-Mono.bin` 与 `CyberTerm-V2.1-4.2C.bin`），**尚无 `V2.2` `.bin` 产物**；`website` 分支本地 `build/` 则停留在 `V1.9.5`。
4. **5 组重复研究报告的引用关系核查（避免误删断链）**：
   - 5 个无时间戳别名报告与对应带时间戳报告 SHA-256 100% 字节一致，但**经全仓引用扫描发现：[`website/docs/web-flash-research.md`](web-flash-research.md) 共 6 处（第 414、435、449、469、501、532 行）直接引用了这 5 个别名路径**，且 `website/research/scripts/` 中 5 个实验脚本（`run-b01.mjs`、`b02a/b02b/b02b2/b02b3a-server.mjs`）会同步写出该别名。
   - **结论**：若维护者批准去重删除这 5 个副本，必须**同步将 `web-flash-research.md` 中 6 处引用改为指向唯一带时间戳报告**，绝不可直接裸删导致文档断链！
5. **本地产物隔离完备**：`/website/.local-prod/`（根目录 `.gitignore`）与 `node_modules/`（`website/research/.gitignore`）均已严格屏蔽，零污染。

---

## 2. 逐文件分类清单

### 2.1 根目录关键配置文件与保护目录

| 路径 | 大小 | 分类 | 状态 | 处置建议与理由 |
| --- | ---: | :---: | --- | --- |
| `.gitattributes` | 214 B | **A** | 已修改 | **提交**：新增 `/website/vendor/esptool-js/* binary`，解决 Windows/Linux vendor SHA-256 跨平台差异 |
| `.gitignore` | ~1.2 KiB | **A** | 已修改 | **提交**：新增 `/website/.local-prod/` 忽略本地自签证书、PID 与日常测试报告 |
| `AGENTS.md` / `CONTRIBUTING.md` / `README.md` / `cyberterm.ps1` / `rlcd*.ps1` | — | **A** | 未改动 | **保留**：仓库核心约定与构建工具 |
| `skills/cyberterm/`（含 `SKILL.md`, `agents/openai.yaml`, `references/*`） | 5 文件 | **A** | 未改动 | **保留**：既有固件/Vi/X5 技能库，与 `website/skills/` 互补不覆盖 |
| `TheHolyGrail/`（`origin/main` 含 6 张照片） | ~3.49 MB（`origin/main`） | **保护资产（A）** | `origin/main` 已存在；`website` 尚未同步 | **绝不删除、移动或重命名**：合入 `main` 后原样保留全部 6 张实物展示照片 |

### 2.2 `build/` 固件产物目录

| 路径 | 大小 | 分类 | 状态 | 处置建议与理由 |
| --- | ---: | :---: | --- | --- |
| `build/README.md` | 5,157 B（`website`） | **A** | `origin/main` 已更新至 V2.1 | **保留**：唯一跨版本固件资源与哈希总表 |
| `build/CyberTerm-V0.5.bin` … `V1.9.5.bin`（14 个） | 942 KB–2.14 MB | **A（历史基线）** | `website` 与 `main` 均有 | **保留**：黑白屏历史正式镜像 |
| `build/CyberTerm-V2.1-Mono.bin` & `V2.1-4.2C.bin` | 2.16 / 2.16 MB | **A（`origin/main` 最新归档对）** | 仅在 `origin/main` | **同步参考**：已在 `website/js/firmware.js` 登记 SHA-256，支持双板校验 |
| `build/CyberTerm-V2.2-Mono.bin` & `V2.2-4.2C.bin` | — | **缺失产物** | **`main` 与 `website` 均尚未生成** | **待编译归档**：严禁用 V1.9.5 或 V2.1 替代 V2.2 验收 |

### 2.3 `website/` 生产静态运行时文件（16 项发布白名单，全部 A 类）

| 路径 | 大小 | 分类 | 生产白名单 | 处置建议 |
| --- | ---: | :---: | :---: | --- |
| `website/index.html` | 12,774 B | **A** | 是 | **提交**：已集成 E3 烧写 UI、双板防错与无障碍播报 |
| `website/favicon.svg` | 307 B | **A** | 是 | **提交**：同源矢量图标，消除线上 404 |
| `website/css/site.css` | 12,546 B | **A** | 是 | **提交**：三色视觉体系与步骤状态样式 |
| `website/js/firmware.js` | 14,933 B | **A** | 是 | **提交**：本地镜像头、分区表校验与 RFC 1321 MD5 |
| `website/js/flasher.js` | 31,427 B | **A** | 是 | **提交**：保留并兼容既有接口与安全门禁 |
| `website/js/main.js` | 12,944 B | **A** | 是 | **提交**：与 `WebFlashOrchestrator` 解耦的 UI 控制器 |
| `website/js/core/esp32s3-constants.js` | 3,305 B | **A** | 是 | **提交**：经实机核验的 ESP32-S3 寄存器与板型常量 |
| `website/js/core/device-manager.js` | 3,957 B | **A** | 是 | **提交**：MAC 跨模式归一化、双板配置与防误烧 |
| `website/js/core/serial-session-manager.js` | 7,596 B | **A** | 是 | **提交**：单会话防中途关口锁、非引用相等重连与 450 ms 去抖 |
| `website/js/core/bootloader-manager.js` | 4,859 B | **A** | 是 | **提交**：1200 bps touch、`NetworkError` 判定、二次授权与弹回检测 |
| `website/js/core/flash-engine.js` | 12,984 B | **A** | 是 | **提交**：`esptool-js` 独立适配层（USJ 看门狗保护、`0x10000` 写入、MD5） |
| `website/js/core/reset-manager.js` | 7,070 B | **A** | 是 | **提交**：清 `OPTION1[0]`、RTS 主复位与单次 RWDT 兜底 |
| `website/js/core/firmware-verifier.js` | 8,122 B | **A** | 是 | **提交**：三道防线校验与诚实 `WrittenUnconfirmed` 降级 |
| `website/js/core/orchestrator.js` | 28,724 B | **A** | 是 | **提交**：顶层状态机与并发会话互斥 |
| `website/vendor/esptool-js/bundle.js` | 337,121 B | **A** | 是 | **保留原样**：官方 `esptool-js@0.8.0`（零修改，LF 二进制保护） |
| `website/vendor/esptool-js/LICENSE` | 11,365 B | **A** | 是 | **保留原样**：Apache-2.0 许可证原文 |

### 2.4 `website/` 工程工具、测试、部署与治理文档（全部 A 类，不进生产白名单）

| 路径 | 大小 | 分类 | 处置建议与理由 |
| --- | ---: | :---: | --- |
| `website/package.json` | ~1.0 KiB | **A** | **提交**：统一 `local:*` / `test*` CLI 入口（零运行时依赖） |
| `website/README.md` / `website/ROADMAP.md` / `website/V0.1详细设计.md` | — | **A** | **提交/保留**：项目入口指南与规划设计 |
| `website/vendor/MANIFEST.md` | 1,902 B | **A** | **保留**：vendor 来源、版本与 SHA-256 审计基准 |
| `website/tests/firmware.test.mjs` | 9,105 B | **A** | **保留**：14 镜像 + 异常镜像与分区表单元测试 |
| `website/tests/flasher.test.mjs` | 17,098 B | **A** | **保留**：基础状态机与安全边界 Mock 测试 |
| `website/tests/core-modules.test.mjs` | 9,874 B | **A** | **提交**：6 大核心模块单元测试 |
| `website/tests/orchestrator.test.mjs` | 15,559 B | **A** | **提交**：端到端状态机 Mock 测试 |
| `website/tests/static-audit.test.mjs` | 3,766 B | **A** | **提交**：零外网、懒加载与 vendor SHA-256 静态审计 |
| `website/tests/local-prod.test.mjs` | ~3.0 KiB | **A** | **提交**：本地生产等效 HTTPS/301/CSP/404 契约测试 |
| `website/tests/deploy.test.mjs` | 9,170 B | **A** | **提交**：生产部署路径护栏与 4 类故障注入自动回滚测试 |
| `website/local-prod/server.mjs` | ~6.4 KiB | **A** | **提交**：本地生产等效 HTTPS + HTTP(301) 服务器 |
| `website/local-prod/cli.mjs` | ~6.3 KiB | **A** | **提交**：`local:start/stop/status/verify` 生命周期管理 |
| `website/local-prod/hardware-preflight.mjs` | ~4.4 KiB | **A** | **提交**：E4 只读硬件 PnP 与镜像哈希预检器 |
| `website/deploy/nginx-vimer.top.conf` | 4,578 B | **A** | **保留**：`vimer.top` 生产 Nginx + HTTPS 配置 |
| `website/deploy/nginx-local-prod.conf` | ~2.7 KiB | **A** | **提交**：可选本地 Nginx 等效配置模板 |
| `website/deploy/deploy-vimer.mjs` | 29,394 B | **A** | **提交**：8 步生产发布脚本（支持 `inplace` 与 `symlink` 自动回滚） |
| `website/deploy/deploy-vimer.sh` | 308 B | **A** | **提交**：Linux/macOS/Git Bash 发布入口包装 |
| `website/deploy/DEPLOY.md` | 10,600+ B | **A** | **提交**：上线、验证与秒级回滚完整手册 |
| `website/docs/web-flash-research.md` | 67,062 B | **A/B** | **提交**：Phase A & B 总研究报告（已正式收口） |
| `website/docs/web-flash-engineering-design.md` | 17,059 B | **A** | **提交**：工程技术设计基线 V1.0 |
| `website/docs/web-flash-implementation-plan.md` | 7,218 B | **A** | **提交**：E1–E4 分阶段实施计划 |
| `website/docs/QUALITY-GATES.md` | 新增 | **A** | **提交**：六层测试证据与 G1–G4 阶段发布门禁 |
| `website/docs/E4-ACCEPTANCE.md` | 新增 | **A** | **提交**：V2.2 双板独立实机验收正式基线 |
| `website/docs/REPOSITORY-HYGIENE.md` | 新增 | **A** | **提交**：版本库长期治理规范 |
| `website/docs/REPOSITORY-AUDIT.md` | 新增 | **A** | **提交**：本次逐文件审查与引用关系记录 |
| `website/docs/knowledge/**` | 新增 15 篇 | **A** | **提交**：结构化、证据分级且附代码/测试索引的 CyberTerm 长期知识库 |
| `website/skills/**` | 新增 8 篇（含索引与 7 项技能） | **A** | **提交**：面向未来智能体的 7 项可执行工程技能库 |
| `website/docs/Web固件烧写专项研究计划.md` | 15,804 B | **B** | **保留归档**：研究立项原始任务书 |
| `website/docs/prototype-and-acceptance.md` | 12,231 B | **B** | **保留归档**：V0.1 早期原型验收基线（部分 W05–W09 状态由 `QUALITY-GATES.md` 与后续 E4 报告接续） |

### 2.5 `website/research/` 逐文件审查（区分 A / B / C / D）

| 路径 | 大小 | 分类 | 处置建议与理由 |
| --- | ---: | :---: | --- |
| `website/research/.gitignore` | 14 B | **A** | **提交**：屏蔽 `node_modules/` |
| `website/research/package.json` | 1,137 B | **A** | **提交**：锁定 `playwright@1.66.1` 及研究/E2E 命令 |
| `website/research/package-lock.json` | 1,235 B | **A** | **提交**：保证 `npm ci` 跨机可复现 |
| `website/research/README.md` | 3,058 B | **B** | **提交归档**：本地研究与 Playwright 环境说明 |
| `website/research/playwright/e3-site-e2e.mjs` | ~14.5 KiB | **A** | **提交**：现役 Chrome/Edge 本地 HTTPS E2E 门禁测试 |
| `website/research/playwright/b01-browser-probe.mjs` | 7,444 B | **B** | **保留归档**：B-01 浏览器环境探针 |
| `website/research/playwright/mock-browser.test.mjs` | 3,676 B | **B** | **保留归档**：B-01 模拟浏览器测试 |
| `website/research/playwright/static-server.mjs` | 2,539 B | **D（待确认）** | **暂保留待确认**：已被 `website/local-prod/server.mjs` 取代；但 `b01-browser-probe.mjs` 仍可能引用，建议先保留或与 B-01 归档同生共灭 |
| `website/research/fixtures/mock-webserial-fixture.json` | 376 B | **B** | **保留归档**：B-01 Mock 夹具 |
| `website/research/scripts/usb-enumeration.ps1` | 7,351 B | **A** | **提交**：**现役依赖**，被 `local-prod/hardware-preflight.mjs` 调用执行 Windows PnP 只读采集 |
| `website/research/scripts/collect-environment.ps1` / `compare-devices.ps1` | 4.5 / 11.2 KB | **B** | **保留归档**：Windows 环境与双板对比只读脚本 |
| `website/research/scripts/run-b01.mjs` 及 `b02a/b02b/b02b2/b02b3a/b02b3b-server.mjs`（6 文件） | 9–23 KB | **B** | **保留归档**：Phase B 硬件实验可复现服务端脚本 |
| `website/research/b02a/`, `b02b/`, `b02b2/`, `b02b3a/`, `b02b3b/`（各 `index.html` + `*-runner.js`，共 10 文件） | 5–33 KB | **B** | **保留归档**：Phase B 浏览器端只读/复位实验复现器 |
| `website/research/results/raw/B01-20261229-010653.json` | 121,634 B | **B** | **保留归档**：B-01 原始 PnP 与双板身份关联真机证据 |
| `website/research/results/raw/B01-20261229-010653-{chrome,msedge}-{main,diag}.png`（4 张） | 83–125 KB | **B（可评估）** | **默认保留归档**：B-01 双浏览器基线截图（总计 ~416 KB，体积可控） |
| `website/research/results/raw/B02a-20261229-014516{.json,-comm.log,-recovery-pnp.json}`（3 文件） | 4.5–55.7 KB | **B** | **保留归档**：B-02a ROM 只读体检唯一原始证据 |
| `website/research/results/reports/B01-20261229-010653-{report.md,summary.csv}` | 12.7 / 3.4 KB | **B** | **保留归档**：B-01 带时间戳权威报告与汇总 CSV |
| `website/research/results/reports/B02a-20261229-014516-{report.md,summary.csv}` | 14.0 / 3.4 KB | **B** | **保留归档**：B-02a 带时间戳权威报告与汇总 CSV |
| `website/research/results/reports/B02b-3b-report.md` | 8,987 B | **B** | **保留归档**：RTS vs RWDT 双路径对比总结报告 |
| `website/research/results/b02b/raw/*` & `reports/B02b1-Edge-20261229-021137-{report.md,summary.csv}` | — | **B** | **保留归档**：B-02b-1 1200 bps 重枚举唯一原始证据 |
| `website/research/results/b02b2/raw/*` & `reports/B02b2-Edge-20261229-022224-{report.md,comparison.csv}` | — | **B** | **保留归档**：B-02b-2 手动 vs 自动进 ROM 寄存器对照原始证据 |
| `website/research/results/b02b3a/raw/*` & `reports/B02b3a-Edge-20261229-023517-{report.md,diff.csv}` | — | **B** | **保留归档**：B-02b-3a 清 `OPTION1[0]` 前后寄存器差分原始证据 |
| `website/research/results/b02b3b/raw/*`（含 `step2-bounce.log`）& `reports/B02b3b{1,2}-*` | — | **B** | **保留归档**：B-02b-3b-1 RTS 与 B-02b-3b-2 RWDT 完整真机证据与 1200 bps 弹回实录 |
| `website/research/results/e3/E3-playwright-2026-12-28T19-17-07-603Z.json` | 3,244 B | **B** | **保留归档**：E3 里程碑双浏览器验收归档快照 |
| **`website/research/results/reports/B01-report.md`** | 12,713 B | **D（已获批去重删除）** | 与 `B01-20261229-010653-report.md` 字节完全相同（`8F7292482BBE`）；已按维护者批准删除并同步修正 `web-flash-research.md` 引用 |
| **`website/research/results/reports/B02a-report.md`** | 14,034 B | **D（已获批去重删除）** | 与 `B02a-20261229-014516-report.md` 字节完全相同（`CED1EEC4B9CE`）；已按维护者批准删除并同步修正 `web-flash-research.md` 引用 |
| **`website/research/results/b02b/reports/B02b-1-report.md`** | 11,291 B | **D（已获批去重删除）** | 与 `B02b1-Edge-20261229-021137-report.md` 字节完全相同（`9FB5367C42E0`）；已按维护者批准删除并同步修正 `web-flash-research.md` 引用 |
| **`website/research/results/b02b2/reports/B02b-2-report.md`** | 10,310 B | **D（已获批去重删除）** | 与 `B02b2-Edge-20261229-022224-report.md` 字节完全相同（`ACB59680F151`）；已按维护者批准删除并同步修正 `web-flash-research.md` 引用 |
| **`website/research/results/b02b3a/reports/B02b-3a-report.md`** | 7,407 B | **D（已获批去重删除）** | 与 `B02b3a-Edge-20261229-023517-report.md` 字节完全相同（`20339DDD69E5`）；已按维护者批准删除并同步修正 `web-flash-research.md` 引用 |
| `website/research/results/e4/E4-Edge-Mono-20261229-0836.log` | 新增 | **B** | **保留归档**：2026-12-29 Edge + 黑白屏真机首烧与复访全链路实测日志 |

### 2.6 `website/diag/` 与本地运行态产物（C / D 类）

| 路径 | 大小 | 分类 | 处置建议与理由 |
| --- | ---: | :---: | --- |
| `website/diag/index.html` & `website/diag/diag.js` | 9.1 / 29.9 KB | **B（已获批保留）** | **保留归档**：经维护者确认保留作为排障备用工具页 |
| `website/research/node_modules/` | 本地依赖 | **C** | **已忽略**：由 `website/research/.gitignore` 屏蔽，绝不提交 |
| `website/.local-prod/`（含 `certs/`, `reports/`, `state.json`, `server.log`） | 本地产物 | **C** | **已忽略**：已加入根目录 `.gitignore`，绝不提交 |

---

## 3. 清理决策执行记录（2026-12-29，经维护者明确批准）

1. **已去重删除 5 个字节重复别名报告，并同步更新 `website/docs/web-flash-research.md` 全部 6 处引用指向唯一带时间戳源文件**（零断链）。
2. **`website/diag/`**：按维护者决定**保留归档**。
3. **`website/research/playwright/static-server.mjs`**：保留以维持 B-01 复现脚本完整可运行。
