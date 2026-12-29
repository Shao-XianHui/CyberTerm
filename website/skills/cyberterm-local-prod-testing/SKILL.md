---
name: cyberterm-local-prod-testing
description: 启动、验证、调试和关闭 CyberTerm 本地生产等效 HTTPS 模拟环境（website/local-prod/），在 Windows/Linux 本机零部署复现 vimer.top 的 HTTPS、HTTP 301、CSP、Permissions-Policy 与 16 文件白名单隔离。
---

# CyberTerm 本地生产模拟环境操作技能（cyberterm-local-prod-testing）

## 1. 适用场景
- 在本机预览和调试 `website/` 页面、ES Module、Web Serial / WebUSB API 与安全响应头；
- 校验本地工作区最新修改是否满足 `vimer.top` 生产 Nginx 同等约束（无需部署到服务器）；
- 为阶段 E4 实机浏览器烧写提供本地 `https://localhost:8443/` 安全上下文入口。

## 2. 前置条件
- 已检出 `CyberTerm` 仓库 `website` 分支；
- 已阅读 [`website/docs/knowledge/testing/local-testing.md`](../../docs/knowledge/testing/local-testing.md) 与 [`website/docs/QUALITY-GATES.md`](../../docs/QUALITY-GATES.md)。

## 3. 工具和环境
- Node.js `>= 20.0.0`、`npm`、`openssl`（自动生成本地自签证书至被忽略的 `website/.local-prod/certs/`）；
- 可选：若本机/WSL 已安装 `nginx`，可参考 [`website/deploy/nginx-local-prod.conf`](../../deploy/nginx-local-prod.conf) 运行真 Nginx 实例；
- 桌面 Chrome 与 Edge（用于 `npm run test:e2e`）。

## 4. 标准操作流程
1. **启动并自动验证本地生产等效环境**：
   ```bash
   cd website
   npm run local:start
   ```
   - 监听 `https://localhost:8443/`（HTTPS 静态服务）与 `http://localhost:8080/`（`301` 跳转 HTTPS）；
   - 直接按请求实时读取工作区磁盘上的 16 个白名单文件，**零内存缓存、零旧构建产物**；
   - 自动验证 `301` 跳转、精确生产 `CSP`、`Permissions-Policy: serial=(self)...` 与非白名单路径 `404`。
2. **随时核查运行状态与生产契约**：
   ```bash
   npm run local:status
   npm run local:verify
   ```
3. **浏览器手工验证**：打开 `https://localhost:8443/`（首次放行本地自签证书），检查 Console 零错误、Network 零外网请求且不预加载 `esptool-js`、`window.isSecureContext === true`、`'serial' in navigator === true`、`'usb' in navigator === true`。
4. **验证完成后停止服务**：
   ```bash
   npm run local:stop
   ```

## 5. 自动化测试命令
```bash
cd website
npm run test:static   # 验证静态审计 + 本地 HTTPS 301/CSP/404 + 16 文件与当前工作区逐字节一致
npm run test:e2e      # Chrome & Edge 真实加载本地生产等效 HTTPS + 5 条模拟 UI 端到端流
npm run test:all      # 完整非硬件自动化门禁（任一失败返回非零退出码）
```

## 6. 安全边界
- **默认禁止**连接 `vimer.top` 或任何公网主机；
- **严禁**将 `website/.local-prod/`（自签私钥/证书、PID、日志、报告）提交到 Git；
- **严禁**在正式网站代码中注入任何“仅限本地测试”的业务后门或跳过校验逻辑。

## 7. 常见故障及恢复方法
- **端口 `8080` / `8443` 被占用**：先运行 `npm run local:stop`，或以 `node ./local-prod/cli.mjs start --http-port=8081 --https-port=8444` 指定端口。
- **`openssl` 找不到**：确认系统 PATH 包含 Git/MSYS2 的 `openssl`（Windows 常见路径 `D:\msys64\usr\bin` 或 `Git\usr\bin`）。
- **页面仍显示旧版 JS**：检查浏览器 DevTools 勾选 “Disable cache” 后强刷（`Ctrl+F5`）；运行 `npm run test:static` 可证实服务端返回字节与磁盘 SHA-256 100% 一致。

## 8. 验收标准
- `npm run local:verify` 退出码 `0`；
- `npm run test:static` 与 `npm run test:e2e` 均退出码 `0`；
- `git status` 不包含 `website/.local-prod/`。

## 9. 相关知识文档链接
- [本地生产模拟环境](../../docs/knowledge/testing/local-testing.md)
- [单元与 Mock 测试边界](../../docs/knowledge/testing/mock-testing.md)
- [vimer.top 生产部署规范](../../docs/knowledge/deployment/production-deployment.md)
