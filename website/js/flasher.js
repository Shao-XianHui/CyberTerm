/**
 * CyberTerm Website V0.1 — Flasher state machine & Web Serial / esptool-js bridge.
 * Legacy Mono state machine. The current dual-board UI uses core/orchestrator.js for
 * partition verification, MD5 device verification, and safe resource cleanup.
 */

import {
  APP_OFFSET,
  ESP32S3_CHIP_ID,
  PARTITION_OFFSET,
  PARTITION_SIZE,
  padTo4,
  validatePartitionTable,
} from "./firmware.js";

export const State = Object.freeze({
  Unsupported: "Unsupported",
  Idle: "Idle",
  Connecting: "Connecting",
  Ready: "Ready",
  Checking: "Checking",
  AwaitingConfirmation: "AwaitingConfirmation",
  EnteringBootloader: "EnteringBootloader",
  Writing: "Writing",
  Verifying: "Verifying",
  Restarting: "Restarting",
  CheckingApplication: "CheckingApplication",
  Success: "Success",
  WrittenUnconfirmed: "WrittenUnconfirmed",
  Error: "Error",
});

export const BUSY_STATES = new Set([
  State.Connecting,
  State.Checking,
  State.EnteringBootloader,
  State.Writing,
  State.Verifying,
  State.Restarting,
  State.CheckingApplication,
]);

export const ESPRESSIF_VID = 0x303A;
const MAX_LOG_LINES = 200;
const MAX_LOG_BYTES = 32 * 1024;
const DSR_PROBE_BYTES = new Uint8Array([0x1B, 0x5B, 0x35, 0x3B, 0x31, 0x48, 0x1B, 0x5B, 0x36, 0x6E]); // ESC[5;1H ESC[6n
const DSR_EXPECTED = "\x1b[5;1R";

export const DEFAULT_TIMEOUTS = Object.freeze({
  connectMs: 20000,
  checkMs: 20000,
  writeInactivityMs: 30000,
  verifyMs: 30000,
  restartMs: 10000,
  rebootSettleMs: 1600,
  probeMs: 2500,
});

export class FlashGuardError extends Error {
  constructor(code, title, detail) {
    super(detail ? `${title}：${detail}` : title);
    this.name = "FlashGuardError";
    this.code = code;
    this.title = title;
    this.detail = detail || "";
  }
}

export function detectEnvironment(win = globalThis) {
  const isSecure = Boolean(win.isSecureContext);
  const serial = win.navigator && win.navigator.serial ? win.navigator.serial : null;
  const hasCrypto = Boolean(win.crypto && win.crypto.subtle);
  if (!isSecure) {
    return {
      supported: false,
      code: "INSECURE_CONTEXT",
      reason: "Web Serial 仅在 HTTPS 或本机 localhost 安全上下文中可用。",
    };
  }
  if (!serial || typeof serial.requestPort !== "function") {
    return {
      supported: false,
      code: "NO_WEB_SERIAL",
      reason: "当前浏览器不支持 Web Serial API（无法直接访问 USB 串口）。",
    };
  }
  if (!hasCrypto) {
    return {
      supported: false,
      code: "NO_WEB_CRYPTO",
      reason: "当前浏览器缺少 Web Crypto 摘要校验接口，无法安全校验固件。",
    };
  }
  return { supported: true, code: "OK", reason: "" };
}

export function classifyError(err, stage = "") {
  if (err && err.name === "FlashGuardError") {
    return {
      code: err.code || "GUARD_BLOCKED",
      severity: "error",
      title: err.title || "已拒绝写入",
      detail: err.detail || "",
    };
  }
  const raw = err && err.message ? String(err.message) : String(err || "");
  const name = err && err.name ? String(err.name) : "";
  if (name === "NotFoundError" || /no port selected/i.test(raw)) {
    return {
      code: "PERMISSION_CANCELLED",
      severity: "info",
      title: "未连接设备",
      detail: "您取消了串口选择，可随时重新点击“连接设备”。",
    };
  }
  if (
    name === "InvalidStateError" ||
    name === "NetworkError" ||
    /already open|failed to open|access denied|busy|in use/i.test(raw)
  ) {
    return {
      code: "PORT_BUSY",
      severity: "error",
      title: "串口无法打开（可能被占用）",
      detail: "请先关闭 PuTTY、Tera Term、Arduino IDE 或其他正在使用该串口的程序，然后重试。",
    };
  }
  if (/timeout|timed out|failed to connect|sync/i.test(raw)) {
    return {
      code: "ROM_TIMEOUT",
      severity: "error",
      title: "连接下载模式超时",
      detail: "设备未响应 ROM 引导协议。请确认使用可传数据的 USB 线，并参考下方恢复说明按 BOOT + 复位手工进入下载模式后重试。",
    };
  }
  if (/md5|hash|verify|checksum/i.test(raw)) {
    return {
      code: "VERIFY_FAILED",
      severity: "error",
      title: "设备端写入校验失败",
      detail: "芯片计算出的 Flash 摘要与本地固件不一致，未判定成功。请检查数据线并按下方恢复说明重新烧录。",
    };
  }
  if (/disconnect|device lost|framing|break|aborted/i.test(raw)) {
    const midWrite = stage === State.Writing || stage === State.Verifying;
    return {
      code: "DISCONNECTED",
      severity: "error",
      title: "USB 连接中断",
      detail: midWrite
        ? "写入过程中发生断线，应用分区可能不完整。引导程序与 NVS 未被擦除，请重新插好线缆并手工进入下载模式重新写入。"
        : "设备已断开连接，请检查 USB 线缆后重新连接。",
    };
  }
  return {
    code: "UNKNOWN",
    severity: "error",
    title: "操作未能完成",
    detail: raw || "发生未预期异常，请展开下方技术细节查看脱敏日志。",
  };
}

function defaultVendorLoader() {
  return import("../vendor/esptool-js/bundle.js");
}

function defaultSleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function runWithTimeout(promise, ms, onTimeoutError) {
  if (!Number.isFinite(ms) || ms <= 0) return promise;
  let timer = null;
  const timeoutPromise = new Promise((_, reject) => {
    timer = setTimeout(() => reject(onTimeoutError()), ms);
  });
  return Promise.race([promise, timeoutPromise]).finally(() => {
    if (timer !== null) clearTimeout(timer);
  });
}

function createInactivityWatchdog(ms, onTimeoutError) {
  let timer = null;
  let rejectFn = null;
  const promise = new Promise((_, reject) => {
    rejectFn = reject;
  });
  const arm = () => {
    if (timer !== null) clearTimeout(timer);
    if (Number.isFinite(ms) && ms > 0) {
      timer = setTimeout(() => rejectFn(onTimeoutError()), ms);
    }
  };
  const stop = () => {
    if (timer !== null) {
      clearTimeout(timer);
      timer = null;
    }
  };
  arm();
  return { promise, touch: arm, stop };
}

export class FlashController {
  constructor(options = {}) {
    this.env = options.env || detectEnvironment();
    this.serialApi = options.serialApi || (globalThis.navigator && globalThis.navigator.serial) || null;
    this.loadVendor = options.loadVendor || defaultVendorLoader;
    this.sleep = options.sleep || defaultSleep;
    this.now = options.now || (() => Date.now());
    this.timeouts = { ...DEFAULT_TIMEOUTS, ...(options.timeouts || {}) };
    this.onUpdate = options.onUpdate || (() => {});

    this.state = this.env.supported ? State.Idle : State.Unsupported;
    this.sessionSeq = 0;
    this.deviceSeq = 0;
    this.port = null;
    this.portInfo = null;
    this.firmware = null;
    this.firmwareBytes = null;
    this.confirmBinding = null;
    this.progress = {
      stageLabel: "",
      percent: null,
      indeterminate: false,
      note: "",
      bytesSent: 0,
      bytesTotal: 0,
    };
    this.lastProgressEmit = 0;
    this.deviceMeta = "尚未核验";
    this.verifyMeta = "尚未执行";
    this.notice = null;
    this.error = null;
    this.logs = [];
    this.logBytes = 0;
    this._activeTransport = null;
    this._portDisconnectHandler = null;
  }

  isBusy() {
    return BUSY_STATES.has(this.state);
  }

  _hasReadyInputs() {
    return (
      this.env.supported &&
      Boolean(this.port) &&
      Boolean(this.firmware && this.firmware.ok && this.firmwareBytes)
    );
  }

  canStart() {
    return !this.isBusy() && this._hasReadyInputs();
  }

  appendLog(line) {
    const clean = String(line || "").replace(/[\r\n]+/g, " ").trim();
    if (!clean) return;
    const entry = `[${new Date(this.now()).toISOString().slice(11, 19)}] ${clean}`;
    this.logs.push(entry);
    this.logBytes += entry.length + 1;
    while (this.logs.length > MAX_LOG_LINES || this.logBytes > MAX_LOG_BYTES) {
      const dropped = this.logs.shift();
      this.logBytes -= (dropped ? dropped.length + 1 : 0);
    }
  }

  getLogText() {
    return this.logs.length ? this.logs.join("\n") : "尚无操作记录。";
  }

  _emit() {
    this.onUpdate(this.snapshot());
  }

  snapshot() {
    return {
      state: this.state,
      env: this.env,
      busy: this.isBusy(),
      canStart: this.canStart(),
      hasPort: Boolean(this.port),
      portInfo: this.portInfo,
      firmware: this.firmware,
      confirmBinding: this.confirmBinding,
      progress: { ...this.progress },
      deviceMeta: this.deviceMeta,
      verifyMeta: this.verifyMeta,
      notice: this.notice,
      error: this.error,
      logText: this.getLogText(),
    };
  }

  _invalidateConfirmation(reasonLog = "") {
    if (this.confirmBinding) {
      this.confirmBinding = null;
      if (this.state === State.AwaitingConfirmation) {
        this.state = this.canStart() ? State.Ready : State.Idle;
      }
      if (reasonLog) this.appendLog(reasonLog);
    }
  }

  _detachPortListeners() {
    if (this.port && this._portDisconnectHandler && typeof this.port.removeEventListener === "function") {
      try {
        this.port.removeEventListener("disconnect", this._portDisconnectHandler);
      } catch (_) {}
    }
    this._portDisconnectHandler = null;
  }

  async connectDevice() {
    if (!this.env.supported || !this.serialApi) return;
    if (this.isBusy()) return;

    const mySession = ++this.sessionSeq;
    this._invalidateConfirmation("重新选择串口，已撤销先前的写入确认。");
    this.error = null;
    this.notice = null;
    this.state = State.Connecting;
    this._emit();

    try {
      const port = await this.serialApi.requestPort();
      if (mySession !== this.sessionSeq) return; // stale callback guard

      this._detachPortListeners();
      this.port = port;
      this.deviceSeq += 1;
      const info = typeof port.getInfo === "function" ? port.getInfo() || {} : {};
      this.portInfo = {
        usbVendorId: info.usbVendorId,
        usbProductId: info.usbProductId,
        isEspressif: info.usbVendorId === ESPRESSIF_VID,
      };
      this.deviceMeta = this.portInfo.usbVendorId
        ? `USB VID:PID ${this.portInfo.usbVendorId.toString(16).padStart(4, "0")}:${(this.portInfo.usbProductId || 0).toString(16).padStart(4, "0")}（待进入下载模式后核验芯片与分区表）`
        : "已授权串口（待进入下载模式后核验芯片与分区表）";
      this.appendLog(`已授权串口：${this.deviceMeta}`);

      if (typeof port.addEventListener === "function") {
        this._portDisconnectHandler = () => {
          if (this.port !== port) return;
          this.appendLog("检测到 USB 串口断开。");
          this._detachPortListeners();
          this.port = null;
          this.portInfo = null;
          this._invalidateConfirmation();
          if (!this.isBusy()) {
            this.state = State.Idle;
            this.notice = {
              level: "warn",
              title: "设备已断开",
              detail: "如需烧录，请重新连接 USB 并点击“连接设备”。",
            };
            this._emit();
          }
        };
        port.addEventListener("disconnect", this._portDisconnectHandler);
      }

      if (!this.portInfo.isEspressif && this.portInfo.usbVendorId !== undefined) {
        this.notice = {
          level: "warn",
          title: "已选择串口，但非乐鑫原生 USB VID",
          detail: "若通过外接串口芯片连接，写入前仍会严格核验 ESP32-S3 芯片与分区表；不匹配将自动拒绝。",
        };
      } else {
        this.notice = null;
      }

      this.state = this._hasReadyInputs() ? State.Ready : State.Idle;
      this._emit();
    } catch (err) {
      if (mySession !== this.sessionSeq) return;
      const mapped = classifyError(err, State.Connecting);
      if (mapped.code === "PERMISSION_CANCELLED") {
        this.notice = { level: "warn", title: mapped.title, detail: mapped.detail };
        this.state = this._hasReadyInputs() ? State.Ready : State.Idle;
      } else {
        this.error = mapped;
        this.state = State.Error;
      }
      this.appendLog(`连接串口未完成：${mapped.title}`);
      this._emit();
    }
  }

  setValidatedFirmware(validationResult, bytes) {
    if (this.isBusy()) return;
    this._invalidateConfirmation("固件文件已变更，先前的确认已自动失效。");
    this.error = null;
    this.notice = null;
    this.verifyMeta = "尚未执行";

    if (!validationResult || !validationResult.ok) {
      this.firmware = validationResult || null;
      this.firmwareBytes = null;
      if (validationResult) {
        this.error = {
          code: validationResult.code || "INVALID_FIRMWARE",
          severity: "error",
          title: validationResult.reason || "固件校验未通过",
          detail: validationResult.detail || "",
        };
        this.appendLog(`拒绝本地固件：${validationResult.reason}`);
      }
      this.state = this.port ? State.Idle : State.Idle;
      this._emit();
      return;
    }

    this.firmware = validationResult;
    this.firmwareBytes = bytes;
    this.appendLog(
      `本地固件校验通过：${validationResult.fileName} (${validationResult.size} B, ${validationResult.versionLabel}, SHA-256 ${validationResult.sha256.slice(0, 12)}...)`
    );
    this.state = this.canStart() ? State.Ready : State.Idle;
    this._emit();
  }

  requestConfirmation() {
    if (!this.canStart()) return false;
    this.error = null;
    this.notice = null;
    this.confirmBinding = {
      sessionSeq: this.sessionSeq,
      deviceSeq: this.deviceSeq,
      fileSha256: this.firmware.sha256,
      fileName: this.firmware.fileName,
      fileSize: this.firmware.size,
      versionLabel: this.firmware.versionLabel,
      address: APP_OFFSET,
    };
    this.state = State.AwaitingConfirmation;
    this._emit();
    return true;
  }

  cancelConfirmation() {
    if (this.state !== State.AwaitingConfirmation) return;
    this.confirmBinding = null;
    this.state = this.canStart() ? State.Ready : State.Idle;
    this.appendLog("用户取消了写入确认。");
    this._emit();
  }

  _setProgress(stageLabel, { percent = null, indeterminate = false, note = "", bytesSent = 0, bytesTotal = 0 } = {}, force = false) {
    const now = this.now();
    if (!force && percent !== null && percent < 100 && now - this.lastProgressEmit < 140) {
      return;
    }
    const clamped = percent === null ? null : Math.max(0, Math.min(100, Math.floor(percent)));
    // Enforce monotonic progress within Writing stage.
    const nextPercent =
      this.state === State.Writing &&
      this.progress.percent !== null &&
      clamped !== null &&
      clamped < this.progress.percent
        ? this.progress.percent
        : clamped;

    this.progress = {
      stageLabel,
      percent: nextPercent,
      indeterminate: Boolean(indeterminate),
      note,
      bytesSent,
      bytesTotal,
    };
    this.lastProgressEmit = now;
    this._emit();
  }

  async _safeCleanupTransport() {
    const t = this._activeTransport;
    this._activeTransport = null;
    if (!t) return;
    try {
      await t.disconnect();
    } catch (_) {
      // Best-effort cleanup; port may already be closed or unplugged.
    }
  }

  /**
   * Safe read-only VT100 DSR probe after reboot. Never sends shell commands or keystrokes.
   */
  async _probeApplicationDsr(port, timeoutMs = 2500) {
    if (!port || typeof port.open !== "function") {
      return { responded: false, reason: "PORT_UNAVAILABLE" };
    }
    let opened = false;
    let reader = null;
    let writer = null;
    try {
      await port.open({ baudRate: 115200 });
      opened = true;
      writer = port.writable.getWriter();
      await writer.write(DSR_PROBE_BYTES);
      writer.releaseLock();
      writer = null;

      reader = port.readable.getReader();
      let received = "";
      const deadline = this.now() + timeoutMs;
      while (this.now() < deadline) {
        const remaining = Math.max(50, deadline - this.now());
        const chunk = await Promise.race([
          reader.read(),
          this.sleep(remaining).then(() => ({ timeout: true })),
        ]);
        if (chunk.timeout || chunk.done) break;
        if (chunk.value) {
          received += new TextDecoder().decode(chunk.value);
          if (received.includes(DSR_EXPECTED)) {
            return { responded: true, reason: "DSR_OK" };
          }
        }
      }
      return { responded: false, reason: "DSR_TIMEOUT" };
    } catch (err) {
      return { responded: false, reason: err && err.name ? err.name : "PROBE_ERROR" };
    } finally {
      if (writer) {
        try { writer.releaseLock(); } catch (_) {}
      }
      if (reader) {
        try { await reader.cancel(); } catch (_) {}
        try { reader.releaseLock(); } catch (_) {}
      }
      if (opened) {
        try { await port.close(); } catch (_) {}
      }
    }
  }

  async confirmAndFlash(boardAcknowledged) {
    if (this.state !== State.AwaitingConfirmation || !this.confirmBinding) {
      return false;
    }
    if (!boardAcknowledged) {
      this.error = {
        code: "BOARD_ACK_REQUIRED",
        severity: "error",
        title: "请先勾选板型核对确认",
        detail: "确认当前连接的是 ESP32-S3-RLCD-4.2 黑白非触摸屏后才能开始写入。",
      };
      this._emit();
      return false;
    }
    // Verify confirmation still matches active device & firmware.
    if (
      !this.port ||
      !this.firmware ||
      !this.firmwareBytes ||
      this.confirmBinding.deviceSeq !== this.deviceSeq ||
      this.confirmBinding.fileSha256 !== this.firmware.sha256
    ) {
      this._invalidateConfirmation("设备或固件已在确认后发生变化，已中止写入。");
      this.error = {
        code: "CONFIRM_STALE",
        severity: "error",
        title: "设备或固件已变更，确认失效",
        detail: "请重新核对设备与固件后再次点击“开始烧录”。",
      };
      this.state = State.Error;
      this._emit();
      return false;
    }

    const mySession = ++this.sessionSeq;
    const targetPort = this.port;
    const targetFw = this.firmware;
    const targetBytes = this.firmwareBytes;
    const binding = this.confirmBinding;
    this.confirmBinding = null;
    this.error = null;
    this.notice = null;
    this.verifyMeta = "等待设备校验";

    const terminal = {
      clean: () => {},
      writeLine: (line) => this.appendLog(line),
      write: (text) => {
        if (text && text.trim()) this.appendLog(text);
      },
    };

    try {
      // 1. EnteringBootloader — lazy-load local vendored esptool-js
      this.state = State.EnteringBootloader;
      this._setProgress("正在准备烧录…", {
        indeterminate: true,
        note: "加载本地烧录模块并进入 ESP32-S3 下载模式。",
      }, true);

      const vendor = await this.loadVendor();
      if (mySession !== this.sessionSeq) return false;
      const { Transport, ESPLoader } = vendor;

      const transport = new Transport(targetPort, false);
      this._activeTransport = transport;
      const loader = new ESPLoader({
        transport,
        baudrate: 460800,
        romBaudrate: 115200,
        terminal,
      });

      let chipName = "";
      try {
        chipName = await runWithTimeout(
          loader.main("default_reset"),
          this.timeouts.connectMs,
          () => new Error("ROM sync timed out (default_reset)")
        );
      } catch (firstErr) {
        this.appendLog(`默认复位未同步（${firstErr.message || firstErr}），尝试 no_reset 连接已处于下载模式的设备…`);
        await this._safeCleanupTransport();
        const retryTransport = new Transport(targetPort, false);
        this._activeTransport = retryTransport;
        loader.transport = retryTransport;
        chipName = await runWithTimeout(
          loader.main("no_reset"),
          this.timeouts.connectMs,
          () => new Error("ROM sync timed out (no_reset)")
        );
      }
      if (mySession !== this.sessionSeq) return false;

      // 2. Checking — strict read-only hardware, security & partition table checks
      this.state = State.Checking;
      this._setProgress("正在检查固件与设备…", {
        indeterminate: true,
        note: "只读核验芯片型号、安全标志、Flash 容量与 0x8000 分区表。",
      }, true);

      if (loader.secureDownloadMode) {
        throw new FlashGuardError(
          "SECURITY_BLOCKED",
          "设备处于 Secure Download Mode，已停止烧录",
          "当前设备不允许读取分区表与执行设备端校验，V0.1 拒绝盲写。"
        );
      }

      if (typeof loader.getSecurityInfo === "function") {
        const sec = await runWithTimeout(
          loader.getSecurityInfo(),
          this.timeouts.checkMs,
          () => new Error("Security info check timed out")
        );
        if (sec && typeof sec.chipId === "number" && sec.chipId !== ESP32S3_CHIP_ID) {
          throw new FlashGuardError(
            "DEVICE_MISMATCH",
            "目标芯片不匹配，已停止烧录",
            `检测到 Chip ID ${sec.chipId}，本工具仅支持 ESP32-S3（ID 9）。请核对板型后重试。`
          );
        }
        if (sec && sec.flashCryptCnt > 0) {
          throw new FlashGuardError(
            "SECURITY_BLOCKED",
            "设备已启用 Flash 加密，已停止烧录",
            "禁止使用本工具向已启用 Flash 加密的设备覆盖应用分区。"
          );
        }
      } else if (!/esp32-?s3/i.test(String(chipName))) {
        throw new FlashGuardError(
          "DEVICE_MISMATCH",
          "目标芯片不匹配，已停止烧录",
          `检测到芯片为 ${chipName || "未知"}，仅支持微雪 ESP32-S3-RLCD-4.2。`
        );
      }

      const detectedFlash = typeof loader.detectFlashSize === "function"
        ? await runWithTimeout(
            loader.detectFlashSize(),
            this.timeouts.checkMs,
            () => new Error("Flash size detection timed out")
          )
        : undefined;
      if (detectedFlash && detectedFlash !== "16MB") {
        throw new FlashGuardError(
          "DEVICE_MISMATCH",
          "Flash 容量不匹配，已停止烧录",
          `检测到 Flash 容量为 ${detectedFlash}，与微雪黑白屏 16MB 规格不符，已拒绝写入。`
        );
      }

      const partBytes = await runWithTimeout(
        loader.readFlash(PARTITION_OFFSET, PARTITION_SIZE, null),
        this.timeouts.checkMs,
        () => new Error("Partition table read timed out")
      );
      if (mySession !== this.sessionSeq) return false;
      // This legacy controller has no dual-board selection or unified-layout flow.
      if (this.firmware?.requiresUnifiedLayout || this.firmware?.ctfw1?.board === "4.2C") {
        throw new FlashGuardError("PARTITION_MISMATCH", "旧版入口仅支持历史 Mono 布局", "请使用双板核验入口。");
      }
      const partCheck = await validatePartitionTable(partBytes);
      if (!partCheck.ok) {
        this.deviceMeta = `${chipName || "ESP32-S3"} · 分区不匹配`;
        throw new FlashGuardError(
          partCheck.code || "PARTITION_MISMATCH",
          "设备分区表不匹配，已停止烧录",
          `${partCheck.reason}${partCheck.detail ? " " + partCheck.detail : ""}`
        );
      }

      this.deviceMeta = `${chipName || "ESP32-S3"} · ${detectedFlash || "16MB"} · 分区表已核验 (${partCheck.sha256.slice(0, 12)}…)`;
      this.appendLog(`设备只读核验通过：${this.deviceMeta}`);

      // Re-check confirmation binding immediately prior to any flash write.
      if (binding.fileSha256 !== targetFw.sha256 || binding.address !== APP_OFFSET) {
        throw new FlashGuardError(
          "CONFIRM_STALE",
          "写入前复核发现镜像绑定异常，已中止写入",
          "请重新选择固件并再次确认。"
        );
      }

      // 3. Writing — fixed 0x10000, eraseAll: false, keep image header params
      this.state = State.Writing;
      this._setProgress("正在写入固件… 0%", {
        percent: 0,
        indeterminate: false,
        note: "仅写入 app0（0x10000），保留 NVS；百分比反映压缩分块传输进度，写入后还将执行设备端校验。",
      }, true);

      const writeWatchdog = createInactivityWatchdog(
        this.timeouts.writeInactivityMs,
        () => new FlashGuardError(
          "WRITE_TIMEOUT",
          "写入长时间无进展（超时）",
          "写入过程可能已中断，应用分区可能不完整。引导程序与 NVS 未被擦除，请检查 USB 线缆并按恢复说明重新进入下载模式后重试。"
        )
      );

      try {
        await Promise.race([
          loader.writeFlash({
            fileArray: [{ data: targetBytes, address: APP_OFFSET }],
            flashMode: "keep",
            flashFreq: "keep",
            flashSize: "keep",
            eraseAll: false,
            compress: true,
            reportProgress: (_fileIdx, written, total) => {
              if (mySession !== this.sessionSeq) return;
              writeWatchdog.touch();
              const pct = total > 0 ? Math.min(100, Math.floor((written * 100) / total)) : 0;
              this._setProgress(`正在写入固件… ${pct}%`, {
                percent: pct,
                indeterminate: false,
                note: `压缩传输进度：${written.toLocaleString("en-US")} / ${total.toLocaleString("en-US")} B（写入完成后将进行设备端摘要校验）`,
                bytesSent: written,
                bytesTotal: total,
              });
            },
          }),
          writeWatchdog.promise,
        ]);
      } finally {
        writeWatchdog.stop();
      }
      if (mySession !== this.sessionSeq) return false;

      // 4. Verifying — explicit Layer B device-side SPI_FLASH_MD5 verification
      this.state = State.Verifying;
      this._setProgress("正在校验写入结果…", {
        indeterminate: true,
        note: "请求芯片对 0x10000 应用区间计算 SPI_FLASH_MD5 并与本地固件核对。",
      }, true);

      const padded = padTo4(targetBytes);
      const flashMd5 = String(
        await runWithTimeout(
          loader.flashMd5sum(APP_OFFSET, padded.length),
          this.timeouts.verifyMs,
          () => new FlashGuardError(
            "VERIFY_TIMEOUT",
            "设备端校验超时",
            "未能取得芯片 Flash 摘要，无法确认写入完整性，请参考恢复说明重新烧录。"
          )
        )
      ).toLowerCase();
      if (mySession !== this.sessionSeq) return false;

      if (!flashMd5 || flashMd5 !== targetFw.md5) {
        this.verifyMeta = `校验失败（设备 ${flashMd5 || "空"} ≠ 本地 ${targetFw.md5}）`;
        throw new FlashGuardError(
          "VERIFY_FAILED",
          "设备端写入校验失败",
          `芯片计算的 SPI_FLASH_MD5（${flashMd5 || "空"}）与本地固件（${targetFw.md5}）不一致，未判定成功。请检查数据线并重新烧录。`
        );
      }
      this.verifyMeta = `SPI_FLASH_MD5 一致 (${flashMd5.slice(0, 12)}…, ${padded.length} B)`;
      this.appendLog(`设备端 MD5 校验通过：${flashMd5}`);

      // 5. Restarting
      this.state = State.Restarting;
      this._setProgress("正在重启设备…", {
        indeterminate: true,
        note: "已写入并校验完成，正在触发硬件复位并释放下载连接。",
      }, true);

      if (typeof loader.after === "function") {
        await runWithTimeout(
          loader.after("hard_reset"),
          this.timeouts.restartMs,
          () => new Error("Restart command timed out")
        );
      }
      await this._safeCleanupTransport();
      if (mySession !== this.sessionSeq) return false;

      // 6. CheckingApplication — Layer C non-destructive DSR probe (never fakes version match)
      this.state = State.CheckingApplication;
      this._setProgress("正在确认 CyberTerm 是否正常启动…", {
        indeterminate: true,
        note: "等待设备复位并发送无副作用终端查询（DSR）；若 USB 重枚举则需人工核对屏幕。",
      }, true);

      await this.sleep(this.timeouts.rebootSettleMs);
      if (mySession !== this.sessionSeq) return false;

      const probe = await this._probeApplicationDsr(targetPort, this.timeouts.probeMs);
      if (mySession !== this.sessionSeq) return false;

      // Layer C honesty rule (V0.1 §7): default Local TTY responds to DSR but does not expose :version.
      this.state = State.WrittenUnconfirmed;
      if (probe.responded) {
        this.appendLog("重启后收到 CyberTerm 终端 DSR 响应（ESC[5;1R），默认串口模式不自动读取版本号。");
        this._setProgress("写入校验通过 · 设备已响应", {
          percent: 100,
          indeterminate: false,
          note: "设备已响应终端查询，但目标版本号需在微雪屏启动画面人工确认。",
        }, true);
        this.notice = {
          level: "ok",
          title: "固件已写入并完成设备端校验；设备已响应，目标版本待屏幕确认",
          detail: `已完成写入与设备端 MD5 核验（${targetFw.versionLabel}），且重启后收到终端响应。请观察微雪屏画面核对版本号与原配置是否保留。`,
        };
      } else {
        this.appendLog(`重启后未自动读到终端响应（${probe.reason}），可能因 USB 重枚举或处于启动页。`);
        this._setProgress("写入校验通过 · 启动待人工确认", {
          percent: 100,
          indeterminate: false,
          note: "固件已写入并完成设备端 MD5 校验，尚未自动确认应用启动。",
        }, true);
        this.notice = {
          level: "warn",
          title: "固件写入并校验成功，尚未自动确认设备启动",
          detail: "设备已触发重启（TinyUSB 重枚举期间浏览器无法自动重连）。请观察微雪屏启动画面确认版本号与原 NVS 配置。",
        };
      }
      this._emit();
      return true;
    } catch (err) {
      await this._safeCleanupTransport();
      if (mySession !== this.sessionSeq) return false;
      const mapped = classifyError(err, this.state);
      this.state = State.Error;
      this.error = mapped;
      this.appendLog(`错误 [${mapped.code}]：${err && err.message ? err.message : mapped.title}`);
      this._emit();
      return false;
    }
  }
}
