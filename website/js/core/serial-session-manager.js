/**
 * CyberTerm Web Flash — SerialSessionManager
 *
 * Encodes all Phase B Web Serial lifecycle realities:
 * - Active session close-guard: strictly blocks accidental mid-flash port close/reopen
 *   (B-02b-3a proved Windows usbser.sys close triggers implicit USJ reset when OPTION1[0]=0).
 * - Non-reference-equality reconnect tracking: B-02b-3b-1 proved Chromium creates a BRAND-NEW
 *   SerialPort object instance (P3 !== P1) when an already-authorized device reconnects.
 * - Post-reset debounce window (>= 450 ms): B-02b-3b-2 proved RWDT full chip reset produces a
 *   ~68 ms transient USJ connect/disconnect pulse before final TinyUSB CDC settles.
 */

import { ENGINEERING_TIMINGS, ESPRESSIF_VID } from "./esp32s3-constants.js";
import { classifyUsbPortInfo } from "./device-manager.js";

function defaultSleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export class SerialSessionError extends Error {
  constructor(code, message) {
    super(message);
    this.name = "SerialSessionError";
    this.code = code;
  }
}

export class SerialSessionManager {
  constructor({ serialApi, sleep = defaultSleep, onLog = () => {} } = {}) {
    this.serialApi = serialApi || (globalThis.navigator && globalThis.navigator.serial) || null;
    this.sleep = sleep;
    this.onLog = onLog;

    this.activePort = null;
    this.sessionLocked = false;
    this.lockReason = "";
    this._connectedListeners = new Set();
    this._disconnectedListeners = new Set();

    this._boundOnConnect = (ev) => {
      const port = ev?.target || ev?.port || null;
      if (!port) return;
      for (const fn of this._connectedListeners) fn(port);
    };
    this._boundOnDisconnect = (ev) => {
      const port = ev?.target || ev?.port || null;
      if (!port) return;
      for (const fn of this._disconnectedListeners) fn(port);
    };

    if (this.serialApi && typeof this.serialApi.addEventListener === "function") {
      this.serialApi.addEventListener("connect", this._boundOnConnect);
      this.serialApi.addEventListener("disconnect", this._boundOnDisconnect);
    }
  }

  destroy() {
    if (this.serialApi && typeof this.serialApi.removeEventListener === "function") {
      this.serialApi.removeEventListener("connect", this._boundOnConnect);
      this.serialApi.removeEventListener("disconnect", this._boundOnDisconnect);
    }
    this._connectedListeners.clear();
    this._disconnectedListeners.clear();
  }

  lockSession(reason) {
    this.sessionLocked = true;
    this.lockReason = String(reason || "critical_serial_session");
  }

  unlockSession() {
    this.sessionLocked = false;
    this.lockReason = "";
  }

  async requestEspressifPort() {
    if (!this.serialApi || typeof this.serialApi.requestPort !== "function") {
      throw new SerialSessionError("NO_WEB_SERIAL", "当前浏览器不支持 Web Serial API。");
    }
    const port = await this.serialApi.requestPort({
      filters: [{ usbVendorId: ESPRESSIF_VID }],
    });
    this.activePort = port;
    return { port, info: classifyUsbPortInfo(port.getInfo ? port.getInfo() : {}) };
  }

  async getAuthorizedPorts() {
    if (!this.serialApi || typeof this.serialApi.getPorts !== "function") return [];
    return await this.serialApi.getPorts();
  }

  /**
   * Guarded close: refuses to close the active port while sessionLocked is true
   * unless forceReleaseAfterDisconnect is explicitly set (e.g., after hardware disconnect).
   */
  async safeClosePort(port, { forceReleaseAfterDisconnect = false } = {}) {
    if (!port) return;
    if (this.sessionLocked && port === this.activePort && !forceReleaseAfterDisconnect) {
      throw new SerialSessionError(
        "SESSION_LOCKED_NO_CLOSE",
        `串口会话已锁定（${this.lockReason}），禁止中途关闭或重开串口。`
      );
    }
    try {
      if (typeof port.close === "function") {
        await port.close();
      }
    } catch (err) {
      if (!forceReleaseAfterDisconnect && err?.name !== "InvalidStateError") {
        throw err;
      }
    }
  }

  /**
   * Wait for a specific SerialPort object to emit a Web Serial disconnect event.
   */
  waitForPortDisconnect(targetPort, timeoutMs) {
    return new Promise((resolve) => {
      let settled = false;
      const done = (disconnected) => {
        if (settled) return;
        settled = true;
        clearTimeout(timer);
        this._disconnectedListeners.delete(onDisc);
        resolve(disconnected);
      };
      const onDisc = (p) => {
        if (p === targetPort) done(true);
      };
      this._disconnectedListeners.add(onDisc);
      const timer = setTimeout(() => done(false), timeoutMs);
    });
  }

  /**
   * Wait for a re-enumerated Espressif SerialPort after mode switch or reset.
   *
   * - Does NOT rely on JS object identity (P3 !== P1 on Chromium reconnect).
   * - Applies a stability debounce window so transient boot-stage pulses
   *   (e.g., 68 ms USJ pulse during RWDT reset in B-02b-3b-2) are filtered out.
   */
  waitForStableReconnect({
    excludePorts = [],
    timeoutMs = ENGINEERING_TIMINGS.appReconnectTimeoutMs,
    debounceMs = ENGINEERING_TIMINGS.reconnectDebounceMs,
  } = {}) {
    const excluded = new Set(excludePorts.filter(Boolean));
    return new Promise((resolve) => {
      let settled = false;
      let candidate = null;
      let stableTimer = null;
      let transientBounceCount = 0;

      const cleanup = () => {
        clearTimeout(overallTimer);
        if (stableTimer) clearTimeout(stableTimer);
        this._connectedListeners.delete(onConn);
        this._disconnectedListeners.delete(onDisc);
      };

      const finish = (result) => {
        if (settled) return;
        settled = true;
        cleanup();
        resolve(result);
      };

      const considerCandidate = (port) => {
        if (!port || excluded.has(port)) return;
        const info = classifyUsbPortInfo(port.getInfo ? port.getInfo() : {});
        if (!info.isEspressif) return;

        candidate = port;
        if (stableTimer) clearTimeout(stableTimer);
        if (debounceMs <= 0) {
          finish({ ok: true, port, info, transientBounceCount });
          return;
        }
        stableTimer = setTimeout(() => {
          if (candidate === port) {
            finish({ ok: true, port, info, transientBounceCount });
          }
        }, debounceMs);
      };

      const onConn = (port) => {
        considerCandidate(port);
      };

      const onDisc = (port) => {
        if (port === candidate) {
          transientBounceCount += 1;
          candidate = null;
          if (stableTimer) {
            clearTimeout(stableTimer);
            stableTimer = null;
          }
          this.onLog(`观测到重枚举瞬态抖动断开（# ${transientBounceCount}），继续等待稳定端口…`);
        }
      };

      this._connectedListeners.add(onConn);
      this._disconnectedListeners.add(onDisc);

      const overallTimer = setTimeout(() => {
        finish({ ok: false, port: null, info: null, transientBounceCount });
      }, timeoutMs);

      // Also check already-authorized ports in case connect fired right before listener registration
      this.getAuthorizedPorts()
        .then((ports) => {
          if (settled || candidate) return;
          const match = ports.find((p) => {
            if (excluded.has(p)) return false;
            const info = classifyUsbPortInfo(p.getInfo ? p.getInfo() : {});
            return info.isEspressif;
          });
          if (match) considerCandidate(match);
        })
        .catch(() => {});
    });
  }
}
