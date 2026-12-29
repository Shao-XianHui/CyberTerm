# CyberTerm Website（vimer.top）

> **当前工程状态**：**E3 工程集成与收尾就绪**（静态运行时、核心适配层 `js/core/`、本地生产等效 HTTPS 测试环境、Chrome/Edge 自动化 E2E、生产一键部署与故障自动回滚脚本、版本库治理、项目知识库与技能库均已完成并通过全部非硬件自动化门禁）。  
> **尚未完成项（待授权）**：**阶段 E4 双板真实硬件烧写验收**（黑白屏 `ESP32-S3-RLCD-4.2` + 三色屏 `ESP32-S3-Touch-RLCD-4.2C`）及 **`vimer.top` 正式生产部署**。

---

## 1. 定位与架构原则

本目录承载 `vimer.top` 静态网站与 ESP32-S3 浏览器固件烧写工具，坚持：
- **100% 纯静态、零后端、零构建、零外网请求**（严格 CSP `connect-src 'none'` + `Permissions-Policy: serial=(self)`）；
- **保留未修改的官方 `vendor/esptool-js/bundle.js`（`0.8.0`，Apache-2.0，按需懒加载）**，全部 ESP32-S3 实机适配（1200 bps touch、二次授权引导、`UARTDEV_BUF_NO=4`、看门狗保护、单会话不关口、清 `OPTION1[0]` + RTS 主复位 / RWDT 兜底、450 ms 去抖）收敛于 `website/js/core/`；
- **严格区分三类测试环境**：Local Production-like（本地生产等效 HTTPS）、Mock / Simulation（模拟测试）、Real Hardware（真实硬件），绝不以 Mock 结果冒充真机结果。

---

## 2. 开箱即用：本地开发与测试命令

> 需 Node.js `>= 20.0.0` 与 `openssl`（Windows Git / MSYS2 均自带）。所有本地运行态证书、PID 与测试报告均自动生成在被 `.gitignore` 忽略的 `website/.local-prod/` 下，默认禁止连接 `vimer.top`。

```bash
cd website

# 首次准备 Chrome / Edge Playwright 自动化测试依赖（固定 playwright@1.66.1）
npm run setup:e2e

# 启动 / 查看 / 验活 / 停止本地生产等效 HTTPS 服务（HTTPS 8443 + HTTP 8080 -> 301 + 生产 CSP/404 隔离）
npm run local:start
npm run local:status
npm run local:verify
npm run local:stop

# 分层质量门禁测试（均有明确退出码）
npm run test:unit      # 单元测试 + 14 个真实 build/CyberTerm-V*.bin 镜像校验
npm run test:mock      # 状态机与异常恢复 Mock 测试
npm run test:static    # 零外网、按需懒加载、vendor SHA-256 与本地 HTTPS 生产契约测试
npm run test:release   # 静态审计 + 离线部署模拟与 4 类故障注入自动回滚测试
npm run test           # 一键运行全部 Node 测试套件（unit + mock + static + release）
npm run test:e2e       # 真实 Chrome & Edge 本地 HTTPS E2E（Suite A 真实加载 + Suite B 模拟 UI 流）
npm run test:all       # Gate G2 完整非硬件自动化门禁（test + test:e2e）
npm run test:hardware  # 纯只读硬件 PnP 与固件哈希预检（绝不自动开串口或烧写）
```

---

## 3. 目录导航

```text
website/
├── index.html, favicon.svg, css/site.css   # 生产静态入口（16 项发布白名单）
├── js/                                     # firmware.js, flasher.js, main.js 与 core/（8 个核心 ES Module）
├── vendor/                                 # 官方 esptool-js@0.8.0（二进制保护、零修改）与 MANIFEST.md
├── local-prod/                             # 本地生产等效 HTTPS 启动器、CLI 与只读硬件预检
├── tests/                                  # Node 原生单元测试、Mock 测试、静态审计、本地契约与部署回滚测试
├── deploy/                                 # vimer.top Nginx 配置、一键安全部署脚本（inplace/symlink）与 DEPLOY.md
├── docs/                                   # 工程设计、实施计划、质量门禁、版本库治理与 knowledge/ 长期知识库
├── skills/                                 # 面向未来智能体的 7 项可执行工程技能库
└── research/                               # Phase B 硬件研究复现脚本、Playwright E2E 与原始真机证据归档
```

---

## 4. 核心文档与知识资产索引

- **E4 V2.2 双板实机验收基线**：[`docs/E4-ACCEPTANCE.md`](docs/E4-ACCEPTANCE.md)
- **工程质量门禁**：[`docs/QUALITY-GATES.md`](docs/QUALITY-GATES.md)
- **项目知识库（A/B/C/D 证据分级 + 代码/测试追溯索引）**：[`docs/knowledge/README.md`](docs/knowledge/README.md)
- **可执行工程技能库（7 项）**：[`skills/README.md`](skills/README.md)
- **版本库治理与逐文件审计**：[`docs/REPOSITORY-HYGIENE.md`](docs/REPOSITORY-HYGIENE.md)、[`docs/REPOSITORY-AUDIT.md`](docs/REPOSITORY-AUDIT.md)
- **生产部署与回滚手册**：[`deploy/DEPLOY.md`](deploy/DEPLOY.md)
- **Phase A/B 总研究报告与工程设计**：[`docs/web-flash-research.md`](docs/web-flash-research.md)、[`docs/web-flash-engineering-design.md`](docs/web-flash-engineering-design.md)
