# CyberTerm Website — V0.1（vimer.top）

> **当前状态**：V0.1 候选构建（Candidate Build）。静态页面、本地镜像校验、状态机与模拟测试已完成；真实设备烧录与生产服务器部署尚未执行，需经用户明确授权后完成实机与上线验收（详见 [prototype-and-acceptance.md](docs/prototype-and-acceptance.md)）。

## 定位与范围

本目录承载 `vimer.top` 的 V0.1 基础版本，遵循 CyberTerm 工程哲学：纯静态、零构建、零第三方运行时依赖、禁用 JavaScript 仍可阅读、支持桌面与移动端自然浏览。

### V0.1 包含

- **单页项目介绍**：面向普通用户的 CyberTerm 简介、三色视觉语言（纸白 `#FAFAF8` / 墨黑 `#202020` / 标识红 `#B52228`）与低动效单光标设计。
- **本地固件烧录工具**：基于浏览器 Web Serial API 与本地同源固定依赖 `esptool-js@0.8.0`（按需动态加载，初始打开不加载），严格限定为 **微雪 ESP32-S3-RLCD-4.2 黑白非触摸屏** 的 `0x10000` 应用分区升级（`eraseAll: false`，保留 NVS）。
- **本地安全核验**：拒绝空文件、超 3 MiB 文件、合并镜像、非 ESP32-S3 芯片镜像、非应用镜像、校验和损坏文件以及未在已审核黑白屏清单中的镜像；写入前只读核验设备芯片、Flash 加密/SDM 状态、16MB 容量与 `0x8000` 3072 字节分区表 SHA-256；写入后显式执行设备端 `SPI_FLASH_MD5` 校验并诚实区分应用启动确认边界。
- **使用说明与恢复指南**：原生折叠面板提供连接准备、浏览器支持说明、板型核对与手工进入 ROM 下载模式恢复步骤。
- **部署配置与离线测试**：Ubuntu + Nginx + Certbot HTTPS 配置示例、手工部署/回退说明与基于 Node 原生 `node:test` 的零依赖单元测试/模拟测试。

### V0.1 明确不包含

- 多页文档系统、《终端之外》在线阅读、在线固件列表/自动下载、Vi 键盘模式、多语言切换、统计分析或后端服务（留待 V0.2+）。

## 目录结构

```text
website/
├── index.html                        # 单页入口（含 noscript 降级与完整交互结构）
├── css/site.css                      # 三色视觉样式与移动优先响应式布局
├── js/
│   ├── firmware.js                   # 纯本地 ESP32-S3 镜像与分区表校验 + RFC 1321 MD5
│   ├── flasher.js                    # 烧录状态机、安全门禁、设备端校验与超时/断线管理
│   └── main.js                       # UI 绑定、无障碍状态播报与脱敏日志复制
├── vendor/
│   ├── MANIFEST.md                   # 本地固定依赖版本、来源与 SHA-256 追溯清单
│   └── esptool-js/
│       ├── bundle.js                 # 官方 esptool-js@0.8.0 ESM 包（按需动态加载）
│       └── LICENSE                   # Apache-2.0 许可证原文
├── tests/
│   ├── firmware.test.mjs             # 14 个正式镜像实测 + 异常镜像/分区表测试
│   ├── flasher.test.mjs              # 状态机、确认绑定、安全拒绝、超时与断线 mock 测试
│   └── static-audit.test.mjs         # 零第三方请求、按需加载与依赖哈希静态审计
├── deploy/
│   ├── nginx-vimer.top.conf          # Ubuntu Nginx HTTPS server block 示例
│   └── DEPLOY.md                     # 最小发布白名单、HTTPS 校验与回退说明
├── docs/
│   └── prototype-and-acceptance.md   # 阶段记录、资产体积实测与 W01–W11 验收证据边界
├── ROADMAP.md                        # 网站中长期路线图
└── V0.1详细设计.md                    # V0.1 详细设计与验收标准
```

## 本地预览与测试

1. **运行自动化测试（零 npm 依赖，需 Node.js >= 20）**：
   ```powershell
   node --test website/tests/*.test.mjs
   ```
2. **本地预览静态页面**：
   ```powershell
   python -m http.server 8080 -d website
   ```
   浏览器打开 `http://localhost:8080/`。

## 依赖与许可

- 本地烧录依赖：`esptool-js@0.8.0`（Apache-2.0），完整来源与 SHA-256 校验记录见 [vendor/MANIFEST.md](vendor/MANIFEST.md)。
- 站点运行时无任何 CDN、远程字体、远程脚本或外部数据请求。
