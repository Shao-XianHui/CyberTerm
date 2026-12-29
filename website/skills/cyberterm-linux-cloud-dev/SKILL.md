---
name: cyberterm-linux-cloud-dev
description: 在 Linux 云端容器、CI Runner、WSL 或无实体 USB 硬件的 Ubuntu 环境中开展 CyberTerm 网站开发、静态审计、离线模拟测试、Nginx 验证与发布前检查。
---

# CyberTerm Linux 云端开发环境操作技能（cyberterm-linux-cloud-dev）

## 1. 适用场景
- 在 GitHub Actions、Linux 云主机、DevContainer 或 WSL Ubuntu 中执行代码开发、静态审计、跨平台换行符验证与离线部署演练；
- 在无物理 ESP32-S3 USB 硬件的云端环境中验证前端逻辑、本地 Nginx 生产等效配置与发布包完整性。

## 2. 前置条件
- 已克隆仓库并切换至目标分支（如 `website`），且完成 `git fetch origin --tags` 核对主分支固件基线；
- 明确区分云端可证明项（Unit / Mock / Static / Offline Deploy / Headless Browser）与**云端不可替代项**（真实 ESP32-S3 USB 硬件验收必须回本地 Windows/实体设备完成）。

## 3. 工具和环境
- Linux x64 / arm64，Node.js `>= 20.0.0`，`npm`，`git`，`openssl`，`curl`，可选 `nginx` 与 Playwright Chromium；
- **注意**：`website/local-prod/hardware-preflight.mjs` 依赖 Windows PowerShell PnP 脚本，在 Linux 云端不可用（云端无实体设备，不应伪造硬件预检通过）。

## 4. 标准操作流程
1. **核验跨平台 vendor 二进制一致性**：
   ```bash
   git ls-files --eol -- website/vendor/esptool-js/
   git status -s -- website/vendor/
   ```
   确认 `bundle.js` 与 `LICENSE` 均为 `i/lf w/lf attr/-text` 且无本地差异。
2. **安装测试依赖并运行全部无硬件自动化门禁**：
   ```bash
   cd website
   npm run test
   ```
3. **验证本地生产等效 HTTPS 服务（Node 版或真 Nginx 版）**：
   ```bash
   cd website
   npm run local:start
   npm run local:verify
   npm run local:stop
   ```
   如需在 Ubuntu/WSL 用真实 `nginx` 复核配置语法与响应头，按 [`website/deploy/nginx-local-prod.conf`](../../deploy/nginx-local-prod.conf) 准备仅含 16 个白名单文件的临时 staging 目录，并用 `nginx -t` 验证。
4. **若在 Linux CI 运行 Playwright**：
   - 安装依赖：`cd website/research && npm ci && npx playwright install chromium`；
   - 注意当前 `e3-site-e2e.mjs` 默认指向 Windows 本机 Chrome/Edge 路径；在 Linux 仅作无头回归时须显式说明仅覆盖 Chromium，不替代 Windows 桌面 Chrome + Edge 实测。

## 5. 自动化测试命令
```bash
cd website
npm run test:unit
npm run test:mock
npm run test:static
npm run test:release
npm run test
```

## 6. 安全边界
- **严禁**在云端环境使用 Mock 或虚拟串口冒充真实硬件 E4 验收通过；
- **严禁**在云端 CI 仓库或日志中明文保存 `vimer.top` SSH 私钥或生产证书；
- **严禁**未经维护者授权在云端触发 `--confirm-production` 生产发布；
- **严禁**修改 `website/vendor/esptool-js/{bundle.js,LICENSE}`。

## 7. 常见故障及恢复方法
- **Linux 与 Windows 检出 vendor 哈希不一致**：核对根目录 `.gitattributes` 含 `/website/vendor/esptool-js/* binary`，并执行 `git checkout -- website/vendor/esptool-js/`。
- **`deploy-vimer.sh` 在 Linux 报 `\r` 语法错误**：确认 `.gitattributes` 含 `*.sh text eol=lf` 且文件为纯 LF 换行，必要时执行 `chmod +x website/deploy/deploy-vimer.sh`。
- **云端无图形界面无法跑桌面 Edge**：仅在云端跑 Gate G1（`npm run test`）与 `test:release`，将双浏览器与真机 Gate G2/G3 留待本地桌面环境闭环。

## 8. 验收标准
- `cd website && npm run test` 退出码 `0`（全部 Unit / Mock / Static / Local-Prod / Offline Deploy 测试通过）；
- `git status -s -- website/vendor/` 为空；
- 所有云端测试报告明确标注 `realHardwareTested: false`。

## 9. 相关知识文档链接
- [本地生产模拟环境](../../docs/knowledge/testing/local-testing.md)
- [vimer.top 生产部署规范](../../docs/knowledge/deployment/production-deployment.md)
- [质量门禁规范](../../docs/QUALITY-GATES.md)
