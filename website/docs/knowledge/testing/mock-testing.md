# 单元与 Mock 测试边界（Mock Testing）

> **铁律**：Mock 测试用于验证**确定性算法、状态机迁移、安全护栏和故障自动回滚逻辑**，**永远不能替代真实 ESP32-S3 硬件验收或真实生产部署验收**。

## 1. 测试分层与命令

| 命令（`cd website`） | 覆盖文件 | 证明范围 | 明确标注 |
| --- | --- | --- | --- |
| `npm run test:unit` | `firmware.test.mjs`、`core-modules.test.mjs` | 14 个真实 `build/CyberTerm-V*.bin` 镜像校验、分区表哈希、MD5、MAC 归一化、跨板拦截、RTS/RWDT 寄存器序列 | Unit + Real `.bin` |
| `npm run test:mock` | `flasher.test.mjs`、`orchestrator.test.mjs` | 首访二次授权、复访零弹窗、RWDT 兜底 + 瞬闪去抖、1200 bps 弹回、中途断线、MD5 不匹配、三色屏拦截、无 DSR 降级 `WrittenUnconfirmed` | `SIMULATED_MOCK_ONLY` |
| `npm run test:static` | `static-audit.test.mjs`、`local-prod.test.mjs` | 零外网请求、零 `innerHTML`、初始不加载 `esptool-js`、官方 vendor SHA-256 一致、本地 HTTPS/301/CSP/404 隔离 | Static Audit |
| `npm run test:release` | `static-audit` + `local-prod` + `deploy.test.mjs` | 部署脚本危险路径拦截、`--confirm-production` 门禁、`inplace`/`symlink` 本地离线模拟、4 类故障注入自动逐字节回滚 | Offline Deploy Sim |
| `npm run test:e2e` | `research/playwright/e3-site-e2e.mjs` | Suite A：真实 Chrome & Edge 本地 HTTPS 零 Mock 页面加载；Suite B：5 条模拟串口 UI 端到端流 | Suite A = Real Browser; Suite B = `SIMULATED_MOCK_ONLY` |

## 2. 防止 Mock 绕过真实安全门禁的约束

- 正式网站源码（`website/index.html`、`js/main.js`、`js/core/*.js`）中**严禁包含任何测试后门、Mock 开关或跳过安全检查的参数**。
- Playwright Mock 仅通过外部测试脚本的 `context.addInitScript` 与 `page.route("**/vendor/esptool-js/bundle.js")` 注入，被测业务代码与生产发布文件 100% 字节一致。
