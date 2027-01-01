# Web 烧写系统架构

> **核心原则**：纯静态、零构建、零后端服务、零外网请求；保留官方 `esptool-js` 原始发行包，将所有 ESP32-S3 真机适配收口在独立 `website/js/core/` 层。

---

## 1. 整体分层架构 [B][C]

```text
website/index.html + css/site.css + js/main.js      (UI 呈现层：解耦，禁止直接操作串口/复位)
                    │
                    ▼
website/js/core/orchestrator.js                     (顶层状态机 + 单调 sessionId 并发互斥)
  ├── device-manager.js                             (双板档案 + MAC 归一化 + 跨板防误烧)
  ├── serial-session-manager.js                     (单会话锁 + 非引用相等重连 + 450 ms 去抖)
  ├── bootloader-manager.js                         (模式探测 + 1200 bps touch + 二次授权引导)
  ├── flash-engine.js                               (esptool-js 适配层 + 看门狗保护 + 0x10000 写入)
  ├── reset-manager.js                              (清 OPTION1[0] + RTS 主复位 + RWDT 兜底)
  └── firmware-verifier.js                          (镜像预检 + 分区表 + Flash MD5 + DSR 探活)
                    │  (仅在需要 ROM 通信/烧写时按需动态 import)
                    ▼
website/vendor/esptool-js/bundle.js                 (官方 esptool-js@0.8.0 原样未修改)
```

## 2. 第三方库治理与适配边界 [A][B]

- **保留未修改的官方 `esptool-js@0.8.0`**：[B] SHA-256 `63ad69922748e250fda9b1949609a96179c5bf6ede150988cfd5e6c3230bb852`，不重写 SLIP 帧协议与 RAM Stub 加载栈；通过 `.gitattributes` 标注 `binary` 确保 Windows/Linux 检出零字节漂移 [A]。
- **独立适配层绕过的 4 个上游缺口**：
  1. **绕过内置 `UsbJtagSerialReset`**：[B] `esptool-js` 默认硬件复位序列与 Arduino-ESP32 TinyUSB CDC 逻辑冲突；本系统统一用 `openAndSync("no_reset")` + `115200 bps` 连接已进 ROM 的端口 [A]。
  2. **修正 `UARTDEV_BUF_NO` 常量错误**：[A][B] 上游 `esptool-js` 错误将 `UARTDEV_BUF_NO_USB` 设为 `3`；真机 B-02a/B-02b-2 实测 ESP32-S3 USB-Serial/JTAG 返回 `4`，适配层以 `esp32s3-constants.js` 显式区分 `4 = USJ` 与 `3 = USB-OTG`。
  3. **显式看门狗保护**：[B] 在 USJ 通道（`4`）加载 RAM Stub 烧写前关闭 RWDT 并开启 SWD 自动喂狗，避免长时烧写触发芯片复位。
  4. **禁止中途切换波特率关口**：[A] 全程固定 `115200 bps` 单会话，杜绝 Windows `usbser.sys` 关口隐式复位。

## 3. 安全与隐私边界 [A][B]

- 严格 CSP `connect-src 'none'`：本地固件 `.bin` 仅在浏览器内存中读取、校验与写入，**绝不上传任何服务器** [A]。
- 初始打开页面仅加载自有 HTML/CSS/JS（共 ~90 KiB 量级），**不加载 `337 KiB` 的 `vendor/esptool-js/bundle.js`** [A]。
- 写范围硬锁定为 `0x10000` 应用分区（V2.6 起两板均要求统一布局、`app0` 启动和 4 MiB 上限，历史版本按板型匹配旧布局，上限 3 MiB），严禁 `eraseAll`、严禁修改 `0x0` Bootloader、`0x8000` 分区表、`0x9000` NVS 与 eFuse [B][C]。
