---
name: cyberterm-web-development
description: 开发、调试并验证 CyberTerm Web 固件烧写网站（website/index.html, css/site.css, js/main.js, js/core/*.js）与本地生产等效 HTTPS 测试环境。
---

# CyberTerm 网站开发技能（cyberterm-web-development）

## 1. 适用场景
- 修改 `website/index.html`、`website/css/site.css`、`website/js/main.js` 或 `website/js/core/*.js`；
- 维护本地生产等效 HTTPS 测试服务（`website/local-prod/`）；
- 运行或扩充单元测试、Mock 状态机测试与 Chrome/Edge Playwright E2E 测试。

## 2. 前置条件
- 已检出 `CyberTerm` 仓库的 `website` 分支；
- 已阅读 [`website/docs/web-flash-engineering-design.md`](../../docs/web-flash-engineering-design.md) 与 [`website/docs/QUALITY-GATES.md`](../../docs/QUALITY-GATES.md)。

## 3. 工具和环境
- Node.js `>= 20.0.0`、`npm`、`openssl`（用于自动生成本地自签 HTTPS 证书）；
- 桌面 Chrome 与 Edge，以及 `website/research/node_modules/playwright`（首次运行 `cd website && npm run setup:e2e` 安装固定版本 `playwright@1.66.1`）。

## 4. 标准操作流程
1. **确认架构解耦**：UI 仅读写 `WebFlashOrchestrator` 状态与事件；所有串口生命周期、1200 bps touch、看门狗保护、复位逻辑必须留在 `website/js/core/`。
2. **启动本地生产等效 HTTPS 调试**：
   ```bash
   cd website
   npm run local:start
   ```
   浏览器访问 `https://localhost:8443/`（与 `vimer.top` 完全一致的 CSP、`Permissions-Policy`、16 文件白名单与 `404` 隔离）。
3. **如新增运行时静态文件**：必须同步更新 `website/deploy/DEPLOY.md`、`website/deploy/deploy-vimer.mjs` 与 `website/local-prod/server.mjs` 的生产白名单。
4. **完成后关闭本地后台服务**：`npm run local:stop`。

## 5. 自动化测试命令
```bash
cd website
npm run test:unit    # 镜像与核心模块单元测试
npm run test:mock    # 状态机与异常恢复 Mock 测试
npm run test:static  # 零外网、懒加载、vendor SHA-256 与本地 HTTPS 契约审计
npm run test:e2e     # 真实 Chrome & Edge 本地 HTTPS E2E（Suite A 真加载 + Suite B 模拟流）
npm run test:all     # 一键跑完 Gate G2 全部非硬件门禁
```

## 6. 安全边界
- **禁止**修改官方 `website/vendor/esptool-js/{bundle.js,LICENSE}`；
- **禁止**引入外部 CDN、远程字体、外网请求或 `innerHTML`；
- **禁止**初始打开页面时静态导入 `vendor/esptool-js/bundle.js`；
- **禁止**在烧写过程中调用 `port.close()` 或切换波特率（防止 Windows `usbser.sys` 隐式复位）；
- **禁止**将 Mock/Playwright 模拟测试结果冒充为真机验收结果。

## 7. 常见故障及恢复方法
- **`static-audit.test.mjs` 报 vendor SHA-256 不一致**：核对 `.gitattributes` 含 `/website/vendor/esptool-js/* binary`，删除工作区被转成 CRLF 的两文件并执行 `git checkout -- website/vendor/esptool-js/bundle.js website/vendor/esptool-js/LICENSE`。
- **`local:start` 报端口占用**：先运行 `npm run local:stop`，或传 `--http-port=8081 --https-port=8444`。
- **Playwright 提示缺少浏览器或包**：运行 `cd website && npm run setup:e2e`。

## 8. 验收标准
- `npm run test:all` 返回退出码 `0`（0 失败、0 跳过）；
- `git status -s -- website/vendor/` 为空；
- `website/.local-prod/` 未出现在 `git status` 中。

## 9. 相关知识文档链接
- [Web 烧写系统架构](../../docs/knowledge/architecture/web-flasher-architecture.md)
- [烧写顶层状态机](../../docs/knowledge/engineering/flashing-state-machine.md)
- [浏览器 Web Serial 生命周期](../../docs/knowledge/engineering/browser-serial-lifecycle.md)
- [本地生产模拟环境](../../docs/knowledge/testing/local-testing.md)
