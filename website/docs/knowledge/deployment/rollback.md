# 生产故障自动回滚与手工秒级恢复（Rollback）

> **核心原则**：线上发现异常时**严禁直接在服务器工作区修改代码热修**；立即回滚到上一已知正常版本，回到本地 Git 仓库修复并完整通过 Gate G1–G4 后再重新发布。

## 1. 脚本内置自动回滚机制（已通过 4 类故障注入离线实测 [C]）

| 故障注入场景 | 脚本自动处置 | 实测验证结果 |
| --- | --- | --- |
| `backup_verify`（备份校验失败） | **在清空目标目录前立即中止**，现网文件零触碰 | `deploy.test.mjs` PASS |
| `copy_midway`（复制中途失败） | 自动清空半成品并逐字节恢复已校验备份 + 复核 SHA-256 | `deploy.test.mjs` PASS |
| `integrity_corrupt`（远端 SHA-256 不一致） | 自动逐字节恢复已校验备份 + 复核 SHA-256 | `deploy.test.mjs` PASS |
| `http_verify`（HTTPS/头/404 验活失败） | `inplace` 模式自动恢复备份；`symlink` 模式原子 `ln -sfn` 切回上一 release 目录 | `deploy.test.mjs` PASS |

## 2. 线上手工回滚命令

### 方式 A：软链接发布模式（秒级原子回滚）
```bash
ls -lt /var/www/vimer.top-releases/
sudo ln -sfn /var/www/vimer.top-releases/<previous-release-dir> /var/www/vimer.top
readlink -f /var/www/vimer.top
```

### 方式 B：原地覆盖发布模式（从已校验备份恢复）
```bash
ls -lt /var/www/vimer.top-backups/
BACKUP="/var/www/vimer.top-backups/<verified-backup-dir>"
sudo find /var/www/vimer.top -mindepth 1 -maxdepth 1 -exec rm -rf {} +
sudo cp -a "$BACKUP/." /var/www/vimer.top/
```

回滚完成后立即复核 `curl -I https://vimer.top/` 与 `curl -I https://vimer.top/js/core/orchestrator.js`。
