# 本地生产模拟环境（Local Production-like Testing）

> 实现位置：[`website/local-prod/server.mjs`](../../../local-prod/server.mjs)、[`website/local-prod/cli.mjs`](../../../local-prod/cli.mjs)、[`website/package.json`](../../../package.json)

## 1. 为什么需要本地生产模拟环境？

避免“每次改页面都必须先部署到 `vimer.top` 才能验证 HTTPS、CSP、`Permissions-Policy` 和 ES Module 路径”，在 Windows 本机即可零依赖复现与 `website/deploy/nginx-vimer.top.conf` 完全等效的运行约束。

## 2. 环境能力与生产等效对照 [A]

| 生产特性（`vimer.top` Nginx） | 本地等效实现（`website/local-prod/server.mjs`） | 验证方式 |
| --- | --- | --- |
| HTTP 80 → HTTPS 301 跳转 | `http://localhost:8080/` → `301 https://localhost:8443/` | `npm run local:verify` / `local-prod.test.mjs` |
| HTTPS 安全上下文（Web Serial / WebUSB） | 自动调用本机 `openssl` 在被 `.gitignore` 忽略的 `website/.local-prod/certs/` 生成自签证书 | Chrome & Edge 实测 `isSecureContext === true` |
| 16 文件最小发布白名单 | 仅允许访问 16 个正式运行时文件；`/tests/`、`/research/`、`/docs/`、`/diag/`、`/deploy/`、`/.git/`、`/package.json` 全部返回 **`404`** | `local-prod.test.mjs` & `e3-site-e2e.mjs` |
| 严格 CSP & `Permissions-Policy` | 与 `nginx-vimer.top.conf` 逐字符一致 | `local:verify` & Playwright Suite A |
| 缓存策略 | `/` & `/index.html` 为 `no-cache, must-revalidate`；`/(css|js|vendor)/` 为 `public, max-age=3600, must-revalidate` | `local-prod.test.mjs` |
| 备选真 Nginx 本地验证 | 提供 [`website/deploy/nginx-local-prod.conf`](../../../deploy/nginx-local-prod.conf) 供 WSL / Linux / Nginx-for-Windows 使用 | 手工配置 |

## 3. 一键命令速查（在 `website/` 目录执行）

```bash
cd website
npm run setup:e2e      # 首次或更新依赖时安装固定版 Playwright (website/research)
npm run local:start    # 启动后台本地 HTTPS(8443) + HTTP(8080 301) 并自动自检
npm run local:status   # 查看运行 PID 与实时安全头/404 校验结果
npm run local:verify   # 对运行中的服务执行生产等效契约断言
npm run local:stop     # 优雅停止本地服务并清理 PID 状态
npm run test           # 运行全部 Node 单元 + Mock + 静态审计 + 本地生产契约 + 离线部署故障注入测试
npm run test:e2e       # 在真实 Chrome & Edge 上运行本地 HTTPS E2E（自动启停服务并归档报告）
npm run test:all       # 一键跑完 test + test:e2e（Gate G2）
npm run test:hardware  # 纯只读硬件 PnP + 固件哈希预检（绝不自动开串口或烧写）
```

> **安全边界**：所有本地命令默认**禁止连接 `vimer.top` 生产服务器**；所有运行态证书、PID、日志与日常测试报告均落在被 `.gitignore` 忽略的 `website/.local-prod/` 下。
