/**
 * CyberTerm Web Flashing Research — Phase B Standalone Non-Writing Diagnostic Prototype.
 *
 * STRICT SAFETY INVARIANT:
 * - Zero flash write / erase / eFuse write calls anywhere in this module.
 * - Never writes blind terminal commands or keystrokes to a running application port.
 * - All ROM entry / reset actions require explicit user authorization checkbox.
 */

import {
  APP_OFFSET,
  PARTITION_OFFSET,
  PARTITION_SIZE,
  sha256Hex,
  validatePartitionTable,
} from "../js/firmware.js";

// ESP32-S3 hardware registers verified against Espressif esptool v5.3.1 (esptool/targets/esp32s3.py)
const S3_REG = Object.freeze({
  UARTDEV_BUF_NO: 0x3fcef14c,
  GPIO_STRAP_REG: 0x60004038,
  RTCCNTL_BASE: 0x60008000,
  RTC_CNTL_WDTCONFIG0_REG: 0x60008098,
  RTC_CNTL_WDTCONFIG1_REG: 0x6000809c,
  RTC_CNTL_WDTWPROTECT_REG: 0x600080b0,
  RTC_CNTL_SWD_CONF_REG: 0x600080b4,
  RTC_CNTL_SWD_WPROTECT_REG: 0x600080b8,
  RTC_CNTL_OPTION1_REG: 0x6000812c,
  RTC_CNTL_WDT_WKEY: 0x50d83aa1,
  RTC_CNTL_SWD_WKEY: 0x8f1d312a,
  RTC_CNTL_SWD_AUTO_FEED_EN: 0x80000000,
  RTC_CNTL_FORCE_DOWNLOAD_BOOT_MASK: 0x1,
});

const ESPRESSIF_VID = 0x303a;

const els = {
  chkAuthReset: document.getElementById("chk-auth-reset"),
  envStatus: document.getElementById("env-status"),
  valPorts: document.getElementById("val-ports"),
  valAppPort: document.getElementById("val-app-port"),
  valRomPort: document.getElementById("val-rom-port"),
  valChip: document.getElementById("val-chip"),
  valPart: document.getElementById("val-part"),
  valApp: document.getElementById("val-app"),
  btnReqApp: document.getElementById("btn-req-app"),
  btnReqRom: document.getElementById("btn-req-rom"),
  btnListPorts: document.getElementById("btn-list-ports"),
  btnWebUsbReq: document.getElementById("btn-webusb-req"),
  btnWebUsbClaim: document.getElementById("btn-webusb-claim"),
  btnTouch1200: document.getElementById("btn-touch-1200"),
  btnTouchLineState: document.getElementById("btn-touch-linestate"),
  btnTouchJtag: document.getElementById("btn-touch-jtag"),
  inpTouchMs: document.getElementById("inp-touch-ms"),
  chkDtrDrop: document.getElementById("chk-dtr-drop"),
  btnRomInspect: document.getElementById("btn-rom-inspect"),
  chkKeep115200: document.getElementById("chk-keep-115200"),
  chkDisableWdt: document.getElementById("chk-disable-wdt"),
  btnExitHard: document.getElementById("btn-exit-hard"),
  btnExitWdt: document.getElementById("btn-exit-wdt"),
  btnReleaseRom: document.getElementById("btn-release-rom"),
  chkClearForceDl: document.getElementById("chk-clear-force-dl"),
  selCycles: document.getElementById("sel-cycles"),
  selEntryMode: document.getElementById("sel-entry-mode"),
  selExitMode: document.getElementById("sel-exit-mode"),
  btnRunCycles: document.getElementById("btn-run-cycles"),
  btnStopCycles: document.getElementById("btn-stop-cycles"),
  btnCopyLog: document.getElementById("btn-copy-log"),
  btnCopyJson: document.getElementById("btn-copy-json"),
  btnClearLog: document.getElementById("btn-clear-log"),
  logOut: document.getElementById("log-out"),
};

const state = {
  t0: performance.now(),
  portIds: new WeakMap(),
  nextPortId: 1,
  appPort: null,
  romPort: null,
  webUsbDevice: null,
  activeTransport: null,
  activeLoader: null,
  busy: false,
  stopRequested: false,
  logs: [],
  report: {
    startedAt: new Date().toISOString(),
    userAgent: navigator.userAgent,
    isSecureContext: window.isSecureContext,
    hasWebSerial: Boolean(navigator.serial),
    hasWebUsb: Boolean(navigator.usb),
    events: [],
    webUsb: null,
    inspections: [],
    cycles: [],
  },
};

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function portTag(port) {
  if (!port) return "null";
  let id = state.portIds.get(port);
  if (!id) {
    id = `P${state.nextPortId++}`;
    state.portIds.set(port, id);
  }
  const info = typeof port.getInfo === "function" ? port.getInfo() || {} : {};
  const vid = info.usbVendorId !== undefined ? info.usbVendorId.toString(16).padStart(4, "0") : "----";
  const pid = info.usbProductId !== undefined ? info.usbProductId.toString(16).padStart(4, "0") : "----";
  return `${id}(${vid}:${pid})`;
}

function log(msg, eventObj = null) {
  const dt = (performance.now() - state.t0).toFixed(1).padStart(8, " ");
  const line = `[+${dt} ms] ${msg}`;
  state.logs.push(line);
  if (state.logs.length > 600) state.logs.shift();
  els.logOut.textContent = state.logs.join("\n");
  els.logOut.scrollTop = els.logOut.scrollHeight;
  if (eventObj) {
    state.report.events.push({ tMs: Number(dt.trim()), ...eventObj });
  }
}

function updateButtons() {
  const authed = els.chkAuthReset.checked;
  const busy = state.busy;
  const hasSerial = Boolean(navigator.serial);
  els.btnReqApp.disabled = !hasSerial || busy;
  els.btnReqRom.disabled = !hasSerial || busy;
  els.btnListPorts.disabled = !hasSerial || busy;
  els.btnWebUsbReq.disabled = !navigator.usb || busy;
  els.btnWebUsbClaim.disabled = !state.webUsbDevice || busy;

  const canTouch = hasSerial && authed && Boolean(state.appPort) && !busy;
  els.btnTouch1200.disabled = !canTouch;
  els.btnTouchLineState.disabled = !canTouch;
  els.btnTouchJtag.disabled = !canTouch;

  const targetRom = state.romPort || state.appPort;
  els.btnRomInspect.disabled = !(hasSerial && authed && Boolean(targetRom) && !busy);
  els.btnExitHard.disabled = !(authed && Boolean(state.activeLoader) && !busy);
  els.btnExitWdt.disabled = !(authed && Boolean(state.activeLoader) && !busy);
  els.btnReleaseRom.disabled = !(Boolean(state.activeTransport) && !busy);

  els.btnRunCycles.disabled = !(hasSerial && authed && Boolean(state.appPort) && !busy);
  els.btnStopCycles.disabled = !busy;

  els.valAppPort.textContent = state.appPort ? portTag(state.appPort) : "未选择";
  els.valRomPort.textContent = state.romPort ? portTag(state.romPort) : "未选择（将回退使用运行态端口句柄测试）";
}

async function refreshPorts(label = "getPorts") {
  if (!navigator.serial) return [];
  const ports = await navigator.serial.getPorts();
  els.valPorts.textContent = `${ports.length} [${ports.map(portTag).join(", ")}]`;
  log(`${label}: count=${ports.length} [${ports.map(portTag).join(", ")}]`, {
    type: label,
    ports: ports.map(portTag),
  });
  return ports;
}

function waitForSerialEvent(eventName, timeoutMs, predicate = () => true) {
  return new Promise((resolve) => {
    let settled = false;
    const onEvent = (ev) => {
      const p = ev.target;
      if (!predicate(p)) return;
      settled = true;
      clearTimeout(timer);
      navigator.serial.removeEventListener(eventName, onEvent);
      resolve({ ok: true, port: p, elapsedMs: Number((performance.now() - start).toFixed(1)) });
    };
    const start = performance.now();
    const timer = setTimeout(() => {
      if (settled) return;
      settled = true;
      navigator.serial.removeEventListener(eventName, onEvent);
      resolve({ ok: false, port: null, elapsedMs: Number((performance.now() - start).toFixed(1)) });
    }, timeoutMs);
    navigator.serial.addEventListener(eventName, onEvent);
  });
}

async function releaseRomSession() {
  const t = state.activeTransport;
  state.activeTransport = null;
  state.activeLoader = null;
  if (!t) return;
  try {
    await t.disconnect();
    log("已释放 ROM Transport 并关闭端口。");
  } catch (err) {
    log(`释放 ROM Transport 时捕获预期/非致命异常: ${err.name || "Error"}: ${err.message || err}`);
    try {
      if (t.device && (t.device.readable || t.device.writable)) {
        await t.device.close();
      }
    } catch (_) {}
  }
}

async function ensureClosed(port) {
  if (!port) return;
  if (port.readable || port.writable) {
    try {
      await port.close();
    } catch (err) {
      log(`预先关闭端口 ${portTag(port)} 异常: ${err.message || err}`);
    }
  }
}

/**
 * Trigger TinyUSB 1200 bps touch (zero data bytes written to serial stream).
 * Matches arduino-esp32 3.3.12 USBCDC::_onLineCoding(1200) -> usb_persist_restart(RESTART_BOOTLOADER).
 */
async function perform1200Touch(port) {
  const holdMs = Math.max(10, Math.min(2000, Number(els.inpTouchMs.value) || 120));
  const dropDtr = els.chkDtrDrop.checked;
  const tag = portTag(port);
  await ensureClosed(port);

  const discPromise = waitForSerialEvent("disconnect", 4000, (p) => p === port);
  const connPromise = waitForSerialEvent("connect", 6000, () => true);

  log(`开始 1200 bps touch -> ${tag} (hold=${holdMs}ms, dropDtr=${dropDtr}, 零数据字节写入)`, {
    type: "touch_1200_start",
    port: tag,
  });
  const tStart = performance.now();
  try {
    await port.open({ baudRate: 1200 });
    if (dropDtr && typeof port.setSignals === "function") {
      try {
        await port.setSignals({ dataTerminalReady: false, requestToSend: false });
      } catch (sigErr) {
        log(`setSignals(DTR=0,RTS=0) 在 1200 touch 期间返回: ${sigErr.name}: ${sigErr.message}`);
      }
    }
    await sleep(holdMs);
  } catch (openErr) {
    log(`open(1200) 异常: ${openErr.name}: ${openErr.message}`);
    throw openErr;
  } finally {
    try {
      await port.close();
    } catch (closeErr) {
      log(`close() 在 1200 touch 后返回(若设备已瞬断属正常): ${closeErr.name}: ${closeErr.message}`);
    }
  }

  const disc = await discPromise;
  log(`disconnect 等待结果: ok=${disc.ok}, elapsed=${disc.elapsedMs}ms`, {
    type: "touch_1200_disconnect",
    ok: disc.ok,
    elapsedMs: disc.elapsedMs,
  });

  const conn = await connPromise;
  const totalMs = Number((performance.now() - tStart).toFixed(1));
  if (conn.ok) {
    log(`自动收到 connect 事件: ${portTag(conn.port)} (sameObj=${conn.port === port}, elapsed=${conn.elapsedMs}ms, total=${totalMs}ms)`, {
      type: "touch_1200_connect",
      port: portTag(conn.port),
      sameObj: conn.port === port,
      elapsedMs: conn.elapsedMs,
    });
    if (conn.port !== port) {
      state.romPort = conn.port;
    }
  } else {
    log(`6000ms 内未收到已授权端口的 connect 事件 — 这表示新枚举的 ROM 端口可能被 Chromium 视为未授权设备（需点击“选择 ROM 端口”核实）。`, {
      type: "touch_1200_no_auto_connect",
      totalMs,
    });
  }
  await refreshPorts("getPorts_after_1200");
  return { disc, conn, totalMs };
}

/**
 * Trigger arduino-esp32 USBCDC::_onLineState 4-step state machine (zero data bytes written):
 * (DTR=0, RTS=1) -> (DTR=1, RTS=1) -> (DTR=1, RTS=0) -> (DTR=0, RTS=0)
 */
async function performTinyUsbLineStateReset(port) {
  const tag = portTag(port);
  await ensureClosed(port);

  const discPromise = waitForSerialEvent("disconnect", 4000, (p) => p === port);
  const connPromise = waitForSerialEvent("connect", 6000, () => true);

  log(`开始 TinyUSB 4 步 DTR/RTS 序列 -> ${tag} (零数据字节写入)`, {
    type: "touch_linestate_start",
    port: tag,
  });
  const tStart = performance.now();
  try {
    await port.open({ baudRate: 115200 });
    // Ensure idle baseline first
    await port.setSignals({ dataTerminalReady: false, requestToSend: false });
    await sleep(60);
    // Step 1: (!dtr && rts) -> CDC_LINE_1
    await port.setSignals({ dataTerminalReady: false, requestToSend: true });
    await sleep(60);
    // Step 2: (dtr && rts) -> CDC_LINE_2
    await port.setSignals({ dataTerminalReady: true, requestToSend: true });
    await sleep(60);
    // Step 3: (dtr && !rts) -> CDC_LINE_3
    await port.setSignals({ dataTerminalReady: true, requestToSend: false });
    await sleep(60);
    // Step 4: (!dtr && !rts) -> usb_persist_restart(RESTART_BOOTLOADER)
    await port.setSignals({ dataTerminalReady: false, requestToSend: false });
    await sleep(100);
  } catch (err) {
    log(`4 步 DTR/RTS 期间异常: ${err.name}: ${err.message}`);
  } finally {
    try {
      await port.close();
    } catch (closeErr) {
      log(`close() 返回: ${closeErr.name}: ${closeErr.message}`);
    }
  }

  const disc = await discPromise;
  log(`disconnect 等待结果: ok=${disc.ok}, elapsed=${disc.elapsedMs}ms`);
  const conn = await connPromise;
  const totalMs = Number((performance.now() - tStart).toFixed(1));
  if (conn.ok) {
    log(`自动收到 connect 事件: ${portTag(conn.port)} (sameObj=${conn.port === port}, elapsed=${conn.elapsedMs}ms)`);
    if (conn.port !== port) state.romPort = conn.port;
  } else {
    log(`6000ms 内未收到自动 connect 事件（若已断开重枚举，请点击“选择 ROM 端口”确认是否为未授权新设备）。`);
  }
  await refreshPorts("getPorts_after_linestate");
  return { disc, conn, totalMs };
}

/**
 * Control baseline: standard esptool-js UsbJtagSerialReset sequence (zero data bytes written).
 */
async function performJtagResetBaseline(port) {
  const tag = portTag(port);
  await ensureClosed(port);
  const discPromise = waitForSerialEvent("disconnect", 2500, (p) => p === port);
  log(`对照测试：标准 UsbJtagSerialReset 序列 -> ${tag} (零数据字节写入)`);
  try {
    await port.open({ baudRate: 115200 });
    await port.setSignals({ requestToSend: false, dataTerminalReady: false });
    await sleep(100);
    await port.setSignals({ dataTerminalReady: true, requestToSend: false });
    await sleep(100);
    await port.setSignals({ requestToSend: true, dataTerminalReady: true });
    await port.setSignals({ dataTerminalReady: false, requestToSend: true });
    await sleep(100);
    await port.setSignals({ requestToSend: false, dataTerminalReady: false });
    await sleep(100);
  } catch (err) {
    log(`UsbJtagSerialReset 异常: ${err.name}: ${err.message}`);
  } finally {
    try {
      await port.close();
    } catch (_) {}
  }
  const disc = await discPromise;
  log(`对照结果：disconnect ok=${disc.ok} (${disc.elapsedMs}ms)`);
  await refreshPorts("getPorts_after_jtag_baseline");
}

function parseAppDesc(bytes) {
  if (!bytes || bytes.length < 288) return null;
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const imageMagic = bytes[0];
  const chipId = view.getUint16(12, true);
  const descMagic = view.getUint32(32, true);
  const readStr = (off, maxLen) => {
    let end = off;
    while (end < off + maxLen && end < bytes.length && bytes[end] !== 0) end++;
    return new TextDecoder().decode(bytes.subarray(off, end));
  };
  return {
    imageMagic: `0x${imageMagic.toString(16)}`,
    chipId,
    appDescMagic: `0x${descMagic.toString(16)}`,
    validAppDesc: descMagic === 0xabcd5432,
    version: readStr(48, 32),
    projectName: readStr(80, 32),
    time: readStr(112, 16),
    date: readStr(128, 16),
    idfVer: readStr(144, 32),
  };
}

/**
 * ESP32-S3 disable_watchdogs() ported from Espressif esptool v5.3.1 (targets/esp32s3.py:310-326).
 */
async function disableS3Watchdogs(loader) {
  const bufNo = (await loader.readReg(S3_REG.UARTDEV_BUF_NO)) & 0xff;
  if (bufNo === 3) {
    await loader.writeReg(S3_REG.RTC_CNTL_WDTWPROTECT_REG, S3_REG.RTC_CNTL_WDT_WKEY);
    await loader.writeReg(S3_REG.RTC_CNTL_WDTCONFIG0_REG, 0);
    await loader.writeReg(S3_REG.RTC_CNTL_WDTWPROTECT_REG, 0);

    await loader.writeReg(S3_REG.RTC_CNTL_SWD_WPROTECT_REG, S3_REG.RTC_CNTL_SWD_WKEY);
    const swdConf = await loader.readReg(S3_REG.RTC_CNTL_SWD_CONF_REG);
    await loader.writeReg(
      S3_REG.RTC_CNTL_SWD_CONF_REG,
      (swdConf | S3_REG.RTC_CNTL_SWD_AUTO_FEED_EN) >>> 0
    );
    await loader.writeReg(S3_REG.RTC_CNTL_SWD_WPROTECT_REG, 0);
    log("已执行 ESP32-S3 disableWatchdogs()（RTC WDT 关闭 + SWD 自动喂狗，UARTDEV_BUF_NO=3）。");
    return true;
  }
  log(`UARTDEV_BUF_NO=${bufNo}（非 USB-Serial/JTAG=3），跳过 USJ 看门狗禁用。`);
  return false;
}

/**
 * Read-only ROM + stub inspection on the selected ROM port.
 */
async function inspectRomPort(port) {
  await releaseRomSession();
  await ensureClosed(port);

  const keep115200 = els.chkKeep115200.checked;
  const doDisableWdt = els.chkDisableWdt.checked;
  const baudrate = keep115200 ? 115200 : 460800;
  const tStart = performance.now();

  log(`加载本地 vendor/esptool-js/bundle.js 并对 ${portTag(port)} 执行 no_reset 只读体检 (baud=${baudrate})…`);
  const { Transport, ESPLoader } = await import("../vendor/esptool-js/bundle.js");
  const transport = new Transport(port, false);
  const terminal = {
    clean: () => {},
    writeLine: (l) => log(`  [esptool-js] ${l}`),
    write: (s) => {
      if (s && s.trim()) log(`  [esptool-js] ${s.trim()}`);
    },
  };
  const loader = new ESPLoader({
    transport,
    baudrate,
    romBaudrate: 115200,
    terminal,
  });
  state.activeTransport = transport;
  state.activeLoader = loader;

  await loader.detectChip("no_reset");
  const chipName = loader.chip ? loader.chip.CHIP_NAME : "unknown";
  const mac = await loader.chip.readMac(loader);
  const desc = await loader.chip.getChipDescription(loader);
  const features = await loader.chip.getChipFeatures(loader);
  const sec = typeof loader.getSecurityInfo === "function" ? await loader.getSecurityInfo() : null;

  const uartBufNo = (await loader.readReg(S3_REG.UARTDEV_BUF_NO)) & 0xff;
  const gpioStrap = (await loader.readReg(S3_REG.GPIO_STRAP_REG)) >>> 0;
  const rtcOpt1 = (await loader.readReg(S3_REG.RTC_CNTL_OPTION1_REG)) >>> 0;

  let wdtDisabled = false;
  if (doDisableWdt && chipName === "ESP32-S3" && !loader.secureDownloadMode) {
    wdtDisabled = await disableS3Watchdogs(loader);
  }

  await loader.runStub();
  if (!keep115200 && loader.romBaudrate !== loader.baudrate) {
    await loader.changeBaud();
  }

  const flashId = await loader.readFlashId();
  const flashSize = await loader.detectFlashSize();

  const partBytes = await loader.readFlash(PARTITION_OFFSET, PARTITION_SIZE, null);
  const partSha = await sha256Hex(partBytes);
  const partCheck = await validatePartitionTable(partBytes);

  const appHdrBytes = await loader.readFlash(APP_OFFSET, 288, null);
  const appDesc = parseAppDesc(appHdrBytes);

  const elapsedMs = Number((performance.now() - tStart).toFixed(1));
  const record = {
    port: portTag(port),
    elapsedMs,
    baudrate,
    chipName,
    desc,
    mac,
    features,
    secureDownloadMode: Boolean(loader.secureDownloadMode),
    securityInfo: sec,
    uartBufNo,
    uartBufMode: uartBufNo === 3 ? "USB-Serial/JTAG" : uartBufNo === 4 ? "USB-OTG" : `UART(${uartBufNo})`,
    gpioStrapHex: `0x${gpioStrap.toString(16)}`,
    gpio0SpiBootBit: Boolean(gpioStrap & (1 << 3)),
    rtcOption1Hex: `0x${rtcOpt1.toString(16)}`,
    forceDownloadBootSet: Boolean(rtcOpt1 & 1),
    wdtDisabled,
    flashIdHex: `0x${flashId.toString(16)}`,
    flashSize,
    partitionSha256: partSha,
    partitionMatchesMono: partCheck.ok,
    partitionEntries: partCheck.entries || [],
    appDesc,
  };

  state.report.inspections.push(record);
  els.valChip.textContent = `${mac} | ${desc} | ${record.uartBufMode} | Flash ${flashSize} (0x${flashId.toString(16)}) | FORCE_DL=${record.forceDownloadBootSet}`;
  els.valPart.textContent = `${partCheck.ok ? "匹配黑白屏" : "与黑白屏不同"} | SHA-256 ${partSha.slice(0, 16)}… | ${record.partitionEntries.map((e) => `${e.label}@0x${e.offset.toString(16)}`).join(", ")}`;
  els.valApp.textContent = appDesc && appDesc.validAppDesc
    ? `ver=${appDesc.version}, proj=${appDesc.projectName}, ${appDesc.date} ${appDesc.time}, idf=${appDesc.idfVer}`
    : JSON.stringify(appDesc);

  log(`只读体检完成 (${elapsedMs}ms): MAC=${mac}, mode=${record.uartBufMode}, FORCE_DOWNLOAD_BOOT=${record.forceDownloadBootSet}, Flash=${flashSize}, PartSHA=${partSha}`, {
    type: "rom_inspect_ok",
    mac,
    uartBufNo,
    forceDownloadBootSet: record.forceDownloadBootSet,
    flashSize,
    partSha,
    elapsedMs,
  });
  return record;
}

/**
 * Exit ROM reliably with optional RTC_CNTL_OPTION1_REG clear and reconnect wait.
 */
async function exitRomAndWaitReconnect(mode = "hard") {
  const loader = state.activeLoader;
  const transport = state.activeTransport;
  if (!loader || !transport) throw new Error("当前没有活动的 ROM 会话。");

  const clearForce = els.chkClearForceDl.checked;
  const appPort = state.appPort;
  const tStart = performance.now();

  const reconnPromise = waitForSerialEvent("connect", 8000, (p) => (appPort ? p === appPort : true));

  if (clearForce) {
    try {
      await loader.writeReg(
        S3_REG.RTC_CNTL_OPTION1_REG,
        0,
        S3_REG.RTC_CNTL_FORCE_DOWNLOAD_BOOT_MASK
      );
      log("已清除 RTC_CNTL_OPTION1_REG bit 0 (FORCE_DOWNLOAD_BOOT = 0)。");
    } catch (err) {
      log(`清除 RTC_CNTL_OPTION1_REG 异常: ${err.message || err}`);
    }
  } else {
    log("对照模式：未清除 RTC_CNTL_OPTION1_REG bit 0。");
  }

  if (mode === "wdt") {
    log("执行 ESP32-S3 RTC WDT 复位 (watchdog_reset)…");
    try {
      await loader.writeReg(S3_REG.RTC_CNTL_WDTWPROTECT_REG, S3_REG.RTC_CNTL_WDT_WKEY);
      await loader.writeReg(S3_REG.RTC_CNTL_WDTCONFIG1_REG, 2000);
      // (1 << 31) | (5 << 28) | (1 << 8) | 2 = 0xD0000102
      await loader.writeReg(S3_REG.RTC_CNTL_WDTCONFIG0_REG, 0xd0000102);
      await loader.writeReg(S3_REG.RTC_CNTL_WDTWPROTECT_REG, 0);
      await sleep(300);
    } catch (err) {
      log(`RTC WDT 复位触发后预期断连: ${err.name}: ${err.message}`);
    }
  } else {
    log("执行 RTS Hard Reset（带瞬时 USB 断连容错）…");
    try {
      await transport.setDTR(false);
      await transport.setRTS(true);
      await sleep(120);
      await transport.setRTS(false);
    } catch (err) {
      log(`Hard Reset 期间捕获预期 USB 瞬断（非致命）: ${err.name}: ${err.message}`);
    }
  }

  await releaseRomSession();

  const reconn = await reconnPromise;
  const totalMs = Number((performance.now() - tStart).toFixed(1));
  if (reconn.ok) {
    log(`自动重连成功！收到 connect 事件: ${portTag(reconn.port)} (matchesAppPort=${reconn.port === appPort}, elapsed=${reconn.elapsedMs}ms, total=${totalMs}ms)`, {
      type: "exit_rom_reconnected",
      mode,
      clearForce,
      port: portTag(reconn.port),
      matchesAppPort: reconn.port === appPort,
      elapsedMs: reconn.elapsedMs,
    });
  } else {
    log(`8000ms 内未收到运行态端口自动重连事件（mode=${mode}, clearForce=${clearForce}）。请观察屏幕是否已正常启动回 CyberTerm。`, {
      type: "exit_rom_reconnect_timeout",
      mode,
      clearForce,
      totalMs,
    });
  }
  await refreshPorts("getPorts_after_exit");
  return { reconn, totalMs };
}

async function runStressCycles() {
  const count = Number(els.selCycles.value) || 1;
  const entryMode = els.selEntryMode.value;
  const exitMode = els.selExitMode.value;
  if (!state.appPort) {
    log("请先选择运行态端口。");
    return;
  }
  state.stopRequested = false;
  log(`=== 开始无写入循环测试: N=${count}, entry=${entryMode}, exit=${exitMode} ===`);
  let passed = 0;
  for (let i = 1; i <= count; i++) {
    if (state.stopRequested) {
      log(`用户中止循环于第 ${i} 轮。`);
      break;
    }
    const cStart = performance.now();
    const rec = { cycle: i, entryMode, exitMode, ok: false };
    try {
      log(`--- 循环 ${i}/${count} ---`);
      const touchRes = entryMode === "1200"
        ? await perform1200Touch(state.appPort)
        : await performTinyUsbLineStateReset(state.appPort);
      rec.enterMs = touchRes.totalMs;

      const romTarget = (touchRes.conn.ok && touchRes.conn.port) || state.romPort;
      if (!romTarget) {
        throw new Error("未获得已授权的 ROM 端口句柄（请先手动授权一次 ROM 端口后再运行自动循环）");
      }
      await sleep(250);
      const insp = await inspectRomPort(romTarget);
      rec.mac = insp.mac;
      rec.inspectMs = insp.elapsedMs;
      rec.partSha = insp.partitionSha256;

      const exitRes = await exitRomAndWaitReconnect(exitMode);
      rec.exitMs = exitRes.totalMs;
      rec.reconnected = exitRes.reconn.ok && exitRes.reconn.port === state.appPort;
      if (!rec.reconnected) {
        throw new Error("退出 ROM 后未能自动重连回原运行态端口");
      }
      rec.ok = true;
      passed += 1;
      // Give TinyUSB CDC a short settle window before the next cycle.
      await sleep(800);
    } catch (err) {
      rec.error = `${err.name || "Error"}: ${err.message || err}`;
      log(`循环 ${i} 失败: ${rec.error}`);
      await releaseRomSession();
      break;
    } finally {
      rec.totalMs = Number((performance.now() - cStart).toFixed(1));
      state.report.cycles.push(rec);
    }
  }
  log(`=== 无写入循环结束: 通过 ${passed}/${count} ===`, {
    type: "stress_summary",
    passed,
    total: count,
  });
}

async function withBusy(fn) {
  if (state.busy) return;
  state.busy = true;
  updateButtons();
  try {
    await fn();
  } catch (err) {
    log(`操作失败: ${err.name || "Error"}: ${err.message || err}`);
  } finally {
    state.busy = false;
    updateButtons();
  }
}

// --- Event Listeners ---

if (navigator.serial) {
  navigator.serial.addEventListener("connect", (ev) => {
    log(`[全局事件] serial connect -> ${portTag(ev.target)}`, {
      type: "global_serial_connect",
      port: portTag(ev.target),
    });
    refreshPorts("getPorts_on_connect");
  });
  navigator.serial.addEventListener("disconnect", (ev) => {
    log(`[全局事件] serial disconnect -> ${portTag(ev.target)}`, {
      type: "global_serial_disconnect",
      port: portTag(ev.target),
    });
    refreshPorts("getPorts_on_disconnect");
  });
}

els.chkAuthReset.addEventListener("change", updateButtons);

els.btnReqApp.addEventListener("click", () => withBusy(async () => {
  const port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_VID }] });
  state.appPort = port;
  log(`已选择运行态端口: ${portTag(port)}`, { type: "select_app_port", port: portTag(port) });
  await refreshPorts("getPorts_after_select_app");
}));

els.btnReqRom.addEventListener("click", () => withBusy(async () => {
  const port = await navigator.serial.requestPort({ filters: [{ usbVendorId: ESPRESSIF_VID }] });
  state.romPort = port;
  log(`已选择 ROM 端口: ${portTag(port)} (sameAsApp=${port === state.appPort})`, {
    type: "select_rom_port",
    port: portTag(port),
    sameAsApp: port === state.appPort,
  });
  await refreshPorts("getPorts_after_select_rom");
}));

els.btnListPorts.addEventListener("click", () => withBusy(() => refreshPorts("manual_getPorts")));

els.btnWebUsbReq.addEventListener("click", () => withBusy(async () => {
  const dev = await navigator.usb.requestDevice({ filters: [{ vendorId: ESPRESSIF_VID }] });
  state.webUsbDevice = dev;
  const ifaces = dev.configuration
    ? dev.configuration.interfaces.map((i) => ({
        num: i.interfaceNumber,
        alts: i.alternates.map((a) => ({
          cls: a.interfaceClass,
          sub: a.interfaceSubclass,
          proto: a.interfaceProtocol,
          name: a.interfaceName || "",
        })),
      }))
    : [];
  state.report.webUsb = {
    vid: `0x${dev.vendorId.toString(16)}`,
    pid: `0x${dev.productId.toString(16)}`,
    productName: dev.productName,
    manufacturerName: dev.manufacturerName,
    serialNumber: dev.serialNumber,
    interfaces: ifaces,
  };
  log(`WebUSB 设备信息: ${JSON.stringify(state.report.webUsb)}`, { type: "webusb_selected" });
}));

els.btnWebUsbClaim.addEventListener("click", () => withBusy(async () => {
  const dev = state.webUsbDevice;
  if (!dev) return;
  try {
    await dev.open();
    if (!dev.configuration) await dev.selectConfiguration(1);
    for (const iface of dev.configuration.interfaces) {
      try {
        await dev.claimInterface(iface.interfaceNumber);
        log(`WebUSB claimInterface(${iface.interfaceNumber}) 成功`);
        await dev.releaseInterface(iface.interfaceNumber);
      } catch (claimErr) {
        log(`WebUSB claimInterface(${iface.interfaceNumber}) 被拒绝: ${claimErr.name}: ${claimErr.message}`);
      }
    }
  } finally {
    try { await dev.close(); } catch (_) {}
  }
}));

els.btnTouch1200.addEventListener("click", () => withBusy(() => perform1200Touch(state.appPort)));
els.btnTouchLineState.addEventListener("click", () => withBusy(() => performTinyUsbLineStateReset(state.appPort)));
els.btnTouchJtag.addEventListener("click", () => withBusy(() => performJtagResetBaseline(state.appPort)));

els.btnRomInspect.addEventListener("click", () => withBusy(async () => {
  const target = state.romPort || state.appPort;
  await inspectRomPort(target);
}));

els.btnExitHard.addEventListener("click", () => withBusy(() => exitRomAndWaitReconnect("hard")));
els.btnExitWdt.addEventListener("click", () => withBusy(() => exitRomAndWaitReconnect("wdt")));
els.btnReleaseRom.addEventListener("click", () => withBusy(releaseRomSession));

els.btnRunCycles.addEventListener("click", () => withBusy(runStressCycles));
els.btnStopCycles.addEventListener("click", () => {
  state.stopRequested = true;
  log("已请求在当前轮结束后停止循环。");
});

els.btnCopyLog.addEventListener("click", async () => {
  await navigator.clipboard.writeText(state.logs.join("\n"));
  log("已复制文本日志到剪贴板。");
});

els.btnCopyJson.addEventListener("click", async () => {
  await navigator.clipboard.writeText(JSON.stringify(state.report, null, 2));
  log("已复制结构化 JSON 摘要到剪贴板。");
});

els.btnClearLog.addEventListener("click", () => {
  state.logs = [];
  els.logOut.textContent = "";
});

// Boot summary
els.envStatus.textContent = `Secure=${window.isSecureContext} | WebSerial=${Boolean(navigator.serial)} | WebUSB=${Boolean(navigator.usb)}`;
log(`诊断原型已就绪。UA=${navigator.userAgent}`);
refreshPorts("initial_getPorts");
updateButtons();
