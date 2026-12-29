/**
 * CyberTerm Web Flash — BootloaderManager
 *
 * Implements Phase B verified bootloader entry and ROM verification:
 * - Recognizes Windows usbser.sys expected 1200 bps touch signature:
 *   open({ baudRate: 1200 }) rejecting with NetworkError + disconnect within <= 1500 ms = SUCCESS.
 * - Distinguishes genuine PORT_BUSY (NetworkError/InvalidStateError with NO disconnect).
 * - Handles persistent origin grant auto-pickup (B-02b-3b-2: 0 ms auto-auth) vs
 *   first-visit browser re-authorization boundary (B-02b-1: browserRequiredReauth = true).
 * - Detects 1200 bps bounce-back to running app (B-02b-3b-2 Attempt 1: 196 ms COM7 -> COM11)
 *   and fails cleanly without infinite retry loops.
 */

import {
  ENGINEERING_TIMINGS,
  ROM_BAUDRATE,
  TOUCH_1200_BAUDRATE,
} from "./esp32s3-constants.js";

function defaultSleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export class BootloaderManager {
  constructor({ sessionManager, deviceManager, sleep = defaultSleep, timings = {}, onLog = () => {} } = {}) {
    this.sessionManager = sessionManager;
    this.deviceManager = deviceManager;
    this.sleep = sleep;
    this.timings = { ...ENGINEERING_TIMINGS, ...timings };
    this.onLog = onLog;
  }

  /**
   * Execute 1200 bps touch on a running TinyUSB CDC SerialPort with zero app data bytes
   * and zero DTR/RTS calls.
   *
   * Returns one of:
   * - { status: "AUTO_ROM_CANDIDATE", romPort, disconnectObserved: true }
   * - { status: "AWAITING_ROM_REAUTH", disconnectObserved: true }
   * - { status: "PORT_BUSY", error }
   * - { status: "NO_DISCONNECT" }
   */
  async trigger1200BpsTouch(appPort) {
    const discPromise = this.sessionManager.waitForPortDisconnect(
      appPort,
      this.timings.touch1200DisconnectTimeoutMs
    );
    const reenumPromise = this.sessionManager.waitForStableReconnect({
      excludePorts: [appPort],
      timeoutMs: this.timings.romReenumWaitMs,
      debounceMs: this.timings.reconnectDebounceMs,
    });

    let openErr = null;
    try {
      await appPort.open({ baudRate: TOUCH_1200_BAUDRATE });
      await this.sleep(this.timings.touch1200HoldMs);
    } catch (err) {
      openErr = err;
      this.onLog(`open(1200) 返回异常（若随后瞬断属 Windows 正常现象）: ${err?.name}: ${err?.message}`);
    } finally {
      try {
        await appPort.close();
      } catch (_) {
        // InvalidStateError / NetworkError expected if USB already dropped.
      }
    }

    const disconnected = await discPromise;
    if (!disconnected) {
      // Cancel waiting cleanly by letting reenumPromise settle if needed
      if (openErr) {
        return {
          status: "PORT_BUSY",
          disconnectObserved: false,
          error: openErr,
        };
      }
      return {
        status: "NO_DISCONNECT",
        disconnectObserved: false,
      };
    }

    // Disconnect confirmed! Now see if Chromium auto-granted the re-enumerated ROM port.
    const reenum = await reenumPromise;
    if (reenum.ok && reenum.port) {
      return {
        status: "AUTO_ROM_CANDIDATE",
        disconnectObserved: true,
        romPort: reenum.port,
        transientBounceCount: reenum.transientBounceCount,
      };
    }

    return {
      status: "AWAITING_ROM_REAUTH",
      disconnectObserved: true,
      romPort: null,
      transientBounceCount: reenum.transientBounceCount,
    };
  }

  /**
   * Probe an already-authorized port with pure ROM openAndSync("no_reset") at fixed 115200 bps,
   * then verify ESP32-S3 Chip ID and Base MAC via DeviceManager.
   *
   * If openAndSync fails after a 1200 bps touch, callers can classify it as BOOTLOADER_BOUNCE
   * (device bounced back to running TinyUSB CDC) and offer single manual retry or BOOT+RESET.
   */
  async syncAndVerifyRom({ loader, expectedCanonicalMac = null, syncAttempts = 5 }) {
    try {
      await loader.openAndSync("no_reset", syncAttempts);
    } catch (err) {
      return {
        ok: false,
        code: "ROM_SYNC_FAILED",
        reason: err?.message || "ROM 同步未响应（设备可能仍在运行态或已弹回应用态）。",
      };
    }

    const chipObj = await loader.identifyChip();
    loader.applyDetectedChip(chipObj);
    const chipId = await loader.getChipId();
    const baseMac = String(await loader.chip.readMac(loader)).toLowerCase();
    const idCheck = this.deviceManager.verifyAndAnchorRomIdentity({
      chipId,
      baseMac,
      expectedCanonicalMac,
    });
    if (!idCheck.ok) {
      return idCheck;
    }

    return {
      ok: true,
      romBaudrate: ROM_BAUDRATE,
      chipId,
      chipName: loader.chip.CHIP_NAME,
      baseMac: idCheck.colonMac,
      canonicalMac: idCheck.canonicalMac,
      secureDownloadMode: Boolean(loader.secureDownloadMode),
      syncStubDetected: Boolean(loader.syncStubDetected),
    };
  }
}
