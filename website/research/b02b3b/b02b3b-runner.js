/**
 * Phase B-02b-3b Independent Reset Path Verification Runner.
 *
 * Strictly enforces TWO MUTUALLY EXCLUSIVE modes selected via URL query (?mode=rts | ?mode=wdt):
 *   - mode=rts (B-02b-3b-1): USB-Serial/JTAG RTS HardReset ONLY
 *       * Runtime guard BLOCKS ALL RWDT/SWD/MWDT register writes.
 *       * Allows ONLY OPTION1[0] clear (0x6000812c, 0, mask=1) x 1.
 *       * Keeps COM7 OPEN and issues verified HardReset:
 *         setSignals({ dataTerminalReady: false, requestToSend: true }) -> 100ms ->
 *         setSignals({ dataTerminalReady: false, requestToSend: false })
 *       * Waits for Web Serial disconnect WHILE PORT IS OPEN (proving reset came from RTS, not close!).
 *   - mode=wdt (B-02b-3b-2): RTC WDT (RWDT) Reset ONLY
 *       * Runtime guard BLOCKS ALL setDTR / setRTS / setSignals calls.
 *       * Allows ONLY OPTION1[0] clear + verified ESP-IDF v5.4.1 RWDT chip-reset sequence
 *         (WDTWPROTECT=0x50d83aa1 -> WDTCONFIG1=2000 -> WDTCONFIG0=0xc0012114 -> WDTFEED=0x80000000 -> WDTWPROTECT=0).
 *       * Keeps COM7 OPEN and waits for Web Serial disconnect WHILE PORT IS OPEN (proving reset came from RWDT!).
 *
 * HARD SAFETY INVARIANTS (BOTH MODES):
 * - ZERO RAM stub upload, ZERO Flash erase/write, ZERO eFuse modification, ZERO auto-retry reset.
 * - Single monochrome board fail-closed check (44:b1:76:a3:2c:08).
 */

const EXPECTED_MONO_MAC = "44:b1:76:a3:2c:08";
const EXPECTED_CANONICAL_MAC = "44b176a32c08";
const ESP32S3_CHIP_ID = 9;
const ESPRESSIF_VID = 0x303a;

const REGS = Object.freeze({
  RTC_CNTL_OPTION1_REG: 0x6000812c,
  GPIO_STRAP_REG: 0x60004038,
  RTC_CNTL_WDTCONFIG0_REG: 0x60008098,
  RTC_CNTL_WDTCONFIG1_REG: 0x6000809c,
  RTC_CNTL_WDTFEED_REG: 0x600080ac,
  RTC_CNTL_WDTWPROTECT_REG: 0x600080b0,
  RTC_CNTL_SWD_CONF_REG: 0x600080b4,
  UARTDEV_BUF_NO: 0x3fcef14c,
});

// Verified against ESP-IDF v5.4.1 hal/esp32s3/include/hal/rwdt_ll.h & soc/esp32s3/register/soc/rtc_cntl_reg.h
const RWDT_WKEY = 0x50d83aa1;
const RWDT_STG0_HOLD_TICKS = 2000; // ~26-50 ms at ~150 kHz RTC_SLOW_CLK (allows WDTWPROTECT=0 ACK before reset)
// WDT_EN(31)=1 | STG0(30:28)=4(RWDT_LL_STG_SEL_RESET_RTC) | CPU_RST_LEN(18:16)=1 | SYS_RST_LEN(15:13)=1 | CHIP_RESET_EN(8)=1 | CHIP_RESET_WIDTH(7:0)=20(0x14)
const RWDT_CONFIG0_RESET_VAL = 0xc0012114;
const RWDT_FEED_BIT = 0x80000000;

const params = new URLSearchParams(window.location.search);
const MODE = params.get("mode") === "wdt" ? "wdt" : "rts";
const PHASE_ID = MODE === "rts" ? "B-02b-3b-1" : "B-02b-3b-2";
const MODE_TITLE = MODE === "rts" ? "B-02b-3b-1: USB-Serial/JTAG RTS HardReset" : "B-02b-3b-2: RTC WDT (RWDT) Reset";

const els = {
  modeBadge: document.getElementById("mode-badge"),
  modeBanner: document.getElementById("mode-banner"),
  envInfo: document.getElementById("env-info"),
  chkAuth: document.getElementById("chk-auth-mode"),
  btnStep1: document.getElementById("btn-step1"),
  btnStep2: document.getElementById("btn-step2"),
  btnStep3: document.getElementById("btn-step3"),
  btnStep4: document.getElementById("btn-step4"),
  btnCopyJson: document.getElementById("btn-copy-json"),
  statusLine: document.getElementById("status-line"),
  writeAuditTbody: document.getElementById("write-audit-tbody"),
  stagesTbody: document.getElementById("stages-tbody"),
  logOut: document.getElementById("log-out"),
};

const tOrigin = performance.now();
const portTags = new WeakMap();
let nextPortTag = 1;

function tagPort(p) {
  if (!p) return "null";
  if (!portTags.has(p)) {
    const info = p.getInfo ? p.getInfo() : {};
    const vid = info.usbVendorId != null ? `0x${info.usbVendorId.toString(16).padStart(4, "0")}` : "?";
    const pid = info.usbProductId != null ? `0x${info.usbProductId.toString(16).padStart(4, "0")}` : "?";
    portTags.set(p, `P${nextPortTag++}(${vid}:${pid})`);
  }
  return portTags.get(p);
}

function relMs() {
  return Number((performance.now() - tOrigin).toFixed(1));
}

function nowIso() {
  return new Date().toISOString();
}

function hex32(v) {
  return `0x${(v >>> 0).toString(16).padStart(8, "0")}`;
}

function sleep(ms) {
  return new Promise((r) => setTimeout(r, ms));
}

const state = {
  startedAt: nowIso(),
  busy: false,
  appPort: null,
  romPort: null,
  pnpInitialApp: null,
  pnpAfterTouchRom: null,
  pnpAfterResetApp: null,
  appDisconnectRelMs: null,
  romConnectAutoRelMs: null,
  romDisconnectAfterResetRelMs: null,
  appReconnectAutoRelMs: null,
  resetTriggeredRelMs: null,
  resetToDisconnectMs: null,
  resetToAppPnpMs: null,
  browserRequiredReauthForRom: null,
  identity: null,
  regsBeforeClear: null,
  regsAfterClear: null,
  writeAuditLog: [],
  serialEvents: [],
  stages: [],
  logs: [],
  commLogs: [],
  step1Done: false,
  step2Done: false,
  step3Done: false,
  step4Done: false,
  lastBundle: null,
};

function log(line, isComm = false) {
  const entry = `[+${String(relMs()).padStart(8, " ")} ms | ${nowIso()}] ${line}`;
  state.logs.push(entry);
  if (isComm) state.commLogs.push(entry);
  els.logOut.textContent = state.logs.join("\n");
  els.logOut.scrollTop = els.logOut.scrollHeight;
}

function setStatus(text, cls = "muted") {
  els.statusLine.textContent = text;
  els.statusLine.className = `status ${cls}`;
}

function recordStage(stageId, name, ok, durationMs, detail) {
  state.stages.push({
    stageId,
    name,
    ok: Boolean(ok),
    atRelMs: relMs(),
    durationMs: durationMs != null ? Number(durationMs.toFixed(1)) : null,
    detail,
  });
  renderStages();
}

function renderStages() {
  els.stagesTbody.textContent = "";
  if (!state.stages.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 6;
    td.className = "muted";
    td.textContent = "尚未开始";
    tr.appendChild(td);
    els.stagesTbody.appendChild(tr);
    return;
  }
  for (const s of state.stages) {
    const tr = document.createElement("tr");
    const cols = [
      s.stageId,
      s.name,
      s.ok ? "PASS" : "FAIL",
      `${s.atRelMs} ms`,
      s.durationMs != null ? `${s.durationMs} ms` : "—",
      s.detail,
    ];
    cols.forEach((txt, idx) => {
      const td = document.createElement("td");
      td.textContent = txt;
      if (idx === 2) td.className = s.ok ? "ok" : "err";
      tr.appendChild(td);
    });
    els.stagesTbody.appendChild(tr);
  }
}

function renderWriteAudit() {
  els.writeAuditTbody.textContent = "";
  if (!state.writeAuditLog.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 7;
    td.className = "muted";
    td.textContent = "尚无寄存器写入";
    tr.appendChild(td);
    els.writeAuditTbody.appendChild(tr);
    return;
  }
  for (const w of state.writeAuditLog) {
    const tr = document.createElement("tr");
    [w.index, w.registerName, w.addressHex, w.beforeHex, w.valueHex, w.maskHex, w.reason].forEach((txt) => {
      const td = document.createElement("td");
      td.textContent = String(txt);
      tr.appendChild(td);
    });
    els.writeAuditTbody.appendChild(tr);
  }
}

function updateControls() {
  const hasSerial = Boolean(window.isSecureContext && navigator.serial);
  const authOk = els.chkAuth.checked;
  els.btnStep1.disabled = !hasSerial || !authOk || state.busy || state.step2Done;
  els.btnStep2.disabled = !hasSerial || !authOk || !state.step1Done || state.busy || state.step2Done;
  els.btnStep3.disabled = !hasSerial || !state.step2Done || state.step3Done || state.busy;
  els.btnStep4.disabled = !hasSerial || !state.step3Done || state.step4Done || state.busy;
  els.btnCopyJson.disabled = !state.lastBundle;
}

els.chkAuth.addEventListener("change", updateControls);

async function fetchPnp() {
  const res = await fetch("/api/b02b3b-pnp", { cache: "no-store" });
  if (!res.ok) throw new Error(`HTTP ${res.status}: ${await res.text()}`);
  return await res.json();
}

function findSingleEspCom(pnp) {
  const coms = (pnp.espressifNodes || []).filter((n) => n.present && n.comPort);
  return coms;
}

// Global Web Serial event listeners
if (navigator.serial) {
  navigator.serial.addEventListener("disconnect", (ev) => {
    const p = ev.target;
    const t = relMs();
    const rec = {
      event: "disconnect",
      atRelMs: t,
      timestamp: nowIso(),
      portTag: tagPort(p),
      isAppPort: p === state.appPort,
      isRomPort: p === state.romPort,
    };
    state.serialEvents.push(rec);
    log(`[WebSerial EVENT] disconnect -> ${rec.portTag} (isApp=${rec.isAppPort}, isRom=${rec.isRomPort})`);
    if (p === state.appPort && state.appDisconnectRelMs === null) {
      state.appDisconnectRelMs = t;
    }
    if (p === state.romPort && state.resetTriggeredRelMs !== null && state.romDisconnectAfterResetRelMs === null) {
      state.romDisconnectAfterResetRelMs = t;
      state.resetToDisconnectMs = Number((t - state.resetTriggeredRelMs).toFixed(1));
      log(`[关键观测] ROM 端口在保持打开状态下收到硬件断开事件！耗时=${state.resetToDisconnectMs} ms`);
    }
  });

  navigator.serial.addEventListener("connect", (ev) => {
    const p = ev.target;
    const t = relMs();
    const rec = {
      event: "connect",
      atRelMs: t,
      timestamp: nowIso(),
      portTag: tagPort(p),
      isAppPort: p === state.appPort,
      isRomPort: p === state.romPort,
    };
    state.serialEvents.push(rec);
    log(`[WebSerial EVENT] connect -> ${rec.portTag} (isApp=${rec.isAppPort}, isRom=${rec.isRomPort})`);
    if (state.step2Done && !state.step3Done && p !== state.appPort) {
      state.romPort = p;
      state.romConnectAutoRelMs = t;
      state.browserRequiredReauthForRom = false;
      state.step3Done = true;
      recordStage("ST3", "ROM 端口自动获权（持久化权限）", true, 0, `自动捕获 ${tagPort(p)}，无需二次弹窗`);
      updateControls();
    } else if (state.resetTriggeredRelMs !== null && state.appReconnectAutoRelMs === null && p !== state.romPort) {
      state.appReconnectAutoRelMs = t;
      log(`[WebSerial EVENT] 复位后新端口自动触发 connect -> ${rec.portTag} (sameAsAppObj=${p === state.appPort}, 距复位 ${Number((t - state.resetTriggeredRelMs).toFixed(1))} ms)`);
    }
  });
}

// Step 1: Authorize running COM11 + read-only PnP check
els.btnStep1.addEventListener("click", async () => {
  if (state.busy) return;
  state.busy = true;
  updateControls();
  const t0 = performance.now();
  try {
    setStatus("请在浏览器弹窗中选择正在运行的黑白屏串口（COM11）…", "muted");
    const port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: ESPRESSIF_VID }],
    });
    log(`用户已选择运行态端口 ${tagPort(port)}（尚未打开）。正在执行只读 Windows PnP 单板核验…`);
    const pnp = await fetchPnp();
    const coms = findSingleEspCom(pnp);
    if (coms.length !== 1) {
      throw new Error(`期望仅 1 个在位乐鑫 COM 口，实际检测到 ${coms.length} 个（${coms.map((c) => c.comPort).join(", ") || "无"}）。`);
    }
    const node = coms[0];
    if (node.canonicalMac !== EXPECTED_CANONICAL_MAC || node.observedUsbMode !== "tinyusb_cdc") {
      throw new Error(`目标状态不符：期望黑白屏 TinyUSB CDC，实测 com=${node.comPort}, mac=${node.canonicalMac}, mode=${node.observedUsbMode}`);
    }
    state.appPort = port;
    state.pnpInitialApp = pnp;
    state.step1Done = true;
    recordStage(
      "ST1",
      "授权运行态串口并核验单板身份",
      true,
      performance.now() - t0,
      `${node.comPort} (${node.usbSerialNumber}, ${node.observedUsbMode}, ${node.containerId}, ${node.locationInfo})`
    );
    setStatus(`已核验运行态 ${node.comPort}。点击“步骤 2”执行 1200 bps touch 进入 ROM。`, "ok");
  } catch (err) {
    recordStage("ST1", "授权运行态串口并核验单板身份", false, performance.now() - t0, err.message);
    setStatus(`步骤 1 失败: ${err.message}`, "err");
  } finally {
    state.busy = false;
    updateControls();
  }
});

// Step 2: 1200 bps touch -> enter ROM -> observe re-enumeration
els.btnStep2.addEventListener("click", async () => {
  if (state.busy || !state.appPort) return;
  state.busy = true;
  updateControls();
  const t0 = performance.now();
  let openErr = null;
  try {
    setStatus("正在执行 1200 bps touch 进入 ROM（零数据字节、零 DTR/RTS）…", "muted");
    log(`开始 1200 bps touch -> ${tagPort(state.appPort)}`);
    try {
      await state.appPort.open({ baudRate: 1200 });
      await sleep(120);
    } catch (err) {
      openErr = `${err.name}: ${err.message}`;
      log(`open(1200) 返回异常（Windows 瞬断常见）: ${openErr}`);
    } finally {
      try {
        await state.appPort.close();
      } catch (e) {
        log(`close(1200) 返回: ${e.name}: ${e.message}`);
      }
    }

    // Wait up to 1.5s for disconnect and ~2.5s for Windows PnP enumeration
    await sleep(2200);
    const ports = await navigator.serial.getPorts();
    const otherPort = ports.find((p) => p !== state.appPort);
    const pnpRom = await fetchPnp();
    const romComs = findSingleEspCom(pnpRom);
    const romNode = romComs.find((n) => n.canonicalMac === EXPECTED_CANONICAL_MAC && n.observedUsbMode === "usb_serial_jtag");
    if (!romNode) {
      throw new Error(`未观测到黑白屏 ROM 态重枚举（当前在位 COM: ${romComs.map((c) => `${c.comPort}/${c.observedUsbMode}`).join(", ") || "无"}）。`);
    }
    state.pnpAfterTouchRom = pnpRom;
    state.step2Done = true;

    const triggerOk = state.appDisconnectRelMs !== null && Boolean(romNode);
    recordStage(
      "ST2",
      "1200 bps touch 进入 ROM 与重枚举观测",
      triggerOk,
      performance.now() - t0,
      `open1200=${openErr || "ok"} | disconnect=${state.appDisconnectRelMs != null ? "observed" : "missing"} | ROM=${romNode.comPort} (${romNode.usbSerialNumber}, ${romNode.containerId})`
    );

    if (otherPort && !state.romPort) {
      state.romPort = otherPort;
      state.browserRequiredReauthForRom = false;
      state.step3Done = true;
      recordStage("ST3", "ROM 端口自动获权（getPorts）", true, 0, `getPorts() 自动返回 ${tagPort(otherPort)}，无需二次弹窗`);
      setStatus(`已进入 ROM (${romNode.comPort}) 且浏览器自动获权！直接点击“步骤 4”执行 ${PHASE_ID}。`, "ok");
    } else if (state.step3Done) {
      setStatus(`已进入 ROM (${romNode.comPort}) 且浏览器自动获权！直接点击“步骤 4”执行 ${PHASE_ID}。`, "ok");
    } else {
      state.browserRequiredReauthForRom = true;
      setStatus(`设备已进入 ROM (${romNode.comPort})，浏览器要求重新授权。请点击“步骤 3”选择 COM7。`, "warn");
    }
  } catch (err) {
    recordStage("ST2", "1200 bps touch 进入 ROM 与重枚举观测", false, performance.now() - t0, err.message);
    setStatus(`步骤 2 失败: ${err.message}`, "err");
  } finally {
    state.busy = false;
    updateControls();
  }
});

// Step 3: Manual re-auth for ROM COM7 (if browser didn't auto-grant)
els.btnStep3.addEventListener("click", async () => {
  if (state.busy || !state.step2Done) return;
  state.busy = true;
  updateControls();
  const t0 = performance.now();
  try {
    setStatus("请在浏览器弹窗中选择 ROM 态串口（COM7）…", "muted");
    const port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: ESPRESSIF_VID }],
    });
    state.romPort = port;
    state.browserRequiredReauthForRom = true;
    state.step3Done = true;
    recordStage(
      "ST3",
      "人工重新授权 ROM 串口",
      true,
      performance.now() - t0,
      `已授权 ${tagPort(port)} (sameAsAppPort=${port === state.appPort})`
    );
    setStatus(`已授权 ROM 串口 ${tagPort(port)}。点击“步骤 4”执行 ${MODE_TITLE}。`, "ok");
  } catch (err) {
    recordStage("ST3", "人工重新授权 ROM 串口", false, performance.now() - t0, err.message);
    setStatus(`步骤 3 取消或失败: ${err.message}`, "err");
  } finally {
    state.busy = false;
    updateControls();
  }
});

async function readSnapshot(loader) {
  const opt1 = (await loader.readReg(REGS.RTC_CNTL_OPTION1_REG)) >>> 0;
  const strap = (await loader.readReg(REGS.GPIO_STRAP_REG)) >>> 0;
  const wdt0 = (await loader.readReg(REGS.RTC_CNTL_WDTCONFIG0_REG)) >>> 0;
  const wdt1 = (await loader.readReg(REGS.RTC_CNTL_WDTCONFIG1_REG)) >>> 0;
  const swd = (await loader.readReg(REGS.RTC_CNTL_SWD_CONF_REG)) >>> 0;
  const bufNoRaw = (await loader.readReg(REGS.UARTDEV_BUF_NO)) >>> 0;
  return {
    option1: { address: "0x6000812c", rawUint32: opt1, rawHex: hex32(opt1), forceDownloadBootBit0: Boolean(opt1 & 1) },
    gpioStrap: { address: "0x60004038", rawUint32: strap, rawHex: hex32(strap), gpio0SpiBootBit3: Boolean(strap & (1 << 3)) },
    wdtConfig0: { address: "0x60008098", rawUint32: wdt0, rawHex: hex32(wdt0), wdtEnBit31: Boolean(wdt0 & 0x80000000) },
    wdtConfig1: { address: "0x6000809c", rawUint32: wdt1, rawHex: hex32(wdt1) },
    swdConf: { address: "0x600080b4", rawUint32: swd, rawHex: hex32(swd), autoFeedBit31: Boolean(swd & 0x80000000) },
    uartdevBufNo: { address: "0x3fcef14c", rawUint32: bufNoRaw, rawHex: `0x${bufNoRaw.toString(16)}`, lowByte: bufNoRaw & 0xff },
  };
}

// Step 4: Single-session ROM SYNC -> MAC -> Read -> Clear OPTION1[0] -> Readback -> KEEP PORT OPEN -> Single Reset -> Observe Recovery
els.btnStep4.addEventListener("click", async () => {
  if (state.busy || !state.romPort || state.step4Done) return;
  state.busy = true;
  updateControls();

  const targetRomPort = state.romPort;
  let transport = null;
  let loader = null;
  let fatalError = null;
  let resetIssuedOk = false;
  let resetMethodDetail = "";

  const terminal = {
    clean: () => {},
    writeLine: (line) => log(`[esptool-js] ${line}`, true),
    write: (text) => {
      if (text && text.trim()) log(`[esptool-js] ${text.trim()}`, true);
    },
  };

  try {
    const { Transport, ESPLoader } = await import("../../vendor/esptool-js/bundle.js");
    transport = new Transport(targetRomPort, true);

    const blockForbidden = (name) => () => {
      throw new Error(`SAFETY_VIOLATION_BLOCKED: ${PHASE_ID} forbids calling ${name}()`);
    };

    // Enforce strict mode isolation on signal controls!
    if (MODE === "wdt") {
      transport.setDTR = blockForbidden("transport.setDTR");
      transport.setRTS = blockForbidden("transport.setRTS");
      transport.setSignals = blockForbidden("transport.setSignals");
    }

    loader = new ESPLoader({
      transport,
      baudrate: 115200,
      romBaudrate: 115200,
      terminal,
    });
    loader.runStub = blockForbidden("loader.runStub");
    loader.writeFlash = blockForbidden("loader.writeFlash");
    loader.eraseFlash = blockForbidden("loader.eraseFlash");
    loader.hardReset = blockForbidden("loader.hardReset");
    loader.after = blockForbidden("loader.after");

    // Audited, allowlisted writeReg wrapper
    const origWriteReg = loader.writeReg.bind(loader);
    const allowedAddrs =
      MODE === "rts"
        ? new Set([REGS.RTC_CNTL_OPTION1_REG])
        : new Set([
            REGS.RTC_CNTL_OPTION1_REG,
            REGS.RTC_CNTL_WDTWPROTECT_REG,
            REGS.RTC_CNTL_WDTCONFIG1_REG,
            REGS.RTC_CNTL_WDTCONFIG0_REG,
            REGS.RTC_CNTL_WDTFEED_REG,
          ]);

    async function auditedWriteReg(regName, addr, value, mask, beforeHex, reason) {
      if (!allowedAddrs.has(addr >>> 0)) {
        throw new Error(`SAFETY_VIOLATION_BLOCKED: ${PHASE_ID} does not allow writing ${regName} (${hex32(addr)})`);
      }
      const entry = {
        index: state.writeAuditLog.length + 1,
        registerName: regName,
        addressHex: hex32(addr),
        beforeHex,
        valueHex: hex32(value),
        maskHex: hex32(mask),
        reason,
        atRelMs: relMs(),
      };
      state.writeAuditLog.push(entry);
      renderWriteAudit();
      log(`[WRITE #${entry.index}] ${regName} (${entry.addressHex}) before=${beforeHex} write=${entry.valueHex} mask=${entry.maskHex} — ${reason}`);
      return await origWriteReg(addr, value, mask, 0, 0);
    }

    // Block any raw un-audited loader.writeReg call
    loader.writeReg = blockForbidden("un-audited loader.writeReg");

    // ST4a: ROM SYNC (no_reset) + Base MAC verification
    let t0 = performance.now();
    setStatus("正在执行 ROM SYNC 与 Base MAC 核验（固定 115200，no_reset，零 Stub）…", "muted");
    await loader.openAndSync("no_reset", 7);
    const chipObj = await loader.identifyChip();
    loader.applyDetectedChip(chipObj);
    const chipId = await loader.getChipId();
    const baseMac = String(await loader.chip.readMac(loader)).toLowerCase();
    if (chipId !== ESP32S3_CHIP_ID || baseMac !== EXPECTED_MONO_MAC) {
      throw new Error(`身份核验失败：chipId=${chipId}, mac=${baseMac}，预期 9 / ${EXPECTED_MONO_MAC}`);
    }
    state.identity = { chipId, chipName: loader.chip.CHIP_NAME, baseMac };
    recordStage("ST4a", "ROM SYNC 与 Base MAC 核验", true, performance.now() - t0, `Chip ID=${chipId} (${loader.chip.CHIP_NAME}), MAC=${baseMac}`);

    // ST4b: Read pre-clear registers
    t0 = performance.now();
    state.regsBeforeClear = await readSnapshot(loader);
    recordStage(
      "ST4b",
      "读取清除前寄存器快照",
      true,
      performance.now() - t0,
      `OPTION1=${state.regsBeforeClear.option1.rawHex} | STRAP=${state.regsBeforeClear.gpioStrap.rawHex} | WDT0=${state.regsBeforeClear.wdtConfig0.rawHex} | SWD=${state.regsBeforeClear.swdConf.rawHex} | BUF_NO=${state.regsBeforeClear.uartdevBufNo.rawHex}`
    );

    // ST4c: Clear OPTION1[0] ONLY & immediate readback verification
    t0 = performance.now();
    await auditedWriteReg(
      "RTC_CNTL_OPTION1_REG",
      REGS.RTC_CNTL_OPTION1_REG,
      0x00000000,
      0x00000001,
      state.regsBeforeClear.option1.rawHex,
      "清除 FORCE_DOWNLOAD_BOOT (bit 0) 以便退出 ROM"
    );
    state.regsAfterClear = await readSnapshot(loader);
    const optClearedOk =
      state.regsAfterClear.option1.rawUint32 === 0 && state.regsAfterClear.gpioStrap.gpio0SpiBootBit3 === true;
    recordStage(
      "ST4c",
      "清除 OPTION1[0] 并立即回读验证",
      optClearedOk,
      performance.now() - t0,
      `OPTION1=${state.regsAfterClear.option1.rawHex} (FORCE_DL=${state.regsAfterClear.option1.forceDownloadBootBit0}) | STRAP=${state.regsAfterClear.gpioStrap.rawHex} (bit3=${state.regsAfterClear.gpioStrap.gpio0SpiBootBit3 ? 1 : 0})`
    );
    if (!optClearedOk) {
      throw new Error(`OPTION1[0] 清除回读未达预期: OPTION1=${state.regsAfterClear.option1.rawHex}, STRAP=${state.regsAfterClear.gpioStrap.rawHex}`);
    }

    // ST4d: KEEP SERIAL PORT OPEN — execute ONLY the selected single reset path!
    t0 = performance.now();
    if (MODE === "rts") {
      setStatus("保持 COM7 打开，正在执行 B-02b-3b-1：USB-Serial/JTAG RTS HardReset…", "muted");
      log("[B-02b-3b-1] 保持 COM7 打开，执行已核验的 RTS HardReset: (DTR=false, RTS=true) -> 100 ms -> (DTR=false, RTS=false)");
      state.resetTriggeredRelMs = relMs();
      await targetRomPort.setSignals({ dataTerminalReady: false, requestToSend: true });
      await sleep(100);
      try {
        await targetRomPort.setSignals({ dataTerminalReady: false, requestToSend: false });
      } catch (sigErr) {
        log(`释放 RTS 时端口已断开（复位立即生效常见现象）: ${sigErr.name}: ${sigErr.message}`);
      }
      resetIssuedOk = true;
      resetMethodDetail = "RTS HardReset: setSignals(DTR=0,RTS=1) -> 100ms -> setSignals(DTR=0,RTS=0)（未提前关闭串口）";
      recordStage("ST4d", "执行 USB-Serial/JTAG RTS HardReset", true, performance.now() - t0, resetMethodDetail);
    } else {
      setStatus("保持 COM7 打开，正在执行 B-02b-3b-2：RTC WDT (RWDT) Reset…", "muted");
      log("[B-02b-3b-2] 保持 COM7 打开（禁用全部 setSignals），按 ESP-IDF v5.4.1 rwdt_ll.h 执行 RWDT 全片复位");
      await auditedWriteReg(
        "RTC_CNTL_WDTWPROTECT_REG",
        REGS.RTC_CNTL_WDTWPROTECT_REG,
        RWDT_WKEY,
        0xffffffff,
        "WO/0x00000000",
        "解锁 RWDT 寄存器写保护 (RWDT_LL_WDT_WKEY_VALUE)"
      );
      await auditedWriteReg(
        "RTC_CNTL_WDTCONFIG1_REG",
        REGS.RTC_CNTL_WDTCONFIG1_REG,
        RWDT_STG0_HOLD_TICKS,
        0xffffffff,
        state.regsAfterClear.wdtConfig1.rawHex,
        "设置 RWDT Stage 0 超时计数值 (2000 ticks ≈ 26-50 ms)"
      );
      state.resetTriggeredRelMs = relMs();
      await auditedWriteReg(
        "RTC_CNTL_WDTCONFIG0_REG",
        REGS.RTC_CNTL_WDTCONFIG0_REG,
        RWDT_CONFIG0_RESET_VAL,
        0xffffffff,
        state.regsAfterClear.wdtConfig0.rawHex,
        "启用 RWDT：WDT_EN=1 | STG0=4(RESET_RTC) | CPU/SYS_RST_LEN=1 | CHIP_RESET_EN=1 | CHIP_RESET_WIDTH=20"
      );
      try {
        await auditedWriteReg(
          "RTC_CNTL_WDTFEED_REG",
          REGS.RTC_CNTL_WDTFEED_REG,
          RWDT_FEED_BIT,
          0xffffffff,
          "WO/0x00000000",
          "喂狗清零 RWDT 计数器使超时窗口确定性启动"
        );
        await auditedWriteReg(
          "RTC_CNTL_WDTWPROTECT_REG",
          REGS.RTC_CNTL_WDTWPROTECT_REG,
          0x00000000,
          0xffffffff,
          hex32(RWDT_WKEY),
          "重新锁定 RWDT 寄存器写保护"
        );
      } catch (wdtTailErr) {
        log(`WDT 喂狗/加锁阶段端口已触发断开（复位提前生效属正常）: ${wdtTailErr.name}: ${wdtTailErr.message}`);
      }
      resetIssuedOk = true;
      resetMethodDetail = "RWDT Reset: WKEY=0x50d83aa1 -> WDTCONFIG1=2000 -> WDTCONFIG0=0xc0012114 -> FEED -> LOCK（未关闭串口、未动 DTR/RTS/SWD/MWDT）";
      recordStage("ST4d", "执行 RTC WDT (RWDT) Reset", true, performance.now() - t0, resetMethodDetail);
    }

    // ST4e: Wait for disconnect WHILE PORT IS STILL OPEN (proves reset did not come from port.close!)
    t0 = performance.now();
    setStatus("正在观测 ROM 端口断开（串口仍保持打开）与 TinyUSB CDC 重枚举…", "muted");
    const discDeadline = performance.now() + 3000;
    while (state.romDisconnectAfterResetRelMs === null && performance.now() < discDeadline) {
      await sleep(50);
    }

    const disconnectedWhileOpen = state.romDisconnectAfterResetRelMs !== null;
    log(`等待断开结束：disconnectedWhileOpen=${disconnectedWhileOpen}, resetToDisconnectMs=${state.resetToDisconnectMs}`);

    // Now safely release host reader/handle AFTER observing whether hardware disconnected while open
    try {
      await transport.disconnect();
    } catch (closeErr) {
      log(`断开后清理句柄返回（设备已掉线属正常）: ${closeErr.name}: ${closeErr.message}`);
    }

    // Poll Windows PnP (read-only) up to ~12s for TinyUSB CDC COM11 re-enumeration
    let appNode = null;
    const pnpStart = performance.now();
    for (let attempt = 1; attempt <= 3; attempt++) {
      if (attempt === 1) await sleep(1200);
      else await sleep(1500);
      const pnpCheck = await fetchPnp();
      const coms = findSingleEspCom(pnpCheck);
      const found = coms.find((n) => n.canonicalMac === EXPECTED_CANONICAL_MAC && n.observedUsbMode === "tinyusb_cdc");
      log(`PnP 恢复轮询 #${attempt}: ${coms.map((c) => `${c.comPort}(${c.usbSerialNumber},${c.observedUsbMode})`).join(", ") || "无"}`);
      if (found) {
        state.pnpAfterResetApp = pnpCheck;
        appNode = found;
        state.resetToAppPnpMs = Number((relMs() - state.resetTriggeredRelMs).toFixed(1));
        break;
      }
      state.pnpAfterResetApp = pnpCheck;
    }

    const recoveryOk = disconnectedWhileOpen && Boolean(appNode);
    recordStage(
      "ST4e",
      "观测 USB 断开与 TinyUSB CDC 恢复重枚举",
      recoveryOk,
      performance.now() - t0,
      `disconnectedWhileOpen=${disconnectedWhileOpen} (${state.resetToDisconnectMs ?? "超时"} ms) | appReconnectEvent=${state.appReconnectAutoRelMs != null ? `${Number((state.appReconnectAutoRelMs - state.resetTriggeredRelMs).toFixed(1))} ms` : "未自动触发"} | PnP恢复=${appNode ? `${appNode.comPort} (${appNode.usbSerialNumber}, ${appNode.observedUsbMode}, ${appNode.containerId}, ${appNode.locationInfo})` : "未恢复 TinyUSB CDC"} | pnpPollElapsed=${Number((performance.now() - pnpStart).toFixed(1))} ms`
    );

    state.step4Done = true;
  } catch (err) {
    fatalError = `${err?.name || "Error"}: ${err?.message || String(err)}`;
    log(`${PHASE_ID} 异常中止: ${fatalError}`);
    try {
      if (transport) await transport.disconnect();
    } catch (_) {}
  }

  const ua = navigator.userAgent;
  const browserBrand = ua.includes("Edg/") ? "Edge" : ua.includes("Chrome/") ? "Chrome" : "Other";
  const allTechnicalPassed =
    !fatalError &&
    resetIssuedOk &&
    state.romDisconnectAfterResetRelMs !== null &&
    Boolean(
      (state.pnpAfterResetApp?.espressifNodes || []).find(
        (n) => n.present && n.canonicalMac === EXPECTED_CANONICAL_MAC && n.observedUsbMode === "tinyusb_cdc"
      )
    );

  const bundle = {
    phase: PHASE_ID,
    mode: MODE,
    modeTitle: MODE_TITLE,
    startedAt: state.startedAt,
    completedAt: nowIso(),
    browser: {
      brand: browserBrand,
      userAgent: ua,
      isSecureContext: Boolean(window.isSecureContext),
      locationHref: window.location.href,
    },
    expectedTargetMac: EXPECTED_MONO_MAC,
    identity: state.identity,
    safetyAudit: {
      flashWritten: false,
      flashErased: false,
      efuseModified: false,
      partitionTableModified: false,
      ramStubUploaded: false,
      autoRetryResetExecuted: false,
      onlyAuthorizedResetPathExecuted: MODE,
      rtsSignalsBlocked: MODE === "wdt",
      wdtWritesBlocked: MODE === "rts",
    },
    timing: {
      appDisconnectRelMs: state.appDisconnectRelMs,
      romConnectAutoRelMs: state.romConnectAutoRelMs,
      resetTriggeredRelMs: state.resetTriggeredRelMs,
      romDisconnectAfterResetRelMs: state.romDisconnectAfterResetRelMs,
      resetToDisconnectMs: state.resetToDisconnectMs,
      appReconnectAutoRelMs: state.appReconnectAutoRelMs,
      resetToAppConnectEventMs:
        state.appReconnectAutoRelMs != null && state.resetTriggeredRelMs != null
          ? Number((state.appReconnectAutoRelMs - state.resetTriggeredRelMs).toFixed(1))
          : null,
      resetToAppPnpObservedMs: state.resetToAppPnpMs,
    },
    browserRequiredReauthForRom: state.browserRequiredReauthForRom,
    disconnectedWhilePortStillOpen: state.romDisconnectAfterResetRelMs !== null,
    allTechnicalPassed,
    fatalError,
    pnpInitialApp: state.pnpInitialApp,
    pnpAfterTouchRom: state.pnpAfterTouchRom,
    pnpAfterResetApp: state.pnpAfterResetApp,
    regsBeforeClear: state.regsBeforeClear,
    regsAfterClear: state.regsAfterClear,
    writeAuditLog: state.writeAuditLog,
    serialEvents: state.serialEvents,
    stages: state.stages,
    logs: state.logs,
    commLogs: state.commLogs,
  };
  state.lastBundle = bundle;

  try {
    const res = await fetch("/api/b02b3b-result", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(bundle),
    });
    if (!res.ok) throw new Error(`HTTP ${res.status}: ${await res.text()}`);
    const saved = await res.json();
    log(`[归档成功] runId=${saved.runId}, report=${saved.reportPath}`);
    setStatus(
      `${PHASE_ID} 已完成并自动归档：${saved.reportPath}（请目视确认黑白屏已正常显示 CyberTerm！）`,
      allTechnicalPassed ? "ok" : "err"
    );
  } catch (err) {
    log(`[归档失败] ${err.message}`);
    setStatus(`实验已结束，但自动归档失败：${err.message}`, "err");
  } finally {
    state.busy = false;
    updateControls();
  }
});

els.btnCopyJson.addEventListener("click", async () => {
  if (!state.lastBundle) return;
  await navigator.clipboard.writeText(JSON.stringify(state.lastBundle, null, 2));
  setStatus("已复制完整 JSON 到剪贴板。", "ok");
});

(function init() {
  els.modeBadge.textContent = MODE_TITLE;
  els.modeBanner.innerHTML =
    MODE === "rts"
      ? "<strong>当前独立模式：B-02b-3b-1（仅 USB-Serial/JTAG RTS HardReset）</strong> — 运行时硬拦截全部 WDT 寄存器写入；仅清 <code>OPTION1[0]</code> 并保持 <code>COM7</code> 打开直接发送 <code>setSignals(DTR=0,RTS=1) → 100 ms → setSignals(DTR=0,RTS=0)</code>，在关口前观测硬件断线与 <code>COM11</code> 恢复。"
      : "<strong>当前独立模式：B-02b-3b-2（仅 RTC WDT / RWDT Reset）</strong> — 运行时硬拦截全部 <code>setDTR/setRTS/setSignals</code>；仅清 <code>OPTION1[0]</code> 并保持 <code>COM7</code> 打开按 ESP-IDF v5.4.1 <code>rwdt_ll.h</code> 写入 RWDT（<code>WKEY=0x50d83aa1</code>, <code>WDTCONFIG1=2000</code>, <code>WDTCONFIG0=0xc0012114</code>, <code>FEED</code>, <code>LOCK</code>），在关口前观测硬件断线与 <code>COM11</code> 恢复。";
  const ua = navigator.userAgent;
  const brand = ua.includes("Edg/") ? "Edge" : ua.includes("Chrome/") ? "Chrome" : "Other";
  els.envInfo.textContent = `浏览器：${brand} | 安全上下文：${window.isSecureContext} | Web Serial：${Boolean(navigator.serial)} | 模式：${PHASE_ID}`;
  log(`${MODE_TITLE} 页面已就绪（尚未打开任何串口）。`);
  updateControls();
})();
