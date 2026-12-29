# vimer.top 部署、更新与回滚说明

> **架构性质**：100% 纯静态网站（HTML / CSS / 原生 ES Module + 同源按需加载 `vendor/esptool-js/bundle.js`），**无需 Node.js 服务端**，通过 Ubuntu + Nginx + Certbot（HTTPS）提供服务。  
> **上线门禁**：执行生产服务器更新前，请确认阶段 E4（黑白屏 + 三色屏）实机验收结果已由维护者审查通过，且最终部署分支与提交 SHA 已确认。

---

## 1. 静态运行时文件白名单（最小发布包）

仅以下静态运行时文件应暴露在 Nginx 网站根目录 `/var/www/vimer.top/` 下：

```text
index.html
favicon.svg
css/site.css
js/firmware.js
js/flasher.js
js/main.js
js/core/esp32s3-constants.js
js/core/device-manager.js
js/core/serial-session-manager.js
js/core/bootloader-manager.js
js/core/flash-engine.js
js/core/reset-manager.js
js/core/firmware-verifier.js
js/core/orchestrator.js
vendor/esptool-js/bundle.js
vendor/esptool-js/LICENSE
```

> **重要隔离要求**：以下目录和开发/研究产物**严禁**复制到 `/var/www/vimer.top/`：
> - `docs/`、`tests/`、`deploy/`、`diag/`、`research/`（含 `node_modules/` 与实验原始 JSON）
> - `README.md`、`ROADMAP.md`、`V0.1详细设计.md`、`vendor/MANIFEST.md`
> - `.git/` 与服务器证书私钥 `/etc/letsencrypt/`

### 固件文件说明
- 当前网站采用**本地读取模式**（用户通过浏览器文件选择器选择本地 `build/CyberTerm-V*.bin`，Nginx CSP `connect-src 'none'` 禁止任何网络上传或自动外联）。
- 如后续希望在 `vimer.top` 同步提供官方固件静态下载（例如 `/firmware/`），只需在 `nginx-vimer.top.conf` 中新增只读 `location /firmware/` 并把已核验 SHA-256 的 `.bin` 文件随发布目录同步，**无需修改 `connect-src 'none'`**（浏览器 `<a download>` 直接下载不触发 XHR/fetch）。

---

## 2. 一键生产部署脚本（`website/deploy/deploy-vimer.mjs` / `deploy-vimer.sh`）

仓库现已提供带前置测试门禁、备份校验、受限清空、完整性核验、HTTPS 验活与失败自动回滚的可执行部署脚本（跨平台支持 Windows PowerShell / Linux / macOS，零第三方 npm 依赖）：

### 2.1 模式 A：原地备份 + 清空 + 复制 + 失败自动回滚（默认 `--mode=inplace`）

```bash
# 生产部署必须显式传入 --confirm-production 与 --host
node website/deploy/deploy-vimer.mjs \
  --mode=inplace \
  --host=<user>@vimer.top \
  --target=/var/www/vimer.top \
  --verify-url=https://vimer.top \
  --confirm-production

# 或在 Linux / macOS / Git Bash 下运行 Shell 入口：
./website/deploy/deploy-vimer.sh --mode=inplace --host=<user>@vimer.top --confirm-production
```

脚本严格按以下 8 步顺序执行：
1. 运行本地全部自动化测试（`firmware` / `flasher` / `core-modules` / `orchestrator` / `static-audit`），任一失败立即中止；
2. 严格校验目标路径（仅允许 `/var/www/vimer.top` 或 `/var/www/vimer.top-*`，硬拦截 `/`、`/var/www`、`..` 及特殊字符）；
3. 连接 `vimer.top` 自动将现有站点完整备份至 `/var/www/vimer.top-backups/<timestamp>`；
4. 逐文件比对备份目录与现网目录 SHA-256，备份未通过校验绝不触碰目标目录；
5. 仅清空目标目录子项；
6. 仅复制 16 个白名单静态文件并校正权限（目录 `755` / 文件 `644`）；
7. 校验远端 16 个文件 SHA-256 100% 一致，并验证 `http→https` 301、`/` 200、CSP、`Permissions-Policy: serial=(self)`、核心 ES Module 与禁用路径 `404`；
8. 第 5–7 步任意失败时，**自动清空并逐字节恢复第 3 步已校验的备份**，同时复核回滚完整性。

### 2.2 模式 B：原子软链接发布（推荐更安全的可选方式，`--mode=symlink`）

```bash
node website/deploy/deploy-vimer.mjs \
  --mode=symlink \
  --host=<user>@vimer.top \
  --target=/var/www/vimer.top \
  --verify-url=https://vimer.top \
  --confirm-production
```

先在 `/var/www/vimer.top-releases/<timestamp>` 完整落盘白名单文件，再以 `ln -sfn` 原子切换 `/var/www/vimer.top`，零停机窗口；如健康检查失败则自动原子切回上一 release 目录。

---

## 3. 备选方式：服务器本地仓库 `git pull` + 白名单原子发布

在 `vimer.top` 上维护一份只读同步仓库（例如 `/opt/CyberTerm-repo`，**不直接将仓库根目录设为 Nginx `root`**，防止 `.git/`、`research/`、`tests/`、`docs/` 暴露），更新时拉取指定部署分支后，用白名单同步到时间戳发布目录并原子切换 `/var/www/vimer.top` 软链接：

### 3.1 首次在服务器准备只读仓库（仅需执行一次）

```bash
sudo mkdir -p /opt/CyberTerm-repo /var/www/vimer.top-releases
sudo chown "$USER":"$USER" /opt/CyberTerm-repo
git clone https://github.com/Shao-XianHui/CyberTerm.git /opt/CyberTerm-repo
cd /opt/CyberTerm-repo
git checkout <部署分支>
```

### 3.2 日常版本更新步骤（标准手工流程）

```bash
# 1. 拉取远端最新代码（严禁在服务器直接修改代码）
cd /opt/CyberTerm-repo
git fetch origin
git status
git pull --ff-only origin <部署分支>

# 核对当前提交 SHA 与预期发布提交一致
git rev-parse HEAD

# 2. 按白名单构建新的只读时间戳发布目录（排除 docs/tests/research/diag/.git）
RELEASE_DIR="/var/www/vimer.top-releases/$(date +%Y%m%d-%H%M%S)-$(git rev-parse --short HEAD)"
sudo mkdir -p "$RELEASE_DIR/css" "$RELEASE_DIR/js/core" "$RELEASE_DIR/vendor/esptool-js"

sudo cp website/index.html website/favicon.svg "$RELEASE_DIR/"
sudo cp website/css/site.css "$RELEASE_DIR/css/"
sudo cp website/js/firmware.js website/js/flasher.js website/js/main.js "$RELEASE_DIR/js/"
sudo cp website/js/core/*.js "$RELEASE_DIR/js/core/"
sudo cp website/vendor/esptool-js/bundle.js website/vendor/esptool-js/LICENSE "$RELEASE_DIR/vendor/esptool-js/"

# 3. 校正权限（目录 755，文件 644）
sudo find "$RELEASE_DIR" -type d -exec chmod 755 {} +
sudo find "$RELEASE_DIR" -type f -exec chmod 644 {} +

# 4. 原子切换当前生效发布目录（无需重启 Nginx，零中断）
sudo ln -sfn "$RELEASE_DIR" /var/www/vimer.top
```

> **是否需要重启 Nginx？** 仅更新静态文件时通过软链接切换即可立即生效，**无需重启 Nginx**；仅当修改了 `/etc/nginx/sites-available/vimer.top` 配置时才执行 `sudo nginx -t && sudo systemctl reload nginx`。  
> **缓存说明**：`nginx-vimer.top.conf` 对 `index.html` 设置了 `Cache-Control: no-cache, must-revalidate`，对 `/(css|js|vendor)/` 设置了 `max-age=3600, must-revalidate`（非 `immutable`）；用户硬刷新（`Ctrl+F5`）或最多 1 小时后即可自动重校验最新 `js/core/*.js`，上线后建议先用浏览器无痕窗口验证。

---

## 4. Nginx 与 HTTPS（Certbot）检查要点

`website/deploy/nginx-vimer.top.conf` 已包含 Web Serial 所需的全部安全与缓存配置：
- **HTTP → HTTPS 301 强制跳转**（Web Serial API 必须在 HTTPS 安全上下文运行）。
- **`Permissions-Policy: serial=(self), camera=(), microphone=(), geolocation=()`**（显式放行同源 Web Serial）。
- **严格 CSP**：`default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self'; font-src 'self'; connect-src 'none'; object-src 'none'; base-uri 'self'; form-action 'none'; frame-ancestors 'none'`。
- **静态资源路径匹配**：`location ~* ^/(css|js|vendor)/` 天然覆盖 `js/core/*.js` 子目录，且配合 `include /etc/nginx/mime.types` 正确返回 ES Module 所需的 JavaScript MIME。
- **隐藏文件拦截**：`location ~ /\.` 禁止访问 `.git` 等隐藏文件；`autoindex off` 禁止目录列举。

---

## 5. 上线后验证清单

```bash
# 1. HTTP 301 跳转 HTTPS
curl -I http://vimer.top/

# 2. 首页返回 200、no-cache、CSP 与 Permissions-Policy: serial=(self)
curl -I https://vimer.top/

# 3. ES Module（含 js/core/）与图标返回 200 及正确 MIME
curl -I https://vimer.top/js/main.js
curl -I https://vimer.top/js/core/orchestrator.js
curl -I https://vimer.top/favicon.svg

# 4. 非白名单研究/测试/隐藏路径必须返回 404
curl -I https://vimer.top/research/
curl -I https://vimer.top/tests/
curl -I https://vimer.top/.git/config
```

在桌面 Chrome / Edge 打开 `https://vimer.top/` 检查 DevTools：
1. Console 零错误、零 CSP 违规、零未捕获异常、零 404；
2. Network 初始加载包含 `index.html`、`favicon.svg`、`css/site.css`、`js/main.js` 与 `js/core/*.js`，**绝不提前加载 `vendor/esptool-js/bundle.js`**，零第三方外网请求；
3. 控制台确认 `window.isSecureContext === true` 且 `'serial' in navigator === true`；
4. 项目介绍、型号切换、折叠 FAQ 与“连接设备”按钮均可正常交互。

---

## 6. 秒级回滚方案

如线上版本出现任何异常，**切勿直接在服务器上改代码修复**，立即恢复上一已知正常版本：

- **若采用软链接发布（`--mode=symlink` 或第 3.2 节）**：

```bash
# 查看历史发布目录（按时间倒序）
ls -lt /var/www/vimer.top-releases/

# 原子回滚到上一已知正常版本
sudo ln -sfn /var/www/vimer.top-releases/<previous-release-dir> /var/www/vimer.top

# 核验当前指向
readlink -f /var/www/vimer.top
```

- **若采用原地覆盖发布（`--mode=inplace`）**：脚本在部署失败时会自动恢复本次备份；若上线后需手工回滚，可从 `/var/www/vimer.top-backups/` 中选取已校验的备份目录完整覆盖恢复。

所有修复必须回到 Git 仓库开发测试通过后，再按第 2 节或第 3.2 节发布新版本。

---

## 7. 本地预览与离线模拟部署测试

```powershell
# 1. 运行全部自动化测试（含本地离线模拟部署与故障注入自动回滚测试）
node --test website/tests/*.test.mjs

# 2. 在仓库根目录启动本地静态预览（http://localhost 属于浏览器安全上下文）
python -m http.server 8080 -d website
```
