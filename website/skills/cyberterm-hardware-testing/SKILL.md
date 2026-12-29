---
name: cyberterm-hardware-testing
description: 执行 CyberTerm ESP32-S3 黑白屏与三色屏的只读硬件预检、人工门控 E4 实机烧写验收与完整证据归档。
---

# CyberTerm 硬件实机测试技能（cyberterm-hardware-testing）

## 1. 适用场景
- 执行只读 Windows USB PnP 设备识别与双板状态核查；
- 在获得维护者明确授权后，按单板隔离原则执行阶段 E4（黑白屏 / 三色屏）浏览器真实烧写、MD5 校验、自动复位与屏幕目视验收。

## 2. 前置条件
- Gate G2（`cd website && npm run test:all`）已 100% 通过；
- **仅连接一块目标硬件**，非目标板已物理断开 USB；
- 已关闭 Arduino IDE、PuTTY、串口监视器等可能占用 COM 口的程序；
- 任何写 Flash / 复位 / 进 ROM 操作前，已获得维护者明确书面批准。

## 3. 工具和环境
- Windows + PowerShell 7 + Node.js `>= 20`；
- 本地生产等效 HTTPS 服务（`https://localhost:8443/`）；
- 桌面 Chrome 与 Edge；
- 只读预检脚本：`website/local-prod/hardware-preflight.mjs` 与 `website/research/scripts/usb-enumeration.ps1`。

## 4. 标准操作流程
1. **只读硬件预检（零串口打开、零状态改变）**：
   ```bash
   cd website
   npm run test:hardware
   ```
   核对输出：仅目标板在线（黑白屏 `44:B1:76:A3:2C:08` 或三色屏 `E8:F6:0A:A7:A1:B8`）、另一块板 `OFFLINE`、目标镜像 SHA-256 吻合。
2. **启动本地生产等效 HTTPS 服务**：`npm run local:start`，确认 `https://localhost:8443/` 自检通过。
3. **人工确认暂停门禁（必须执行）**：向维护者明确告知目标板 MAC、目标镜像路径与 SHA-256、预期副作用（仅写 `0x10000`，保留 NVS）与失败恢复方法（按住 `BOOT` + 轻按 `RESET`），**暂停并等待明确确认**。
4. **引导浏览器实机操作**：
   - 在 Chrome / Edge 打开 `https://localhost:8443/`（首次允许本地自签证书）；
   - 选择正确板型 → 连接设备 → 自动 1200 bps 进 ROM（首访按引导完成一次二次授权）→ 核对页面显示的 MAC 与分区表通过 → 选择目标 `.bin` → 勾选板型确认 → 开始烧写；
   - 观察写入进度 → `SPI_FLASH_MD5` 通过 → 自动 RTS 复位退出 ROM → 自动重连与 DSR 探活。
5. **维护者目视确认与归档**：请维护者目视确认屏幕正常启动、版本号正确且原 NVS 配置保留；记录浏览器版本、耗时、日志与结果到独立实验报告。
6. **结束清理**：`npm run local:stop`。

## 5. 自动化测试命令
```bash
cd website
npm run test:hardware   # 纯只读 PnP 与镜像哈希预检（退出码 0=单板就绪, 2=未连接或双板同时在线）
npm run local:start
npm run local:verify
npm run local:stop
```

## 6. 安全边界
- **严禁**未经维护者确认执行 Flash 擦除、固件写入、1200 bps 复位或寄存器修改；
- **严禁**在两块板同时接入时执行烧写；
- **严禁**执行全片擦除（`eraseAll: true`）或修改 `0x0` / `0x8000` / `0x9000` / eFuse；
- **严禁**将 `WrittenUnconfirmed` 或 USB 重枚举写成“应用启动成功”；
- **严禁**对三色屏刷入黑白屏固件镜像。

## 7. 常见故障及恢复方法
- **1200 bps 弹回应用态（`BOOTLOADER_BOUNCE`）**：点击界面重试一次；若仍弹回，手工**按住 `BOOT` 键不放 → 轻按一次 `RESET` 键 → 松开 `BOOT` 键**，直接连接 ROM 端口。
- **烧写中途拔线导致无法开机**：`0x0` Bootloader 与 `0x8000` 分区表未被修改，按上述手工 `BOOT + RESET` 重新进入 ROM 后重刷 `0x10000` 即可恢复。
- **串口被占用（`PORT_BUSY`）**：关闭其他串口程序或已打开同一设备的浏览器标签页。

## 8. 验收标准
- 黑白屏与三色屏各自独立记录 PASS / FAIL / BLOCKED；
- 含真实设备 MAC、浏览器版本、耗时、MD5 校验结果、复位路径、DSR 结果、屏幕目视确认与 NVS 保留结论。

## 9. 相关知识文档链接
- [双板实机验收标准](../../docs/knowledge/testing/hardware-acceptance.md)
- [ESP32-S3 复位机制与寄存器实证](../../docs/knowledge/hardware/usb-reset-mechanisms.md)
- [异常分类与错误恢复策略](../../docs/knowledge/engineering/error-recovery.md)
- [跨模式设备身份关联](../../docs/knowledge/architecture/device-identity.md)
