# vimer.top V0.1 部署与运维说明

> 本说明仅用于经过明确授权后的手工部署（V0.1 范围，不提前建设自动化发布流水线）。  
> 执行生产部署前，请确认 `website/docs/prototype-and-acceptance.md` 中真机烧录与恢复验收已由用户确认通过，或已取得用户明确授权先以“仅项目介绍”形态上线。

---

## 1. 部署文件白名单（最小发布包）

仅以下静态运行时文件应复制到服务器发布目录（推荐 `/var/www/vimer.top/`）：

```text
index.html
css/site.css
js/firmware.js
js/flasher.js
js/main.js
vendor/esptool-js/bundle.js
vendor/esptool-js/LICENSE
```

以下开发与文档文件**不要**部署到 Web 根目录：

- `README.md`、`ROADMAP.md`、`V0.1详细设计.md`
- `docs/`、`tests/`、`deploy/`、`vendor/MANIFEST.md`

---

## 2. 本地预览

`http://localhost` 被现代浏览器视为安全上下文（Secure Context），可直接用于预览布局及授权后的 Web Serial 测试：

```powershell
# 在仓库根目录运行（Python 3）
python -m http.server 8080 -d website
```

随后访问 `http://localhost:8080/`。

---

## 3. Ubuntu + Nginx + Certbot 部署步骤

### 3.1 前置检查（不修改现有服务）

1. 检查域名解析（确认 `vimer.top` 的 A / AAAA 记录指向目标主机）：
   ```bash
   dig +short A vimer.top
   dig +short AAAA vimer.top
   ```
2. 检查服务器 80 / 443 端口监听与已有 Nginx 站点配置，避免覆盖现有服务：
   ```bash
   sudo ss -tlnp | grep -E ':(80|443)\b'
   ls -la /etc/nginx/sites-enabled/
   ```
3. 如尚未安装 Nginx 与 Certbot：
   ```bash
   sudo apt update
   sudo apt install -y nginx certbot python3-certbot-nginx
   ```

### 3.2 准备版本目录与静态文件

推荐使用带时间戳的发布目录配合软链接切换，便于秒级回退：

```bash
RELEASE_DIR="/var/www/vimer.top-releases/$(date +%Y%m%d-%H%M%S)"
sudo mkdir -p "$RELEASE_DIR/css" "$RELEASE_DIR/js" "$RELEASE_DIR/vendor/esptool-js"

# 将本仓库白名单文件复制到 $RELEASE_DIR（例如通过 scp / rsync 从工作机上传）
# 随后校验文件权限（目录 755，文件 644）
sudo find "$RELEASE_DIR" -type d -exec chmod 755 {} +
sudo find "$RELEASE_DIR" -type f -exec chmod 644 {} +

# 原子切换当前发布目录
sudo ln -sfn "$RELEASE_DIR" /var/www/vimer.top
```

### 3.3 配置 Nginx 与签发 HTTPS 证书

1. 先部署仅监听 80 端口的基础配置，或参考 `website/deploy/nginx-vimer.top.conf` 写入 `/etc/nginx/sites-available/vimer.top`：
   ```bash
   sudo ln -s /etc/nginx/sites-available/vimer.top /etc/nginx/sites-enabled/vimer.top
   sudo nginx -t
   sudo systemctl reload nginx
   ```
2. 申请并配置 Let's Encrypt 证书（Certbot 会自动填入证书路径并配置 HTTPS）：
   ```bash
   sudo certbot --nginx -d vimer.top
   ```
3. 核对 `/etc/nginx/sites-available/vimer.top` 保留了 `nginx-vimer.top.conf` 中的安全头、缓存头与 `try_files $uri $uri/ =404;`，再校验重载：
   ```bash
   sudo nginx -t && sudo systemctl reload nginx
   ```
4. 验证证书自动续签：
   ```bash
   sudo certbot renew --dry-run
   ```

> **证书私钥严禁入库**：`/etc/letsencrypt/` 下的私钥仅留在服务器本机，禁止提交至 Git。  
> **HSTS 提醒**：V0.1 故意不启用 `Strict-Transport-Security`，避免首次上线阶段不可逆锁定浏览器。

---

## 4. 上线后检查清单

```bash
# 1. HTTP 自动 301 跳转 HTTPS
curl -I http://vimer.top/

# 2. 首页返回 200、no-cache 及安全头
curl -I https://vimer.top/

# 3. ES 模块返回正确 JavaScript MIME（application/javascript 或 text/javascript）
curl -I https://vimer.top/js/main.js

# 4. 不存在路径返回 404（非 SPA 200 回退）
curl -I https://vimer.top/does-not-exist

# 5. 隐藏文件拒绝访问
curl -I https://vimer.top/.git/config
```

在浏览器 DevTools Network 面板确认：

- 初始打开页面只加载 `index.html`、`css/site.css`、`js/main.js`、`js/flasher.js`、`js/firmware.js`，**不加载** `vendor/esptool-js/bundle.js`；
- 全程 **零** 第三方域名请求、零 CDN 请求、零数据上传；
- 仅在用户点击确认写入后才按需请求同源 `vendor/esptool-js/bundle.js`。

---

## 5. 回退方法

如新版本出现问题，切换软链接回上一 release 目录即可秒级回退：

```bash
ls -lt /var/www/vimer.top-releases/
sudo ln -sfn /var/www/vimer.top-releases/<previous-release> /var/www/vimer.top
sudo systemctl reload nginx
```

如需完全下线站点配置：

```bash
sudo rm -f /etc/nginx/sites-enabled/vimer.top
sudo nginx -t && sudo systemctl reload nginx
```
