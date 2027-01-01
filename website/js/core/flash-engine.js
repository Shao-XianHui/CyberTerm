/**
 * CyberTerm Web Flash — FlashEngine
 *
 * Independent ESP32-S3 adapter over the unmodified official esptool-js@0.8.0 bundle.
 *
 * Key Phase A/B invariants enforced here:
 * - Lazy dynamic import of ../../vendor/esptool-js/bundle.js (never loaded on initial page load).
 * - Single open serial session at fixed 115200 bps (never calls changeBaudrate / close-reopen).
 * - Corrects upstream esptool-js UARTDEV_BUF_NO_USB=3 bug (uses ESP-IDF v5.4.1 constant 4 = USJ).
 * - Disables RWDT and enables SWD auto-feed on USJ before stub/flash write (matching esptool 5.3.1).
 * - Strictly restricts flash writes to APP_OFFSET (0x10000), eraseAll=false, 4 MiB for V2.6+, 3 MiB for legacy.
 * - Verifies device-side SPI_FLASH_MD5 and reads back 288-byte 0x10000 app header before reset.
 */

import { padTo4 } from "../firmware.js";
import {
  ESP32S3_CHIP_ID,
  ESP32S3_REGS,
  ROM_BAUDRATE,
  ROM_BUF_NO,
} from "./esp32s3-constants.js";

function defaultVendorLoader() {
  return import("../../vendor/esptool-js/bundle.js");
}

function runWithTimeout(promise, ms, makeErr) {
  if (!Number.isFinite(ms) || ms <= 0) return promise;
  let timer = null;
  const timeoutPromise = new Promise((_, reject) => {
    timer = setTimeout(() => reject(makeErr()), ms);
  });
  return Promise.race([promise, timeoutPromise]).finally(() => {
    if (timer !== null) clearTimeout(timer);
  });
}

function createInactivityWatchdog(ms, makeErr) {
  let timer = null;
  let rejectFn = null;
  const promise = new Promise((_, reject) => {
    rejectFn = reject;
  });
  const touch = () => {
    if (timer !== null) clearTimeout(timer);
    if (Number.isFinite(ms) && ms > 0) {
      timer = setTimeout(() => rejectFn(makeErr()), ms);
    }
  };
  const stop = () => {
    if (timer !== null) clearTimeout(timer);
    timer = null;
  };
  touch();
  return { promise, touch, stop };
}

export class FlashEngineError extends Error {
  constructor(code, title, detail = "") {
    super(detail ? `${title}：${detail}` : title);
    this.name = "FlashEngineError";
    this.code = code;
    this.title = title;
    this.detail = detail;
  }
}

export class FlashEngine {
  constructor({ loadVendor = defaultVendorLoader, timeouts = {}, onLog = () => {} } = {}) {
    this.loadVendor = loadVendor;
    this.onLog = onLog;
    this.timeouts = {
      connectMs: 15000,
      checkMs: 20000,
      stubMs: 15000,
      writeInactivityMs: 30000,
      verifyMs: 30000,
      ...timeouts,
    };
    this.transport = null;
    this.loader = null;
    this.port = null;
    this.uartdevBufNo = null;
    this.watchdogAuditLog = [];
  }

  /**
   * Open a ROM session using fixed 115200 bps and no_reset (zero DTR/RTS reset sequences).
   */
  async openRomSession(port, { syncAttempts = 5 } = {}) {
    const vendor = await this.loadVendor();
    const { Transport, ESPLoader } = vendor;

    const terminal = {
      clean: () => {},
      writeLine: (line) => this.onLog(`[esptool] ${line}`),
      write: (text) => {
        if (text && text.trim()) this.onLog(`[esptool] ${text.trim()}`);
      },
    };

    const transport = new Transport(port, false);
    const loader = new ESPLoader({
      transport,
      baudrate: ROM_BAUDRATE,
      romBaudrate: ROM_BAUDRATE,
      terminal,
    });

    this.transport = transport;
    this.loader = loader;
    this.port = port;
    this.uartdevBufNo = null;
    this.watchdogAuditLog = [];

    await runWithTimeout(
      loader.openAndSync("no_reset", syncAttempts),
      this.timeouts.connectMs,
      () => new FlashEngineError("ROM_TIMEOUT", "连接下载模式超时", "设备未响应 ESP32-S3 ROM SYNC。")
    );

    return { transport, loader };
  }

  /**
   * Read-only ROM inspection prior to uploading RAM stub:
   * Chip ID, Base MAC, Security Info (SDM / flashCryptCnt), UARTDEV_BUF_NO, OPTION1, GPIO_STRAP.
   */
  async inspectRomIdentity() {
    if (!this.loader) {
      throw new FlashEngineError("NO_SESSION", "尚未建立 ROM 会话");
    }
    const loader = this.loader;
    const chipObj = await runWithTimeout(
      loader.identifyChip(),
      this.timeouts.checkMs,
      () => new FlashEngineError("CHECK_TIMEOUT", "芯片识别超时")
    );
    loader.applyDetectedChip(chipObj);

    const chipId = await loader.getChipId();
    if (chipId !== ESP32S3_CHIP_ID) {
      throw new FlashEngineError(
        "DEVICE_MISMATCH",
        "目标芯片不匹配",
        `检测到 Chip ID=${chipId}，仅支持 ESP32-S3 (ID 9)。`
      );
    }

    const securityInfo =
      typeof loader.getSecurityInfo === "function"
        ? await runWithTimeout(
            loader.getSecurityInfo(false),
            this.timeouts.checkMs,
            () => new FlashEngineError("CHECK_TIMEOUT", "读取芯片安全标志超时")
          )
        : null;

    if (loader.secureDownloadMode || securityInfo?.parsedFlags?.SECURE_DOWNLOAD_ENABLE) {
      throw new FlashEngineError(
        "SECURITY_BLOCKED",
        "设备处于 Secure Download Mode",
        "当前设备禁止读取分区表和设备端校验，已拒绝盲写。"
      );
    }
    if (securityInfo && securityInfo.flashCryptCnt > 0) {
      throw new FlashEngineError(
        "SECURITY_BLOCKED",
        "设备已启用 Flash 加密",
        "禁止使用本工具覆盖已启用 Flash 加密的设备。"
      );
    }

    const baseMac = String(await loader.chip.readMac(loader)).toLowerCase();
    const bufNoRaw = (await loader.readReg(ESP32S3_REGS.UARTDEV_BUF_NO)) >>> 0;
    const bufNo = bufNoRaw & 0xff;
    this.uartdevBufNo = bufNo;

    const option1 = (await loader.readReg(ESP32S3_REGS.RTC_CNTL_OPTION1_REG)) >>> 0;
    const gpioStrap = (await loader.readReg(ESP32S3_REGS.GPIO_STRAP_REG)) >>> 0;

    return {
      chipId,
      chipName: loader.chip.CHIP_NAME || "ESP32-S3",
      baseMac,
      securityInfo,
      uartdevBufNo: bufNo,
      usbChannel:
        bufNo === ROM_BUF_NO.USB_SERIAL_JTAG
          ? "USB-Serial/JTAG"
          : bufNo === ROM_BUF_NO.USB_OTG
            ? "USB-OTG"
            : `UART(${bufNo})`,
      option1,
      gpioStrap,
      syncStubDetected: Boolean(loader.syncStubDetected),
    };
  }

  /**
   * Matches esptool@5.3.1 ESP32S3ROM.disable_watchdogs() for USB-Serial/JTAG flashing:
   * prevents RWDT/SWD timeout during multi-megabyte stub flash writes.
   */
  async disableWatchdogsIfUsj() {
    if (!this.loader || this.uartdevBufNo !== ROM_BUF_NO.USB_SERIAL_JTAG) {
      return { applied: false, writes: [] };
    }
    const loader = this.loader;
    const logWrite = async (reg, addr, value, reason) => {
      this.watchdogAuditLog.push({
        registerName: reg,
        addressHex: `0x${(addr >>> 0).toString(16).padStart(8, "0")}`,
        valueHex: `0x${(value >>> 0).toString(16).padStart(8, "0")}`,
        reason,
      });
      await loader.writeReg(addr, value, 0xffffffff, 0, 0);
    };

    // Disable RTC WDT
    await logWrite("RTC_CNTL_WDTWPROTECT_REG", ESP32S3_REGS.RTC_CNTL_WDTWPROTECT_REG, ESP32S3_REGS.RWDT_WKEY, "解锁 RWDT 以禁用长时烧写超时");
    await logWrite("RTC_CNTL_WDTCONFIG0_REG", ESP32S3_REGS.RTC_CNTL_WDTCONFIG0_REG, 0x00000000, "长时烧写前关闭 RWDT");
    await logWrite("RTC_CNTL_WDTWPROTECT_REG", ESP32S3_REGS.RTC_CNTL_WDTWPROTECT_REG, 0x00000000, "重锁 RWDT");

    // Enable SWD auto-feed
    const swdBefore = (await loader.readReg(ESP32S3_REGS.RTC_CNTL_SWD_CONF_REG)) >>> 0;
    const swdAfter = (swdBefore | ESP32S3_REGS.SWD_AUTO_FEED_EN_MASK) >>> 0;
    await logWrite("RTC_CNTL_SWD_WPROTECT_REG", ESP32S3_REGS.RTC_CNTL_SWD_WPROTECT_REG, ESP32S3_REGS.SWD_WKEY, "解锁 SWD");
    await logWrite("RTC_CNTL_SWD_CONF_REG", ESP32S3_REGS.RTC_CNTL_SWD_CONF_REG, swdAfter, "启用 SWD 自动喂狗避免长时烧写复位");
    await logWrite("RTC_CNTL_SWD_WPROTECT_REG", ESP32S3_REGS.RTC_CNTL_SWD_WPROTECT_REG, 0x00000000, "重锁 SWD");

    return { applied: true, writes: [...this.watchdogAuditLog] };
  }

  /**
   * Upload volatile RAM stub (without changing baudrate or reopening serial port),
   * detect Flash size, and read 0x8000 partition table + existing 0x10000 app header.
   */
  async prepareStubAndReadFlashMetadata(boardProfile) {
    if (!this.loader) {
      throw new FlashEngineError("NO_SESSION", "尚未建立 ROM 会话");
    }
    const loader = this.loader;
    await this.disableWatchdogsIfUsj();

    if (!loader.IS_STUB) {
      await runWithTimeout(
        loader.runStub(),
        this.timeouts.stubMs,
        () => new FlashEngineError("STUB_TIMEOUT", "上传 RAM Stub 超时")
      );
    }

    const flashSize =
      typeof loader.detectFlashSize === "function"
        ? await runWithTimeout(
            loader.detectFlashSize(),
            this.timeouts.checkMs,
            () => new FlashEngineError("CHECK_TIMEOUT", "检测 Flash 容量超时")
          )
        : null;

    if (boardProfile.flashSize && flashSize && flashSize !== boardProfile.flashSize) {
      throw new FlashEngineError(
        "DEVICE_MISMATCH",
        "Flash 容量不匹配",
        `检测到 ${flashSize}，与 ${boardProfile.displayName} 预期 ${boardProfile.flashSize} 不符。`
      );
    }

    const partitionBytes = await runWithTimeout(
      loader.readFlash(boardProfile.partitionOffset, boardProfile.partitionSize, null),
      this.timeouts.checkMs,
      () => new FlashEngineError("CHECK_TIMEOUT", "读取分区表超时")
    );

    return {
      flashSize: flashSize || boardProfile.flashSize || "unknown",
      partitionBytes,
    };
  }

  // Same boot_app0 signature as CyberTerm/tools/direct.py. A matching
  // partition table alone cannot prove that app0 is selected.
  async verifyUnifiedBootSelection() {
    if (!this.loader) throw new FlashEngineError("NO_SESSION", "尚未建立 ROM 会话");
    const boot = await runWithTimeout(
      this.loader.readFlash(0xe000, 8192, null),
      this.timeouts.checkMs,
      () => new FlashEngineError("CHECK_TIMEOUT", "读取 OTA 启动选择超时")
    );
    const matches = (offset, bytes) => bytes.every((value, i) => boot[offset + i] === value);
    if (boot?.length !== 8192 ||
        !matches(0, [1, 0, 0, 0]) ||
        !matches(24, [255, 255, 255, 255, 0x9a, 0x98, 0x43, 0x47]) ||
        !matches(4096, [0, 0, 0, 0]) ||
        !matches(4120, Array(8).fill(255))) {
      throw new FlashEngineError("OTA_SELECTION_UNKNOWN", "未确认 app0 启动选择，已停止");
    }
  }

  /**
   * Write validated application firmware strictly to boardProfile.appOffset (0x10000),
   * never erasing whole chip or touching bootloader/partition/NVS regions.
   */
  async writeAppImage({ bytes, boardProfile, maxAppSize = null, onProgress = () => {} }) {
    if (!this.loader) {
      throw new FlashEngineError("NO_SESSION", "尚未建立 ROM 会话");
    }
    const cap = Math.min(maxAppSize, boardProfile.appMaxSize);
    if (!Number.isSafeInteger(cap) || cap <= 0) {
      throw new FlashEngineError("INVALID_IMAGE", "无法确定应用容量，已拒绝写入。");
    }
    if (!(bytes instanceof Uint8Array) || bytes.length === 0 || bytes.length > cap) {
      throw new FlashEngineError("INVALID_IMAGE", "固件大小超出应用分区范围，已拒绝写入。");
    }
    if (boardProfile.appOffset !== 0x10000) {
      throw new FlashEngineError("UNSAFE_OFFSET", `拒绝非标准应用写入地址：0x${boardProfile.appOffset.toString(16)}`);
    }

    const watchdog = createInactivityWatchdog(
      this.timeouts.writeInactivityMs,
      () =>
        new FlashEngineError(
          "WRITE_TIMEOUT",
          "写入长时间无进展（超时）",
          "请检查 USB 数据线并按恢复指引重新进入下载模式后重试（Bootloader 与 NVS 未被擦除）。"
        )
    );

    let lastPct = -1;
    try {
      await Promise.race([
        this.loader.writeFlash({
          fileArray: [{ data: bytes, address: boardProfile.appOffset }],
          flashMode: "keep",
          flashFreq: "keep",
          flashSize: "keep",
          eraseAll: false,
          compress: true,
          reportProgress: (_idx, written, total) => {
            watchdog.touch();
            const pct = total > 0 ? Math.min(100, Math.floor((written * 100) / total)) : 0;
            const monotonicPct = Math.max(lastPct, pct);
            if (monotonicPct !== lastPct || written === total) {
              lastPct = monotonicPct;
              onProgress({ percent: monotonicPct, bytesSent: written, bytesTotal: total });
            }
          },
        }),
        watchdog.promise,
      ]);
    } finally {
      watchdog.stop();
    }
  }

  /**
   * Compute device-side SPI_FLASH_MD5 over the padded app range and read back the first 288 B
   * of 0x10000 to verify esp_app_desc_t directly from Flash.
   */
  async verifyWrittenFlash({ bytes, boardProfile }) {
    if (!this.loader) {
      throw new FlashEngineError("NO_SESSION", "尚未建立 ROM 会话");
    }
    const padded = padTo4(bytes);
    const deviceMd5 = String(
      await runWithTimeout(
        this.loader.flashMd5sum(boardProfile.appOffset, padded.length),
        this.timeouts.verifyMs,
        () => new FlashEngineError("VERIFY_TIMEOUT", "设备端 SPI_FLASH_MD5 校验超时")
      )
    ).toLowerCase();

    let readbackHeaderBytes = null;
    if (typeof this.loader.readFlash === "function") {
      readbackHeaderBytes = await runWithTimeout(
        this.loader.readFlash(boardProfile.appOffset, 288, null),
        this.timeouts.checkMs,
        () => new FlashEngineError("VERIFY_TIMEOUT", "回读 0x10000 应用头超时")
      );
    }

    return {
      paddedLength: padded.length,
      deviceMd5,
      readbackHeaderBytes,
    };
  }

  /**
   * Release transport/reader handles safely (only call after reset disconnect or on fatal error).
   */
  async releaseTransport() {
    const t = this.transport;
    this.transport = null;
    this.loader = null;
    this.port = null;
    if (!t) return;
    try {
      await t.disconnect();
    } catch (_) {
      // Expected if device already dropped off USB after reset.
    }
  }
}
