# CyberTerm Web Flash — 本地研究与自动化实验环境

本目录承载 Web 固件烧写专项研究的**独立本地实验工程**，与正式静态网站（`website/index.html`、`css/`、`js/`、`vendor/`）完全解耦，不进入生产静态部署包。

## 安全红线（阶段 B-01）

- **严格只读**：所有 `B-01` 脚本与 Playwright 探针**绝不打开任何 ESP32 串口、绝不发送字节、绝不调用 `setSignals`/DTR/RTS、绝不执行 1200 bps touch、绝不复位设备或写入寄存器/Flash**。
- **数据不可覆盖**：每次实验生成独立时间戳前缀的原始 JSON 文件（以独占创建模式 `wx` 写入 `results/raw/`），防止覆盖历史证据。
- **真机与模拟严格隔离**：Playwright 无法绕过浏览器 Web Serial 用户授权弹窗；模拟测试（`npm run test:mock`）仅验证页面与测试框架逻辑，**绝不作为真实 USB 硬件验收证据**。

## 目录结构

```text
website/research/
├── package.json                      # 固定依赖版本（playwright@1.66.1）与一键命令
├── README.md                         # 本说明
├── scripts/
│   ├── collect-environment.ps1       # 采集 Windows/Node/npm/Chrome/Edge/Playwright/USB 数量
│   ├── usb-enumeration.ps1           # Windows PnP 只读枚举（绝不打开串口）
│   ├── compare-devices.ps1           # 双板 USB 身份关联与字段可靠性分析
│   └── run-b01.mjs                   # B-01 一键编排脚本（重复采样 + Playwright + JSON/CSV/报告）
├── playwright/
│   ├── static-server.mjs             # 仅限本地开发/研究的 loopback 静态服务
│   ├── b01-browser-probe.mjs         # Chrome/Edge 实测安全上下文、Web Serial/WebUSB 与 getPorts()
│   └── mock-browser.test.mjs         # 明确标记为模拟的 Playwright 离线框架校验
├── fixtures/
│   └── mock-webserial-fixture.json   # 仅限模拟测试使用的 Web Serial 假数据
└── results/
    ├── raw/                          # 原始 JSON 与浏览器截图（只增不覆）
    └── reports/                      # 汇总 CSV 与 B-01 研究报告
```

## 一键初始化与运行命令

在仓库根目录或 `website/research` 目录运行：

```powershell
# 1. 初始化固定版本依赖（使用本机已安装的 Chrome 与 Edge，无需额外下载浏览器）
cd e:\开发\CyberTerm\website\research
npm ci --ignore-scripts

# 2. 一键执行完整 B-01（环境采集 + 5 次只读 USB 重复采样 + 双板比对 + Chrome/Edge Playwright 探针 + 模拟对照 + 生成 JSON/CSV/报告）
npm run b01
```

单项命令：

```powershell
npm run env            # 仅采集本地软硬件环境信息
npm run usb            # 单次 Windows PnP 只读 USB 枚举
npm run compare        # 双板 USB 身份关联分析
npm run browser:probe  # Chrome & Edge 本地只读 Playwright 探针
npm run test:mock      # 运行明确标记为模拟的 Playwright 框架单测
```
