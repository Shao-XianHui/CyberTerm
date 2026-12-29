/**
 * CyberTerm Web Flash — ResetManager
 *
 * Implements the Phase B verified deterministic ESP32-S3 ROM exit strategy:
 *   1. Clear RTC_CNTL_OPTION1_REG[0] (0x6000812c, value=0, mask=1) & readback OPTION1 + GPIO_STRAP[3].
 *   2. Primary path (USJ): Keep ROM port OPEN, issue USB-Serial/JTAG RTS HardReset
 *      setSignals(DTR=0, RTS=1) -> 100 ms -> setSignals(DTR=0, RTS=0), wait for disconnect while open.
 *   3. Controlled single fallback: ONLY if RTS fails to disconnect within timeout (or channel is USB-OTG),
 *      issue ONE verified ESP-IDF v5.4.1 RWDT whole-chip reset:
 *      WDTWPROTECT=0x50d83aa1 -> WDTCONFIG1=2000 -> WDTCONFIG0=0xc0012114 -> WDTFEED=0x80000000 -> WDTWPROTECT=0.
 *   4. Never blindly loop; record every single register write in writeAuditLog.
 */

import {
  ENGINEERING_TIMINGS,
  ESP32S3_REGS,
  ROM_BUF_NO,
  RWDT_RESET_PARAMS,
} from "./esp32s3-constants.js";

function defaultSleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function hex32(v) {
  return `0x${(v >>> 0).toString(16).padStart(8, "0")}`;
}

export class ResetManager {
  constructor({ sessionManager, sleep = defaultSleep, timings = {}, onLog = () => {} } = {}) {
    this.sessionManager = sessionManager;
    this.sleep = sleep;
    this.timings = { ...ENGINEERING_TIMINGS, ...timings };
    this.onLog = onLog;
  }

  /**
   * Clear FORCE_DOWNLOAD_BOOT and exit ROM cleanly without premature port.close().
   *
   * @param {object} params
   * @param {object} params.loader - Active ESPLoader-compatible instance (readReg, writeReg)
   * @param {SerialPort} params.romPort - Active open ROM SerialPort (setSignals)
   * @param {number} [params.uartdevBufNo] - Observed UARTDEV_BUF_NO low byte (4=USJ, 3=USB-OTG)
   */
  async exitRomAndReset({ loader, romPort, uartdevBufNo = ROM_BUF_NO.USB_SERIAL_JTAG }) {
    const writeAuditLog = [];
    const auditedWrite = async (regName, addr, value, mask, beforeHex, reason) => {
      writeAuditLog.push({
        index: writeAuditLog.length + 1,
        registerName: regName,
        addressHex: hex32(addr),
        beforeHex,
        valueHex: hex32(value),
        maskHex: hex32(mask),
        reason,
      });
      await loader.writeReg(addr, value, mask, 0, 0);
    };

    // Step 1: Read pre-clear OPTION1 & clear bit 0 ONLY, then readback OPTION1 + GPIO_STRAP
    const optBefore = (await loader.readReg(ESP32S3_REGS.RTC_CNTL_OPTION1_REG)) >>> 0;
    if ((optBefore & ESP32S3_REGS.RTC_CNTL_FORCE_DOWNLOAD_BOOT_MASK) !== 0) {
      await auditedWrite(
        "RTC_CNTL_OPTION1_REG",
        ESP32S3_REGS.RTC_CNTL_OPTION1_REG,
        0x00000000,
        ESP32S3_REGS.RTC_CNTL_FORCE_DOWNLOAD_BOOT_MASK,
        hex32(optBefore),
        "清除 FORCE_DOWNLOAD_BOOT (bit 0) 以便退出 ROM"
      );
    }

    const optAfter = (await loader.readReg(ESP32S3_REGS.RTC_CNTL_OPTION1_REG)) >>> 0;
    const strapAfter = (await loader.readReg(ESP32S3_REGS.GPIO_STRAP_REG)) >>> 0;
    const optionCleared = (optAfter & ESP32S3_REGS.RTC_CNTL_FORCE_DOWNLOAD_BOOT_MASK) === 0;
    const strapSpiBoot = (strapAfter & ESP32S3_REGS.GPIO_STRAP_SPI_BOOT_MASK) !== 0;

    if (!optionCleared) {
      return {
        ok: false,
        method: "none",
        code: "OPTION1_CLEAR_FAILED",
        optionBeforeHex: hex32(optBefore),
        optionAfterHex: hex32(optAfter),
        strapAfterHex: hex32(strapAfter),
        strapSpiBoot,
        disconnectedWhileOpen: false,
        writeAuditLog,
      };
    }

    // Step 2: Primary path (RTS HardReset) for USB-Serial/JTAG; skip directly to RWDT on USB-OTG
    let disconnected = false;
    let methodUsed = "none";

    if (uartdevBufNo !== ROM_BUF_NO.USB_OTG && romPort && typeof romPort.setSignals === "function") {
      this.onLog("执行主复位路径：USB-Serial/JTAG RTS HardReset（保持串口打开）…");
      const discPromise = this.sessionManager.waitForPortDisconnect(
        romPort,
        this.timings.rtsDisconnectTimeoutMs
      );
      await romPort.setSignals({ dataTerminalReady: false, requestToSend: true });
      await this.sleep(this.timings.rtsPulseMs);
      try {
        await romPort.setSignals({ dataTerminalReady: false, requestToSend: false });
      } catch (_) {
        // Immediate USB disconnect during RTS release is expected when reset fires rapidly.
      }
      disconnected = await discPromise;
      if (disconnected) {
        methodUsed = "rts_hard_reset";
        return {
          ok: true,
          method: methodUsed,
          optionBeforeHex: hex32(optBefore),
          optionAfterHex: hex32(optAfter),
          strapAfterHex: hex32(strapAfter),
          strapSpiBoot,
          disconnectedWhileOpen: true,
          writeAuditLog,
        };
      }
      this.onLog("RTS HardReset 超时未断开，切换至单次受控 RTC WDT (RWDT) 复位兜底…");
    }

    // Step 3: Controlled single fallback — ESP-IDF v5.4.1 verified RWDT whole-chip reset
    const wdt0Before = (await loader.readReg(ESP32S3_REGS.RTC_CNTL_WDTCONFIG0_REG)) >>> 0;
    const wdt1Before = (await loader.readReg(ESP32S3_REGS.RTC_CNTL_WDTCONFIG1_REG)) >>> 0;
    const wdtDiscPromise = this.sessionManager.waitForPortDisconnect(
      romPort,
      this.timings.rwdtDisconnectTimeoutMs
    );

    await auditedWrite(
      "RTC_CNTL_WDTWPROTECT_REG",
      ESP32S3_REGS.RTC_CNTL_WDTWPROTECT_REG,
      ESP32S3_REGS.RWDT_WKEY,
      0xffffffff,
      "WO/0x00000000",
      "解锁 RWDT 写保护 (RWDT_LL_WDT_WKEY_VALUE)"
    );
    await auditedWrite(
      "RTC_CNTL_WDTCONFIG1_REG",
      ESP32S3_REGS.RTC_CNTL_WDTCONFIG1_REG,
      RWDT_RESET_PARAMS.STG0_HOLD_TICKS,
      0xffffffff,
      hex32(wdt1Before),
      "设置 RWDT Stage 0 超时 (2000 ticks)"
    );
    await auditedWrite(
      "RTC_CNTL_WDTCONFIG0_REG",
      ESP32S3_REGS.RTC_CNTL_WDTCONFIG0_REG,
      RWDT_RESET_PARAMS.CONFIG0_VALUE,
      0xffffffff,
      hex32(wdt0Before),
      "启用 RWDT 全片复位 (WDT_EN=1, STG0=4 RESET_RTC, CHIP_RESET_EN=1, WIDTH=20)"
    );
    try {
      await auditedWrite(
        "RTC_CNTL_WDTFEED_REG",
        ESP32S3_REGS.RTC_CNTL_WDTFEED_REG,
        RWDT_RESET_PARAMS.FEED_VALUE,
        0xffffffff,
        "WO/0x00000000",
        "喂狗清零 RWDT 计数器"
      );
      await auditedWrite(
        "RTC_CNTL_WDTWPROTECT_REG",
        ESP32S3_REGS.RTC_CNTL_WDTWPROTECT_REG,
        0x00000000,
        0xffffffff,
        hex32(ESP32S3_REGS.RWDT_WKEY),
        "重新锁定 RWDT 写保护"
      );
    } catch (_) {
      // Early reset disconnect before lock ACK is expected when RWDT fires rapidly.
    }

    disconnected = await wdtDiscPromise;
    methodUsed = disconnected ? "rtc_wdt_reset" : "failed_both";
    return {
      ok: disconnected,
      method: methodUsed,
      code: disconnected ? "OK" : "RESET_DISCONNECT_TIMEOUT",
      optionBeforeHex: hex32(optBefore),
      optionAfterHex: hex32(optAfter),
      strapAfterHex: hex32(strapAfter),
      strapSpiBoot,
      disconnectedWhileOpen: disconnected,
      writeAuditLog,
    };
  }
}
