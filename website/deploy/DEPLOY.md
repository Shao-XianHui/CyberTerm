# vimer.top 构建、部署、验证与回滚说明

> **架构性质**：**构建时关联，运行时完全独立**（Connected at Build Time. Independent at Runtime.）。  
> 权威中英文产品描述 Markdown（`docs/product/DESCRIPTION.{zh-CN,en}.md`）与唯一页面模板（`website/src/templates/page.html`）仅在**构建阶段**由零依赖 Node.js 脚本（`website/scripts/build.mjs`）渲染为独立静态发布目录 **`website/dist/`**；**生产服务器只托管 `website/dist/` 的纯静态产物，零 Node.js 后端、不解析 Markdown、不渲染模板**。

---

## 1. 完整构建与发布链路（源码 → 构建 → 本地验收 → `vimer.top`）

```text
权威文案源 (docs/product/DESCRIPTION.{zh-CN,en}.md)
  + 唯一页面模板 (website/src/templates/page.html)
  + 静态资产 (favicon.svg, css/, js/, vendor/esptool-js/)
          │
          ▼  cd website && npm run build  (Node.js 原生零依赖构建)
独立静态发布目录 website/dist/ (23 个确定性静态文件，Git 忽略)
  ├── index.html          (中文正式页，URL: https://vimer.top/)
  ├── en/index.html       (英文正式页，URL: https://vimer.top/en/)
  ├── favicon.svg
  ├── css/site.css
  ├── images/*.webp       (4 张真实 CyberTerm 硬件实拍图)
  ├── js/{firmware,flasher,product-copy,i18n,main}.js
  ├── js/core/*.js        (8 个核心 ES Module)
  └── vendor/esptool-js/{bundle.js,LICENSE}
          │
          ▼  cd website && npm run test:all  (本地 HTTPS 生产模拟 + 双浏览器 E2E + 构建一致性校验)
          ▼  deploy-vimer.mjs --confirm-production 或 服务器构建后原子发布
生产目录 /var/www/vimer.top/ (Ubuntu + Nginx + Certbot HTTPS)
```

### 1.1 中英文 URL 结构与语言切换机制
- **中文页面（默认）**：`https://vimer.top/` → 对应构建产物 `dist/index.html`（`<html lang="zh-CN">`）。
- **英文页面**：`https://vimer.top/en/` → 对应构建产物 `dist/en/index.html`（`<html lang="en">`，`/en` 自动 `301` 跳转 `/en/`）。
- **语言切换**：
  - 禁用 JS（`<noscript>`）或页面空闲时，顶栏 `中文 / EN` 通过原生 `<a href>` 在 `/` 与 `/en/` 之间直接切换；
  - 若设备已连接或正在选择/烧写固件，前端自动转为**原地无刷新切换语言**，绝不中断当前 Web Serial 会话或丢失状态。

### 1.2 23 项构建产物发布白名单（唯一允许进入 `/var/www/vimer.top/`）

```text
index.html
en/index.html
favicon.svg
css/site.css
images/hero-hardware.webp
images/dual-editions.webp
images/ssh-session.webp
images/field-usage.webp
js/firmware.js
js/flasher.js
js/product-copy.js
js/i18n.js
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

> **重要隔离要求**：以下源码、模板、构建工具与研究目录**严禁**进入 `website/dist/` 或 `/var/www/vimer.top/`：
> - `src/`、`scripts/`、`docs/`、`tests/`、`deploy/`、`diag/`、`research/`、`local-prod/`、`skills/`、`.local-prod/`
> - `package.json`、`README.md`、`ROADMAP.md`、`V0.1详细设计.md`、`vendor/MANIFEST.md`
> - `.git/` 与服务器证书私钥 `/etc/letsencrypt/`

---

## 2. 本地构建与生产模拟验收（发布前必跑）

```bash
cd website

# 1. 若修改过 docs/product/ 权威文案，先同步 README 并构建 dist/
npm run sync:product-copy

# 2. 单独构建 website/dist/（零第三方依赖）
npm run build

# 3. 跑全量门禁：构建一致性 + 静态审计 + 本地 HTTPS dist/ 契约 + 离线部署回滚 + Chrome/Edge 双语 E2E
npm run test:all

# 4. 本地生产等效 HTTPS 人工预览（直接托管 website/dist/，非开发源文件）
npm run local:start   # 访问 https://localhost:8443/ 与 https://localhost:8443/en/
npm run local:verify  # 校验 /、/en -> 301 /en/、/en/、CSP、Permissions-Policy、/src/ 404
npm run local:stop
```

---

## 3. 方式 A：一键生产部署脚本（`website/deploy/deploy-vimer.mjs` / `deploy-vimer.sh`）

脚本内置完整闭环：**自动构建 `website/dist/` → 跑全量本地测试（含构建一致性） → 备份现网并校验 SHA-256 → 受限清空或原子切换 → 仅复制 `dist/` 19 项白名单 → 核验远端 19 文件 SHA-256 及 `/` 与 `/en/` HTTPS 响应 → 任意失败自动回滚**。

```bash
# 模式 1（默认）：原地备份 + 校验 + 清空 + 复制 dist/ 19 文件 + 失败自动回滚
node website/deploy/deploy-vimer.mjs \
  --mode=inplace \
  --host=<user>@vimer.top \
  --target=/var/www/vimer.top \
  --verify-url=https://vimer.top \
  --confirm-production

# 模式 2（更安全可选）：时间戳目录 + ln -sfn 原子软链接切换 + 失败原子回滚
node website/deploy/deploy-vimer.mjs \
  --mode=symlink \
  --host=<user>@vimer.top \
  --target=/var/www/vimer.top \
  --verify-url=https://vimer.top \
  --confirm-production

# Linux / macOS / Git Bash Shell 入口：
./website/deploy/deploy-vimer.sh --mode=symlink --host=<user>@vimer.top --confirm-production
```

---

## 4. 方式 B：服务器本地只读仓库拉取 + 离线构建 + 原子发布

如维护者在 `vimer.top` 自行更新（服务器需装有 Node.js `>= 20` 仅用于构建期执行 `build.mjs`，**运行时无需 Node.js 进程**）：

```bash
# 1. 拉取远端 website 分支并核对提交 SHA
cd /opt/CyberTerm-repo
git fetch origin
git status
git checkout website
git pull --ff-only origin website
git rev-parse HEAD

# 2. 在构建期生成独立静态目录 website/dist/ 并执行一致性核验
cd /opt/CyberTerm-repo/website
node ./scripts/build.mjs
node ./scripts/sync-product-copy.mjs --check

# 3. 仅将 website/dist/ 完整复制到时间戳发布目录（严禁复制仓库其他目录）
RELEASE_DIR="/var/www/vimer.top-releases/$(date +%Y%m%d-%H%M%S)-$(git rev-parse --short HEAD)"
sudo mkdir -p "$RELEASE_DIR"
sudo cp -a /opt/CyberTerm-repo/website/dist/. "$RELEASE_DIR/"
sudo find "$RELEASE_DIR" -type d -exec chmod 755 {} +
sudo find "$RELEASE_DIR" -type f -exec chmod 644 {} +

# 4. 原子切换生效软链接（纯静态，无需重启 Nginx）
sudo ln -sfn "$RELEASE_DIR" /var/www/vimer.top
```

---

## 5. Nginx 配置与上线后验活清单

`website/deploy/nginx-vimer.top.conf` 已同时为 `/`、`/index.html`、`/en/`、`/en/index.html` 配置 `Cache-Control: no-cache, must-revalidate`、`Content-Security-Policy`（`connect-src 'none'`）与 `Permissions-Policy: serial=(self), camera=(), microphone=(), geolocation=()`；若首次部署新配置，执行 `sudo nginx -t && sudo systemctl reload nginx`。

```bash
# 1. HTTP 301 跳转 HTTPS
curl -I http://vimer.top/

# 2. 中文首页 (/) 与英文首页 (/en/) 均返回 200、no-cache、CSP 与 Permissions-Policy
curl -I https://vimer.top/
curl -I https://vimer.top/en/

# 3. 核心 ES Module 与静态图标返回 200 及正确 MIME
curl -I https://vimer.top/js/product-copy.js
curl -I https://vimer.top/js/i18n.js
curl -I https://vimer.top/js/main.js
curl -I https://vimer.top/js/core/orchestrator.js
curl -I https://vimer.top/favicon.svg

# 4. 源码模板、构建脚本、研究与隐藏路径必须全部返回 404
curl -I https://vimer.top/src/templates/page.html
curl -I https://vimer.top/scripts/build.mjs
curl -I https://vimer.top/research/
curl -I https://vimer.top/tests/
curl -I https://vimer.top/.git/config
```

在桌面 Chrome / Edge 无痕窗口检查 `https://vimer.top/` 与 `https://vimer.top/en/`：
1. Console 零错误、零 CSP 违规、零 404；
2. Network 零第三方外网请求，且**绝不提前加载 `vendor/esptool-js/bundle.js`**；
3. `window.isSecureContext === true` 且 `'serial' in navigator === true`；
4. `中文 / EN` 切换正常，中英文四部分产品介绍与 `docs/product/` 权威文案一致。

---

## 6. 秒级回滚方案

如线上版本出现异常，**切勿直接在服务器热修代码**，立即回滚到上一已知正常版本：

- **软链接模式（`--mode=symlink` 或第 4 节）**：
  ```bash
  ls -lt /var/www/vimer.top-releases/
  sudo ln -sfn /var/www/vimer.top-releases/<previous-release-dir> /var/www/vimer.top
  readlink -f /var/www/vimer.top
  ```
- **原地覆盖模式（`--mode=inplace`）**：脚本在发布失败时已自动恢复备份；上线后手工回滚可从 `/var/www/vimer.top-backups/` 选定已校验备份覆盖回 `/var/www/vimer.top/`。
