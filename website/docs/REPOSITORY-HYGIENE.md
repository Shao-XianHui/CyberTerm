# CyberTerm 版本库治理规范（Repository Hygiene）

> **适用范围**：整个 `CyberTerm` 仓库（重点治理 `website/` 网站工程、研究归档、技能与知识库，同时衔接根目录 `build/`、`skills/`、`docs/` 与 `.gitignore` / `.gitattributes`）。  
> **基本原则**：**正式发布物、研究证据、本地运行产物、过时冗余严格分层**；未经维护者确认，不得删除有争议或有历史价值的资产。

---

## 1. 四类文件分类标准

| 分类 | 名称 | 定义 | Git 策略 |
| --- | --- | --- | --- |
| **A 类** | 正式版本库文件 | 网站运行、核心模块、自动化测试、本地生产模拟工具、生产部署脚本、Nginx 配置、版本约束文件、长期工程文档、知识库与技能库 | **必须纳入 Git 长期维护** |
| **B 类** | 研究归档文件 | 具有长期工程复现和取证价值的专项研究报告、真机实验原始 JSON/CSV/通信日志、关键对比截图与只读实验工具 | **按“单份权威、不重复存副本”原则纳入归档** |
| **C 类** | 本地产物 | `node_modules/`、本地自签 TLS 证书、本地服务 PID/日志、临时测试报告、Playwright 缓存、编译中间产物 | **必须加入 `.gitignore`，严禁入库** |
| **D 类** | 过时或冗余文件 | 已被新文档取代的草案、字节完全相同的重复副本、不再维护的临时页面或测试脚本 | **标记待确认清单，经维护者批准后再清理** |

---

## 2. 目录管理原则

| 目录 | 定位 | 是否进入生产 `/var/www/vimer.top/` | 治理规则 |
| --- | --- | :---: | --- |
| `website/` 根目录（`index.html`, `favicon.svg`） | 生产静态入口 | **是（白名单）** | 仅放最小静态入口与图标；开发文档和 `package.json` 不进发布白名单 |
| `website/css/`, `website/js/`, `website/js/core/` | 正式前端源码与核心烧写引擎 | **是（白名单）** | 100% 纳入 Git；零外部请求、零 `innerHTML` |
| `website/vendor/` | 固定第三方静态依赖 | **仅 `esptool-js/{bundle.js,LICENSE}`** | 必须配套 `MANIFEST.md`（来源、版本、许可证、SHA-256），并在 `.gitattributes` 标注 `binary` |
| `website/tests/` | Node 原生自动化测试 | 否 | 100% 纳入 Git；作为 Gate G1/G2 必跑门禁 |
| `website/local-prod/` | 本地生产等效 HTTPS 启动器与只读硬件预检 | 否 | 100% 纳入 Git；运行态产物落盘在被忽略的 `website/.local-prod/` |
| `website/deploy/` | Nginx 配置、生产部署脚本与回滚手册 | 否 | 100% 纳入 Git；严禁存放服务器密钥、IP 凭据或证书私钥 |
| `website/docs/` | 工程设计、实施计划、质量门禁、治理文档与 `knowledge/` 知识库 | 否 | 100% 纳入 Git；单一事实源，结论须标 A/B/C/D 证据等级 |
| `website/skills/` | 面向未来智能体的可执行工程技能 | 否 | 100% 纳入 Git；与根目录 `skills/cyberterm/` 分工明确、互不冲突 |
| `website/research/` | Phase B 历史硬件研究工具与原始真机证据 | 否 | 保留唯一权威原始证据与可复现脚本；`node_modules/` 严格忽略；清理重复副本须审批 |
| `website/diag/` | 早期实验期只读/手动诊断页 | 否 | 暂归 D 类待确认（保留至 E4 双板验收完成后决定归档或移除） |
| `website/.local-prod/` | 本地自签证书、PID、日志、日常测试报告 | 否 | **C 类本地产物**，已在根目录 `.gitignore` 忽略 |
| `build/` | 已验收正式固件镜像与跨版本总表 | 否 | 仅保留经审核的 `CyberTerm-V*.bin` 与 `build/README.md`；新版本大产物推荐结合 GitHub Release 管理 |
| `TheHolyGrail/` | 实物硬件照片与关键视觉资产 | 否 | **硬性保护规则：任何分支或本地工作区存在 `TheHolyGrail/` 时严禁删除或批量清理**（当前 `website` 分支经核查不存在该目录） |

---

## 3. 专项资产管理规则

### 3.1 `package.json` 与 `package-lock.json`
- **`website/package.json`（A 类，必须提交）**：作为网站工程统一 CLI 入口（`local:start/stop`、`test*`），本身零第三方依赖；不在 16 项生产静态白名单内，不会被部署到 `vimer.top`。
- **`website/research/package.json` 与 `website/research/package-lock.json`（A/B 类，必须提交）**：锁定 `playwright@1.66.1` 精确版本，保证不同开发者运行 `npm run setup:e2e`（即 `npm --prefix ./research ci`）结果一致。
- **`node_modules/`（C 类，严禁提交）**：由 `website/research/.gitignore` 与根目录 `.gitignore` 共同屏蔽。

### 3.2 研究归档保留规则（JSON / CSV / LOG / PNG）
- **保留**：每个已完成硬件实验阶段（`B-01`, `B-02a`, `B-02b-1`, `B-02b-2`, `B-02b-3a`, `B-02b-3b-1`, `B-02b-3b-2`）的 **1 份原始 JSON**、**1 份原始通信/事件 LOG**、**1 份汇总 CSV**、**1 份阶段报告 Markdown**、以及首次验证异常现象的关键日志（如 `B02b3b2-Edge-20261229-025147-step2-bounce.log`）。
- **去重（需维护者确认）**：同一报告存在“带时间戳文件名”与“无时间戳别名文件名”且 SHA-256 100% 相同时，仅保留一份权威副本。
- **截图（PNG）**：仅保留作为里程碑基线的关键截图（如 B-01 Chrome/Edge 主页与诊断页对比基线 4 张）；日常回归测试截图与 JSON 一律写入被 `.gitignore` 忽略的 `website/.local-prod/reports/`。

### 3.3 固件产物（`.bin`）管理规则
- 根目录 `.gitignore` 已强制规则：忽略所有临时 `*.bin`，仅显式放行 `/build/CyberTerm-V[0-9]*.[0-9]*.bin` 与 `/build/README.md`。
- 本机开发编译产物一律输出到被忽略的 `.cyberterm/build/`，禁止散落到仓库根目录或 `website/`。
- **长期演进建议**：现有 14 个黑白屏历史正式镜像（总计 ~26.7 MiB）作为已审核校验基线保持不动；未来新增高频版本或三色屏大容量镜像时，优先在 GitHub Releases 分发 `.bin` 二进制，仓库内仅维护轻量的校验清单（版本号、板型、分区表哈希、SHA-256、下载地址），避免 Git 仓库体积线性膨胀。

### 3.4 依赖与 Vendor 管理规则
- 官方第三方静态库（当前唯一例外：`website/vendor/esptool-js/`）必须满足四要素：
  1. 原始发行包原样保留，**禁止直接修改源码**；ESP32-S3 特殊适配统一放在 `website/js/core/`。
  2. 保留完整许可证文件（`LICENSE`）。
  3. 在 `website/vendor/MANIFEST.md` 记录包名、精确版本、来源 URL、许可证与 SHA-256。
  4. 在根目录 `.gitattributes` 显式标注 `/website/vendor/esptool-js/* binary`，防止 Windows/Linux 换行符转换破坏字节一致性与哈希审计。

---

## 4. 新增文件决策标准与定期清理建议

### 新增文件前自检 4 问
1. **生产需要吗？** 若是，必须同时更新 `DEPLOY.md`、`deploy-vimer.mjs`、`local-prod/server.mjs` 的生产白名单并过静态审计。
2. **是否属于运行态临时产物？** 若是（证书、日志、截图、缓存），必须写入 `.local-prod/` 或 `.cyberterm/` 并确认已被 `.gitignore` 覆盖。
3. **是否与既有文档重复？** 优先更新权威知识库文档，禁止创建新的“v2/final/copy”副本。
4. **是否包含敏感信息？** 严禁入库服务器 SSH 私钥、Wi-Fi 密码、生产证书 `.pem/.key` 或个人设备凭证。

### 定期清理周期
- **每次发布前（Gate G2/G4）**：检查 `git status` 确认无未忽略本地产物，核对 `git status -s -- website/vendor/` 为空。
- **每个里程碑收口（如 E4 完成后）**：清理 `website/.local-prod/` 过期测试报告；经维护者批准后处理本周期新增的 D 类待清理清单。
