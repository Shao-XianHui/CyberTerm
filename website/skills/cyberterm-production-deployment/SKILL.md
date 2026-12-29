---
name: cyberterm-production-deployment
description: 将经过验收的 CyberTerm 静态网站安全部署到 vimer.top 生产服务器，执行备份校验、白名单落盘、HTTPS 验活与自动/手工回滚。
---

# CyberTerm 生产部署与回滚技能（cyberterm-production-deployment）

## 1. 适用场景
- 在 Gate G1–G3 全部通过并获得维护者明确授权后，将 `website/` 16 个白名单静态文件发布到 `vimer.top`；
- 本地离线模拟演练部署脚本与故障自动回滚；
- 生产环境出现异常时执行秒级回滚。

## 2. 前置条件
- Gate G2（`npm run test:all`）与目标板型 Gate G3（实机验收）已获维护者批准；
- `git status` 干净，待发布的分支与提交 SHA 已确定；
- 已获得维护者明确授权连接 `vimer.top` 及合法的 SSH 访问凭据（严禁硬编码密码或私钥入库）。

## 3. 工具和环境
- Node.js `>= 20.0.0`、`ssh`、`scp`、`curl`；
- 部署脚本：`website/deploy/deploy-vimer.mjs` 与 `website/deploy/deploy-vimer.sh`；
- 生产服务器：Ubuntu + Nginx（`website/deploy/nginx-vimer.top.conf`）+ Certbot HTTPS。

## 4. 标准操作流程
1. **先跑本地离线发布与故障注入演练（不连生产）**：
   ```bash
   cd website
   npm run test:release
   ```
2. **向维护者确认发布参数并获取显式授权**（分支、提交 SHA、部署模式 `inplace` 或 `symlink`、目标主机与目录 `/var/www/vimer.top`）。
3. **执行一键生产发布**（默认 `inplace` 8 步备份清空复制，或更安全的 `symlink` 原子发布）：
   ```bash
   node website/deploy/deploy-vimer.mjs \
     --mode=inplace \
     --host=<user>@vimer.top \
     --target=/var/www/vimer.top \
     --verify-url=https://vimer.top \
     --confirm-production
   ```
   （可选原子软链接模式：将 `--mode=inplace` 改为 `--mode=symlink`。）
4. **人工复核生产页面**：用无痕 Chrome / Edge 打开 `https://vimer.top/`，检查 DevTools Console 零报错、Network 零外网请求且不预加载 `esptool-js`、`window.isSecureContext === true`、`'serial' in navigator === true`。

## 5. 自动化测试命令
```bash
cd website
npm run test:release   # 静态审计 + 本地 HTTPS 契约 + 6 项离线部署与 4 类故障注入自动回滚测试
```

## 6. 安全边界
- **严禁**未经维护者明确授权传入 `--confirm-production` 或连接生产服务器；
- **严禁**绕过目标路径白名单（仅允许 `/var/www/vimer.top` 或 `/var/www/vimer.top-*`）；
- **严禁**复制 `docs/`、`tests/`、`research/`、`diag/`、`deploy/`、`local-prod/`、`skills/`、`.git/`、`package.json` 到生产目录；
- **严禁**在生产服务器上直接编辑文件热修代码。

## 7. 常见故障及恢复方法
- **发布中途失败（复制/SHA-256/HTTPS 验活异常）**：脚本自动触发逐字节备份恢复（`inplace`）或原子切回上一 release 软链接（`symlink`）并复核完整性。
- **上线后发现问题需手工秒级回滚**：
  - `symlink` 模式：`sudo ln -sfn /var/www/vimer.top-releases/<previous> /var/www/vimer.top`；
  - `inplace` 模式：从 `/var/www/vimer.top-backups/<verified-backup>` 完整覆盖回 `/var/www/vimer.top`。

## 8. 验收标准
- 部署脚本退出码 `0`；
- 远端 16 文件 SHA-256 与本地 100% 一致；
- `http://vimer.top/` 返回 `301 → https://vimer.top/`，首页 `200` 且 CSP / `Permissions-Policy: serial=(self)` 正确，`/research/` `/tests/` `/.git/config` 均返回 `404`。

## 9. 相关知识文档链接
- [vimer.top 生产部署规范](../../docs/knowledge/deployment/production-deployment.md)
- [生产故障自动回滚与手工秒级恢复](../../docs/knowledge/deployment/rollback.md)
- [部署手册 DEPLOY.md](../../deploy/DEPLOY.md)
