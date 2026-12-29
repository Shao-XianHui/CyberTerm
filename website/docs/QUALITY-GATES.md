# CyberTerm Website 工程质量门禁（Quality Gates）

> **核心原则**：严禁混用测试证据级别；Mock 通过不等于真实硬件通过，本地 HTTPS 模拟通过不等于生产服务器通过。任何未验证项必须如实标注，不得跳过测试。

---

## 1. 六层测试证据矩阵

| 测试层级 | 命令入口（`cd website`） | 证明内容 | **不能证明**的内容 | 证据等级 |
| --- | --- | --- | --- | --- |
| **1. Unit（单元测试）** | `npm run test:unit` | 纯模块算法与契约正确：14 个正式固件镜像结构/哈希、分区表校验、MD5、MAC 跨模式归一化、跨板拦截、RTS/RWDT 寄存器写入序列 | 真实浏览器 API 行为或真实 ESP32-S3 响应 | C（代码逻辑实证） |
| **2. Mock（模拟测试）** | `npm run test:mock` | 完整状态机、二次确认失效、并发防抖、1200 bps `NetworkError`、弹回检测、中途中断、MD5 不匹配、三色屏防错、无 DSR 降级为 `WrittenUnconfirmed` | 真实 USB 枚举时序、Windows `usbser.sys` 行为或 Flash 持久化 | C（模拟行为） |
| **3. Static Audit（静态与生产等效审计）** | `npm run test:static` | 零外网请求/CDN/上传、初始不加载 `esptool-js`、官方 vendor SHA-256 跨平台一致（LF 二进制保护）、本地 HTTPS 301/CSP/`Permissions-Policy`/16 文件白名单与 `404` 隔离 | 浏览器运行时渲染或真实生产证书续签 | A/B（确定性资产核验） |
| **4. Release / Deploy Simulation（离线发布与回滚验证）** | `npm run test:release` | 生产部署脚本路径硬护栏、`--confirm-production` 门禁、`inplace` / `symlink` 全流程、4 类故障注入（备份校验失败中止、复制中断/哈希篡改/HTTP 异常自动逐字节回滚） | 真实 SSH 连通性或 `vimer.top` 主机权限 | C（离线模拟） |
| **5. Browser E2E（真实浏览器测试）** | `npm run test:e2e` | 真实 Chrome & Edge 在本地生产等效 HTTPS（含 `vimer.top` 同款 CSP 与 `Permissions-Policy`）下零报错加载、ES Module 解析、`window.isSecureContext`、Web Serial / WebUSB API 暴露、按需懒加载及 5 条 UI 端到端交互流 | 真实硬件 USB 弹窗授权与物理 Flash 读写 | A（页面加载）+ C（模拟 UI 流） |
| **6. Hardware & Production（真机与生产验活）** | `npm run test:hardware`（只读预检）+ 人工授权实机烧写 + 生产上线核查 | 黑白屏 & 三色屏真机 1200 bps 进 ROM、MAC 核验、`0x10000` 写入、设备端 MD5、自动复位、屏幕启动确认、NVS 保留；以及 `https://vimer.top/` 线上真实可用 | — | **A（最高级真机/生产实测）** |

---

## 2. 阶段发布门禁标准

### Gate G1：本地开发提交门禁（每次改代码必跑）
```bash
cd website
npm run test
```
通过条件：
- `firmware` / `flasher` / `core-modules` / `orchestrator` / `static-audit` / `local-prod` / `deploy` 全部退出码 `0`（0 失败、0 跳过）。
- `git status -s -- website/vendor/` 为空（官方 vendor 零改动）。

### Gate G2：合入 `website` 分支 / PR 门禁
```bash
cd website
npm run test:all
```
通过条件：
- Gate G1 全部通过；
- Chrome 与 Edge 双浏览器 `test:e2e` 全部通过（Suite A 零控制台错误/零外网请求/零提前加载 `esptool-js`，Suite B 5/5 交互流通过）；
- 自动归档 JSON 报告生成于 `website/.local-prod/reports/`（被 `.gitignore` 忽略，不污染工作区）。

### Gate G3：双板实机验收门禁（阶段 E4，进入生产发布前必需）
前置条件：
1. Gate G2 全部通过；
2. 仅连接**单块目标板**，另一块板物理断开；
3. 运行 `npm run test:hardware`（纯只读预检）确认目标 MAC 与目标镜像 SHA-256；
4. 取得维护者明确人工授权。

通过条件（黑白屏与三色屏**分别独立判定**，不得互相替代）：
- 设备身份（Base MAC）与目标板型 100% 匹配；
- 运行态通过 1200 bps touch 自动进入 ROM（或明确记录手工兜底）；
- 烧写前只读分区表核验通过，禁止全片擦除；
- `0x10000` 写入完成且设备端 `SPI_FLASH_MD5` 与本地 100% 一致；
- 烧后自动复位退出 ROM，USB 重新枚举恢复应用态；
- 维护者目视确认屏幕正常显示目标版本号且既有 NVS 配置保留。

> **三色屏当前门禁说明**：在三色屏正式编译固件产物与分区表基线哈希确立前，允许通过 UI/架构防错验收（确认严禁烧入黑白屏镜像），真实烧写验收待三色屏正式固件就绪后独立补齐。

### Gate G4：生产发布门禁（部署到 `vimer.top`）
通过条件：
- Gate G2 + Gate G3（目标开放板型）均已通过并由维护者审查；
- `git status` 干净，部署分支与目标提交 SHA 已锁定；
- 通过 `website/deploy/deploy-vimer.mjs --confirm-production`（默认 `inplace` 或可选 `symlink`）执行发布：前置测试通过 → 备份并校验通过 → 白名单 16 文件落盘 → SHA-256 与 HTTPS 验活通过；
- 若任意验证失败，确认脚本已自动回滚且回滚完整性校验通过。
