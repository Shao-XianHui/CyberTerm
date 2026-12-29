# 浏览器 Web Serial 生命周期与权限行为

> 实现位置：[`website/js/core/serial-session-manager.js`](../../../js/core/serial-session-manager.js)、[`website/js/core/bootloader-manager.js`](../../../js/core/bootloader-manager.js)

## 1. 安全上下文与浏览器兼容边界 [A][B]

- Web Serial API 仅在安全上下文（`https://vimer.top` 或本地 `https://localhost` / `http://localhost`）且响应头允许 `Permissions-Policy: serial=(self)` 的桌面 Chromium 内核浏览器（Chrome / Edge）中可用 [A][B]。
- 本轮已通过 Playwright 在真实 Chrome `159.0.8154.113` 与 Edge `159.0.4402.78` 验证 `window.isSecureContext === true`、`'serial' in navigator === true`、`'usb' in navigator === true` [A]。
- **权限限制 [A][B]**：`navigator.serial.requestPort()` 必须由真实用户手势（点击事件）触发，Playwright 无法绕过系统授权弹窗。

## 2. 首访二次授权 vs 同源再次访问 [A]

由阶段 B-02b-1 与 B-02b-3b 真机实测证实：
1. **首次访问某源站（如首次打开 `https://vimer.top`）**：
   - 用户授权运行态 `COM11`（序列号 `44B176A32C08`）。
   - `1200 bps` touch 后设备重枚举为 ROM 态 `COM7`（序列号 `44:B1:76:A3:2C:08`，`ContainerId` 不同）。
   - 浏览器视其为新设备，`getPorts()` 尚不包含 `COM7`，此时状态机平稳进入 `AwaitingRomReauth`，引导用户再点一次按钮授权 `COM7`（用户无需按任何实体按键）。
2. **同一源站再次访问（如已授权过 `COM11` 与 `COM7`）**：
   - `1200 bps` touch 后浏览器通过同源持久化权限**0 ms 自动通过 `connect` 事件交付 `COM7`**，无需二次弹窗，实现全自动无感进入 ROM [A]。

## 3. 三个必须遵守的 Chromium 串口生命周期铁律 [A][C]

1. **禁止中途关闭 ROM 串口（`sessionLock`）**：在 `OPTION1[0]=0` 时关闭串口，Windows `usbser.sys` 会隐式复位芯片；整个校验→烧写→MD5→复位前禁止任何 UI 卸载或切换波特率触发 `port.close()` [A]。
2. **绝不用 `ev.target === oldPort` 判定重连**：B-02b-3b-1 实测证实，设备重启后 Chromium 会分配**全新的 `SerialPort` 对象实例**（`P3 !== P1`）。重连监听必须基于 `VID=0x303A` + 排除已失活端口集合来捕获新端口 [A]。
3. **450 ms 重连去抖稳定窗口**：B-02b-3b-2 实测 RWDT 全片复位后二级引导期间会出现约 `68.4 ms` 的短暂 USJ 枚举瞬闪（`P3`）再切为稳态应用端口（`P4`）；必须要求新端口稳定存在至少 `450 ms` 未发生 `disconnect` 才执行打开与 DSR 探活 [A][C]。
