/**
 * CyberTerm Web Flash — WebFlashOrchestrator
 *
 * Single-source-of-truth state machine integrating all 6 Phase E1/E2 modules:
 *   DeviceManager, SerialSessionManager, BootloaderManager,
 *   FlashEngine, ResetManager, FirmwareVerifier.
 *
 * Strictly enforces:
 * - Monotonic sessionSeq guards so stale async callbacks can never mutate current state.
 * - Zero premature port.close() during ROM verification / flashing / reset.
 * - Explicit two-step browser re-auth state (AwaitingRomReauth) on first visit,
 *   and seamless auto-pickup on repeat visits when browser persists COM7/12 grant.
 * - Honest Layer C reporting: never equates USB re-enumeration alone to Success.
 */

import { detectEnvironment, classifyError } from "../flasher.js";
import { ENGINEERING_TIMINGS } from "./esp32s3-constants.js";
import { DeviceManager } from "./device-manager.js";
import { SerialSessionManager } from "./serial-session-manager.js";
import { BootloaderManager } from "./bootloader-manager.js";
import { FlashEngine } from "./flash-engine.js";
import { ResetManager } from "./reset-manager.js";
import { FirmwareVerifier } from "./firmware-verifier.js";

export const OrchestratorState = Object.freeze({
  Unsupported: "Unsupported",
  Idle: "Idle",
  Connecting: "Connecting",
  DetectingMode: "DetectingMode",
  EnteringBootloader: "EnteringBootloader",
  AwaitingRomReauth: "AwaitingRomReauth",
  VerifyingDevice: "VerifyingDevice",
  ReadyToFlash: "ReadyToFlash",
  AwaitingConfirm: "AwaitingConfirm",
  Flashing: "Flashing",
  VerifyingFlash: "VerifyingFlash",
  Resetting: "Resetting",
  WaitingAppReconnect: "WaitingAppReconnect",
  VerifyingApp: "VerifyingApp",
  Success: "Success",
  WrittenUnconfirmed: "WrittenUnconfirmed",
  Error: "Error",
});

export const BUSY_ORCHESTRATOR_STATES = new Set([
  OrchestratorState.Connecting,
  OrchestratorState.DetectingMode,
  OrchestratorState.EnteringBootloader,
  OrchestratorState.VerifyingDevice,
  OrchestratorState.Flashing,
  OrchestratorState.VerifyingFlash,
  OrchestratorState.Resetting,
  OrchestratorState.WaitingAppReconnect,
  OrchestratorState.VerifyingApp,
]);

const MAX_LOG_LINES = 200;
const MAX_LOG_BYTES = 32 * 1024;

function defaultSleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export class WebFlashOrchestrator {
  constructor(options = {}) {
    this.env = options.env || detectEnvironment();
    this.sleep = options.sleep || defaultSleep;
    this.now = options.now || (() => Date.now());
    this.onUpdate = options.onUpdate || (() => {});
    this.timings = { ...ENGINEERING_TIMINGS, ...(options.timings || {}) };

    this.logs = [];
    this.logBytes = 0;

    const onLog = (line) => this.appendLog(line);

    this.deviceManager = options.deviceManager || new DeviceManager(options.initialBoardId || "rlcd42-mono");
    this.sessionManager =
      options.sessionManager ||
      new SerialSessionManager({
        serialApi: options.serialApi,
        sleep: this.sleep,
        onLog,
      });
    this.bootloaderManager =
      options.bootloaderManager ||
      new BootloaderManager({
        sessionManager: this.sessionManager,
        deviceManager: this.deviceManager,
        sleep: this.sleep,
        timings: this.timings,
        onLog,
      });
    this.flashEngine =
      options.flashEngine ||
      new FlashEngine({
        loadVendor: options.loadVendor,
        timeouts: options.timeouts,
        onLog,
      });
    this.resetManager =
      options.resetManager ||
      new ResetManager({
        sessionManager: this.sessionManager,
        sleep: this.sleep,
        timings: this.timings,
        onLog,
      });
    this.firmwareVerifier =
      options.firmwareVerifier ||
      new FirmwareVerifier({
        sleep: this.sleep,
        now: this.now,
      });

    this.state = this.env.supported ? OrchestratorState.Idle : OrchestratorState.Unsupported;
    this.sessionSeq = 0;
    this.deviceSeq = 0;

    this.appPort = null;
    this.romPort = null;
    this.romIdentity = null;
    this.flashMeta = null;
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
    this.deviceMeta = "尚未连接";
    this.verifyMeta = "尚未执行";
    this.notice = null;
    this.error = null;
    this.lastResetResult = null;
  }

  destroy() {
    this.sessionSeq += 1;
    this.sessionManager.unlockSession();
    this.sessionManager.destroy();
    this.flashEngine.releaseTransport().catch(() => {});
  }

  isBusy() {
    return BUSY_ORCHESTRATOR_STATES.has(this.state);
  }

  canFlash() {
    return (
      !this.isBusy() &&
      this.state === OrchestratorState.ReadyToFlash &&
      Boolean(this.romPort && this.romIdentity && this.firmware && this.firmware.ok && this.firmwareBytes)
    );
  }

  appendLog(line) {
    const clean = String(line || "").replace(/[\r\n]+/g, " ").trim();
    if (!clean) return;
    const entry = `[${new Date(this.now()).toISOString().slice(11, 19)}] ${clean}`;
    this.logs.push(entry);
    this.logBytes += entry.length + 1;
    while (this.logs.length > MAX_LOG_LINES || this.logBytes > MAX_LOG_BYTES) {
      const dropped = this.logs.shift();
      this.logBytes -= dropped ? dropped.length + 1 : 0;
    }
  }

  getLogText() {
    return this.logs.length ? this.logs.join("\n") : "尚无操作记录。";
  }

  _emit() {
    this.onUpdate(this.snapshot());
  }

  _setProgress(stageLabel, opts = {}) {
    this.progress = {
      stageLabel,
      percent: opts.percent ?? null,
      indeterminate: Boolean(opts.indeterminate),
      note: opts.note ?? "",
      bytesSent: opts.bytesSent ?? 0,
      bytesTotal: opts.bytesTotal ?? 0,
    };
    this._emit();
  }

  snapshot() {
    const profile = this.deviceManager.getBoardProfile();
    return {
      state: this.state,
      env: this.env,
      busy: this.isBusy(),
      boardProfile: profile,
      hasRomSession: Boolean(this.romPort && this.romIdentity),
      romIdentity: this.romIdentity,
      firmware: this.firmware,
      canFlash: this.canFlash(),
      confirmBinding: this.confirmBinding,
      progress: { ...this.progress },
      deviceMeta: this.deviceMeta,
      verifyMeta: this.verifyMeta,
      notice: this.notice,
      error: this.error,
      lastResetResult: this.lastResetResult,
      logText: this.getLogText(),
    };
  }

  async selectBoard(boardId) {
    if (this.isBusy()) return false;
    await this._cleanupActiveSession();
    this.deviceManager.setBoardProfile(boardId);
    this.confirmBinding = null;
    this.error = null;
    this.notice = null;
    this.state = this.env.supported ? OrchestratorState.Idle : OrchestratorState.Unsupported;
    this.deviceMeta = "板型已切换，请重新连接设备";
    if (this.firmwareBytes && this.firmware) {
      await this.selectFirmwareBytes(this.firmwareBytes, this.firmware.fileName);
    } else {
      this._emit();
    }
    return true;
  }

  async selectFirmwareBytes(bytes, fileName, options = {}) {
    if (this.isBusy()) return { ok: false };
    const profile = this.deviceManager.getBoardProfile();
    const res = await this.firmwareVerifier.validateLocalImage(bytes, fileName, profile, options);
    this.confirmBinding = null;
    if (this.state === OrchestratorState.AwaitingConfirm) {
      this.state = OrchestratorState.ReadyToFlash;
    }
    if (res.ok) {
      this.firmware = res;
      this.firmwareBytes = bytes;
      this.error = null;
      this.appendLog(`固件预检通过：${res.fileName} (${res.versionLabel || res.appHeader?.version || "未命名"}, SHA-256 ${res.sha256.slice(0, 12)}…)`);
    } else {
      this.firmware = res;
      this.firmwareBytes = null;
      this.error = {
        code: res.code,
        severity: "error",
        title: res.reason || "固件校验未通过",
        detail: res.detail || "",
      };
      this.appendLog(`固件预检拒绝 [${res.code}]：${res.reason}`);
    }
    this._emit();
    return res;
  }

  async _cleanupActiveSession() {
    this.sessionManager.unlockSession();
    await this.flashEngine.releaseTransport();
    this.romPort = null;
    this.romIdentity = null;
    this.flashMeta = null;
    this.confirmBinding = null;
  }

  /**
   * User clicks "连接设备":
   * 1. Request port via Web Serial.
   * 2. Probe whether port is already in ROM mode (short no_reset sync).
   * 3. If running app, trigger 1200 bps touch -> either auto-capture ROM port (repeat visit)
   *    or transition cleanly to AwaitingRomReauth (first visit).
   */
  async connectDevice() {
    if (!this.env.supported || this.isBusy()) return false;
    const mySeq = ++this.sessionSeq;
    await this._cleanupActiveSession();

    this.error = null;
    this.notice = null;
    this.state = OrchestratorState.Connecting;
    this._setProgress("正在选择设备…", { indeterminate: true, note: "请在浏览器弹窗中选择 CyberTerm USB 串口。" });

    try {
      const { port, info } = await this.sessionManager.requestEspressifPort();
      if (mySeq !== this.sessionSeq) return false;
      this.deviceSeq += 1;
      this.appendLog(`已授权设备端口 (${info.vidHex || "?"}:${info.pidHex || "?"})`);

      // Step A: Probe if already in ROM mode (fast 2-attempt no_reset sync)
      this.state = OrchestratorState.DetectingMode;
      this._setProgress("正在识别设备状态…", { indeterminate: true, note: "检测设备处于正常运行态还是下载模式。" });

      let alreadyRom = false;
      try {
        await this.flashEngine.openRomSession(port, { syncAttempts: 2 });
        alreadyRom = true;
      } catch (_) {
        await this.flashEngine.releaseTransport();
      }
      if (mySeq !== this.sessionSeq) return false;

      if (alreadyRom) {
        this.appendLog("检测到设备已处于 ROM 下载模式，直接进入身份核验。");
        return await this._verifyOpenRomSession(port, mySeq);
      }

      // Step B: Running app -> trigger 1200 bps touch
      this.appPort = port;
      this.state = OrchestratorState.EnteringBootloader;
      this._setProgress("正在自动进入下载模式…", {
        indeterminate: true,
        note: "通过 1200 bps 触发设备切换至下载模式，无需按实体按键。",
      });

      const touchRes = await this.bootloaderManager.trigger1200BpsTouch(port);
      if (mySeq !== this.sessionSeq) return false;

      if (touchRes.status === "PORT_BUSY") {
        throw touchRes.error || new Error("Failed to open serial port.");
      }
      if (touchRes.status === "NO_DISCONNECT") {
        this.state = OrchestratorState.Error;
        this.error = {
          code: "BOOTLOADER_NO_TRIGGER",
          severity: "error",
          title: "未能自动切换至下载模式",
          detail: "设备未响应自动切换请求。请确认设备正在运行 CyberTerm V1.1+ 固件，或按住 BOOT 键同时轻按复位键手工进入下载模式后再点击“连接设备”。",
        };
        this._emit();
        return false;
      }

      if (touchRes.status === "AUTO_ROM_CANDIDATE" && touchRes.romPort) {
        this.appendLog("浏览器已自动复用同源权限捕获下载端口，正在验证 ROM 通信…");
        try {
          await this.flashEngine.openRomSession(touchRes.romPort, { syncAttempts: 5 });
        } catch (_) {
          await this.flashEngine.releaseTransport();
          this.state = OrchestratorState.Error;
          this.error = {
            code: "BOOTLOADER_BOUNCE",
            severity: "error",
            title: "自动进入下载模式未稳定（设备已弹回应用）",
            detail: "设备短暂切换后返回了正常运行界面。请直接点击“连接设备”再试一次，或按住 BOOT 键同时轻按复位键手工进入下载模式。",
          };
          this._emit();
          return false;
        }
        if (mySeq !== this.sessionSeq) return false;
        return await this._verifyOpenRomSession(touchRes.romPort, mySeq);
      }

      // First-visit Chromium permission boundary (proven in B-02b-1)
      this.state = OrchestratorState.AwaitingRomReauth;
      this.deviceMeta = "设备已进入下载模式，等待浏览器授权下载端口";
      this.notice = {
        level: "warn",
        title: "设备已自动进入下载模式，请完成一次浏览器端口确认",
        detail: "由于首次在当前站点访问下载端口，浏览器需要您再点一次“选择下载端口”并在弹窗中选中新出现的 USB 串行设备（无需按板子按键）。",
      };
      this._setProgress("等待选择下载端口…", { indeterminate: true, note: "点击“选择下载端口”即可继续自动核验。" });
      return true;
    } catch (err) {
      if (mySeq !== this.sessionSeq) return false;
      await this._cleanupActiveSession();
      const mapped = classifyError(err, this.state);
      if (mapped.code === "PERMISSION_CANCELLED") {
        this.state = OrchestratorState.Idle;
        this.notice = { level: "warn", title: mapped.title, detail: mapped.detail };
      } else {
        this.state = OrchestratorState.Error;
        this.error = mapped;
      }
      this._emit();
      return false;
    }
  }

  /**
   * User clicks "选择下载端口" during AwaitingRomReauth (first-visit browser permission boundary).
   */
  async authorizeRomPort() {
    if (this.state !== OrchestratorState.AwaitingRomReauth || this.isBusy()) return false;
    const mySeq = ++this.sessionSeq;
    this.error = null;
    this.notice = null;
    this.state = OrchestratorState.Connecting;
    this._setProgress("正在授权下载端口…", { indeterminate: true, note: "请在浏览器弹窗中选择新出现的 USB 串行设备。" });

    try {
      const { port } = await this.sessionManager.requestEspressifPort();
      if (mySeq !== this.sessionSeq) return false;
      this.deviceSeq += 1;
      try {
        await this.flashEngine.openRomSession(port, { syncAttempts: 5 });
      } catch (_) {
        await this.flashEngine.releaseTransport();
        this.state = OrchestratorState.Error;
        this.error = {
          code: "BOOTLOADER_BOUNCE",
          severity: "error",
          title: "所选端口未响应下载模式",
          detail: "请确认选择了新出现的下载串口；若设备已返回 CyberTerm 界面，请点击“连接设备”重试或手工按 BOOT + 复位。",
        };
        this._emit();
        return false;
      }
      if (mySeq !== this.sessionSeq) return false;
      return await this._verifyOpenRomSession(port, mySeq);
    } catch (err) {
      if (mySeq !== this.sessionSeq) return false;
      await this._cleanupActiveSession();
      const mapped = classifyError(err, this.state);
      if (mapped.code === "PERMISSION_CANCELLED") {
        this.state = OrchestratorState.AwaitingRomReauth;
        this.notice = { level: "warn", title: "尚未选择下载端口", detail: "您可以再次点击“选择下载端口”继续。" };
      } else {
        this.state = OrchestratorState.Error;
        this.error = mapped;
      }
      this._emit();
      return false;
    }
  }

  /**
   * Verify open ROM session (Chip ID, Base MAC, Security Flags, Stub + Flash Size + 0x8000 Partition Table).
   * Keeps the ROM port OPEN and LOCKED for subsequent flashing (zero mid-session close/reopen!).
   */
  async _verifyOpenRomSession(port, mySeq) {
    this.state = OrchestratorState.VerifyingDevice;
    this.sessionManager.activePort = port;
    this.sessionManager.lockSession("rom_verified_session");
    this._setProgress("正在核验设备身份与分区表…", {
      indeterminate: true,
      note: "读取芯片型号、MAC 地址、Flash 容量与 0x8000 分区表（单会话 115200 bps）。",
    });

    try {
      const profile = this.deviceManager.getBoardProfile();
      const romInfo = await this.flashEngine.inspectRomIdentity();
      if (mySeq !== this.sessionSeq) return false;

      const idCheck = this.deviceManager.verifyAndAnchorRomIdentity({
        chipId: romInfo.chipId,
        baseMac: romInfo.baseMac,
      });
      if (!idCheck.ok) {
        throw Object.assign(new Error(idCheck.reason), {
          name: "FlashGuardError",
          code: idCheck.code,
          title: "设备身份核验未通过",
          detail: idCheck.reason,
        });
      }

      const meta = await this.flashEngine.prepareStubAndReadFlashMetadata(profile);
      if (mySeq !== this.sessionSeq) return false;

      const partCheck = await this.firmwareVerifier.verifyDevicePartitionTable(meta.partitionBytes, profile);
      if (!partCheck.ok) {
        throw Object.assign(new Error(partCheck.reason), {
          name: "FlashGuardError",
          code: partCheck.code || "PARTITION_MISMATCH",
          title: "设备分区表与所选板型不匹配",
          detail: `${partCheck.reason}${partCheck.detail ? " " + partCheck.detail : ""}`,
        });
      }

      if (mySeq !== this.sessionSeq) return false;
      if (partCheck.layout === "unified_v26") {
        await this.flashEngine.verifyUnifiedBootSelection();
        if (mySeq !== this.sessionSeq) return false;
      }
      this.romPort = port;
      this.romIdentity = {
        ...romInfo,
        canonicalMac: idCheck.canonicalMac,
        colonMac: idCheck.colonMac,
      };
      this.flashMeta = {
        flashSize: meta.flashSize,
        partitionSha256: partCheck.sha256,
        layout: partCheck.layout,
        slotSize: partCheck.slotSize,
      };
      const layoutLabel = this.flashMeta.layout === "unified_v26" ? "统一 4 MiB 分区" : "历史分区";
      this.deviceMeta = `${romInfo.chipName} · MAC ${idCheck.colonMac} · ${meta.flashSize} · ${romInfo.usbChannel} · ${layoutLabel}已核验`;
      this.state = OrchestratorState.ReadyToFlash;
      this.notice = {
        level: "ok",
        title: "设备已就绪（身份与分区核验通过）",
        detail: `已锁定 ${profile.displayName}（MAC ${idCheck.colonMac}，${layoutLabel}）。请选择匹配固件并点击“开始烧写”。`,
      };
      this._setProgress("设备已就绪", { percent: 0, indeterminate: false, note: "等待开始烧写。" });
      return true;
    } catch (err) {
      if (mySeq !== this.sessionSeq) return false;
      await this._cleanupActiveSession();
      this.state = OrchestratorState.Error;
      this.error = classifyError(err, OrchestratorState.VerifyingDevice);
      this.appendLog(`设备核验失败 [${this.error.code}]：${this.error.detail || this.error.title}`);
      this._emit();
      return false;
    }
  }

  requestFlashConfirmation() {
    if (!this.canFlash()) return false;
    const layoutCompat = this.firmwareVerifier.verifyFirmwareLayoutCompatibility(
      this.firmware,
      this.flashMeta
    );
    if (!layoutCompat.ok) {
      this.error = {
        code: layoutCompat.code,
        severity: "error",
        title: layoutCompat.reason,
        detail: layoutCompat.detail,
      };
      this.appendLog(`分区布局不匹配 [${layoutCompat.code}]：${layoutCompat.reason}`);
      this._emit();
      return false;
    }
    const profile = this.deviceManager.getBoardProfile();
    this.confirmBinding = {
      deviceSeq: this.deviceSeq,
      boardId: profile.id,
      boardName: profile.displayName,
      mac: this.romIdentity.colonMac,
      fileName: this.firmware.fileName,
      fileSize: this.firmware.size,
      fileSha256: this.firmware.sha256,
      partitionSha256: this.flashMeta.partitionSha256,
      versionLabel: this.firmware.versionLabel || this.firmware.appHeader?.version || "已校验镜像",
      address: profile.appOffset,
    };
    this.error = null;
    this.notice = null;
    this.state = OrchestratorState.AwaitingConfirm;
    this._emit();
    return true;
  }

  cancelConfirmation() {
    if (this.state !== OrchestratorState.AwaitingConfirm) return;
    this.confirmBinding = null;
    this.state = this.romPort && this.romIdentity ? OrchestratorState.ReadyToFlash : OrchestratorState.Idle;
    this._emit();
  }

  /**
   * Execute confirmed flash write -> MD5 + 0x10000 header verification ->
   * OPTION1[0] clear + RTS HardReset (or single RWDT fallback) ->
   * debounced app reconnect -> VT100 DSR liveness check.
   */
  async confirmAndFlash(boardAcknowledged) {
    if (this.state !== OrchestratorState.AwaitingConfirm || !this.confirmBinding) return false;
    if (!boardAcknowledged) {
      this.error = {
        code: "BOARD_ACK_REQUIRED",
        severity: "error",
        title: "请先勾选确认板型与固件一致",
        detail: "确认当前设备与目标固件匹配后再开始烧写。",
      };
      this._emit();
      return false;
    }

    const binding = this.confirmBinding;
    if (
      !this.romPort ||
      !this.romIdentity ||
      !this.firmware ||
      !this.firmwareBytes ||
      binding.boardId !== this.deviceManager.getBoardProfile().id ||
      binding.partitionSha256 !== this.flashMeta?.partitionSha256 ||
      !this.firmwareVerifier.verifyFirmwareLayoutCompatibility(this.firmware, this.flashMeta).ok ||
      binding.deviceSeq !== this.deviceSeq ||
      binding.fileSha256 !== this.firmware.sha256
    ) {
      this.confirmBinding = null;
      this.state = OrchestratorState.Error;
      this.error = {
        code: "CONFIRM_STALE",
        severity: "error",
        title: "设备或固件已变更，确认失效",
        detail: "请重新核对后再次点击开始烧写。",
      };
      this._emit();
      return false;
    }

    const mySeq = ++this.sessionSeq;
    const profile = this.deviceManager.getBoardProfile();
    const romPort = this.romPort;
    const targetFw = this.firmware;
    const targetBytes = this.firmwareBytes;
    const uartdevBufNo = this.romIdentity.uartdevBufNo;
    this.confirmBinding = null;
    this.error = null;
    this.notice = null;
    this.lastResetResult = null;

    // Watch for unexpected mid-flash USB disconnect
    let midWriteDisconnected = false;
    const onUnexpectedDisconnect = (ev) => {
      if ((ev?.target || ev?.port) === romPort) {
        midWriteDisconnected = true;
      }
    };
    const serialApi = this.sessionManager.serialApi;
    if (serialApi && typeof serialApi.addEventListener === "function") {
      serialApi.addEventListener("disconnect", onUnexpectedDisconnect);
    }

    try {
      // 1. Flashing (locked single session, 115200 bps, 0x10000 only)
      this.state = OrchestratorState.Flashing;
      this.sessionManager.lockSession("flashing_app_partition");
      this._setProgress("正在写入固件… 0%", {
        percent: 0,
        indeterminate: false,
        note: "仅写入 0x10000 应用分区，保留 NVS 配置；写入期间请勿拔线。",
      });

      await this.flashEngine.writeAppImage({
        bytes: targetBytes,
        boardProfile: profile,
        maxAppSize: targetFw.maxAppSize,
        onProgress: ({ percent, bytesSent, bytesTotal }) => {
          if (mySeq !== this.sessionSeq) return;
          this._setProgress(`正在写入固件… ${percent}%`, {
            percent,
            indeterminate: false,
            note: `已传输 ${bytesSent.toLocaleString("en-US")} / ${bytesTotal.toLocaleString("en-US")} B`,
            bytesSent,
            bytesTotal,
          });
        },
      });
      if (mySeq !== this.sessionSeq) return false;

      // 2. VerifyingFlash (device SPI_FLASH_MD5 + 0x10000 app header readback)
      this.state = OrchestratorState.VerifyingFlash;
      this._setProgress("正在校验固件完整性…", {
        indeterminate: true,
        note: "在芯片端计算 SPI_FLASH_MD5 并回读 0x10000 应用描述头。",
      });

      const flashCheckRaw = await this.flashEngine.verifyWrittenFlash({
        bytes: targetBytes,
        boardProfile: profile,
      });
      if (mySeq !== this.sessionSeq) return false;

      const flashVerdict = this.firmwareVerifier.verifyDeviceFlashResult({
        localFirmware: targetFw,
        deviceMd5: flashCheckRaw.deviceMd5,
        readbackHeaderBytes: flashCheckRaw.readbackHeaderBytes,
      });
      if (!flashVerdict.ok) {
        this.verifyMeta = `校验失败 (${flashVerdict.code})`;
        throw Object.assign(new Error(flashVerdict.reason), {
          name: "FlashGuardError",
          code: flashVerdict.code,
          title: flashVerdict.reason,
          detail: flashVerdict.detail,
        });
      }

      this.verifyMeta = `MD5 一致 (${flashVerdict.deviceMd5.slice(0, 12)}…, ${flashCheckRaw.paddedLength} B)`;
      this.appendLog(`设备端完整性校验通过：${this.verifyMeta}`);

      // Stop treating ROM disconnect as unexpected — reset is about to trigger it!
      if (serialApi && typeof serialApi.removeEventListener === "function") {
        serialApi.removeEventListener("disconnect", onUnexpectedDisconnect);
      }

      // 3. Resetting (clear OPTION1[0] + RTS HardReset primary + single RWDT fallback)
      this.state = OrchestratorState.Resetting;
      this._setProgress("正在重启设备…", {
        indeterminate: true,
        note: "清除下载标志并触发芯片重启进入新固件。",
      });

      const reconnectWait = this.sessionManager.waitForStableReconnect({
        excludePorts: [romPort],
        timeoutMs: this.timings.appReconnectTimeoutMs,
        debounceMs: this.timings.reconnectDebounceMs,
      });

      const resetRes = await this.resetManager.exitRomAndReset({
        loader: this.flashEngine.loader,
        romPort,
        uartdevBufNo,
      });
      this.lastResetResult = resetRes;
      if (mySeq !== this.sessionSeq) return false;

      // Now safe to release dead ROM handle
      this.sessionManager.unlockSession();
      await this.flashEngine.releaseTransport();
      this.romPort = null;

      if (!resetRes.ok) {
        this.state = OrchestratorState.WrittenUnconfirmed;
        this.notice = {
          level: "warn",
          title: "固件已完整写入并通过校验，但未能自动重启",
          detail: "请拔掉 USB 并关闭电源后重新上电，检查屏幕是否正常进入新版本 CyberTerm。",
        };
        this._setProgress("写入校验通过 · 请手动重启设备", { percent: 100, indeterminate: false });
        return true;
      }

      this.appendLog(`设备已通过 ${resetRes.method} 退出下载模式，等待重新连接…`);

      // 4. WaitingAppReconnect (debounced non-=== new SerialPort capture)
      this.state = OrchestratorState.WaitingAppReconnect;
      this._setProgress("等待设备重启并重新连接…", {
        indeterminate: true,
        note: "等待 CyberTerm 完成启动并重新枚举 USB。",
      });

      const reconnected = await reconnectWait;
      if (mySeq !== this.sessionSeq) return false;

      if (!reconnected.ok || !reconnected.port) {
        this.state = OrchestratorState.WrittenUnconfirmed;
        this.notice = {
          level: "warn",
          title: "固件已写入并校验通过，尚未自动确认应用启动",
          detail: `已完成设备端 MD5 核验（${targetFw.versionLabel}），设备已触发重启。请直接查看设备屏幕确认新版本已正常启动。`,
        };
        this._setProgress("写入校验通过 · 请查看屏幕确认", { percent: 100, indeterminate: false });
        return true;
      }

      // 5. VerifyingApp (VT100 DSR liveness probe — NEVER equate USB reconnect to app boot success!)
      this.state = OrchestratorState.VerifyingApp;
      this._setProgress("正在验证 CyberTerm 应用启动…", {
        indeterminate: true,
        note: "向重连后的设备发送无副作用终端探活指令。",
      });

      const probe = await this.firmwareVerifier.probeRunningApplication(reconnected.port, {
        timeoutMs: 2500,
        settleMs: 500,
      });
      if (mySeq !== this.sessionSeq) return false;

      if (probe.alive) {
        this.state = OrchestratorState.Success;
        this.notice = {
          level: "ok",
          title: `升级成功：${targetFw.versionLabel || "目标固件"} 已写入、校验并正常启动`,
          detail: `设备端 MD5 与 0x10000 应用头校验通过，且重启后 CyberTerm 终端响应正常（MAC ${this.romIdentity.colonMac}）。`,
        };
        this._setProgress("升级完成", { percent: 100, indeterminate: false, note: "设备已恢复正常运行。" });
      } else {
        this.state = OrchestratorState.WrittenUnconfirmed;
        this.notice = {
          level: "warn",
          title: "固件写入并校验通过，USB 已重连，但终端探活未应答",
          detail: `设备端 MD5 已通过（${targetFw.versionLabel}），USB 已恢复连接，但未收到终端应答（${probe.reason}）。请目视确认设备屏幕是否正常显示 CyberTerm。`,
        };
        this._setProgress("写入校验通过 · 请目视确认屏幕", { percent: 100, indeterminate: false });
      }
      return true;
    } catch (err) {
      if (mySeq !== this.sessionSeq) return false;
      await this._cleanupActiveSession();
      this.state = OrchestratorState.Error;
      this.error = midWriteDisconnected
        ? classifyError(new Error("USB disconnected during flash"), OrchestratorState.Flashing)
        : classifyError(err, this.state);
      this.appendLog(`烧写流程异常 [${this.error.code}]：${this.error.detail || this.error.title}`);
      this._emit();
      return false;
    } finally {
      if (serialApi && typeof serialApi.removeEventListener === "function") {
        serialApi.removeEventListener("disconnect", onUnexpectedDisconnect);
      }
    }
  }
}
