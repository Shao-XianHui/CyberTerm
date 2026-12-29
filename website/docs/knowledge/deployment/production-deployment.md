# vimer.top 生产部署规范（Production Deployment）

> 权威脚本与手册：[`website/deploy/deploy-vimer.mjs`](../../../deploy/deploy-vimer.mjs)、[`website/deploy/deploy-vimer.sh`](../../../deploy/deploy-vimer.sh)、[`website/deploy/DEPLOY.md`](../../../deploy/DEPLOY.md)、[`website/deploy/nginx-vimer.top.conf`](../../../deploy/nginx-vimer.top.conf)

## 1. 生产架构基线 [B]

- **托管形态**：Ubuntu + Nginx + Certbot HTTPS，**100% 纯静态文件**，零 Node.js 后端、零数据库、零外网请求。
- **发布白名单**：仅限 16 个经静态审计的运行时文件（`index.html`, `favicon.svg`, `css/site.css`, `js/{firmware,flasher,main}.js`, `js/core/*.js` 8 文件, `vendor/esptool-js/{bundle.js,LICENSE}`）。
- **严禁上线**：`docs/`, `tests/`, `deploy/`, `diag/`, `research/`, `local-prod/`, `skills/`, `.local-prod/`, `package.json`, `.git/`, 证书私钥。

## 2. 一键安全部署流程（8 步强制顺序）

生产连接必须显式传入 `--confirm-production` 与 `--host=<user>@vimer.top`：

```bash
# 模式 A（默认）：原地备份 + 校验 + 清空 + 白名单复制 + 失败自动回滚
node website/deploy/deploy-vimer.mjs \
  --mode=inplace \
  --host=<user>@vimer.top \
  --target=/var/www/vimer.top \
  --verify-url=https://vimer.top \
  --confirm-production

# 模式 B（更安全可选）：时间戳目录 + ln -sfn 原子软链接切换 + 失败原子回滚
node website/deploy/deploy-vimer.mjs \
  --mode=symlink \
  --host=<user>@vimer.top \
  --target=/var/www/vimer.top \
  --verify-url=https://vimer.top \
  --confirm-production
```

脚本内置安全保障（已通过 `website/tests/deploy.test.mjs` 6 项离线模拟与故障注入验证 [C]；真实服务器上线验收尚待授权 [D]）：
1. 前置执行完整本地测试门禁，任一失败立即中止；
2. 硬校验目标路径（仅允许 `/var/www/vimer.top` 或 `/var/www/vimer.top-*`，严防误删其他目录）；
3. 备份现网目录至 `/var/www/vimer.top-backups/<timestamp>` 并逐文件校验 SHA-256；
4. 备份校验通过后才清空目标目录并复制 16 个白名单文件；
5. 全量校验远端 16 文件 SHA-256、HTTP→HTTPS `301`、`/` `200`、CSP、`Permissions-Policy: serial=(self)`、核心 ES Module 与禁用路径 `404`；
6. 第 4–5 步任意异常立即自动恢复已校验备份并复核哈希。
