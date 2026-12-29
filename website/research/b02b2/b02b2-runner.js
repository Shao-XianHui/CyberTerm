/**
 * Phase B-02b-2 Strictly Read-Only ROM State Comparison Runner.
 *
 * Compares 1200 bps auto-entered ROM state (COM7) against Phase B-02a manual BOOT+RESET baseline.
 *
 * HARD SAFETY INVARIANTS (static + runtime monkey-patch guards):
 * - ZERO RAM stub upload (loader.runStub blocked).
 * - ZERO register writes (loader.writeReg blocked).
 * - ZERO watchdog modification & ZERO clearing of RTC_CNTL_OPTION1_REG[0] (FORCE_DOWNLOAD_BOOT).
 * - ZERO DTR/RTS/hard_reset/watchdog_reset (transport.setDTR/setRTS/setSignals blocked).
 * - ZERO Flash erase/write/readFlash (pure ROM READ_REG & GET_SECURITY_INFO only).
 * - Cleanly closes COM7 without exiting ROM; preserves device state.
 */

const EXPECTED_MONO_MAC = "44:b1:76:a3:2c:08";
const EXPECTED_CANONICAL_MAC = "44b176a32c08";
const ESP32S3_CHIP_ID = 9;
const ESPRESSIF_VID = 0x303a;

// Verified against ESP-IDF v5.4.1 headers & Phase B-02a real hardware
const RO_REGS = Object.freeze({
  GPIO_STRAP_REG: 0x60004038,
  RTC_CNTL_OPTION1_REG: 0x6000812c,
  RTC_CNTL_WDTCONFIG0_REG: 0x60008098,
  RTC_CNTL_SWD_CONF_REG: 0x600080b4,
  UARTDEV_BUF_NO: 0x3fcef14c,
});

const els = {
  envInfo: document.getElementById("env-info"),
  btnSelectRom: document.getElementById("btn-select-rom"),
  btnRun: document.getElementById("btn-run-b02b2"),
  btnCopyJson: document.getElementById("btn-copy-json"),
  statusLine: document.getElementById("status-line"),
  compareTbody: document.getElementById("compare-tbody"),
  stepsTbody: document.getElementById("steps-tbody"),
  logOut: document.getElementById("log-out"),
};

const state = {
  baseline: null,
  port: null,
  portInfo: null,
  pnpBefore: null,
  pnpAfter: null,
  running: false,
  usbDisconnectedDuringRun: false,
  steps: [],
  comparison: [],
  logs: [],
  commLogs: [],
  lastBundle: null,
};

function nowIso() {
  return new Date().toISOString();
}

function log(line, isComm = false) {
  const entry = `[${nowIso()}] ${line}`;
  state.logs.push(entry);
  if (isComm) state.commLogs.push(entry);
  els.logOut.textContent = state.logs.join("\n");
  els.logOut.scrollTop = els.logOut.scrollHeight;
}

function setStatus(text, cls = "muted") {
  els.statusLine.textContent = text;
  els.statusLine.className = `status ${cls}`;
}

function updateControls() {
  const hasSerial = Boolean(window.isSecureContext && navigator.serial);
  els.btnSelectRom.disabled = !hasSerial || state.running;
  els.btnRun.disabled = !hasSerial || !state.port || !state.pnpBefore || state.running;
  els.btnCopyJson.disabled = !state.lastBundle;
}

function renderSteps() {
  els.stepsTbody.textContent = "";
  if (!state.steps.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 6;
    td.className = "muted";
    td.textContent = "尚未执行";
    tr.appendChild(td);
    els.stepsTbody.appendChild(tr);
    return;
  }
  for (const s of state.steps) {
    const tr = document.createElement("tr");
    const cols = [
      `${s.stepId}: ${s.name}`,
      s.status === "PASS" ? "通过" : s.status === "RUNNING" ? "执行中…" : `失败 (${s.error || ""})`,
      s.durationMs != null ? `${s.durationMs} ms` : "—",
      s.requestSummary,
      s.responseSummary || "—",
      s.sideEffect,
    ];
    cols.forEach((txt, idx) => {
      const td = document.createElement("td");
      td.textContent = txt;
      if (idx === 1) td.className = s.status === "PASS" ? "ok" : s.status === "FAIL" ? "err" : "muted";
      tr.appendChild(td);
    });
    els.stepsTbody.appendChild(tr);
  }
}

function renderComparison() {
  els.compareTbody.textContent = "";
  if (!state.comparison.length) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 6;
    td.className = "muted";
    td.textContent = "等待执行步骤 2…";
    tr.appendChild(td);
    els.compareTbody.appendChild(tr);
    return;
  }
  for (const row of state.comparison) {
    const tr = document.createElement("tr");
    const cols = [row.item, row.source, row.b02aValue, row.b02b2Value, row.verdict, row.explanation];
    cols.forEach((txt, idx) => {
      const td = document.createElement("td");
      td.textContent = txt;
      if (idx === 4) {
        td.className =
          row.verdict === "完全一致" ? "ok" : row.verdict === "存在差异" ? "warn" : row.verdict === "部分一致" ? "warn" : "muted";
      }
      tr.appendChild(td);
    });
    els.compareTbody.appendChild(tr);
  }
}

async function fetchJson(url) {
  const res = await fetch(url, { cache: "no-store" });
  if (!res.ok) throw new Error(`HTTP ${res.status} (${url}): ${await res.text()}`);
  return await res.json();
}

async function runStep(stepId, name, requestSummary, sideEffect, fn) {
  const step = {
    stepId,
    name,
    requestSummary,
    responseSummary: "",
    responseData: null,
    durationMs: null,
    ok: false,
    status: "RUNNING",
    retried: false,
    usbDisconnected: false,
    usesRamStub: false,
    sideEffect,
    error: null,
  };
  state.steps.push(step);
  renderSteps();
  log(`>>> [${stepId}] ${name} — ${requestSummary}`);
  const t0 = performance.now();
  const discBefore = state.usbDisconnectedDuringRun;
  try {
    const out = await fn(step);
    step.durationMs = Number((performance.now() - t0).toFixed(1));
    step.ok = true;
    step.status = "PASS";
    step.usbDisconnected = state.usbDisconnectedDuringRun && !discBefore;
    step.responseData = out.data ?? null;
    step.responseSummary = out.summary ?? JSON.stringify(out.data);
    log(`<<< [${stepId}] PASS (${step.durationMs} ms): ${step.responseSummary}`);
    renderSteps();
    return out.data;
  } catch (err) {
    step.durationMs = Number((performance.now() - t0).toFixed(1));
    step.ok = false;
    step.status = "FAIL";
    step.usbDisconnected = state.usbDisconnectedDuringRun && !discBefore;
    step.error = `${err?.name || "Error"}: ${err?.message || String(err)}`;
    log(`!!! [${stepId}] FAIL (${step.durationMs} ms): ${step.error}`);
    renderSteps();
    throw err;
  }
}

function buildComparisonRows(baseline, current) {
  const b = baseline || {};
  const c = current || {};
  const rows = [];
  const add = (item, source, b02aValue, b02b2Value, verdict, explanation) => {
    rows.push({ item, source, b02aValue, b02b2Value, verdict, explanation });
  };

  // 1. Chip ID & Base MAC
  const idMatch = b.chipId === c.chipId && b.baseMac === c.baseMac;
  add(
    "芯片身份与 Base MAC",
    "GET_SECURITY_INFO + eFuse 0x60007044/48",
    `Chip ID=${b.chipId} (${b.chipName}), MAC=${b.baseMac}`,
    `Chip ID=${c.chipId} (${c.chipName}), MAC=${c.baseMac}`,
    idMatch ? "完全一致" : "存在差异",
    idMatch ? "确认同一块黑白屏 ESP32-S3-RLCD-4.2" : "设备身份不一致，需核查硬件"
  );

  // 2. Chip Revision & Features
  const revMatch = b.description === c.description && b.crystalMHz === c.crystalMHz;
  add(
    "Chip Revision 与特性",
    "eFuse Block1/2 只读",
    `${b.description} | XTAL ${b.crystalMHz} MHz`,
    `${c.description} | XTAL ${c.crystalMHz} MHz`,
    revMatch ? "完全一致" : "存在差异",
    "硅片版本、封装与晶振频率属于芯片固有只读属性"
  );

  // 3. GPIO_STRAP_REG
  const strapSameRaw = b.gpioStrap?.rawHex === c.gpioStrap?.rawHex;
  const strapSameBit3 = b.gpioStrap?.gpio0SpiBootBit3 === c.gpioStrap?.gpio0SpiBootBit3;
  add(
    "GPIO_STRAP_REG",
    "0x60004038",
    `${b.gpioStrap?.rawHex} (bit3 GPIO0=${b.gpioStrap?.gpio0SpiBootBit3 ? "1/SPI_BOOT" : "0/DOWNLOAD"})`,
    `${c.gpioStrap?.rawHex} (bit3 GPIO0=${c.gpioStrap?.gpio0SpiBootBit3 ? "1/SPI_BOOT" : "0/DOWNLOAD"})`,
    strapSameRaw ? "完全一致" : strapSameBit3 ? "部分一致" : "存在差异",
    strapSameRaw
      ? "与手动 BOOT 采样值一致"
      : "手动按 BOOT 复位时 GPIO0 被拉低 (bit3=0)；1200 bps 软件进 ROM 未按 BOOT，GPIO0 保持上拉 (bit3=1/SPI_BOOT)"
  );

  // 4. RTC_CNTL_OPTION1_REG
  const opt1Same = b.rtcCntlOption1?.rawHex === c.rtcCntlOption1?.rawHex;
  add(
    "RTC_CNTL_OPTION1_REG",
    "0x6000812c",
    `${b.rtcCntlOption1?.rawHex} (bit0 FORCE_DOWNLOAD_BOOT=${b.rtcCntlOption1?.forceDownloadBootBit0})`,
    `${c.rtcCntlOption1?.rawHex} (bit0 FORCE_DOWNLOAD_BOOT=${c.rtcCntlOption1?.forceDownloadBootBit0})`,
    opt1Same ? "完全一致" : "存在差异",
    c.rtcCntlOption1?.forceDownloadBootBit0
      ? "1200 bps 路径由 usb_persist_restart(RESTART_BOOTLOADER) 置位 bit0=1，导致即便 GPIO0=1 仍强制进入 ROM；退出 ROM 前须清除此位或冷断电"
      : "FORCE_DOWNLOAD_BOOT 为 0（与预期不同，需重点排查）"
  );

  // 5. RTC_CNTL_WDTCONFIG0_REG
  const wdtSameRaw = b.rtcCntlWdtConfig0?.rawHex === c.rtcCntlWdtConfig0?.rawHex;
  const wdtSameEn = b.rtcCntlWdtConfig0?.wdtEnBit31 === c.rtcCntlWdtConfig0?.wdtEnBit31;
  add(
    "WDTCONFIG0 (RTC_CNTL_WDTCONFIG0_REG)",
    "0x60008098",
    `${b.rtcCntlWdtConfig0?.rawHex} (bit31 WDT_EN=${b.rtcCntlWdtConfig0?.wdtEnBit31})`,
    `${c.rtcCntlWdtConfig0?.rawHex} (bit31 WDT_EN=${c.rtcCntlWdtConfig0?.wdtEnBit31})`,
    wdtSameRaw ? "完全一致" : wdtSameEn ? "部分一致" : "存在差异",
    wdtSameRaw
      ? "ROM 下载态下 RTC WDT 保持关闭，两种进入路径一致"
      : "RTC WDT 配置寄存器与手动 BOOT 存在差异，需结合位域进一步分析"
  );

  // 6. RTC_CNTL_SWD_CONF_REG (bonus read-only comparison from B-02a)
  const swdSameRaw = b.rtcCntlSwdConf?.rawHex === c.rtcCntlSwdConf?.rawHex;
  add(
    "RTC_CNTL_SWD_CONF_REG (附带只读对照)",
    "0x600080b4",
    `${b.rtcCntlSwdConf?.rawHex} (AUTO_FEED=${b.rtcCntlSwdConf?.autoFeedBit31}, DIS=${b.rtcCntlSwdConf?.disableBit30})`,
    `${c.rtcCntlSwdConf?.rawHex} (AUTO_FEED=${c.rtcCntlSwdConf?.autoFeedBit31}, DIS=${c.rtcCntlSwdConf?.disableBit30})`,
    swdSameRaw ? "完全一致" : "存在差异",
    "Super Watchdog 只读观测对照（零写入）"
  );

  // 7. UARTDEV_BUF_NO
  const bufSame = b.uartdevBufNo?.lowByte === c.uartdevBufNo?.lowByte;
  add(
    "UARTDEV_BUF_NO",
    "0x3fcef14c",
    `${b.uartdevBufNo?.rawHex} (lowByte=${b.uartdevBufNo?.lowByte}, ${b.uartdevBufNo?.lowByte === 4 ? "USB-Serial/JTAG(4)" : b.uartdevBufNo?.mode})`,
    `${c.uartdevBufNo?.rawHex} (lowByte=${c.uartdevBufNo?.lowByte}, ${c.uartdevBufNo?.mode})`,
    bufSame ? "完全一致" : "存在差异",
    bufSame
      ? "均通过 ESP32-S3 硬件 USB-Serial/JTAG 通道 (ESP_ROM_USB_SERIAL_DEVICE_NUM=4) 通信，再次印证 esptool-js UARTDEV_BUF_NO_USB=3 常量错误"
      : "ROM 通信通道与手动 BOOT 不同"
  );

  // 8. Security Info
  const secSame = b.securityInfo?.flags === c.securityInfo?.flags && b.securityInfo?.flashCryptCnt === c.securityInfo?.flashCryptCnt;
  add(
    "Security Info",
    "GET_SECURITY_INFO (0x14)",
    `flags=0x${(b.securityInfo?.flags ?? 0).toString(16)}, flashCryptCnt=${b.securityInfo?.flashCryptCnt}, SDM=${Boolean(b.securityInfo?.parsedFlags?.SECURE_DOWNLOAD_ENABLE)}`,
    `flags=0x${(c.securityInfo?.flags ?? 0).toString(16)}, flashCryptCnt=${c.securityInfo?.flashCryptCnt}, SDM=${Boolean(c.securityInfo?.parsedFlags?.SECURE_DOWNLOAD_ENABLE)}`,
    secSame ? "完全一致" : "存在差异",
    "安全下载标志位属于 eFuse 只读状态"
  );

  return rows;
}

// Step 1: User selects COM7 via Web Serial (user gesture first, then read-only PnP single-board guard)
els.btnSelectRom.addEventListener("click", async () => {
  if (state.running) return;
  state.running = true;
  updateControls();
  try {
    setStatus("请在浏览器弹窗中选择当前 ROM 态串口（COM7 / USB 串行设备）…", "muted");
    const port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: ESPRESSIF_VID }],
    });
    const info = port.getInfo();
    const vidHex = info.usbVendorId != null ? `0x${info.usbVendorId.toString(16).padStart(4, "0")}` : "unknown";
    const pidHex = info.usbProductId != null ? `0x${info.usbProductId.toString(16).padStart(4, "0")}` : "unknown";
    log(`用户已选择 Web Serial 端口 (${vidHex}:${pidHex})，尚未打开串口。正在执行只读 Windows PnP 单板核验…`);

    const pnp = await fetchJson("/api/b02b2-pnp");
    const presentComs = (pnp.espressifNodes || []).filter((n) => n.present && n.comPort);
    if (presentComs.length !== 1) {
      state.port = null;
      state.pnpBefore = null;
      throw new Error(`期望仅 1 个在位乐鑫 COM 口，实际检测到 ${presentComs.length} 个（${presentComs.map((n) => n.comPort).join(", ") || "无"}）。请核查硬件隔离后重试。`);
    }
    const node = presentComs[0];
    if (node.canonicalMac !== EXPECTED_CANONICAL_MAC || node.observedUsbMode !== "usb_serial_jtag") {
      state.port = null;
      state.pnpBefore = null;
      throw new Error(`在位设备不符合预期 ROM 态黑白屏：com=${node.comPort}, mac=${node.canonicalMac}, mode=${node.observedUsbMode}。立即暂停。`);
    }

    state.port = port;
    state.portInfo = { usbVendorId: info.usbVendorId ?? null, usbProductId: info.usbProductId ?? null, vidHex, pidHex };
    state.pnpBefore = pnp;
    log(`只读 PnP 核验通过：唯一在位乐鑫串口 ${node.comPort} (${node.usbSerialNumber}, mode=${node.observedUsbMode}, ContainerId=${node.containerId})。`);
    setStatus(`已授权 ${node.comPort} (${vidHex}:${pidHex}) 且单板 ROM 态核验通过。点击“步骤 2”开始纯只读寄存器采集。`, "ok");
  } catch (err) {
    log(`步骤 1 未完成: ${err.name}: ${err.message}`);
    setStatus(`步骤 1 未完成: ${err.message}`, "err");
  } finally {
    state.running = false;
    updateControls();
  }
});

// Step 2: Execute strictly read-only ROM register reads, close cleanly without reset, compare & archive
els.btnRun.addEventListener("click", async () => {
  if (!state.port || state.running) return;
  state.running = true;
  state.steps = [];
  state.comparison = [];
  state.commLogs = [];
  state.usbDisconnectedDuringRun = false;
  state.lastBundle = null;
  updateControls();
  renderSteps();
  renderComparison();
  setStatus("正在执行 B-02b-2 纯只读寄存器采集（固定 115200，no_reset，零 Stub，零写入，零复位）…", "muted");

  const startedAt = nowIso();
  const targetPort = state.port;
  let transport = null;
  let loader = null;
  let fatalError = null;
  const collected = {};

  const onDisconnect = (ev) => {
    if (ev.target === targetPort) {
      state.usbDisconnectedDuringRun = true;
      log("[USB 事件] 目标 SerialPort 发生 disconnect！", true);
    }
  };
  navigator.serial.addEventListener("disconnect", onDisconnect);

  const terminal = {
    clean: () => {},
    writeLine: (line) => log(`[esptool-js] ${line}`, true),
    write: (text) => {
      if (text && text.trim()) log(`[esptool-js] ${text.trim()}`, true);
    },
  };

  try {
    const { Transport, ESPLoader } = await import("../../vendor/esptool-js/bundle.js");
    transport = new Transport(targetPort, true);

    // Runtime hard safety guards: forbid any signal/reset/stub/write calls!
    const blockForbidden = (methodName) => () => {
      throw new Error(`SAFETY_VIOLATION_BLOCKED: B-02b-2 strictly forbids calling ${methodName}()`);
    };
    transport.setDTR = blockForbidden("transport.setDTR");
    transport.setRTS = blockForbidden("transport.setRTS");
    transport.setSignals = blockForbidden("transport.setSignals");

    loader = new ESPLoader({
      transport,
      baudrate: 115200,
      romBaudrate: 115200,
      terminal,
    });
    loader.writeReg = blockForbidden("loader.writeReg");
    loader.runStub = blockForbidden("loader.runStub");
    loader.writeFlash = blockForbidden("loader.writeFlash");
    loader.eraseFlash = blockForbidden("loader.eraseFlash");
    loader.hardReset = blockForbidden("loader.hardReset");
    loader.after = blockForbidden("loader.after");

    // Step 1: ROM SYNC (no_reset)
    await runStep(
      "R01",
      "ROM SYNC (no_reset)",
      "open({baudRate:115200}) + openAndSync('no_reset', 7)，零 DTR/RTS 复位",
      "纯 ROM 同步，无持久状态变化",
      async () => {
        await loader.openAndSync("no_reset", 7);
        const stubDetected = Boolean(loader.syncStubDetected);
        collected.sync = { syncOk: true, syncStubDetected: stubDetected, romBaudrate: 115200 };
        return {
          data: collected.sync,
          summary: `SYNC 成功 (syncStubDetected=${stubDetected})`,
        };
      }
    );

    // Step 2: Chip ID
    await runStep(
      "R02",
      "读取 Chip ID",
      "identifyChip() -> GET_SECURITY_INFO (0x14)",
      "纯 ROM 只读",
      async () => {
        const chipObj = await loader.identifyChip();
        loader.applyDetectedChip(chipObj);
        const chipId = await loader.getChipId();
        if (chipId !== ESP32S3_CHIP_ID) {
          throw new Error(`Chip ID 异常：实际 ${chipId}，预期 ${ESP32S3_CHIP_ID}`);
        }
        collected.chipId = chipId;
        collected.chipName = loader.chip.CHIP_NAME;
        collected.secureDownloadMode = Boolean(loader.secureDownloadMode);
        return {
          data: { chipId, chipName: collected.chipName, secureDownloadMode: collected.secureDownloadMode },
          summary: `Chip ID=${chipId} (${collected.chipName}), SDM=${collected.secureDownloadMode}`,
        };
      }
    );

    // Step 3: Base MAC + fail-closed monochrome identity check
    await runStep(
      "R03",
      "读取 Base MAC 并核验黑白屏身份",
      "readMac() -> ESP_READ_REG(0x60007044, 0x60007048)",
      "纯 ROM 只读",
      async () => {
        const mac = String(await loader.chip.readMac(loader)).toLowerCase();
        const matchesTarget = mac === EXPECTED_MONO_MAC;
        if (!matchesTarget) {
          throw new Error(`Base MAC 不匹配！实测=${mac}，预期=${EXPECTED_MONO_MAC}`);
        }
        collected.baseMac = mac;
        return {
          data: { baseMac: mac, expectedMonoMac: EXPECTED_MONO_MAC, matchesTarget },
          summary: `MAC=${mac}（与黑白屏目标一致）`,
        };
      }
    );

    // Step 4: Chip Revision & Features
    await runStep(
      "R04",
      "读取 Chip Revision 与特性",
      "getChipDescription() + getMajorChipVersion() + getMinorChipVersion() + getChipFeatures() + getCrystalFreq()",
      "纯 ROM 只读（eFuse Block1/2）",
      async () => {
        const description = await loader.chip.getChipDescription(loader);
        const majorRev = await loader.chip.getMajorChipVersion(loader);
        const minorRev = await loader.chip.getMinorChipVersion(loader);
        const features = await loader.chip.getChipFeatures(loader);
        const crystalMHz = await loader.chip.getCrystalFreq(loader);
        collected.description = description;
        collected.majorRev = majorRev;
        collected.minorRev = minorRev;
        collected.features = features;
        collected.crystalMHz = crystalMHz;
        return {
          data: { description, majorRev, minorRev, features, crystalMHz },
          summary: `${description} | ${features.join(", ")} | XTAL ${crystalMHz} MHz`,
        };
      }
    );

    // Step 5: Security Info
    await runStep(
      "R05",
      "读取 Security Info",
      "getSecurityInfo(false) -> GET_SECURITY_INFO (0x14)",
      "纯 ROM 只读",
      async () => {
        const sec = await loader.getSecurityInfo(false);
        collected.securityInfo = sec;
        return {
          data: sec,
          summary: `flags=0x${sec.flags.toString(16)}, flashCryptCnt=${sec.flashCryptCnt}, chipId=${sec.chipId}, apiVer=${sec.apiVersion}, SDM=${Boolean(sec.parsedFlags?.SECURE_DOWNLOAD_ENABLE)}`,
        };
      }
    );

    // Step 6: GPIO_STRAP_REG
    await runStep(
      "R06",
      "读取 GPIO_STRAP_REG",
      `readReg(0x${RO_REGS.GPIO_STRAP_REG.toString(16)})`,
      "纯 ROM 只读（零写入）",
      async () => {
        const val = (await loader.readReg(RO_REGS.GPIO_STRAP_REG)) >>> 0;
        const gpio0SpiBootBit3 = Boolean(val & (1 << 3));
        const rawHex = `0x${val.toString(16).padStart(8, "0")}`;
        collected.gpioStrap = { address: "0x60004038", rawHex, rawUint32: val, gpio0SpiBootBit3 };
        return {
          data: collected.gpioStrap,
          summary: `GPIO_STRAP=${rawHex} (bit3 GPIO0=${gpio0SpiBootBit3 ? "1/SPI_BOOT" : "0/DOWNLOAD_BOOT"})`,
        };
      }
    );

    // Step 7: RTC_CNTL_OPTION1_REG, WDTCONFIG0, SWD_CONF, UARTDEV_BUF_NO
    await runStep(
      "R07",
      "读取 RTC_CNTL_OPTION1 / WDTCONFIG0 / SWD_CONF / UARTDEV_BUF_NO",
      "readReg(0x6000812c, 0x60008098, 0x600080b4, 0x3fcef14c)",
      "纯 ROM 只读（零寄存器写入、未清除 FORCE_DOWNLOAD_BOOT、未修改看门狗）",
      async () => {
        const opt1 = (await loader.readReg(RO_REGS.RTC_CNTL_OPTION1_REG)) >>> 0;
        const wdt0 = (await loader.readReg(RO_REGS.RTC_CNTL_WDTCONFIG0_REG)) >>> 0;
        const swd = (await loader.readReg(RO_REGS.RTC_CNTL_SWD_CONF_REG)) >>> 0;
        const bufNoRaw = (await loader.readReg(RO_REGS.UARTDEV_BUF_NO)) >>> 0;
        const bufNo = bufNoRaw & 0xff;
        const usbModeLabel = bufNo === 4 ? "USB-Serial/JTAG(4)" : bufNo === 3 ? "USB-OTG(3)" : `UART(${bufNo})`;

        collected.rtcCntlOption1 = {
          address: "0x6000812c",
          rawHex: `0x${opt1.toString(16).padStart(8, "0")}`,
          rawUint32: opt1,
          forceDownloadBootBit0: Boolean(opt1 & 1),
        };
        collected.rtcCntlWdtConfig0 = {
          address: "0x60008098",
          rawHex: `0x${wdt0.toString(16).padStart(8, "0")}`,
          rawUint32: wdt0,
          wdtEnBit31: Boolean(wdt0 & 0x80000000),
        };
        collected.rtcCntlSwdConf = {
          address: "0x600080b4",
          rawHex: `0x${swd.toString(16).padStart(8, "0")}`,
          rawUint32: swd,
          autoFeedBit31: Boolean(swd & 0x80000000),
          disableBit30: Boolean(swd & 0x40000000),
        };
        collected.uartdevBufNo = {
          address: "0x3fcef14c",
          rawHex: `0x${bufNoRaw.toString(16)}`,
          rawUint32: bufNoRaw,
          lowByte: bufNo,
          mode: usbModeLabel,
        };
        return {
          data: {
            rtcCntlOption1: collected.rtcCntlOption1,
            rtcCntlWdtConfig0: collected.rtcCntlWdtConfig0,
            rtcCntlSwdConf: collected.rtcCntlSwdConf,
            uartdevBufNo: collected.uartdevBufNo,
          },
          summary: `OPTION1=${collected.rtcCntlOption1.rawHex} (FORCE_DL=${collected.rtcCntlOption1.forceDownloadBootBit0}) | WDT0=${collected.rtcCntlWdtConfig0.rawHex} (EN=${collected.rtcCntlWdtConfig0.wdtEnBit31}) | SWD=${collected.rtcCntlSwdConf.rawHex} | BUF_NO=${usbModeLabel}`,
        };
      }
    );
  } catch (err) {
    fatalError = `${err?.name || "Error"}: ${err?.message || String(err)}`;
    log(`B-02b-2 执行中止: ${fatalError}`);
  } finally {
    // Step 8: Cleanly close serial port WITHOUT reset or exiting ROM
    await runStep(
      "R08",
      "正常关闭串口（不发复位、不退出 ROM）",
      "transport.disconnect() -> reader.cancel() + port.close()",
      "仅释放主机串口句柄；设备继续停留在当前 1200 bps ROM 状态",
      async () => {
        if (transport) {
          await transport.disconnect();
        }
        return {
          data: { closed: targetPort.readable === null && targetPort.writable === null },
          summary: `串口已关闭 (readable=${targetPort.readable === null ? "null" : "open"}, writable=${targetPort.writable === null ? "null" : "open"})，未执行任何复位`,
        };
      }
    );
    navigator.serial.removeEventListener("disconnect", onDisconnect);
  }

  // Post-read Windows PnP verification (confirm device stayed in ROM COM7 unchanged)
  try {
    state.pnpAfter = await fetchJson("/api/b02b2-pnp");
    const afterComs = (state.pnpAfter.espressifNodes || []).filter((n) => n.present && n.comPort);
    log(`采集后 Windows PnP 复核：在位乐鑫串口 = ${afterComs.map((n) => `${n.comPort}(${n.usbSerialNumber},${n.observedUsbMode})`).join(", ") || "无"}`);
  } catch (err) {
    log(`采集后 PnP 复核失败: ${err.message}`);
  }

  if (!fatalError) {
    state.comparison = buildComparisonRows(state.baseline, collected);
    renderComparison();
  }

  const ua = navigator.userAgent;
  const browserBrand = ua.includes("Edg/") ? "Edge" : ua.includes("Chrome/") ? "Chrome" : "Other";
  const allPassed = !fatalError && state.steps.every((s) => s.ok);
  const bundle = {
    phase: "B-02b-2",
    startedAt,
    completedAt: nowIso(),
    browser: {
      brand: browserBrand,
      userAgent: ua,
      isSecureContext: Boolean(window.isSecureContext),
      locationHref: window.location.href,
    },
    portInfo: state.portInfo,
    expectedTargetMac: EXPECTED_MONO_MAC,
    safetyAudit: {
      flashWritten: false,
      flashErased: false,
      efuseModified: false,
      ramStubUploaded: false,
      registersWritten: false,
      watchdogModified: false,
      forceDownloadBootCleared: false,
      dtrRtsResetExecuted: false,
      watchdogResetExecuted: false,
      romExited: false,
      usbDisconnectedDuringRun: state.usbDisconnectedDuringRun,
      runtimeWriteGuardsActive: true,
    },
    allPassed,
    fatalError,
    pnpBefore: state.pnpBefore,
    pnpAfter: state.pnpAfter,
    b02aBaseline: state.baseline,
    collected,
    comparison: state.comparison,
    steps: state.steps,
    logs: state.logs,
    commLogs: state.commLogs,
  };
  state.lastBundle = bundle;

  try {
    const res = await fetch("/api/b02b2-result", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(bundle),
    });
    if (!res.ok) throw new Error(`HTTP ${res.status}: ${await res.text()}`);
    const saved = await res.json();
    log(`[归档成功] runId=${saved.runId}, report=${saved.reportPath}`);
    setStatus(`B-02b-2 已完成并自动归档：${saved.reportPath}`, allPassed ? "ok" : "err");
  } catch (err) {
    log(`[归档失败] ${err.message}`);
    setStatus(`采集已完成，但自动归档失败：${err.message}`, "err");
  } finally {
    state.running = false;
    updateControls();
  }
});

els.btnCopyJson.addEventListener("click", async () => {
  if (!state.lastBundle) return;
  await navigator.clipboard.writeText(JSON.stringify(state.lastBundle, null, 2));
  setStatus("已复制完整 JSON 到剪贴板。", "ok");
});

// Initialize: load B-02a baseline (read-only) and show environment summary
(async function init() {
  try {
    state.baseline = await fetchJson("/api/b02a-baseline");
    const ua = navigator.userAgent;
    const brand = ua.includes("Edg/") ? "Edge" : ua.includes("Chrome/") ? "Chrome" : "Other";
    els.envInfo.textContent =
      `浏览器：${brand} | 安全上下文：${window.isSecureContext} | Web Serial：${Boolean(navigator.serial)} | ` +
      `已加载 B-02a 手动 BOOT 基线 (${state.baseline.experimentId}: GPIO_STRAP=${state.baseline.gpioStrap.rawHex}, OPTION1=${state.baseline.rtcCntlOption1.rawHex}, WDT0=${state.baseline.rtcCntlWdtConfig0.rawHex}, BUF_NO=${state.baseline.uartdevBufNo.rawHex})`;
    log(`页面初始化完成，已只读加载 B-02a 基线 ${state.baseline.experimentId}。`);
  } catch (err) {
    els.envInfo.textContent = `加载 B-02a 基线失败: ${err.message}`;
    els.envInfo.className = "err";
    log(`初始化错误: ${err.message}`);
  }
  updateControls();
})();
